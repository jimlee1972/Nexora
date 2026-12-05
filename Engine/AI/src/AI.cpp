#include "Nexora/AI/AI.h"
#include "PolicyInternal.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <queue>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace nexora::ai {
namespace {
constexpr double kEpsilon = 1e-9;

bool Finite(Vec3 value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

Vec3 Add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Mul(Vec3 value, double scale) { return {value.x * scale, value.y * scale, value.z * scale}; }
double LengthSquared(Vec3 value) {
  return value.x * value.x + value.y * value.y + value.z * value.z;
}
double Length(Vec3 value) { return std::sqrt(LengthSquared(value)); }
Vec3 Normalize(Vec3 value) {
  const auto length = Length(value);
  return length > kEpsilon ? Mul(value, 1.0 / length) : Vec3{};
}

double Distance(Vec3 a, Vec3 b) { return Length(Sub(a, b)); }

// width * height in GridCostField's member-initializer list runs before the constructor body can
// validate anything; an overflowing product would silently undersize costs_ while width_/height_
// keep their large, non-zero, un-reset values, making every in-range Set()/Cost() index an
// out-of-bounds access into a too-small vector. Returns 0 (an intentionally empty field) for a
// zero dimension or an overflowing product alike, so the constructor body's existing
// width_==0/height_==0 reset can be extended with an emptiness check to catch both cases.
std::size_t SafeGridArea(std::size_t width, std::size_t height) {
  if (width == 0 || height == 0 || width > std::numeric_limits<std::size_t>::max() / height)
    return 0;
  return width * height;
}

std::int64_t CrowdCell(double x, double size) {
  return static_cast<std::int64_t>(std::floor(x / size));
}

std::uint64_t CrowdKey(std::int64_t x, std::int64_t z) {
  const auto ux = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x));
  const auto uz = static_cast<std::uint64_t>(static_cast<std::uint32_t>(z));
  return (ux << 32U) | uz;
}

double CurveValue(const UtilityConsideration &consideration) {
  const auto input = std::clamp(consideration.input, 0.0, 1.0);
  switch (consideration.curve) {
  case UtilityCurve::Linear:
    return input;
  case UtilityCurve::Inverse:
    return 1.0 - input;
  case UtilityCurve::Quadratic:
    return input * input;
  case UtilityCurve::Step:
    return input >= consideration.threshold ? 1.0 : 0.0;
  }
  return 0.0;
}
} // namespace

GridCostField::GridCostField(Vec3 origin, double cell_size, std::size_t width, std::size_t height,
                             double default_cost)
    : origin_(origin), cell_size_(cell_size), width_(width), height_(height),
      costs_(SafeGridArea(width, height), std::max(0.0, default_cost)) {
  if (!Finite(origin_) || !std::isfinite(cell_size_) || cell_size_ <= 0.0 || width_ == 0 ||
      height_ == 0 || costs_.empty()) {
    cell_size_ = 0.0;
    width_ = 0;
    height_ = 0;
    costs_.clear();
  }
}

bool GridCostField::Set(std::size_t x, std::size_t z, double cost) {
  if (x >= width_ || z >= height_ || !std::isfinite(cost) || cost < 0.0)
    return false;
  costs_[z * width_ + x] = cost;
  ++generation_;
  return true;
}

double GridCostField::Cost(Vec3 position) const {
  if (cell_size_ <= 0.0 || !Finite(position))
    return 0.0;
  const auto x = static_cast<std::int64_t>(std::floor((position.x - origin_.x) / cell_size_));
  const auto z = static_cast<std::int64_t>(std::floor((position.z - origin_.z) / cell_size_));
  if (x < 0 || z < 0 || static_cast<std::size_t>(x) >= width_ ||
      static_cast<std::size_t>(z) >= height_)
    return 0.0;
  return costs_[static_cast<std::size_t>(z) * width_ + static_cast<std::size_t>(x)];
}

bool HierarchicalNavigationWorld::AddRegion(NavRegion region) {
  if (generation_ == std::numeric_limits<std::uint64_t>::max() || region.id == 0 ||
      regions_.contains(region.id))
    return false;
  for (const auto neighbour : region.neighbours)
    if (neighbour == 0 || neighbour == region.id)
      return false;
  regions_.emplace(region.id, std::move(region));
  ++generation_;
  return true;
}

bool HierarchicalNavigationWorld::AddNode(NavNode node) {
  if (generation_ == std::numeric_limits<std::uint64_t>::max() || node.id == 0 ||
      node.region == 0 || !regions_.contains(node.region) || nodes_.contains(node.id) ||
      !Finite(node.position))
    return false;
  for (const auto neighbour : node.neighbours)
    if (neighbour == 0 || neighbour == node.id)
      return false;
  nodes_.emplace(node.id, std::move(node));
  ++generation_;
  return true;
}

