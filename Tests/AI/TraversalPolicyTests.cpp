#include "Nexora/AI/NavMeshStreaming.h"
#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::ai;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
NavigationTraversalPolicy Policy(std::initializer_list<NavigationActionCost> actions,
                                 bool unlisted = false) {
  return NavigationTraversalPolicy(std::span(actions.begin(), actions.size()), unlisted);
}
NavMeshTile Square(NavMeshTileId id, double x) {
  return {
      {id, 1}, {{x, 0, 0}, {x + 1, 0, 0}, {x + 1, 0, 1}, {x, 0, 1}}, {{{0, 1, 2}}, {{0, 2, 3}}}};
}
void Setup(StreamedNavMesh &mesh) {
  const std::array links{NavMeshOffMeshLink{1, 1, 2, {.8, 0, .3}, {3.2, 0, .7}, 37, true, 10},
                         NavMeshOffMeshLink{2, 1, 2, {.8, 0, .3}, {3.2, 0, .7}, 38, true, 1}};
  Require(mesh.SetOffMeshLinks(links) && mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 3)),
          "actual action-edge/cost topology");
}
const Vec3 kStart{.2, 0, .2}, kGoal{3.8, 0, .8};
NavigationPath Query(const StreamedNavMesh &mesh, const NavigationTraversalPolicy &policy) {
  const auto path = mesh.World().FindPath(*mesh.Locate(kStart), *mesh.Locate(kGoal), policy);
  Require(path.has_value(), "actual policy-aware graph search");
  return *path;
}
void PolicyValues() {
  Require(!Policy({}).ActionCost(37) && !Policy({}, true).ActionCost(0) &&
              Policy({}, true).ActionCost(37) == 0,
          "empty deny policy and explicit legacy-like fallback");
  auto input = std::vector<NavigationActionCost>{{38, 20}, {37, 0}};
  const NavigationTraversalPolicy owned(input);
  input.clear();
  Require(owned == Policy({{37, 0}, {38, 20}}) && owned != Policy({{37, 0}, {38, 20}}, true),
          "canonical copied values independent of input order/lifetime");
  const auto invalid = [](std::span<const NavigationActionCost> actions) {
    try {
      NavigationTraversalPolicy policy(actions);
      (void)policy;
    } catch (const std::invalid_argument &) {
      return;
    }
    throw std::runtime_error("invalid action policy accepted");
  };
  for (auto entry : {NavigationActionCost{0, 0},
                     {1, -1},
                     {1, 1000001},
                     {1, std::numeric_limits<double>::infinity()},
                     {1, std::numeric_limits<double>::quiet_NaN()}})
    invalid(std::span(&entry, 1));
  const std::array duplicate{NavigationActionCost{1, 0}, NavigationActionCost{1, 2}};
  invalid(duplicate);
  input.resize(MaximumNavigationActions + 1);
  invalid(input);
  input.clear();
  for (std::uint32_t i = 1; i <= MaximumNavigationActions; ++i)
    input.push_back({i, double(i)});
  Require(NavigationTraversalPolicy(input).ActionCost(64) == 64, "full64-action policy");
}
void GraphMetadata() {
  const std::vector<NavRegion> regions{{1, {}}};
  const std::vector<NavNode> nodes{{1, 1, {0, 0, 0}, {2, 4}},
                                   {2, 1, {1, 0, 0}, {3}},
                                   {3, 1, {2, 0, 0}, {}},
                                   {4, 1, {10, 0, 0}, {3}}};
  HierarchicalNavigationWorld world;
  Require(world.ReplaceTopology(regions, nodes, true, {{2, 3, 37, 0}}),
          "metadata binds a real directed edge");
  const auto legacy = world.FindPath(1, 3), walker = world.FindPath(1, 3, Policy({}));
  Require(legacy && legacy->nodes == std::vector<NavNodeId>{1, 2, 3} && !legacy->traversal_policy &&
              walker && walker->nodes == std::vector<NavNodeId>{1, 4, 3},
          "denied action finds a longer ordinary walking alternative");
  Require(world.FindPath(1, 3, Policy({{37, 20}}))->nodes == walker->nodes,
          "per-agent action cost changes route choice");
  const auto generation = world.Generation();
  for (auto bad : {NavigationActionEdge{9, 3, 37, 0},
                   {2, 4, 37, 0},
                   {2, 3, 0, 0},
                   {2, 3, 37, -1},
                   {2, 3, 37, std::numeric_limits<double>::quiet_NaN()},
                   {2, 3, 37, 1000001}})
    Require(!world.ReplaceTopology(regions, nodes, true, {bad}) &&
                world.Generation() == generation &&
                world.FindPath(1, 3, Policy({}))->nodes == walker->nodes,
            "invalid metadata preserves prior graph/generation/action gate");
  Require(!world.ReplaceTopology(regions, nodes, true, {{2, 3, 37, 0}, {2, 3, 38, 0}}),
          "duplicate directed metadata rejected");
  Require(!world.ReplaceTopology(
              regions, nodes, true,
              std::vector<NavigationActionEdge>(MaximumNavigationActionEdges + 1, {2, 3, 37, 0})),
          "metadata quota");
  Require(world.RemoveRegion(1) && world.AddRegion({1, {}}),
          "retire original action-bearing region");
  for (const auto &node : nodes)
    Require(world.AddNode(node), "recreate ordinary IDs");
  Require(world.FindPath(1, 3, Policy({}))->nodes == legacy->nodes,
          "removed region metadata cannot alias reintroduced ordinary node IDs");
  HierarchicalNavigationWorld regional;
  Require(regional.ReplaceTopology({{1, {2, 3}}, {2, {4}}, {3, {4}}, {4, {}}},
                                   {{1, 1, {0, 0, 0}, {2, 3}},
                                    {2, 2, {1, 0, 0}, {4}},
                                    {3, 3, {10, 0, 0}, {4}},
                                    {4, 4, {2, 0, 0}, {}}},
                                   false, {{2, 4, 37, 0}}),
          "legacy single-coarse-corridor world");
  Require(regional.FindPath(1, 4)->nodes == std::vector<NavNodeId>{1, 2, 4} &&
              regional.FindPath(1, 4, Policy({}))->nodes == std::vector<NavNodeId>{1, 3, 4},
          "filtered query retains reachable regions for an otherwise hidden walking detour");
  std::vector<NavNode> star{{1, 1, {0, 0, 0}, {}}};
  std::vector<NavigationActionEdge> metadata;
  for (std::uint32_t i = 0; i < MaximumNavigationActionEdges; ++i) {
    star[0].neighbours.push_back(i + 2);
    star.push_back({i + 2, 1, {double(i + 1), 0, 0}, {}});
    metadata.push_back({1, i + 2, 37, 0});
  }
  Require(world.ReplaceTopology(regions, star, true, metadata) &&
              !world.FindPath(1, 513, Policy({})) && world.FindPath(1, 513, Policy({{37, 0}})),
          "all512 directed action metadata entries admitted and filtered");
}
void MeshCostsAndConsumption() {
  StreamedNavMesh mesh;
  Setup(mesh);
  const auto generation = mesh.World().Generation();
  const auto legacy = mesh.World().FindPath(*mesh.Locate(kStart), *mesh.Locate(kGoal));
  Require(legacy && mesh.ResolveRoute(*legacy, kStart, kGoal)->legs[0].next->action == 38,
          "authored cost is applied once on the anchor crossing in legacy search");
  const auto only37 = Policy({{37, 2}}), prefer37 = Policy({{37, 0}, {38, 20}});
  const auto path = Query(mesh, only37);
  Require(path.traversal_policy && *path.traversal_policy == only37 &&
              !mesh.ResolveRoute(path, kStart, kGoal) && !mesh.Resolve(path, kStart, kGoal) &&
              !mesh.ResolveFunnel(path, kStart, kGoal),
          "policy-bearing paths require explicit policy consumption");
  const auto route = mesh.ResolveRoute(path, kStart, kGoal, only37);
  Require(route && route->legs[0].next->action == 37 && route->legs[0].next->additional_cost == 12,
          "typed handoff exposes authored plus per-agent cost once");
  const auto preferred = Query(mesh, prefer37);
  Require(mesh.ResolveRoute(preferred, kStart, kGoal, Policy({{38, 20}, {37, 0}}))
                  ->legs[0]
                  .next->action == 37,
          "equivalent canonical policies consume the same route");
  Require(!mesh.ResolveRoute(path, kStart, kGoal, Policy({{37, 3}})) &&
              !mesh.ResolveRoute(path, kStart, kGoal, Policy({})) &&
              mesh.World().Generation() == generation,
          "policy cost or ability changes invalidate consumption without world-generation changes");
  auto forged = *legacy;
  forged.traversal_policy = only37;
  Require(!mesh.ResolveRoute(forged, kStart, kGoal, only37),
          "explicit resolver rechecks actual forbidden actions");
  Require(!mesh.World().FindPath(*mesh.Locate(kStart), *mesh.Locate(kGoal), Policy({})),
          "walker cannot use either disconnected action");
  const auto reverse = mesh.World().FindPath(*mesh.Locate(kGoal), *mesh.Locate(kStart), only37);
  const auto back = mesh.ResolveRoute(*reverse, kGoal, kStart, only37);
  Require(back && back->legs[0].next->reverse && back->legs[0].next->additional_cost == 12,
          "reverse action crossing uses the same bounded cost policy");
  const auto single = mesh.World().FindPath(*mesh.Locate(kStart), *mesh.Locate(kStart), Policy({}));
  Require(single && !mesh.ResolveFunnel(*single, kStart, kStart) &&
              mesh.ResolveRoute(*single, kStart, kStart, Policy({}))->legs.size() == 1,
          "filtered ordinary same-face path consumes through the explicit typed API");
  auto bad = NavMeshOffMeshLink{1, 1, 2, {.8, 0, .3}, {3.2, 0, .7}, 37, true, -1};
  Require(!mesh.SetOffMeshLinks(std::span(&bad, 1)) && mesh.World().Generation() == generation,
          "negative authored cost rejects atomically");
  bad.traversal_cost = std::numeric_limits<double>::infinity();
  Require(!mesh.SetOffMeshLinks(std::span(&bad, 1)), "nonfinite authored cost rejected");
}
void SynchronousPolicies() {
  StreamedNavMesh mesh;
  Setup(mesh);
  NavigationQueryScheduler queries(2);
  const auto a = *mesh.Locate(kStart), b = *mesh.Locate(kGoal);
  auto policy = Policy({{37, 0}});
  Require(queries.Submit(1, a, b, 0, 1, mesh.World().Generation(), policy) &&
              queries.Submit(2, a, b, 0, 1, mesh.World().Generation(), Policy({})),
          "independent per-agent requests");
  policy = Policy({});
  Require(queries.Process(mesh.World(), 1) == 2, "synchronous policy-aware query budget");
  const auto results = queries.DrainResults();
  Require(results.size() == 2 && results[0].path &&
              results[1].status == NavigationResultStatus::Unreachable &&
              mesh.ResolveRoute(*results[0].path, kStart, kGoal, Policy({{37, 0}})),
          "Submit copies policy before later host mutation and isolates agents");
}
struct Gate final {
  nexora::core::JobSystem &pool;
  std::promise<void> entered, release;
  std::shared_future<void> released{release.get_future().share()};
  nexora::core::JobHandle job;
  explicit Gate(nexora::core::JobSystem &jobs) : pool(jobs) {
    nexora::core::JobDescriptor d;
    d.function = [this](const auto &) {
      entered.set_value();
      Require(released.wait_for(8s) == std::future_status::ready, "bounded policy snapshot gate");
    };
    job = pool.Submit(std::move(d));
    Require(entered.get_future().wait_for(3s) == std::future_status::ready,
            "actual Core worker held");
  }
  ~Gate() {
    release.set_value();
    pool.Wait(job);
  }
};
void AsynchronousPolicies() {
  StreamedNavMesh mesh;
  Setup(mesh);
  NavigationQueryScheduler queries(1);
  const auto a = *mesh.Locate(kStart), b = *mesh.Locate(kGoal);
  nexora::core::JobSystem jobs(1);
  jobs.Start();
  auto policy = Policy({{37, 2}});
  {
    Gate gate(jobs);
    Require(queries.Submit(1, a, b, 0, 1, mesh.World().Generation(), policy) &&
                queries.Dispatch(jobs, mesh.World(), 1) == 1,
            "actual owned policy snapshot job");
    policy = Policy({{38, 0}});
  }
  jobs.Stop();
  Require(queries.Collect(mesh.World().Generation()) == 1, "collect copied policy job");
  const auto old = queries.DrainResults();
  Require(old.size() == 1 && old[0].path &&
              !mesh.ResolveRoute(*old[0].path, kStart, kGoal, policy) &&
              mesh.ResolveRoute(*old[0].path, kStart, kGoal, Policy({{37, 2}})),
          "completed old policy cannot be consumed under new abilities");
  jobs.Start();
  {
    Gate gate(jobs);
    Require(queries.Submit(1, a, b, 0, 2, mesh.World().Generation(), Policy({{37, 0}})) &&
                queries.Dispatch(jobs, mesh.World(), 2) == 1 &&
                queries.Submit(1, a, b, 0, 3, mesh.World().Generation(), policy),
            "new per-agent policy coalesces queued/in-flight demand");
  }
  jobs.Stop();
  Require(queries.Collect(mesh.World().Generation()) == 1, "collect superseded job");
  const auto cancelled = queries.DrainResults();
  Require(cancelled.size() == 1 && cancelled[0].status == NavigationResultStatus::Cancelled &&
              !cancelled[0].path,
          "coalescing suppresses old-policy output");
  jobs.Start();
  Require(queries.Dispatch(jobs, mesh.World(), 3) == 1, "dispatch current copied policy");
  jobs.Stop();
  Require(queries.Collect(mesh.World().Generation()) == 1, "collect current policy");
  const auto current = queries.DrainResults();
  Require(current.size() == 1 && current[0].path, "current policy path published");
  const auto route = mesh.ResolveRoute(*current[0].path, kStart, kGoal, policy);
  Require(route && route->legs[0].next->action == 38 && route->legs[0].next->additional_cost == 1,
          "current agent policy survives resubmission and actual worker completion");
}
} // namespace
int main() {
  try {
    PolicyValues();
    GraphMetadata();
    MeshCostsAndConsumption();
    SynchronousPolicies();
    AsynchronousPolicies();
    std::cout << "NAVIGATION_TRAVERSAL agents=1 costs=1 policy_snapshot=1 consumption_gate=1 "
                 "core_jobs=1\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
