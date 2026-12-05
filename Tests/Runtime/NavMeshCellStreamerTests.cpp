#include "Nexora/AIIntegration/NavMeshCellStreamer.h"
#if defined(NEXORA_TEST_NAVMESH_ATLAS)
#include "Nexora/NavMeshCook/Cook.h"
#endif

#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora;
using namespace nexora::ai;
using namespace nexora::ai::integration;
using namespace nexora::runtime::large_world;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
NavMeshTile Square(std::uint32_t id) {
  const double x = id - 1;
  return {
      {id, 1}, {{x, 0, 0}, {x + 1, 0, 0}, {x + 1, 0, 1}, {x, 0, 1}}, {{{0, 1, 2}}, {{0, 2, 3}}}};
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root =
          std::filesystem::temp_directory_path() / ("nexora-cell-nav-" + std::to_string(random()));
      if (std::filesystem::create_directory(root))
        return;
    }
    throw std::runtime_error("temporary cooked directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(std::uint32_t id) const { Write(Square(id)); }
  void Write(const NavMeshTile &tile) const {
    const auto id = tile.key.id;
    const auto bytes = EncodeNavMeshTile(tile);
    std::ofstream out(root / (std::to_string(id) + "_1.nxnav"), std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    Require(static_cast<bool>(out), "real cooked file written");
  }
};
void Add(StreamingManager &manager, std::uint32_t count) {
  for (std::uint32_t i = 1; i <= count; ++i) {
    const double x = i - 1;
    Require(manager.AddCell({i, 1000 + i, 2000 + i, {{x, -1, 0}, {x + 1, 1, 1}}, 100, 0, 10, 0}),
            "register actual runtime cell");
  }
}
std::vector<NavMeshCellBinding> Bindings(std::uint32_t count) {
  std::vector<NavMeshCellBinding> values;
  for (std::uint32_t i = 1; i <= count; ++i)
    values.push_back({i, {i, 1}});
  return values;
}
template <class Predicate>
void Until(NavMeshCellStreamer &nav, StreamingManager &manager, core::JobSystem &jobs,
           std::uint64_t &tick, Predicate predicate) {
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  do {
    Require(nav.Synchronize(manager, jobs, tick++), "valid frame synchronization");
    const auto &m = nav.Metrics();
    Require(m.requested <= 2 && m.unloaded <= 2 && m.published <= 2 &&
                m.pending <= MaximumNavLoads &&
                nav.Mesh().ResidentCount() <= MaximumResidentNavTiles,
            "per-frame and resident bounds");
    if (predicate())
      return;
    std::this_thread::sleep_for(1ms);
  } while (std::chrono::steady_clock::now() < deadline);
  throw std::runtime_error("native asynchronous streaming deadline");
}
void DemandQueriesAndPins() {
  Files files;
  for (std::uint32_t i = 1; i <= 4; ++i)
    files.Write(i);
  StreamingManager manager({10000, 0}, 0);
  Add(manager, 4);
  Require(manager.AddOrUpdateSource({90, {.5, 0, .5}, 10, 10, 1}) && manager.Update(), "demand");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  Require(nav.BindCells(Bindings(4)), "bind catalog");
  Require(!nav.BindCells(Bindings(4)), "catalog cannot change live world identity");
  core::JobSystem jobs(2);
  jobs.Start();
  std::uint64_t tick = 0;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 4; });
  const ai::Vec3 start{2.1, 0, .2}, goal{3.9, 0, .8};
  const auto from = nav.Locate(start), to = nav.Locate(goal);
  Require(from && to, "ready endpoints");
  NavigationQueryScheduler queries(1);
  const auto query_tick = tick++;
  Require(queries.Submit(1, *from, *to, 0, query_tick, nav.Mesh().World().Generation()) != 0,
          "query admitted");
  Require(queries.Dispatch(jobs, nav.Mesh().World(), query_tick) == 1, "actual Core query job");
  jobs.Stop();
  Require(queries.Collect(nav.Mesh().World().Generation()) == 1, "query result collected");
  const auto results = queries.DrainResults();
  Require(results.size() == 1 && results[0].path && nav.Resolve(*results[0].path, start, goal),
          "demand-aware surface corridor");
  const auto path = *results[0].path;
  const auto surface = nav.Resolve(path, start, goal);
  Require(surface && surface->waypoints.size() == 2 &&
              nav.Mesh().Resolve(path, start, goal)->waypoints.size() > 2,
          "actual Runtime demand-aware consumer uses the surface funnel");

  jobs.Start();
  const auto late_tick = tick++;
  Require(queries.Submit(1, *from, *to, 0, late_tick, nav.Mesh().World().Generation()) != 0 &&
              queries.Dispatch(jobs, nav.Mesh().World(), late_tick) == 1,
          "old snapshot result awaits owner collection");
  jobs.Stop();
  jobs.Start();

  Require(manager.RemoveSource(90) && manager.Update(), "remove actual runtime demand");
  Require(nav.Synchronize(manager, jobs, tick++), "bounded retirement frame");
  Require(queries.Collect(nav.Mesh().World().Generation()) == 1, "late query collected");
  const auto stale = queries.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "runtime-driven retirement invalidates unpublished query result");
  Require(nav.Mesh().Resident(3) && nav.Mesh().Resident(4),
          "two retiring tiles remain physically present");
  Require(!nav.IsReady(4) && !nav.Locate(goal),
          "retiring tile immediately unavailable to gameplay");
  auto current_generation_path = path;
  current_generation_path.generation = nav.Mesh().World().Generation();
  Require(nav.Mesh().Resolve(current_generation_path, start, goal).has_value(),
          "underlying retiring geometry still resolves");
  Require(!nav.Resolve(current_generation_path, start, goal),
          "demand gate rejects retiring corridor");
  Require(!nav.Synchronize(manager, jobs, tick - 1) && !nav.Synchronize(manager, jobs, 0),
          "same/backward ticks cannot bypass rebuild budget");

  Require(manager.SetOccupiedFootprint(5000, {{3.1, -.1, .1}, {3.9, .1, .9}}) && manager.Update(),
          "actual character footprint pin without visible source");
  Require(nav.Synchronize(manager, jobs, tick++), "pin protects resident tile");
  Require(nav.IsReady(4) && nav.Mesh().Resident(4), "occupied tile retained");
  Require(manager.ClearOccupiedFootprint(5000) && manager.Update(), "release footprint pin");
  Require(nav.Synchronize(manager, jobs, tick++), "retire final tile");
  Require(nav.Mesh().ResidentCount() == 0 && !nav.Resolve(path, start, goal),
          "old path invalidated");
  jobs.Stop();
}
struct GatedSource final : INavMeshTileSource {
  std::shared_ptr<const INavMeshTileSource> files;
  mutable std::atomic<bool> entered{};
  mutable std::atomic<bool> release{};
  mutable std::atomic<unsigned> reads{};
  explicit GatedSource(std::shared_ptr<const INavMeshTileSource> source)
      : files(std::move(source)) {}
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const core::CancellationToken &token) const override {
    ++reads;
    entered = true;
    // Test-controlled delay is cooperative; destruction/cancellation never strands a worker.
    while (!release.load() && !token.IsCancellationRequested())
      std::this_thread::sleep_for(1ms);
    return token.IsCancellationRequested() ? std::vector<std::byte>{} : files->Read(key, token);
  }
};
void CancelAndRetry() {
  Files files;
  files.Write(1);
  StreamingManager manager({1000, 0}, 0);
  Add(manager, 1);
  Require(manager.SetOccupied(1, true) && manager.Update(), "pin source");
  auto source = std::make_shared<GatedSource>(CreateDirectoryNavMeshSource(files.root));
  core::JobSystem jobs(1);
  NavMeshCellStreamer nav(source);
  Require(nav.BindCells(Bindings(1)), "catalog");
  std::uint64_t tick = 1;
  Require(!nav.Synchronize(manager, jobs, tick++) && !nav.Metrics().tick &&
              nav.Metrics().pending == 0 && source->reads.load() == 0,
          "stopped pool refuses frame before admission or caller IO");
  jobs.Start();
  Until(nav, manager, jobs, tick, [&] { return source->entered.load(); });
  Require(manager.SetOccupied(1, false) && manager.Update(), "lose demand while read runs");
  Require(nav.Synchronize(manager, jobs, tick++) && nav.Metrics().cancelled == 1,
          "cancel before collect");
  source->release = true;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().pending == 0; });
  Require(nav.Mesh().ResidentCount() == 0, "late worker cannot resurrect removed demand");
  Require(manager.SetOccupied(1, true) && manager.Update(), "demand returns");
  Until(nav, manager, jobs, tick, [&] { return nav.IsReady(1); });
  Require(source->reads.load() >= 2U, "new demand uses fresh asynchronous read");
  Require(manager.SetOccupied(1, false) && manager.Update(), "retire before missing file");
  Until(nav, manager, jobs, tick, [&] { return nav.Mesh().ResidentCount() == 0; });
  std::filesystem::remove(files.root / "1_1.nxnav");
  Require(manager.SetOccupied(1, true) && manager.Update(), "missing-file demand");
  Until(nav, manager, jobs, tick, [&] { return nav.IsFailed(1); });
  const auto reads = source->reads.load();
  for (unsigned i = 0; i < 5; ++i)
    Require(nav.Synchronize(manager, jobs, tick++), "failed frame");
  Require(source->reads.load() == reads && !nav.IsReady(1),
          "failure is latched, no per-tick IO retry storm");
  files.Write(1);
  Require(nav.RetryFailed(1) && !nav.RetryFailed(1), "explicit content-ready retry");
  Until(nav, manager, jobs, tick, [&] { return nav.IsReady(1); });
  jobs.Stop();
}
void QuotaAndAdmission() {
  Files files;
  StreamingManager manager({100000, 0}, 0);
  Add(manager, 34);
  Require(manager.AddOrUpdateSource({90, {}, 100, 100, 0}) && manager.SetOccupied(34, true) &&
              manager.Update(),
          "over-quota demand with high-ID pin");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  Require(!nav.BindCells({}) && !nav.BindCells(std::vector<NavMeshCellBinding>(
                                    NavMeshCellStreamer::MaximumBindings + 1)),
          "catalog size bounds");
  auto invalid = Bindings(2);
  invalid[1].tile.id = 1;
  Require(!nav.BindCells(invalid), "duplicate tile binding rejected transactionally");
  invalid = Bindings(2);
  invalid[1].cell = 1;
  Require(!nav.BindCells(invalid), "duplicate cell rejected");
  invalid = Bindings(1);
  invalid[0].tile.id = 1U << 22U;
  Require(!nav.BindCells(invalid), "wire key limit");
  Require(nav.BindCells(Bindings(34)), "bind after invalid admission");
  for (std::uint32_t i = 1; i <= 34; ++i)
    files.Write(i);
  core::JobSystem jobs(4);
  jobs.Start();
  std::uint64_t tick = 1;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 32; });
  Require(nav.Metrics().desired == 34 && nav.Metrics().deferred == 2 && nav.IsReady(34) &&
              nav.IsReady(33) && !nav.IsReady(1) && !nav.IsReady(2),
          "pin first, nearby cells before low IDs, deterministic quota and deferred cells");
  const auto generation = nav.Mesh().World().Generation();
  for (std::uint32_t i = 1; i <= 34; ++i)
    Require(manager.SetOccupied(i, true), "pin pressure");
  Require(manager.Update() && !nav.Synchronize(manager, jobs, tick), "too many pins refused");
  Require(nav.Mesh().World().Generation() == generation && nav.Metrics().tick == tick - 1,
          "pin overflow preserves previous frame and topology");
  StreamingManager missing({1000, 0}, 0);
  Require(!nav.Synchronize(missing, jobs, tick), "unknown cell rejected before state changes");
  jobs.Stop();
}
void RuntimeBudget() {
  Files files;
  files.Write(1);
  files.Write(2);
  StreamingManager manager({100, 0}, 0);
  Add(manager, 2);
  Require(manager.AddOrUpdateSource({90, {.5, 0, .5}, 10, 10, 0}) && !manager.Update(),
          "actual runtime budget rejects one full cell");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  Require(nav.BindCells(Bindings(2)), "budget catalog");
  core::JobSystem jobs(2);
  jobs.Start();
  std::uint64_t tick = 1;
  Until(nav, manager, jobs, tick, [&] { return nav.IsReady(1); });
  Require(nav.Metrics().desired == 1 && !nav.IsReady(2) && !nav.IsFailed(2),
          "AI uses granted residency, not rejected raw demand");
  Require(manager.SetOccupied(2, true) && !manager.Update(), "occupied cell wins runtime budget");
  Until(nav, manager, jobs, tick, [&] { return nav.IsReady(2); });
  Require(!nav.IsReady(1) && nav.Mesh().ResidentCount() == 1, "follow changed runtime grant");
  jobs.Stop();
}
void OffMeshResidency() {
  Files files;
  StreamingManager manager({10000, 0}, 0);
  for (std::uint32_t id = 1; id <= 4; ++id) {
    auto tile = Square(id);
    for (auto &vertex : tile.vertices)
      vertex.x += 2 * id;
    files.Write(tile);
    const double x = 3 * id - 1;
    Require(manager.AddCell({id, 1000 + id, 2000 + id, {{x, -1, 0}, {x + 1, 1, 1}}, 100, 0, 10, 0}),
            "register cells aligned with disconnected actual cooked surfaces");
  }
  Require(manager.AddOrUpdateSource({90, {6, 0, .5}, 20, 20, 1}) && manager.Update(),
          "actual residency demand");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  const NavMeshOffMeshLink link{9, 3, 4, {8.8, 0, .3}, {11.2, 0, .7}, 17, false};
  Require(!nav.SetOffMeshLinks(std::span(&link, 1)), "unbound owner rejects link catalog");
  Require(nav.BindCells(Bindings(4)) && nav.SetOffMeshLinks(std::span(&link, 1)),
          "mapped off-mesh catalog precedes real asynchronous loads");
  auto unmapped = link;
  unmapped.to_tile = 99;
  Require(!nav.SetOffMeshLinks(std::span(&unmapped, 1)), "only mapped endpoint tiles admitted");
  core::JobSystem jobs(2);
  jobs.Start();
  std::uint64_t tick = 1;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 4; });
  const Vec3 start{8.2, 0, .2}, goal{11.8, 0, .8};
  const auto from = nav.Locate(start), to = nav.Locate(goal);
  Require(from && to, "resident bound endpoints");
  NavigationQueryScheduler queries(1);
  const auto query_tick = tick++;
  Require(queries.Submit(1, *from, *to, 0, query_tick, nav.Mesh().World().Generation()) &&
              queries.Dispatch(jobs, nav.Mesh().World(), query_tick) == 1,
          "real Runtime/Core linked route job");
  jobs.Stop();
  Require(queries.Collect(nav.Mesh().World().Generation()) == 1, "collect actual route snapshot");
  const auto results = queries.DrainResults();
  Require(results.size() == 1 && results[0].path && !nav.Resolve(*results[0].path, start, goal),
          "surface-only consumer refuses action path");
  const auto route = nav.ResolveRoute(*results[0].path, start, goal);
  Require(route && route->legs.size() == 2 && route->legs[0].next &&
              route->legs[0].next->action == 17,
          "demand-aware owner exposes explicit gameplay action");
  const std::array action_costs{NavigationActionCost{17, 2}};
  const NavigationTraversalPolicy policy(action_costs);
  NavigationQueryScheduler filtered(1);
  jobs.Start();
  const auto filtered_tick = tick++;
  Require(
      filtered.Submit(2, *from, *to, 0, filtered_tick, nav.Mesh().World().Generation(), policy) &&
          filtered.Dispatch(jobs, nav.Mesh().World(), filtered_tick) == 1,
      "actual Runtime query owns per-agent traversal policy");
  jobs.Stop();
  Require(filtered.Collect(nav.Mesh().World().Generation()) == 1, "collect filtered Runtime route");
  const auto policy_results = filtered.DrainResults();
  Require(policy_results.size() == 1 && policy_results[0].path, "filtered path ready");
  const auto filtered_route = nav.ResolveRoute(*policy_results[0].path, start, goal, policy);
  Require(filtered_route && filtered_route->legs[0].next->additional_cost == 2 &&
              !nav.ResolveRoute(*policy_results[0].path, start, goal) &&
              !nav.ResolveRoute(*policy_results[0].path, start, goal, NavigationTraversalPolicy{}),
          "Runtime consumes exact policy and rejects legacy or changed-ability handoff");
  jobs.Start();
  Require(manager.RemoveSource(90) && manager.Update() && nav.Synchronize(manager, jobs, tick++),
          "remove demand with bounded physical tile retirement");
  Require(nav.Mesh().Resident(3) && nav.Mesh().Resident(4),
          "late endpoint tiles remain physically resident after first two unloads");
  const auto retained = nav.Mesh().World().FindPath(*from, *to);
  Require(retained && nav.Mesh().ResolveRoute(*retained, start, goal) &&
              !nav.ResolveRoute(*retained, start, goal),
          "Runtime policy denies unselected action endpoints before their physical retirement");
  const auto retained_filtered = nav.Mesh().World().FindPath(*from, *to, policy);
  Require(retained_filtered && nav.Mesh().ResolveRoute(*retained_filtered, start, goal, policy) &&
              !nav.ResolveRoute(*retained_filtered, start, goal, policy),
          "policy-aware overload preserves immediate residency denial");
  Require(nav.Synchronize(manager, jobs, tick++) && nav.Mesh().ResidentCount() == 0 &&
              !nav.ResolveRoute(*results[0].path, start, goal),
          "eventual unload removes connectors and old generation");
  jobs.Stop();
  Require(route->legs[0].next->action == 17, "copied route stays owning after Runtime retirement");
  std::cout << "NAVMESH_OFFMESH_RUNTIME actions=1 residency_gate=1\n";
  std::cout << "NAVIGATION_TRAVERSAL_RUNTIME exact_policy=1 costs=1 residency_gate=1\n";
}
void BlockedResidency() {
  Files files;
  for (std::uint32_t i = 1; i <= 4; ++i)
    files.Write(i);
  StreamingManager manager({10000, 0}, 0);
  Add(manager, 4);
  Require(manager.AddOrUpdateSource({90, {.5, 0, .5}, 10, 10, 1}) && manager.Update(),
          "actual blocker residency demand");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  const NavMeshBlocker wall{1, {2.1, -.1, .1}, {2.9, .1, .9}};
  const auto overlay = std::span(&wall, 1);
  Require(!nav.SetBlockers(overlay) && nav.BindCells(Bindings(4)) && nav.SetBlockers(overlay),
          "only bound owner accepts overlay, before actual source publications");
  core::JobSystem jobs(2);
  jobs.Start();
  std::uint64_t tick = 1;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 4; });
  Require(nav.IsReady(3) && nav.Mesh().ResidentCount() == 4 && !nav.Locate({2.5, 0, .5}),
          "geometry ready metrics remain true for an entirely blocked tile");
  const auto first = nav.Locate({.2, 0, .5}), last = nav.Locate({3.8, 0, .5});
  Require(first && last && !nav.Mesh().World().FindPath(*first, *last),
          "current blocker prevents transit through resident middle tile");
  const auto previous_tick = nav.Metrics().tick;
  Require(nav.SetBlockers({}) && nav.Metrics().tick == previous_tick && nav.Metrics().ready == 4,
          "caller-budgeted overlay leaves Synchronize work accounting unchanged");
  const Vec3 start{2.2, 0, .2}, goal{3.8, 0, .8};
  const auto from = nav.Locate(start), to = nav.Locate(goal);
  Require(from && to, "cleared overlay restores endpoint faces");
  NavigationQueryScheduler queries(1);
  const auto query_tick = tick++;
  Require(queries.Submit(1, *from, *to, 0, query_tick, nav.Mesh().World().Generation()) &&
              queries.Dispatch(jobs, nav.Mesh().World(), query_tick) == 1,
          "actual Runtime/Core query before overlay update");
  jobs.Stop();
  Require(nav.SetBlockers(overlay) && queries.Collect(nav.Mesh().World().Generation()) == 1,
          "replace overlay while completed snapshot waits for collection");
  const auto stale = queries.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "actual stale Runtime query cannot consume blocked endpoint");
  auto invalid = wall;
  invalid.id = 0;
  const auto generation = nav.Mesh().World().Generation();
  Require(!nav.SetBlockers(std::span(&invalid, 1)) &&
              nav.Mesh().World().Generation() == generation &&
              nav.Metrics().tick == previous_tick && !nav.Locate(start),
          "invalid replacement preserves Runtime graph, overlay and frame metrics");
  Require(nav.SetBlockers({}), "clear before fresh route");
  const auto fresh = nav.Mesh().World().FindPath(*from, *to);
  Require(fresh && nav.Resolve(*fresh, start, goal), "fresh active demand consumes reopened path");
  jobs.Start();
  Require(manager.RemoveSource(90) && manager.Update() && nav.Synchronize(manager, jobs, tick++),
          "begin bounded physical tile retirement");
  Require(nav.Mesh().Resident(3) && nav.Mesh().Resident(4) && nav.SetBlockers(overlay) &&
              nav.SetBlockers({}),
          "overlay can change while last two tiles remain physically resident");
  const auto retained = nav.Mesh().World().FindPath(*from, *to);
  Require(retained && nav.Mesh().ResolveFunnel(*retained, start, goal) &&
              !nav.Resolve(*retained, start, goal) && !nav.Locate(start),
          "clearing blockers never bypasses immediate mapped/selected/ready retirement gate");
  jobs.Stop();
  std::cout << "NAVMESH_BLOCKERS_RUNTIME ready_geometry=1 stale_query=1 retirement_gate=1\n";
}
#if defined(NEXORA_TEST_NAVMESH_ATLAS)
void CookedAtlasResidency() {
  const std::array vertices{Vec3{0, 0, 0}, Vec3{0, 0, 16}, Vec3{16, 0, 16}, Vec3{16, 0, 0}};
  const std::array triangles{std::array<std::uint32_t, 3>{0, 1, 2},
                             std::array<std::uint32_t, 3>{0, 2, 3}};
  const std::array keys{NavMeshTileKey{11, 1}, NavMeshTileKey{12, 1}, NavMeshTileKey{13, 1},
                        NavMeshTileKey{14, 1}};
  auto atlas = navmesh_cook::CookAtlas(keys, 2, 2, vertices, triangles);
  Require(atlas.error == navmesh_cook::CookError::None && atlas.tiles.size() == 4,
          "actual native atlas for Runtime residency owner");
  Files files;
  for (const auto &tile : atlas.tiles)
    files.Write(tile);
  StreamingManager manager({10000, 0}, 0);
  std::vector<NavMeshCellBinding> bindings;
  for (std::uint32_t i = 0; i < 4; ++i) {
    const double x = (i % 2) * 8, z = (i / 2) * 8;
    Require(manager.AddCell(
                {i + 1, 1001 + i, 2001 + i, {{x, -1, z}, {x + 8, 1, z + 8}}, 100, 0, 10, 0}),
            "Runtime cells match actual atlas domains");
    bindings.push_back({i + 1, keys[i]});
  }
  Require(manager.AddOrUpdateSource({90, {8, 0, 8}, 30, 30, 1}) && manager.Update(),
          "actual atlas residency demand");
  NavMeshCellStreamer nav(CreateDirectoryNavMeshSource(files.root));
  Require(nav.BindCells(bindings), "bind cooked atlas IDs to Runtime cells");
  core::JobSystem jobs(2);
  jobs.Start();
  std::uint64_t tick = 1;
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 4; });
  const Vec3 start{1, 0, 12}, goal{15, 0, 12};
  const auto from = nav.Locate(start), to = nav.Locate(goal);
  Require(from && to, "ready endpoints across actual cooked tile seam");
  NavigationQueryScheduler queries(1);
  const auto query_tick = tick++;
  Require(queries.Submit(1, *from, *to, 0, query_tick, nav.Mesh().World().Generation()) &&
              queries.Dispatch(jobs, nav.Mesh().World(), query_tick) == 1,
          "actual Runtime/Core atlas query");
  jobs.Stop();
  Require(queries.Collect(nav.Mesh().World().Generation()) == 1, "collect cooked Runtime route");
  const auto results = queries.DrainResults();
  Require(results.size() == 1 && results[0].path && nav.Resolve(*results[0].path, start, goal),
          "actual native atlas/file/residency/scheduled surface route");
  jobs.Start();
  Require(manager.RemoveSource(90) && manager.Update() && nav.Synchronize(manager, jobs, tick++),
          "bounded atlas retirement frame");
  Require(nav.Mesh().Resident(13) && nav.Mesh().Resident(14),
          "last atlas row remains physically resident");
  const auto retained = nav.Mesh().World().FindPath(*from, *to);
  Require(retained && nav.Mesh().ResolveFunnel(*retained, start, goal) &&
              !nav.Resolve(*retained, start, goal),
          "exact seam never bypasses mapped/selected/ready admission during retirement");
  Require(manager.AddOrUpdateSource({90, {8, 0, 8}, 30, 30, 1}) && manager.Update(),
          "restore demand");
  Until(nav, manager, jobs, tick, [&] { return nav.Metrics().ready == 4; });
  const auto fresh = nav.Mesh().World().FindPath(*from, *to);
  Require(fresh && nav.Resolve(*fresh, start, goal),
          "restored atlas demand reuses exact shared seam");
  jobs.Stop();
  std::cout << "RECAST_ATLAS_RUNTIME mapped=1 seam_route=1 retirement_gate=1\n";
}
#endif
} // namespace
int main() {
  DemandQueriesAndPins();
  CancelAndRetry();
  QuotaAndAdmission();
  RuntimeBudget();
  OffMeshResidency();
  BlockedResidency();
#if defined(NEXORA_TEST_NAVMESH_ATLAS)
  CookedAtlasResidency();
#endif
}