bool HierarchicalNavigationWorld::RemoveRegion(NavRegionId region) {
  if (generation_ == std::numeric_limits<std::uint64_t>::max() || !regions_.erase(region))
    return false;
  for (auto it = nodes_.begin(); it != nodes_.end();) {
    if (it->second.region == region)
      it = nodes_.erase(it);
    else
      ++it;
  }
  std::erase_if(action_edges_, [&](const auto &entry) {
    return !nodes_.contains(entry.second.from) || !nodes_.contains(entry.second.to);
  });
  ++generation_;
  return true;
}

bool HierarchicalNavigationWorld::ReplaceTopology(std::vector<NavRegion> regions,
                                                  std::vector<NavNode> nodes,
                                                  bool complete_region_search,
                                                  std::vector<NavigationActionEdge> action_edges) {
  if (generation_ == std::numeric_limits<std::uint64_t>::max())
    return false;
  std::unordered_map<NavRegionId, NavRegion> replacement_regions;
  std::unordered_map<NavNodeId, NavNode> replacement_nodes;
  for (auto &region : regions) {
    const auto id = region.id;
    if (id == 0 || !replacement_regions.emplace(id, std::move(region)).second)
      return false;
  }
  for (auto &node : nodes) {
    const auto id = node.id;
    if (id == 0 || !Finite(node.position) || !replacement_regions.contains(node.region) ||
        !replacement_nodes.emplace(id, std::move(node)).second)
      return false;
  }
  for (const auto &[id, region] : replacement_regions) {
    std::unordered_set<NavRegionId> seen;
    for (const auto next : region.neighbours)
      if (next == id || !replacement_regions.contains(next) || !seen.insert(next).second)
        return false;
  }
  for (const auto &[id, node] : replacement_nodes) {
    std::unordered_set<NavNodeId> seen;
    for (const auto next : node.neighbours)
      if (next == id || !replacement_nodes.contains(next) || !seen.insert(next).second)
        return false;
  }
  if (action_edges.size() > MaximumNavigationActionEdges)
    return false;
  std::map<std::pair<NavNodeId, NavNodeId>, NavigationActionEdge> replacement_actions;
  for (const auto &edge : action_edges) {
    const auto from = replacement_nodes.find(edge.from);
    if (from == replacement_nodes.end() || !replacement_nodes.contains(edge.to) || !edge.action ||
        !std::isfinite(edge.additional_cost) || edge.additional_cost < 0 ||
        edge.additional_cost > MaximumNavigationAdditionalCost ||
        std::ranges::find(from->second.neighbours, edge.to) == from->second.neighbours.end() ||
        !replacement_actions.emplace(std::pair{edge.from, edge.to}, edge).second)
      return false;
  }
  action_edges_.swap(replacement_actions);
  regions_.swap(replacement_regions);
  nodes_.swap(replacement_nodes);
  complete_region_search_ = complete_region_search;
  ++generation_;
  return true;
}

const NavNode *HierarchicalNavigationWorld::FindNode(NavNodeId node) const {
  const auto found = nodes_.find(node);
  return found == nodes_.end() ? nullptr : &found->second;
}

