#include "Nexora/AIIntegration/NavMeshCharacterNavigation.h"

#include "Nexora/Runtime/Runtime.h"

#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace nexora::ai::integration {
namespace {
bool Finite(Vec3 p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
         std::abs(p.x) <= 1000000 && std::abs(p.y) <= 1000000 && std::abs(p.z) <= 1000000;
}
Vec3 Position(const runtime::CharacterState &s) {
  return {s.position.x, s.position.y, s.position.z};
}
bool Valid(const NavMeshAgentInput &input) {
  const auto &s = *input.character;
  const auto &settings = input.settings;
  return Finite(Position(s)) && Finite({s.velocity.x, s.velocity.y, s.velocity.z}) &&
         std::isfinite(settings.speed) && settings.speed >= 0 && settings.speed <= 5 &&
         std::isfinite(settings.arrival_distance) && settings.arrival_distance > 0 &&
         settings.arrival_distance <= 1;
}
std::size_t Budget(std::size_t budget) {
  if (!budget || budget > 32)
    throw std::invalid_argument("navigation query budget must be 1..32");
  return budget;
}
} // namespace
NavMeshCharacterNavigation::NavMeshCharacterNavigation(const NavMeshCellStreamer &navigation,
                                                       std::size_t query_budget)
    : navigation_(navigation), queries_(Budget(query_budget)) {}
