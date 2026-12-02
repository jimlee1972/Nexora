#include "Nexora/AI/NavMeshStreaming.h"

#include <chrono>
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
NavMeshTile Square(NavMeshTileId id, std::uint64_t revision = 1, double y = 0) {
  const auto x = static_cast<double>(id - 1);
  return {{id, revision},
          {{x, y, 0}, {x + 1, y, 0}, {x + 1, y, 1}, {x, y, 1}},
          {{{0, 1, 2}}, {{0, 2, 3}}}};
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root =
          std::filesystem::temp_directory_path() / ("nexora-navmesh-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary tile directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(NavMeshTileKey key, const std::vector<std::byte> &bytes) const {
    std::ofstream out(root /
                          (std::to_string(key.id) + "_" + std::to_string(key.revision) + ".nxnav"),
                      std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    Require(static_cast<bool>(out), "tile file written");
  }
};
void WireAndGeometry() {
  const auto original = Square(1);
  const auto bytes = EncodeNavMeshTile(original);
  const auto decoded = DecodeNavMeshTile(bytes);
  Require(decoded && decoded->key == original.key && decoded->vertices == original.vertices &&
              decoded->triangles == original.triangles,
          "canonical cooked tile round trip");
  for (std::size_t n = 0; n < bytes.size(); ++n)
    Require(!DecodeNavMeshTile(std::span(bytes).first(n)), "all truncated prefixes rejected");
  auto bad = bytes;
  bad.push_back(std::byte{0});
  Require(!DecodeNavMeshTile(bad), "trailing data rejected");
  bad = bytes;
  bad[4] = std::byte{2};
  Require(!DecodeNavMeshTile(bad), "unknown schema rejected");
  bad = bytes;
  bad[6] = std::byte{1};
  Require(!DecodeNavMeshTile(bad), "reserved bits rejected");
  bad = bytes;
  bad[20] = std::byte{255};
  bad[21] = std::byte{255};
  Require(!DecodeNavMeshTile(bad), "oversized declared allocation rejected");
  auto tile = original;
  tile.vertices[0].x = std::numeric_limits<double>::quiet_NaN();
  Require(EncodeNavMeshTile(tile).empty(), "NaN rejected");
  tile = original;
  tile.vertices[0].x = 1000001;
  Require(EncodeNavMeshTile(tile).empty(), "coordinate profile bounded");
  tile = original;
  tile.vertices[2].y = 10;
  Require(EncodeNavMeshTile(tile).empty(), "unwalkable slope rejected");
  tile = original;
  tile.triangles[0] = {0, 2, 1};
  Require(EncodeNavMeshTile(tile).empty(), "wrong winding rejected");
  tile = original;
  tile.triangles[0] = {0, 0, 1};
  Require(EncodeNavMeshTile(tile).empty(), "degenerate face rejected");
  tile = original;
  tile.triangles[0][2] = 99;
  Require(EncodeNavMeshTile(tile).empty(), "out-of-range vertex rejected");
  tile = original;
  tile.triangles.push_back(tile.triangles[0]);
  Require(EncodeNavMeshTile(tile).empty(), "duplicate triangle rejected");
  tile = original;
  tile.key.id = 1U << 22U;
  Require(EncodeNavMeshTile(tile).empty(), "stable node ID domain bounded");
  tile = original;
  tile.vertices.resize(MaximumNavTileVertices + 1);
  Require(EncodeNavMeshTile(tile).empty(), "vertex count bounded");
}
void TopologyAndCorridors() {
  StreamedNavMesh mesh;
  const Vec3 start{0.2, 0.1, 0.2}, goal{1.8, 0.1, 0.8};
  Require(mesh.Publish(Square(1)), "first resident tile");
  Require(!mesh.Locate(goal), "unloaded tile cannot locate a goal");
  Require(mesh.Publish(Square(2)), "exact shared seam loaded");
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  Require(from && to, "project onto resident surfaces");
  const auto graph_path = mesh.World().FindPath(*from, *to);
  Require(graph_path && graph_path->nodes.size() >= 2, "cross-tile graph path");
  const auto surface = mesh.Resolve(*graph_path, start, goal);
  Require(surface && surface->waypoints.front().y == 0 && surface->waypoints.back().y == 0,
          "surface waypoints use measured tile height");
  for (const auto &point : surface->waypoints)
    Require(mesh.Locate(point).has_value(), "every waypoint lies on a resident surface");
  // Sample segment interiors as well: midpoint portals keep each segment inside a convex triangle.
  for (std::size_t i = 1; i < surface->waypoints.size(); ++i) {
    const auto a = surface->waypoints[i - 1], b = surface->waypoints[i];
    for (unsigned step = 0; step <= 10; ++step) {
      const auto t = static_cast<double>(step) / 10;
      Require(mesh.Locate({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)})
                  .has_value(),
              "corridor segment stays on walkable triangles");
    }
  }
  Require(!mesh.Locate({0.5, 2, 0.5}), "no unlimited vertical snapping");
  const auto generation = mesh.World().Generation();
  auto duplicate = Square(3);
  duplicate.vertices = Square(1).vertices;
  Require(!mesh.Publish(duplicate) && mesh.World().Generation() == generation &&
              mesh.ResidentCount() == 2,
          "coincident/nonmanifold insertion is atomic");
  Require(!mesh.Publish(Square(1)) && mesh.World().Generation() == generation,
          "old resident revision rejected");
  Require(mesh.Publish(Square(1, 2)) && mesh.World().Generation() == generation + 1,
          "same-size replacement advances world identity");
  Require(!mesh.Resolve(*graph_path, start, goal), "old route cannot resolve after replacement");
  Require(mesh.Unload(2) && !mesh.World().FindNode(*to) && !mesh.Locate(goal),
          "unload removes nodes and seams");
  Require(!mesh.Unload(2), "repeated unload is a no-op");
  Require(mesh.Publish(Square(2, 2)), "neighbour can reload");
  auto shifted = Square(2, 3);
  for (auto &vertex : shifted.vertices)
    vertex.x += 0.001;
  Require(mesh.Publish(shifted), "unmatched seam remains legal closed boundary");
  const auto shifted_goal = mesh.Locate({1.8, 0, 0.8});
  Require(shifted_goal && !mesh.World().FindPath(*mesh.Locate(start), *shifted_goal),
          "no teleport across seam gaps");
  StreamedNavMesh capacity;
  for (NavMeshTileId id = 1; id <= MaximumResidentNavTiles; ++id)
    Require(capacity.Publish(Square(id)), "resident capacity admitted");
  const auto before = capacity.World().Generation();
  Require(!capacity.Publish(Square(static_cast<NavMeshTileId>(MaximumResidentNavTiles + 1))) &&
              capacity.World().Generation() == before,
          "resident quota has no implicit eviction");
  // Two same-region islands must be allowed to route out through another resident region.
  HierarchicalNavigationWorld islands;
  Require(islands.ReplaceTopology(
              {{1, {2}}, {2, {1}}},
              {{1, 1, {0, 0, 0}, {2}}, {2, 2, {1, 0, 0}, {3}}, {3, 1, {2, 0, 0}, {}}}),
          "bulk topology admitted");
  Require(islands.FindPath(1, 3).has_value(), "reachable region search permits island detour");
  const auto old = islands.Generation();
  Require(!islands.ReplaceTopology({{1, {}}}, {{1, 1, {0, 0, 0}, {99}}}) &&
              islands.Generation() == old && islands.FindPath(1, 3),
          "invalid graph replacement preserves old world");
}
void CollectAll(NavMeshStreamer &stream) {
  while (stream.Collect() != 0) {
  }
}
void FilesAndBudgets() {
  Files files;
  for (NavMeshTileId id = 1; id <= MaximumNavLoads; ++id)
    files.Write({id, 1}, EncodeNavMeshTile(Square(id)));
  const auto source = CreateDirectoryNavMeshSource(files.root);
  Require(source != nullptr && !CreateDirectoryNavMeshSource(files.root / "missing"),
          "actual source root validation");
  nexora::core::CancellationSource cancel;
  Require(source->Read({1, 1}, cancel.Token()) == EncodeNavMeshTile(Square(1)),
          "actual bounded file read");
  cancel.Cancel();
  Require(source->Read({1, 1}, cancel.Token()).empty(), "cancelled read performs no work");
  NavMeshStreamer stream(source);
  std::vector<NavMeshLoadId> requests;
  for (NavMeshTileId id = 1; id <= MaximumNavLoads; ++id) {
    requests.push_back(stream.Request({id, 1}));
    Require(requests.back() != 0, "load admission bounded");
  }
  Require(stream.Request({1, 2}) == 0 && stream.PendingCount() == MaximumNavLoads,
          "failed coalescing admission cannot cancel existing work");
  nexora::core::JobSystem jobs(2);
  bool stopped = false;
  try {
    (void)stream.Dispatch(jobs, 1);
  } catch (const std::exception &) {
    stopped = true;
  }
  Require(stopped && stream.PendingCount() == MaximumNavLoads, "stopped pool preserves requests");
  jobs.Start();
  for (std::uint64_t tick = 1; tick <= 4; ++tick) {
    Require(stream.Dispatch(jobs, tick) == 2 && stream.Dispatch(jobs, tick) == 0,
            "two jobs per tick across calls");
  }
  bool backwards = false;
  try {
    (void)stream.Dispatch(jobs, 3);
  } catch (const std::invalid_argument &) {
    backwards = true;
  }
  Require(backwards, "backward dispatch tick rejected");
  jobs.Stop();
  Require(stream.Collect() == 2 && stream.PendingCount() == MaximumNavLoads - 2,
          "caller publication/rebuild budget capped");
  CollectAll(stream);
  const auto results = stream.DrainResults();
  Require(results.size() == MaximumNavLoads && stream.Mesh().ResidentCount() == MaximumNavLoads,
          "all actual files published");
  for (const auto &result : results)
    Require(result.status == NavMeshLoadStatus::Loaded, "successful job status");
  Require(stream.Request({1, 1}) != 0, "old-revision attempt is tracked");
  jobs.Start();
  (void)stream.Dispatch(jobs, 5);
  jobs.Stop();
  CollectAll(stream);
  Require(stream.DrainResults().front().status == NavMeshLoadStatus::Rejected,
          "old resident revision cannot publish");
  files.Write({1, 2}, EncodeNavMeshTile(Square(1, 3)));
  Require(stream.Request({1, 2}) != 0 && stream.Request({9, 1}) != 0,
          "wrong-version and missing-file attempts tracked");
  jobs.Start();
  (void)stream.Dispatch(jobs, 6);
  jobs.Stop();
  CollectAll(stream);
  for (const auto &result : stream.DrainResults())
    Require(result.status == NavMeshLoadStatus::Failed,
            "file identity mismatch or absence cannot mutate world");
  Require(stream.Mesh().Resident(1)->revision == 1,
          "failed replacement retains known resident data");
  files.Write({10, 1}, std::vector<std::byte>(MaximumNavTileBytes + 1));
  nexora::core::CancellationSource alive;
  Require(source->Read({10, 1}, alive.Token()).empty(),
          "oversized source rejected before allocation");
  NavMeshStreamer bounded_results(source);
  for (std::size_t i = 0; i < MaximumNavLoadResults; ++i) {
    const auto id = bounded_results.Request({1, 1});
    Require(id && bounded_results.Cancel(id) && !bounded_results.Cancel(id) &&
                bounded_results.Collect() == 1,
            "queued cancellation produces exactly one terminal record");
  }
  Require(!bounded_results.Request({1, 1}), "unconsumed terminal-result admission bound");
  Require(bounded_results.DrainResults().size() == MaximumNavLoadResults &&
              bounded_results.Request({1, 1}),
          "draining results reopens admission");
}
class GateSource final : public INavMeshTileSource {
public:
  mutable std::promise<void> entered;
  std::promise<void> release;
  std::shared_future<void> released{release.get_future().share()};
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const nexora::core::CancellationToken &) const override {
    entered.set_value();
    if (released.wait_for(5s) != std::future_status::ready)
      throw std::runtime_error("source gate timeout");
    return EncodeNavMeshTile(Square(key.id, key.revision));
  }
};
struct ReleaseGuard final {
  std::promise<void> &promise;
  bool released{};
  void Release() {
    if (!released) {
      promise.set_value();
      released = true;
    }
  }
  ~ReleaseGuard() { Release(); }
};
class ThrowingSource final : public INavMeshTileSource {
public:
  std::vector<std::byte> Read(NavMeshTileKey,
                              const nexora::core::CancellationToken &) const override {
    throw std::runtime_error("source failure fixture");
  }
};
void WorkerFailure() {
  NavMeshStreamer stream(std::make_shared<ThrowingSource>());
  Require(stream.Request({1, 1}) != 0 && stream.Request({2, 1}) != 0, "failure requests tracked");
  nexora::core::JobSystem jobs(2);
  jobs.Start();
  Require(stream.Dispatch(jobs, 1) == 2, "failing jobs submitted");
  jobs.Stop();
  Require(stream.Collect() == 2 && stream.Mesh().ResidentCount() == 0,
          "worker exceptions isolated");
  for (const auto &result : stream.DrainResults())
    Require(result.status == NavMeshLoadStatus::Failed, "worker failure status");
  Files files;
  files.Write({1, 1}, EncodeNavMeshTile(Square(1)));
  NavMeshStreamer cancelled(CreateDirectoryNavMeshSource(files.root));
  const auto id = cancelled.Request({1, 1});
  jobs.Start();
  Require(cancelled.Dispatch(jobs, 1) == 1, "post-completion cancellation job");
  jobs.Stop();
  Require(cancelled.Cancel(id) && cancelled.Collect() == 1 &&
              cancelled.DrainResults().front().status == NavMeshLoadStatus::Cancelled &&
              cancelled.Mesh().ResidentCount() == 0,
          "cancellation wins before caller publication");
}
void CancellationAndLifetime() {
  nexora::core::JobSystem jobs(1);
  auto source = std::make_shared<GateSource>();
  NavMeshStreamer stream(source);
  const auto request = stream.Request({1, 1});
  jobs.Start();
  ReleaseGuard release{source->release};
  Require(request && stream.Dispatch(jobs, 1) == 1, "running load submitted");
  Require(source->entered.get_future().wait_for(5s) == std::future_status::ready,
          "actual read worker entered");
  Require(stream.Collect() == 0 && stream.Unload(1), "nonblocking collection and in-flight unload");
  release.Release();
  jobs.Stop();
  CollectAll(stream);
  const auto results = stream.DrainResults();
  Require(results.size() == 1 && results[0].status == NavMeshLoadStatus::Cancelled &&
              stream.Mesh().ResidentCount() == 0,
          "late source completion cannot resurrect unloaded tile");
  Files files;
  files.Write({1, 1}, EncodeNavMeshTile(Square(1)));
  files.Write({1, 2}, EncodeNavMeshTile(Square(1, 2)));
  NavMeshStreamer coalesced(CreateDirectoryNavMeshSource(files.root));
  const auto old = coalesced.Request({1, 1}), fresh = coalesced.Request({1, 2});
  Require(old && fresh && coalesced.Collect() == 1,
          "superseded queued work retired without dispatch");
  jobs.Start();
  Require(coalesced.Dispatch(jobs, 2) == 1, "only newest tile read");
  jobs.Stop();
  CollectAll(coalesced);
  const auto all = coalesced.DrainResults();
  Require(all.size() == 2 && all[0].status == NavMeshLoadStatus::Cancelled &&
              all[1].status == NavMeshLoadStatus::Loaded &&
              coalesced.Mesh().Resident(1)->revision == 2,
          "coalesced revision has one publication authority");
  auto held_source = std::make_shared<GateSource>();
  auto owner = std::make_unique<NavMeshStreamer>(held_source);
  Require(owner->Request({1, 1}) != 0, "owned source load");
  jobs.Start();
  ReleaseGuard held_release{held_source->release};
  Require(owner->Dispatch(jobs, 3) == 1, "lifetime load submitted");
  Require(held_source->entered.get_future().wait_for(5s) == std::future_status::ready,
          "lifetime worker entered");
  owner.reset();
  held_release.Release();
  jobs.Stop(); // Worker owns result/source, never owner.
}
void QueryGeneration() {
  StreamedNavMesh mesh;
  Require(mesh.Publish(Square(1)) && mesh.Publish(Square(2)), "query tiles published");
  const Vec3 start{0.1, 0, 0.2}, goal{1.9, 0, 0.8};
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  Require(from && to, "query endpoints");
  NavigationQueryScheduler scheduler(1);
  nexora::core::JobSystem jobs(1);
  std::promise<void> entered, release_promise;
  const auto released = release_promise.get_future().share();
  jobs.Start();
  ReleaseGuard release{release_promise};
  nexora::core::JobDescriptor gate;
  gate.function = [&](const auto &) {
    entered.set_value();
    Require(released.wait_for(5s) == std::future_status::ready, "query gate timeout");
  };
  const auto blocker = jobs.Submit(std::move(gate));
  Require(entered.get_future().wait_for(5s) == std::future_status::ready, "query worker gated");
  Require(scheduler.Submit(1, *from, *to, 0, 1, mesh.World().Generation()) &&
              scheduler.Dispatch(jobs, mesh.World(), 1) == 1,
          "existing scheduler owns old topology snapshot");
  const auto previous = mesh.World().Generation();
  Require(mesh.Publish(Square(2, 2)) && mesh.World().Generation() == previous + 1,
          "equal tile counts still invalidate old snapshots");
  release.Release();
  jobs.Wait(blocker);
  jobs.Stop();
  Require(scheduler.Collect(mesh.World().Generation()) == 1, "query completion collected");
  const auto stale = scheduler.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "old geometry result suppressed as Stale");
  Require(scheduler.Submit(1, *from, *to, 0, 2, mesh.World().Generation()) != 0,
          "fresh route request");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, mesh.World(), 2) == 1, "fresh snapshot job");
  jobs.Stop();
  Require(scheduler.Collect(mesh.World().Generation()) == 1, "fresh completion");
  const auto fresh = scheduler.DrainResults();
  Require(fresh.size() == 1 && fresh[0].status == NavigationResultStatus::Completed &&
              fresh[0].path && mesh.Resolve(*fresh[0].path, start, goal),
          "scheduler result resolves to surface corridor");
}
} // namespace
int main() {
  try {
    WireAndGeometry();
    TopologyAndCorridors();
    FilesAndBudgets();
    WorkerFailure();
    CancellationAndLifetime();
    QueryGeneration();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "NavMesh streaming test failure: " << error.what() << '\n';
    return 1;
  }
}