std::optional<NavigationPath>
HierarchicalNavigationWorld::FindPath(NavNodeId start, NavNodeId goal,
                                      const INavigationCostProvider *cost) const {
  return FindPathImpl(start, goal, cost, nullptr);
}
std::optional<NavigationPath>
HierarchicalNavigationWorld::FindPath(NavNodeId start, NavNodeId goal,
                                      const NavigationTraversalPolicy &policy,
                                      const INavigationCostProvider *cost) const {
  return FindPathImpl(start, goal, cost, &policy);
}
std::optional<NavigationPath>
HierarchicalNavigationWorld::FindPathImpl(NavNodeId start, NavNodeId goal,
                                          const INavigationCostProvider *cost,
                                          const NavigationTraversalPolicy *policy) const {
  const auto start_it = nodes_.find(start);
  const auto goal_it = nodes_.find(goal);
  if (start_it == nodes_.end() || goal_it == nodes_.end())
    return std::nullopt;
  const bool complete_regions = complete_region_search_ || policy != nullptr;

  std::unordered_set<NavRegionId> allowed_regions;
  if (start_it->second.region == goal_it->second.region && !complete_regions) {
    allowed_regions.insert(start_it->second.region);
  } else {
    std::queue<NavRegionId> open_regions;
    std::unordered_map<NavRegionId, NavRegionId> parent_regions;
    open_regions.push(start_it->second.region);
    parent_regions[start_it->second.region] = 0;
    while (!open_regions.empty() &&
           (complete_regions || !parent_regions.contains(goal_it->second.region))) {
      const auto current = open_regions.front();
      open_regions.pop();
      const auto region = regions_.find(current);
      if (region == regions_.end())
        continue;
      for (const auto next : region->second.neighbours) {
        if (!regions_.contains(next) || parent_regions.contains(next))
          continue;
        parent_regions[next] = current;
        open_regions.push(next);
      }
    }
    if (!parent_regions.contains(goal_it->second.region))
      return std::nullopt;
    if (complete_regions) {
      for (const auto &[id, parent_region] : parent_regions) {
        (void)parent_region;
        allowed_regions.insert(id);
      }
    } else {
      for (auto at = goal_it->second.region; at != 0; at = parent_regions.at(at))
        allowed_regions.insert(at);
    }
  }

  struct Candidate final {
    double total{};
    NavNodeId node{};
    bool operator>(const Candidate &other) const {
      if (total != other.total)
        return total > other.total;
      return node > other.node;
    }
  };

  std::priority_queue<Candidate, std::vector<Candidate>, std::greater<>> open;
  std::unordered_map<NavNodeId, double> distance{{start, 0.0}};
  std::unordered_map<NavNodeId, NavNodeId> parent{{start, 0}};
  open.push({0.0, start});

  while (!open.empty()) {
    const auto current = open.top();
    open.pop();
    if (current.node == goal)
      break;
    const auto current_it = nodes_.find(current.node);
    if (current_it == nodes_.end() || !allowed_regions.contains(current_it->second.region))
      continue;
    const auto known = distance.find(current.node);
    if (known == distance.end() || current.total > known->second + kEpsilon)
      continue;
    for (const auto next_id : current_it->second.neighbours) {
      const auto next_it = nodes_.find(next_id);
      if (next_it == nodes_.end() || !allowed_regions.contains(next_it->second.region))
        continue;
      auto edge = Distance(current_it->second.position, next_it->second.position);
      if (const auto at = action_edges_.find({current.node, next_id}); at != action_edges_.end()) {
        edge += at->second.additional_cost;
        if (policy) {
          const auto action_cost = policy->ActionCost(at->second.action);
          if (!action_cost)
            continue;
          edge += *action_cost;
        }
      }
      if (cost)
        edge += std::max(0.0, cost->Cost(next_it->second.position));
      const auto next_distance = current.total + edge;
      const auto existing = distance.find(next_id);
      if (existing == distance.end() || next_distance + kEpsilon < existing->second) {
        distance[next_id] = next_distance;
        parent[next_id] = current.node;
        open.push({next_distance, next_id});
      }
    }
  }

  if (!parent.contains(goal))
    return std::nullopt;
  std::vector<NavNodeId> path;
  for (auto at = goal; at != 0; at = parent.at(at))
    path.push_back(at);
  std::ranges::reverse(path);
  return NavigationPath{std::move(path), generation_,
                        policy ? std::make_optional(*policy) : std::nullopt};
}

NavigationQueryScheduler::NavigationQueryScheduler(std::size_t budget_per_tick)
    : budget_per_tick_(budget_per_tick) {}

NavigationRequestId NavigationQueryScheduler::Submit(AgentId agent, NavNodeId start, NavNodeId goal,
                                                     std::int32_t priority, std::uint64_t tick,
                                                     std::uint64_t navigation_generation) {
  return SubmitOwned(agent, start, goal, priority, tick, navigation_generation, std::nullopt);
}
NavigationRequestId NavigationQueryScheduler::Submit(AgentId agent, NavNodeId start, NavNodeId goal,
                                                     std::int32_t priority, std::uint64_t tick,
                                                     std::uint64_t navigation_generation,
                                                     const NavigationTraversalPolicy &policy) {
  return SubmitOwned(agent, start, goal, priority, tick, navigation_generation, policy);
}
NavigationRequestId NavigationQueryScheduler::SubmitOwned(
    AgentId agent, NavNodeId start, NavNodeId goal, std::int32_t priority, std::uint64_t tick,
    std::uint64_t navigation_generation, std::optional<NavigationTraversalPolicy> policy) {
  if (agent == 0 || start == 0 || goal == 0)
    return 0;
  if (const auto old = latest_by_agent_.find(agent); old != latest_by_agent_.end())
    Cancel(old->second);
  const auto id = next_id_++;
  pending_.push_back(
      {{id, agent, start, goal, priority, tick, navigation_generation}, false, std::move(policy)});
  latest_by_agent_[agent] = id;
  ++stats_.submitted;
  return id;
}

bool NavigationQueryScheduler::Cancel(NavigationRequestId id) {
  for (auto &work : in_flight_) {
    if (work.request.id == id && !work.cancelled) {
      work.cancelled = true;
      work.cancellation.Cancel();
      ++stats_.cancelled;
      return true;
    }
  }
  for (auto &pending : pending_) {
    if (pending.request.id != id || pending.cancelled)
      continue;
    pending.cancelled = true;
    ++stats_.cancelled;
    return true;
  }
  return false;
}