NavMeshCharacterNavigation::~NavMeshCharacterNavigation() {
  for (const auto &[id, ticket] : tickets_)
    if (!ticket.cancelled)
      queries_.Cancel(id);
}
void NavMeshCharacterNavigation::CancelQuery(Agent &agent) {
  const auto at = tickets_.find(agent.query);
  if (at != tickets_.end() && !at->second.cancelled) {
    queries_.Cancel(at->first);
    at->second.cancelled = true;
  }
}
void NavMeshCharacterNavigation::Reset(Agent &agent) {
  CancelQuery(agent); // Keep the ticket/ref until actual terminal collection, even after cancel.
  agent.follower.Cancel();
  agent.following = false;
  agent.failed_key.reset();
}
bool NavMeshCharacterNavigation::SetGoal(AgentId id, Vec3 goal) {
  if (!id || !Finite(goal) || (!agents_.contains(id) && agents_.size() == MaximumAgents))
    return false;
  auto &agent = agents_.try_emplace(id, navigation_).first->second;
  if (agent.goal == goal)
    return true;
  Reset(agent);
  agent.goal = goal;
  return true;
}
bool NavMeshCharacterNavigation::ClearGoal(AgentId id) {
  const auto at = agents_.find(id);
  if (at == agents_.end())
    return false;
  Reset(at->second);
  at->second.goal.reset();
  return true;
}
bool NavMeshCharacterNavigation::Remove(AgentId id) {
  const auto at = agents_.find(id);
  if (at == agents_.end())
    return false;
  CancelQuery(at->second);
  agents_.erase(at); // Orphan tickets still count toward MaximumQueries until terminal publication.
  return true;
}
bool NavMeshCharacterNavigation::Retry(AgentId id) {
  const auto at = agents_.find(id);
  if (at == agents_.end() || !at->second.goal)
    return false;
  Reset(at->second);
  return true;
}
std::optional<NavMeshNavigationFrame>
NavMeshCharacterNavigation::Update(std::span<const NavMeshAgentInput> inputs, double seconds,
                                   core::JobSystem &jobs, const runtime::PhysicsWorld &physics,
                                   const runtime::CharacterController &controller,
                                   std::uint64_t tick) {
  return UpdateImpl(inputs, seconds, jobs, physics, controller, tick, nullptr, {});
}
std::optional<NavMeshNavigationFrame> NavMeshCharacterNavigation::UpdateWorld(
    runtime::World &world, std::span<const NavMeshWorldAgentInput> inputs, double seconds,
    core::JobSystem &jobs, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, std::uint64_t tick) {
  if (inputs.size() > MaximumAgents)
    return {};
  std::array<NavMeshAgentInput, MaximumAgents> agents;
  std::array<std::uint64_t, MaximumAgents> roots;
  for (std::size_t i = 0; i < inputs.size(); ++i) {
    const auto &input = inputs[i];
    agents[i] = {input.agent, input.character, input.settings, input.collision_ready};
    roots[i] = input.root_entity;
  }
  return UpdateImpl(std::span(agents).first(inputs.size()), seconds, jobs, physics, controller,
                    tick, &world, std::span(roots).first(inputs.size()));
}
std::optional<NavMeshNavigationFrame> NavMeshCharacterNavigation::UpdateImpl(
    std::span<const NavMeshAgentInput> inputs, double seconds, core::JobSystem &jobs,
    const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
    std::uint64_t tick, runtime::World *world, std::span<const std::uint64_t> roots) {
  if (inputs.size() > MaximumAgents || !std::isfinite(seconds) || seconds <= 0 || seconds > .25 ||
      jobs.WorkerCount() == 0 || (pool_ && pool_ != &jobs) || (last_tick_ && tick <= *last_tick_))
    return {};
  if (world) {
    if (roots.size() != inputs.size())
      return {};
    // Bounded quadratic admission uses no storage, so even a late invalid association refuses
    // before batch allocation, old result collection, omitted-agent cancellation or actor writes.
    for (std::size_t i = 0; i < inputs.size(); ++i) {
      const auto &input = inputs[i];
      if (!input.character || !agents_.contains(input.agent) || !Valid(input) || !roots[i])
        return {};
      const auto *entity = world->FindEntity(roots[i]);
      if (!entity || entity->parent || !runtime::IsValidTransform(entity->transform))
        return {};
      for (std::size_t j = 0; j < i; ++j)
        if (input.agent == inputs[j].agent || input.character == inputs[j].character ||
            roots[i] == roots[j])
          return {};
    }
  }
  std::map<AgentId, const NavMeshAgentInput *> batch;
  std::set<const runtime::CharacterState *> characters;
  for (const auto &input : inputs)
    if (!input.character || !agents_.contains(input.agent) || !Valid(input) ||
        !batch.emplace(input.agent, &input).second || !characters.insert(input.character).second)
      return {};
  NavMeshNavigationFrame frame;
  frame.agents.reserve(inputs.size());
  for (auto &[id, agent] : agents_)
    if (!batch.contains(id))
      Reset(agent);
  const auto generation = navigation_.Mesh().World().Generation();
  frame.collected = queries_.Collect(generation);
  for (auto &result : queries_.DrainResults()) {
    const auto at = tickets_.find(result.id);
    if (at == tickets_.end())
      continue;
    const auto ticket = at->second;
    tickets_.erase(at);
    const auto agent_at = agents_.find(ticket.agent);
    if (agent_at == agents_.end() || agent_at->second.query != result.id)
      continue;
    auto &agent = agent_at->second;
    agent.query = 0;
    if (ticket.cancelled || !agent.goal || ticket.key.goal != *agent.goal ||
        ticket.key.generation != generation || !batch.contains(ticket.agent))
      continue;
    if (result.status == NavigationResultStatus::Completed && result.path &&
        result.path->traversal_policy == NavigationTraversalPolicy{}) {
      // Only our canonical deny-all action policy may be projected to a surface-only path.
      // Adopt then validates every actual face/portal; no action connector can become a walk.
      result.path->traversal_policy.reset();
      agent.following = agent.follower.Adopt(
          *result.path, Position(*batch.at(ticket.agent)->character), *agent.goal);
    } else if (result.status == NavigationResultStatus::Unreachable ||
               result.status == NavigationResultStatus::Failed) {
      agent.failed_key = ticket.key;
      agent.failure = result.status == NavigationResultStatus::Unreachable
                          ? NavMeshAgentStatus::Unreachable
                          : NavMeshAgentStatus::Failed;
    }
  }
  for (std::size_t index = 0; index < inputs.size(); ++index) {
    const auto &input = inputs[index];
    auto &agent = agents_.at(input.agent);
    std::optional<Key> key;
    if (agent.goal) {
      const auto from = navigation_.Locate(Position(*input.character)),
                 to = navigation_.Locate(*agent.goal);
      if (from && to)
        key = Key{*from, *to, generation, *agent.goal};
    }
    if (!key) {
      Reset(agent);
    } else if (agent.query) {
      const auto &ticket = tickets_.at(agent.query);
      if (ticket.key != *key)
        Reset(agent);
    }
    const auto follow =
        world ? agent.follower.TickWorld(*world, roots[index], *input.character, seconds, physics,
                                         controller, tick, input.settings, input.collision_ready)
              : agent.follower.Tick(*input.character, seconds, physics, controller, tick,
                                    input.settings, input.collision_ready);
    NavMeshAgentFrame out{input.agent, NavMeshAgentStatus::Idle, {}};
    if (!follow) {
      out.status = NavMeshAgentStatus::Rejected;
    } else {
      out.follow = *follow;
      if (agent.following && follow->status == NavMeshFollowStatus::NeedsPath) {
        Reset(agent);
      }
      if (!agent.goal)
        out.status = NavMeshAgentStatus::Idle;
      else if (!key)
        out.status = NavMeshAgentStatus::WaitingForNavigation;
      else if (agent.following)
        out.status = NavMeshAgentStatus::Following;
      else if (agent.failed_key == key)
        out.status = agent.failure;
      else {
        out.status = NavMeshAgentStatus::Planning;
        if (!agent.query && tickets_.size() < MaximumQueries &&
            queries_.Stats().submitted < std::numeric_limits<NavigationRequestId>::max() - 1) {
          // Reserve tracking storage before accepting a scheduler request.
          tickets_.emplace(0, Ticket{input.agent, *key, false});
          NavigationRequestId request{};
          try {
            request = queries_.Submit(input.agent, key->start, key->end, 0, tick, generation,
                                      NavigationTraversalPolicy{});
          } catch (...) {
            tickets_.erase(0);
            throw;
          }
          if (request) {
            auto reserved = tickets_.extract(0);
            reserved.key() = request;
            tickets_.insert(std::move(reserved));
            agent.query = request;
          } else
            tickets_.erase(0);
        }
      }
    }
    frame.agents.push_back(std::move(out));
  }
  frame.dispatched = queries_.Dispatch(jobs, navigation_.Mesh().World(), tick);
  frame.retained_queries = tickets_.size();
  last_tick_ = tick;
  pool_ = &jobs;
  return frame;
}
} // namespace nexora::ai::integration
