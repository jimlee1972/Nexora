#include "Nexora/AI/NavMeshStreaming.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace nexora::ai;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
NavMeshTile Face(Vec3 a = {0, 0, 0}, Vec3 b = {10, 0, 0}, Vec3 c = {0, 0, 10}) {
  return {{1, 1}, {a, b, c}, {{0, 1, 2}}};
}
NavMeshTile Square(NavMeshTileId id, double x, double z = 0, std::uint64_t revision = 1) {
  return {{id, revision},
          {{x, 0, z}, {x + 1, 0, z}, {x + 1, 0, z + 1}, {x, 0, z + 1}},
          {{0, 1, 2}, {0, 2, 3}}};
}
void Set(StreamedNavMesh &mesh, const NavMeshBlocker &box) {
  Require(mesh.SetBlockers(std::span(&box, 1)), "valid owning blocker replacement");
}
void Grid(StreamedNavMesh &mesh) {
  for (unsigned z = 0; z < 3; ++z)
    for (unsigned x = 0; x < 3; ++x)
      Require(mesh.Publish(Square(1 + z * 3 + x, x, z)), "real bounded walking grid");
}
std::optional<NavigationPath> Path(const StreamedNavMesh &mesh, Vec3 start, Vec3 goal) {
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  return from && to ? mesh.World().FindPath(*from, *to) : std::nullopt;
}
const NavMeshBlocker centre{9, {1.1, -.1, 1.1}, {1.9, .1, 1.9}};
const Vec3 start{.2, 0, 1.5}, goal{2.8, 0, 1.5};
void AnalyticGeometry() {
  StreamedNavMesh mesh;
  auto face = Face();
  const auto bytes = EncodeNavMeshTile(face);
  Require(mesh.Publish(face), "triangle profile");
  Set(mesh, {1, {8, -.1, 8}, {9, .1, 9}});
  Require(mesh.Locate({1, 0, 1}).has_value(),
          "overlapping AABBs alone do not block outside triangle");
  Set(mesh, {1, {2, -.1, 2}, {3, .1, 3}});
  Require(!mesh.Locate({1, 0, 1}) && mesh.Resident(1)->revision == 1 && mesh.ResidentCount() == 1,
          "box inside triangle blocks whole face without changing residency/revision");
  Require(EncodeNavMeshTile(face) == bytes, "original NXNM geometry is never mutated");
  Set(mesh, {1, {0, 0, 0}, {0, 0, 0}});
  Require(!mesh.Locate({1, 0, 1}), "closed point contact blocks complete face");
  const auto gap = std::nextafter(0.0, 1.0);
  Set(mesh, {1, {0, gap, 0}, {10, 1, 10}});
  Require(mesh.Locate({1, 0, 1}).has_value(), "strict positive Y gap is not a contact");
  StreamedNavMesh slope;
  Require(slope.Publish(Face({0, 0, 0}, {4, 2, 0}, {0, 0, 4})), "real sloped face");
  Set(slope, {1, {2.8, -.1, .4}, {3.2, .1, .8}});
  Require(slope.Locate({1, .5, 1}).has_value(),
          "plane separation keeps box below sloped surface available");
  Set(slope, {1, {2.8, 1.3, .4}, {3.2, 1.7, .8}});
  Require(!slope.Locate({1, .5, 1}),
          "actual sloped intersection blocks without an inside source vertex");
  StreamedNavMesh layers;
  auto stacked = Face();
  stacked.vertices.insert(stacked.vertices.end(), {{0, 3, 0}, {10, 3, 0}, {0, 3, 10}});
  stacked.triangles.push_back({3, 4, 5});
  Require(layers.Publish(stacked), "stacked surfaces");
  Set(layers, {1, {2, -.1, 2}, {3, .1, 3}});
  Require(!layers.Locate({1, 0, 1}) && layers.Locate({1, 3, 1}),
          "3D blocker never flattens layers into XZ mask");
  StreamedNavMesh translated;
  auto far = Face();
  for (auto &v : far.vertices) {
    v.x += 999900;
    v.z -= 999900;
  }
  Require(translated.Publish(far), "large signed coordinates");
  Set(translated, {1, {999908, -.1, -999892}, {999909, .1, -999891}});
  Require(translated.Locate({999901, 0, -999899}).has_value(),
          "SAT separation survives large world origin");
  Set(translated, {1, {999902, -.1, -999898}, {999903, .1, -999897}});
  Require(!translated.Locate({999901, 0, -999899}),
          "large-coordinate actual contact remains blocked");
}
void CandidateLocation() {
  StreamedNavMesh mesh;
  Require(mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 1)), "candidate seam geometry");
  const NavNodeId left = (1U << 10U) | 1U, right = (2U << 10U) | 2U;
  const std::array both{right, left};
  const std::array only_right{NavNodeId{0}, (1U << 10U) | 513U, right, right};
  Require(mesh.Locate({1, 0, .5}, both) == left && mesh.Locate({1, 0, .5}, only_right) == right,
          "candidate membership handles seam ambiguity with order-independent ascending-ID ties");
  Require(!mesh.Locate({1, 0, .5}, {}) && !mesh.Locate({.2, 0, .5}, only_right),
          "empty whitelist or unrelated candidates never fall back to global location");
  const NavMeshBlocker box{1, {1.1, -.1, .1}, {1.9, .1, .9}};
  Set(mesh, box);
  Require(!mesh.Locate({1, 0, .5}, only_right),
          "blocked candidates never become available by whitelist");
  std::vector<NavNodeId> oversized(MaximumResidentNavTiles * MaximumNavTileTriangles + 1, left);
  Require(!mesh.Locate({1, 0, .5}, oversized) &&
              !mesh.Locate({std::numeric_limits<double>::quiet_NaN(), 0, .5}, both),
          "candidate work count and finite position bounds refuse");
  StreamedNavMesh layers;
  auto stacked = Face();
  stacked.vertices.insert(stacked.vertices.end(), {{0, .5, 0}, {10, .5, 0}, {0, .5, 10}});
  stacked.triangles.push_back({3, 4, 5});
  Require(layers.Publish(stacked), "candidate height ordering source");
  const std::array floors{NavNodeId{1026}, NavNodeId{1025}};
  Require(layers.Locate({1, .4, 1}, floors) == NavNodeId{1026} &&
              layers.Locate({1, .25, 1}, floors) == NavNodeId{1025},
          "candidate nearest-height then stable-ID ties preserve stacked surfaces");
}
void WalkingIdentityAndRollback() {
  StreamedNavMesh mesh;
  Grid(mesh);
  const auto original = Path(mesh, start, goal);
  Require(original && mesh.ResolveFunnel(*original, start, goal), "original centre route");
  Require(std::ranges::any_of(original->nodes, [](auto n) { return n >> 10U == 5; }),
          "original shortest path crosses centre");
  std::array catalog{centre, NavMeshBlocker{20, {100, 0, 100}, {101, 1, 101}}};
  Require(mesh.SetBlockers(catalog), "owned centre/far catalog");
  const auto generation = mesh.World().Generation();
  std::ranges::reverse(catalog);
  Require(mesh.SetBlockers(catalog) && mesh.World().Generation() == generation,
          "canonical identical order-independent catalog is a true no-op");
  catalog[1].minimum = {200, 0, 200};
  Require(!mesh.Locate({1.5, 0, 1.5}), "caller mutations cannot change the owning overlay");
  const auto detour = Path(mesh, start, goal);
  Require(detour && mesh.Resolve(*detour, start, goal) &&
              mesh.ResolveFunnel(*detour, start, goal) && mesh.ResolveRoute(*detour, start, goal) &&
              std::ranges::none_of(detour->nodes, [](auto n) { return n >> 10U == 5; }),
          "remaining actual faces provide an alternative walk instead of blocked shortcut");
  auto forged = *original;
  forged.generation = generation;
  Require(!mesh.Resolve(*original, start, goal) && !mesh.Resolve(forged, start, goal) &&
              !mesh.ResolveFunnel(forged, start, goal) && !mesh.ResolveRoute(forged, start, goal),
          "both stale epoch and current-generation blocked node forgery are refused");
  const auto a = mesh.Locate(start), b = mesh.Locate(goal);
  const NavigationTraversalPolicy policy;
  const auto filtered = mesh.World().FindPath(*a, *b, policy);
  Require(filtered && mesh.ResolveRoute(*filtered, start, goal, policy),
          "policy-aware surface consumption respects overlay");
  Require(mesh.Unload(5) && mesh.Publish(Square(5, 1, 1, 2)) && !mesh.Locate({1.5, 0, 1.5}) &&
              mesh.Resident(5)->revision == 2,
          "overlay survives unload and newer source publication with stable triangle slots");
  const auto before = mesh.World().Generation();
  auto bad = centre;
  bad.id = 0;
  Require(!mesh.SetBlockers(std::span(&bad, 1)), "zero blocker ID");
  bad = centre;
  bad.maximum.x = bad.minimum.x - 1;
  Require(!mesh.SetBlockers(std::span(&bad, 1)), "ordered bounds");
  bad = centre;
  bad.minimum.y = std::numeric_limits<double>::quiet_NaN();
  Require(!mesh.SetBlockers(std::span(&bad, 1)), "finite bounds");
  bad = centre;
  bad.maximum.z = 1000001;
  Require(!mesh.SetBlockers(std::span(&bad, 1)), "world coordinate quota");
  const std::array duplicate{centre, centre};
  Require(!mesh.SetBlockers(duplicate) && mesh.World().Generation() == before &&
              !mesh.Locate({1.5, 0, 1.5}) && mesh.Resident(5)->revision == 2,
          "all malformed replacements preserve graph/catalog/generation/revision");
  std::vector<NavMeshBlocker> full;
  for (std::uint32_t i = 1; i <= MaximumNavMeshBlockers; ++i)
    full.push_back({i, {100 + double(i), 0, 100}, {100 + double(i), 0, 100}});
  Require(mesh.SetBlockers(full) && mesh.Locate({1.5, 0, 1.5}),
          "64 blockers admitted and old region reopens");
  const auto quota_generation = mesh.World().Generation();
  full.push_back({1000, {}, {}});
  Require(!mesh.SetBlockers(full) && mesh.World().Generation() == quota_generation,
          "65th blocker refuses whole replacement");
  Require(mesh.SetBlockers({}) && Path(mesh, start, goal), "explicit clear restores authored walk");
  StreamedNavMesh hidden;
  Require(hidden.Publish(Square(1, 0)), "original manifold tile");
  Set(hidden, {1, {-10, -10, -10}, {10, 10, 10}});
  const auto masked = hidden.World().Generation();
  Require(!hidden.Publish(Square(2, 0)) && hidden.World().Generation() == masked &&
              hidden.ResidentCount() == 1,
          "blocking everything cannot hide coincident nonmanifold publication");
}
void OffMeshChords() {
  StreamedNavMesh mesh;
  const NavMeshOffMeshLink link{1, 1, 2, {.8, 0, .3}, {3.2, 0, .7}, 37, true, 2};
  Require(mesh.SetOffMeshLinks(std::span(&link, 1)) && mesh.Publish(Square(1, 0)) &&
              mesh.Publish(Square(2, 3)),
          "authored gap link");
  const Vec3 first{.2, 0, .2}, last{3.8, 0, .8};
  const std::array costs{NavigationActionCost{37, 1}};
  const NavigationTraversalPolicy policy(costs);
  const auto from = mesh.Locate(first), to = mesh.Locate(last);
  const auto route = [&] { return mesh.World().FindPath(*from, *to, policy); };
  Require(route().has_value(), "unblocked typed action");
  Set(mesh, {1, {1.4, -.1, .6}, {1.6, .1, .8}});
  Require(route().has_value(), "box inside chord AABB but off the actual line does not disable it");
  Set(mesh, {1, {1.5, -.1, .2}, {2.5, .1, .8}});
  Require(mesh.Locate(first) && mesh.Locate(last) && !route(),
          "blocked straight chord suspends action despite free endpoints");
  Require(mesh.SetBlockers({}) && route().has_value(),
          "catalog link reactivates without reauthoring");
  Set(mesh, {1, {.75, -.1, .25}, {.85, .1, .35}});
  Require(!route(), "blocked original endpoint face suspends both directions");
  auto invalid = link;
  invalid.to = {20, 0, 20};
  const auto generation = mesh.World().Generation();
  Require(!mesh.SetOffMeshLinks(std::span(&invalid, 1)) && mesh.World().Generation() == generation,
          "masked faces cannot hide invalid original endpoint admission");
  Require(mesh.SetBlockers({}), "reopen endpoint");
  const auto active = route();
  const auto typed = active ? mesh.ResolveRoute(*active, first, last, policy) : std::nullopt;
  Require(typed && typed->legs[0].next && typed->legs[0].next->additional_cost == 3,
          "reactivated action retains authored/per-agent cost and exact policy gate");
}
struct Release final {
  std::promise<void> &promise;
  bool sent{};
  void Send() {
    if (!sent) {
      promise.set_value();
      sent = true;
    }
  }
  ~Release() { Send(); }
};
void ActualStaleJobs() {
  StreamedNavMesh mesh;
  Grid(mesh);
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  nexora::core::JobSystem jobs(1);
  jobs.Start();
  std::promise<void> entered, unblock;
  const auto ready = unblock.get_future().share();
  Release release{unblock};
  nexora::core::JobDescriptor gate;
  gate.function = [&](const auto &) {
    entered.set_value();
    Require(ready.wait_for(5s) == std::future_status::ready, "worker gate timeout");
  };
  const auto blocker = jobs.Submit(std::move(gate));
  Require(entered.get_future().wait_for(5s) == std::future_status::ready,
          "actual worker gate entered");
  NavigationQueryScheduler scheduler(1);
  Require(scheduler.Submit(7, *from, *to, 0, 1, mesh.World().Generation()) &&
              scheduler.Dispatch(jobs, mesh.World(), 1) == 1,
          "query owns pre-blocker topology snapshot");
  Set(mesh, centre);
  release.Send();
  jobs.Wait(blocker);
  jobs.Stop();
  Require(scheduler.Collect(mesh.World().Generation()) == 1, "collect completed old snapshot");
  const auto stale = scheduler.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "late pre-overlay path cannot publish against new blocker generation");
  Require(scheduler.Submit(7, *from, *to, 0, 2, mesh.World().Generation()),
          "new overlay-aware query");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, mesh.World(), 2) == 1, "actual new snapshot dispatch");
  jobs.Stop();
  Require(scheduler.Collect(mesh.World().Generation()) == 1, "collect detour worker");
  const auto fresh = scheduler.DrainResults();
  Require(fresh.size() == 1 && fresh[0].path && mesh.ResolveFunnel(*fresh[0].path, start, goal) &&
              std::ranges::none_of(fresh[0].path->nodes, [](auto n) { return n >> 10U == 5; }),
          "actual new worker sees active-face detour");
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root =
          std::filesystem::temp_directory_path() / ("nexora-blockers-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary blocker directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(const NavMeshTile &tile) const {
    const auto bytes = EncodeNavMeshTile(tile);
    std::ofstream out(
        root / (std::to_string(tile.key.id) + "_" + std::to_string(tile.key.revision) + ".nxnav"),
        std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    Require(bool(out), "real blocker source bytes");
  }
};
void StreamedEpochs() {
  Files files;
  for (std::uint32_t i = 1; i <= 3; ++i)
    files.Write(Square(i, i - 1));
  NavMeshStreamer streamer(CreateDirectoryNavMeshSource(files.root));
  nexora::core::JobSystem jobs(2);
  jobs.Start();
  for (std::uint32_t i = 1; i <= 3; ++i)
    Require(streamer.Request({i, 1}), "actual tile source request");
  Require(streamer.Dispatch(jobs, 1) == 2 && streamer.Dispatch(jobs, 2) == 1,
          "bounded source dispatch");
  jobs.Stop(); // Source work is complete, caller publication has not occurred.
  const NavMeshBlocker wall{1, {1.1, -.1, .1}, {1.9, .1, .9}};
  Require(streamer.SetBlockers(std::span(&wall, 1)) && streamer.Collect() == 2 &&
              streamer.Collect() == 1,
          "late source publications all use current owning overlay");
  const auto loads = streamer.DrainResults();
  Require(loads.size() == 3 &&
              std::ranges::all_of(loads,
                                  [](auto r) { return r.status == NavMeshLoadStatus::Loaded; }) &&
              streamer.Mesh().ResidentCount() == 3 &&
              !Path(streamer.Mesh(), {.2, 0, .5}, {2.8, 0, .5}),
          "geometry remains resident/loaded while blocked transit has no route");
  Require(streamer.Unload(2), "blocked tile unload");
  files.Write(Square(2, 1, 0, 2));
  Require(streamer.Request({2, 2}), "new source revision");
  jobs.Start();
  Require(streamer.Dispatch(jobs, 3) == 1, "actual reload worker");
  jobs.Stop();
  Require(streamer.Collect() == 1 && !streamer.Mesh().Locate({1.5, 0, .5}) &&
              streamer.Mesh().Resident(2)->revision == 2,
          "reload does not silently discard current blockers");
  Require(streamer.SetBlockers({}) && Path(streamer.Mesh(), {.2, 0, .5}, {2.8, 0, .5}),
          "clear reopens actual reloaded file route");
}
} // namespace
int main() {
  try {
    AnalyticGeometry();
    CandidateLocation();
    WalkingIdentityAndRollback();
    OffMeshChords();
    ActualStaleJobs();
    StreamedEpochs();
    std::cout << "NAVMESH_BLOCKERS sat3d=1 closed=1 detour=1 atomic=1 link_chords=1 stale_jobs=1 "
                 "streamed_epochs=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