void NavigationQueryScheduler::SortPending(std::uint64_t tick) {
  std::ranges::stable_sort(pending_, [tick](const Pending &a, const Pending &b) {
    if (a.cancelled != b.cancelled)
      return !a.cancelled;
    if (a.request.priority != b.request.priority)
      return a.request.priority > b.request.priority;
    const auto age_a = tick >= a.request.submitted_tick ? tick - a.request.submitted_tick : 0;
    const auto age_b = tick >= b.request.submitted_tick ? tick - b.request.submitted_tick : 0;
    if (age_a != age_b)
      return age_a > age_b;
    return a.request.id < b.request.id;
  });
}

std::size_t NavigationQueryScheduler::Process(const HierarchicalNavigationWorld &world,
                                              std::uint64_t tick,
                                              const INavigationCostProvider *cost) {
  if (!in_flight_.empty())
    throw std::logic_error("collect asynchronous navigation before synchronous processing");
  SortPending(tick);

  std::size_t processed = 0;
  std::vector<Pending> deferred;
  deferred.reserve(pending_.size());
  for (auto &pending : pending_) {
    if (pending.cancelled) {
      results_.push_back({pending.request.id, pending.request.agent,
                          NavigationResultStatus::Cancelled, std::nullopt});
      const auto latest = latest_by_agent_.find(pending.request.agent);
      if (latest != latest_by_agent_.end() && latest->second == pending.request.id)
        latest_by_agent_.erase(latest);
      continue;
    }
    if (processed >= budget_per_tick_) {
      deferred.push_back(std::move(pending));
      continue;
    }
    ++processed;
    if (pending.request.navigation_generation != world.Generation()) {
      results_.push_back(
          {pending.request.id, pending.request.agent, NavigationResultStatus::Stale, std::nullopt});
      ++stats_.stale;
    } else {
      auto path =
          pending.policy
              ? world.FindPath(pending.request.start, pending.request.goal, *pending.policy, cost)
              : world.FindPath(pending.request.start, pending.request.goal, cost);
      const auto status =
          path ? NavigationResultStatus::Completed : NavigationResultStatus::Unreachable;
      results_.push_back({pending.request.id, pending.request.agent, status, std::move(path)});
      ++stats_.completed;
    }
    const auto latest = latest_by_agent_.find(pending.request.agent);
    if (latest != latest_by_agent_.end() && latest->second == pending.request.id)
      latest_by_agent_.erase(latest);
  }
  pending_ = std::move(deferred);
  stats_.deferred += pending_.size();
  stats_.max_processed_per_tick = std::max(stats_.max_processed_per_tick, processed);
  return processed;
}

std::size_t
NavigationQueryScheduler::Dispatch(core::JobSystem &jobs, const HierarchicalNavigationWorld &world,
                                   std::uint64_t tick,
                                   std::shared_ptr<const INavigationCostProvider> cost) {
  if (dispatch_tick_ && tick < *dispatch_tick_)
    throw std::invalid_argument("navigation dispatch ticks must be monotonic");
  if (!dispatch_tick_ || tick != *dispatch_tick_) {
    dispatch_tick_ = tick;
    dispatched_this_tick_ = 0;
  }
  SortPending(tick);
  std::shared_ptr<const HierarchicalNavigationWorld> snapshot;
  std::size_t dispatched = 0;
  while (!pending_.empty()) {
    const auto pending = pending_.front();
    const auto &request = pending.request;
    if (pending.cancelled || request.navigation_generation != world.Generation()) {
      results_.push_back(
          {request.id, request.agent,
           pending.cancelled ? NavigationResultStatus::Cancelled : NavigationResultStatus::Stale,
           std::nullopt});
      if (!pending.cancelled)
        ++stats_.stale;
      const auto latest = latest_by_agent_.find(request.agent);
      if (latest != latest_by_agent_.end() && latest->second == request.id)
        latest_by_agent_.erase(latest);
      pending_.erase(pending_.begin());
      continue;
    }
    if (dispatched_this_tick_ >= budget_per_tick_ || in_flight_.size() >= budget_per_tick_)
      break;
    if (!snapshot)
      snapshot = std::make_shared<const HierarchicalNavigationWorld>(world);
    InFlight work{request,
                  std::make_shared<NavigationResult>(NavigationResult{
                      request.id, request.agent, NavigationResultStatus::Failed, {}}),
                  {},
                  {},
                  false};
    // Allocate the tracking slot before submitting: a successful job must never become untracked.
    in_flight_.reserve(in_flight_.size() + 1);
    core::JobDescriptor descriptor;
    descriptor.cancellation = work.cancellation.Token();
    descriptor.debug_name = "Navigation.FindPath";
    descriptor.function = [snapshot, cost, request, policy = pending.policy,
                           result = work.result](const auto &token) {
      if (token.IsCancellationRequested())
        return;
      auto path = policy ? snapshot->FindPath(request.start, request.goal, *policy, cost.get())
                         : snapshot->FindPath(request.start, request.goal, cost.get());
      result->status =
          path ? NavigationResultStatus::Completed : NavigationResultStatus::Unreachable;
      result->path = std::move(path);
    };
    work.job = jobs.Submit(std::move(descriptor));
    in_flight_.push_back(std::move(work));
    pending_.erase(pending_.begin());
    ++dispatched;
    ++dispatched_this_tick_;
    stats_.max_processed_per_tick = std::max(stats_.max_processed_per_tick, dispatched_this_tick_);
  }
  stats_.deferred += pending_.size();
  return dispatched;
}

std::size_t NavigationQueryScheduler::Collect(std::uint64_t navigation_generation) {
  std::size_t collected = 0;
  for (auto at = in_flight_.begin(); at != in_flight_.end();) {
    const auto status = at->job.Status();
    if (status == core::JobStatus::Queued || status == core::JobStatus::Running) {
      ++at;
      continue;
    }
    // Status synchronizes with worker completion before accessing its result storage.
    auto result = *at->result;
    if (at->cancelled || status == core::JobStatus::Cancelled) {
      result.status = NavigationResultStatus::Cancelled;
    } else if (at->request.navigation_generation != navigation_generation) {
      result.status = NavigationResultStatus::Stale;
      ++stats_.stale;
    } else if (status == core::JobStatus::Failed) {
      result.status = NavigationResultStatus::Failed;
      ++stats_.failed;
    } else {
      ++stats_.completed;
    }
    if (result.status != NavigationResultStatus::Completed)
      result.path.reset();
    results_.push_back(std::move(result));
    const auto latest = latest_by_agent_.find(at->request.agent);
    if (latest != latest_by_agent_.end() && latest->second == at->request.id)
      latest_by_agent_.erase(latest);
    at = in_flight_.erase(at);
    ++collected;
  }
  return collected;
}

std::vector<NavigationResult> NavigationQueryScheduler::DrainResults() {
  auto out = std::move(results_);
  results_.clear();
  return out;
}

std::size_t NavigationQueryScheduler::PendingCount() const noexcept {
  return static_cast<std::size_t>(
      std::ranges::count_if(pending_, [](const Pending &pending) { return !pending.cancelled; }) +
      std::ranges::count_if(in_flight_, [](const InFlight &work) { return !work.cancelled; }));
}

std::vector<CrowdResult> CrowdSystem::Solve(std::span<const CrowdAgentInput> agents) const {
  std::vector<CrowdResult> out;
  out.reserve(agents.size());
  if (agents.empty())
    return out;

  double max_radius = 0.5;
  for (const auto &agent : agents)
    if (std::isfinite(agent.radius) && agent.radius > 0.0)
      max_radius = std::max(max_radius, agent.radius);
  const auto cell_size = std::max(1.0, max_radius * 4.0);

  std::unordered_map<std::uint64_t, std::vector<std::size_t>> cells;
  cells.reserve(agents.size());
  for (std::size_t i = 0; i < agents.size(); ++i) {
    if (!Finite(agents[i].position))
      continue;
    cells[CrowdKey(CrowdCell(agents[i].position.x, cell_size),
                   CrowdCell(agents[i].position.z, cell_size))]
        .push_back(i);
  }

  for (std::size_t i = 0; i < agents.size(); ++i) {
    const auto &agent = agents[i];
    Vec3 velocity = Finite(agent.preferred_velocity) ? agent.preferred_velocity : Vec3{};
    Vec3 separation{};
    if (agent.agent != 0 && Finite(agent.position) && std::isfinite(agent.radius) &&
        agent.radius > 0.0) {
      const auto cx = CrowdCell(agent.position.x, cell_size);
      const auto cz = CrowdCell(agent.position.z, cell_size);
      for (std::int64_t dz = -1; dz <= 1; ++dz) {
        for (std::int64_t dx = -1; dx <= 1; ++dx) {
          const auto found = cells.find(CrowdKey(cx + dx, cz + dz));
          if (found == cells.end())
            continue;
          for (const auto j : found->second) {
            if (j == i)
              continue;
            const auto &other = agents[j];
            if (!Finite(other.position) || !std::isfinite(other.radius) || other.radius <= 0.0)
              continue;
            const auto away = Sub(agent.position, other.position);
            const auto distance = Length(away);
            const auto desired = agent.radius + other.radius;
            if (distance > kEpsilon && distance < desired)
              separation = Add(separation, Mul(away, (desired - distance) / (distance * desired)));
          }
        }
      }
    }
    velocity = Add(velocity, separation);
    const auto speed_limit = std::isfinite(agent.max_speed) ? std::max(0.0, agent.max_speed) : 0.0;
    const auto speed = std::min(Length(velocity), speed_limit);
    const auto direction = Normalize(velocity);
    out.push_back({agent.agent, {direction, speed, direction, CharacterMovementMode::Grounded, 0}});
  }
  return out;
}

std::optional<UtilityDecision> UtilityAI::Select(std::span<const UtilityAction> actions,
                                                 std::uint64_t tick,
                                                 std::uint32_t current_action_id,
                                                 double hysteresis) const {
  std::optional<UtilityDecision> best;
  std::optional<UtilityDecision> current;
  const auto switch_margin = std::isfinite(hysteresis) ? std::max(0.0, hysteresis) : 0.0;

  for (const auto &candidate : actions) {
    if (tick < candidate.cooldown_until_tick || !std::isfinite(candidate.bias) ||
        candidate.bias < 0.0)
      continue;
    double score = candidate.bias;
    bool valid = true;
    for (const auto &consideration : candidate.considerations) {
      if (!std::isfinite(consideration.input) || !std::isfinite(consideration.weight) ||
          consideration.weight < 0.0 || !std::isfinite(consideration.threshold)) {
        valid = false;
        break;
      }
      score *= std::pow(CurveValue(consideration), consideration.weight);
    }
    if (!valid || !std::isfinite(score))
      continue;

    const UtilityDecision decision{candidate.action, score};
    if (candidate.action.action_id == current_action_id)
      current = decision;
    if (!best || score > best->score + kEpsilon ||
        (std::abs(score - best->score) <= kEpsilon &&
         candidate.action.action_id < best->action.action_id))
      best = decision;
  }

  if (best && current && best->action.action_id != current->action.action_id &&
      best->score <= current->score + switch_margin + kEpsilon)
    return current;
  return best;
}

AISchedule SimulationLODPolicy::Classify(const AgentRelevance &relevance) const {
  if (!std::isfinite(relevance.distance) || relevance.distance < 0.0)
    return {};
  if (relevance.important || relevance.in_combat || relevance.distance <= 30.0)
    return {PerceptionLOD::Full, 1, 1, 1, false};
  if (relevance.visible || relevance.recently_interacted || relevance.distance <= 100.0)
    return {PerceptionLOD::Reduced, 4, 4, 4, false};
  if (relevance.distance <= 300.0)
    return {PerceptionLOD::Far, 16, 16, 32, false};
  return {PerceptionLOD::Dormant, 0, 0, 0, true};
}

bool SimulationLODPolicy::ShouldRun(AgentId agent, std::uint64_t tick,
                                    std::uint32_t interval_ticks) noexcept {
  if (agent == 0 || interval_ticks == 0)
    return false;
  return tick % interval_ticks == agent % interval_ticks;
}

std::vector<AIWorkItem> AISimulationScheduler::Build(std::span<const AIAgentScheduleInput> agents,
                                                     std::uint64_t tick) {
  stats_ = {};
  stats_.total_agents = agents.size();

  std::vector<AIWorkItem> work;
  work.reserve(agents.size());
  for (const auto &agent : agents) {
    const auto schedule = policy_.Classify(agent.relevance);
    if (schedule.dormant) {
      ++stats_.dormant_agents;
      continue;
    }
    ++stats_.active_agents;

    const auto perception =
        SimulationLODPolicy::ShouldRun(agent.agent, tick, schedule.perception_interval_ticks);
    const auto decision =
        SimulationLODPolicy::ShouldRun(agent.agent, tick, schedule.decision_interval_ticks);
    const auto navigation =
        SimulationLODPolicy::ShouldRun(agent.agent, tick, schedule.navigation_interval_ticks);
    stats_.perception_updates += perception ? 1U : 0U;
    stats_.decision_updates += decision ? 1U : 0U;
    stats_.navigation_updates += navigation ? 1U : 0U;
    if (perception || decision || navigation)
      work.push_back({agent.agent, schedule.lod, perception, decision, navigation});
  }
  return work;
}

PolicyEvaluation IPolicyRuntime::EvaluateAt(std::span<const PolicyObservation> observations,
                                            std::uint64_t tick, std::vector<AIAction> &actions) {
  PolicyEvaluation result{Evaluate(observations, actions)};
  if (result.status == PolicyEvaluationStatus::Ready)
    result.source_tick = tick;
  return result;
}

PolicyBatchResult PolicyRuntimeDriver::Evaluate(std::span<const PolicyObservation> observations,
                                                std::uint64_t tick) {
  std::vector<AIAction> actions;
  const auto evaluation = runtime_.EvaluateAt(observations, tick, actions);
  auto status = evaluation.status;
  const auto *identity = runtime_.PolicyId();
  std::string policy_id = identity ? identity : "";
  const auto version = runtime_.PolicyVersion();
  std::vector<AgentId> agents;
  agents.reserve(observations.size());
  for (const auto &observation : observations)
    agents.push_back(observation.agent);

  const auto fresh = evaluation.source_tick && *evaluation.source_tick <= tick &&
                     tick - *evaluation.source_tick <= max_stale_ticks_;
  if (status == PolicyEvaluationStatus::Ready && actions.size() == observations.size() && fresh &&
      detail::ValidPolicyActions(actions)) {
    auto cached = actions;
    cached_actions_.swap(cached);
    cached_agents_.swap(agents);
    cached_policy_id_.swap(policy_id);
    cached_policy_version_ = version;
    cached_tick_ = *evaluation.source_tick;
    cached_epoch_ = evaluation.epoch;
    has_cache_ = !cached_policy_id_.empty();
    return {status, std::move(actions), false, false, cached_tick_, cached_epoch_};
  }
  if (status == PolicyEvaluationStatus::Ready || status > PolicyEvaluationStatus::Invalid)
    status = PolicyEvaluationStatus::Invalid;

  const auto cache_age_valid = has_cache_ && cached_actions_.size() == observations.size() &&
                               cached_agents_ == agents && cached_policy_id_ == policy_id &&
                               cached_policy_version_ == version &&
                               cached_epoch_ == evaluation.epoch && tick >= cached_tick_ &&
                               tick - cached_tick_ <= max_stale_ticks_;
  if (status == PolicyEvaluationStatus::Deferred && cache_age_valid)
    return {status, cached_actions_, false, true, cached_tick_, cached_epoch_};

  std::vector<AIAction> fallback(observations.size(), fallback_action_);
  return {status, std::move(fallback), true, false, std::nullopt, evaluation.epoch};
}

SelfPlayFrame SelfPlayBridge::Capture() const {
  return {step_, environment_.Observe(), environment_.Rewards(), environment_.Done()};
}

std::optional<SelfPlayFrame> SelfPlayBridge::Reset(std::uint64_t seed) {
  if (!environment_.Reset(seed))
    return std::nullopt;
  step_ = 0;
  return Capture();
}

std::optional<SelfPlayFrame> SelfPlayBridge::Step(std::span<const AIAction> actions) {
  if (environment_.Done() || !environment_.ApplyActions(actions) || !environment_.StepSimulation())
    return std::nullopt;
  ++step_;
  return Capture();
}

struct SelfPlayBatchOrchestrator::Slot final {
  Slot(SelfPlayWorldId world_id, std::uint64_t world_seed, ISelfPlayEnvironment &world_environment,
       IPolicyRuntime &policy_runtime, AIAction fallback_action, std::uint64_t max_stale_ticks)
      : snapshot{world_id, world_seed, SelfPlayWorldState::Pending, std::nullopt, {}, false, false},
        environment(world_environment), bridge(environment),
        policy(policy_runtime, fallback_action, max_stale_ticks) {}

  SelfPlayWorldSnapshot snapshot;
  ISelfPlayEnvironment &environment;
  SelfPlayBridge bridge;
  PolicyRuntimeDriver policy;
};

namespace {
std::uint64_t SplitMix64(std::uint64_t value) noexcept {
  value += 0x9e3779b97f4a7c15ULL;
  value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31U);
}

// Mixes the base seed before combining it with the world ID. Adding them first made neighbouring
// base seeds share nearly every world seed (base 1234 world 2 equalled base 1235 world 1), so runs
// launched with consecutive base seeds were heavily correlated.
std::uint64_t DeriveSelfPlaySeed(std::uint64_t base_seed, SelfPlayWorldId world) noexcept {
  return SplitMix64(SplitMix64(base_seed) + world);
}
} // namespace

SelfPlayBatchOrchestrator::SelfPlayBatchOrchestrator(
    IPolicyRuntime &runtime, AIAction fallback_action, std::uint64_t max_stale_ticks,
    std::uint64_t base_seed, std::size_t max_worlds, std::size_t worlds_per_tick)
    : runtime_(runtime), fallback_action_(fallback_action), max_stale_ticks_(max_stale_ticks),
      base_seed_(base_seed), max_worlds_(max_worlds), worlds_per_tick_(worlds_per_tick) {
  if (max_worlds_ == 0 || worlds_per_tick_ == 0)
    throw std::invalid_argument("self-play world and per-tick budgets must be non-zero");
  slots_.reserve(max_worlds_);
}

SelfPlayBatchOrchestrator::~SelfPlayBatchOrchestrator() = default;

std::optional<SelfPlayWorldId>
SelfPlayBatchOrchestrator::AddWorld(ISelfPlayEnvironment &environment) {
  if (slots_.size() >= max_worlds_ || next_world_id_ == 0)
    return std::nullopt;
  for (const auto &slot : slots_)
    if (&slot->environment == &environment)
      return std::nullopt;

  const auto id = next_world_id_++;
  slots_.push_back(std::make_unique<Slot>(id, DeriveSelfPlaySeed(base_seed_, id), environment,
                                          runtime_, fallback_action_, max_stale_ticks_));
  RefreshStats();
  return id;
}

bool SelfPlayBatchOrchestrator::Retire(SelfPlayWorldId world) {
  const auto found = std::ranges::find_if(slots_, [world](const auto &slot) {
    return slot->snapshot.id == world && (slot->snapshot.state == SelfPlayWorldState::Completed ||
                                          slot->snapshot.state == SelfPlayWorldState::Failed);
  });
  if (found == slots_.end())
    return false;

  const auto index = static_cast<std::size_t>(std::distance(slots_.begin(), found));
  slots_.erase(found);
  if (slots_.empty())
    next_slot_ = 0;
  else {
    if (index < next_slot_)
      --next_slot_;
    next_slot_ %= slots_.size();
  }
  RefreshStats();
  return true;
}

SelfPlayOrchestratorTick SelfPlayBatchOrchestrator::Tick(std::uint64_t tick) {
  SelfPlayOrchestratorTick result;
  if (slots_.empty())
    return result;
  const auto eligible_worlds = stats_.pending_worlds + stats_.active_worlds;

  std::size_t scanned = 0;
  while (scanned < slots_.size() && result.processed_worlds < worlds_per_tick_) {
    auto &slot = *slots_[next_slot_];
    next_slot_ = (next_slot_ + 1) % slots_.size();
    ++scanned;
    auto &snapshot = slot.snapshot;
    if (snapshot.state == SelfPlayWorldState::Completed ||
        snapshot.state == SelfPlayWorldState::Failed)
      continue;

    ++result.processed_worlds;
    try {
      if (snapshot.state == SelfPlayWorldState::Pending) {
        auto initial = slot.bridge.Reset(snapshot.seed);
        if (!initial) {
          snapshot.state = SelfPlayWorldState::Failed;
          snapshot.failure = "environment reset failed";
          result.updates.push_back(snapshot);
          continue;
        }
        snapshot.frame = std::move(*initial);
        snapshot.state =
            snapshot.frame->done ? SelfPlayWorldState::Completed : SelfPlayWorldState::Active;
      }

      if (snapshot.state == SelfPlayWorldState::Active) {
        auto policy_result = slot.policy.Evaluate(snapshot.frame->observations, tick);
        snapshot.used_fallback = policy_result.used_fallback;
        snapshot.reused_cached_action = policy_result.reused_cached;
        auto next = slot.bridge.Step(policy_result.actions);
        if (!next) {
          snapshot.state = SelfPlayWorldState::Failed;
          snapshot.failure = "environment action or simulation step failed";
        } else {
          snapshot.frame = std::move(*next);
          ++stats_.simulation_steps;
          if (snapshot.frame->done)
            snapshot.state = SelfPlayWorldState::Completed;
        }
      }
    } catch (const std::exception &error) {
      snapshot.state = SelfPlayWorldState::Failed;
      snapshot.failure = std::string("self-play callback threw: ") + error.what();
    } catch (...) {
      snapshot.state = SelfPlayWorldState::Failed;
      snapshot.failure = "self-play callback threw an unknown exception";
    }
    result.updates.push_back(snapshot);
  }

  RefreshStats();
  stats_.max_processed_per_tick = std::max(stats_.max_processed_per_tick, result.processed_worlds);
  result.deferred_worlds = eligible_worlds - result.processed_worlds;
  return result;
}

std::vector<SelfPlayWorldSnapshot> SelfPlayBatchOrchestrator::Snapshot() const {
  std::vector<SelfPlayWorldSnapshot> snapshots;
  snapshots.reserve(slots_.size());
  for (const auto &slot : slots_)
    snapshots.push_back(slot->snapshot);
  return snapshots;
}

void SelfPlayBatchOrchestrator::RefreshStats() noexcept {
  const auto simulation_steps = stats_.simulation_steps;
  const auto max_processed = stats_.max_processed_per_tick;
  stats_ = {};
  stats_.registered_worlds = slots_.size();
  stats_.simulation_steps = simulation_steps;
  stats_.max_processed_per_tick = max_processed;
  for (const auto &slot : slots_) {
    switch (slot->snapshot.state) {
    case SelfPlayWorldState::Pending:
      ++stats_.pending_worlds;
      break;
    case SelfPlayWorldState::Active:
      ++stats_.active_worlds;
      break;
    case SelfPlayWorldState::Completed:
      ++stats_.completed_worlds;
      break;
    case SelfPlayWorldState::Failed:
      ++stats_.failed_worlds;
      break;
    }
  }
}

} // namespace nexora::ai
