#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"
#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>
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
NavMeshTile Square(std::uint32_t id, std::uint64_t revision, double shift = 0) {
  const double x = id - 1;
  return {{id, revision},
          {{x, 0, shift}, {x + 1, 0, shift}, {x + 1, 0, shift + 1}, {x, 0, shift + 1}},
          {{0, 1, 2}, {0, 2, 3}}};
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() /
             ("nexora-nav-revisions-" + std::to_string(random()));
      if (std::filesystem::create_directory(root))
        return;
    }
    throw std::runtime_error("revision test directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(NavMeshTile tile) const {
    const auto bytes = EncodeNavMeshTile(tile);
    Require(!bytes.empty(), "strict source geometry");
    std::ofstream output(
        root / (std::to_string(tile.key.id) + "_" + std::to_string(tile.key.revision) + ".nxnav"),
        std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
    output.close();
    Require(bool(output), "actual versioned file write");
  }
};
struct Source final : INavMeshTileSource {
  std::shared_ptr<const INavMeshTileSource> files;
  mutable std::array<std::atomic<unsigned>, 8> reads{};
  mutable std::atomic<bool> entered{}, release{};
  bool gated{};
  Source(std::shared_ptr<const INavMeshTileSource> input, bool gate)
      : files(std::move(input)), gated(gate) {}
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const core::CancellationToken &token) const override {
    if (key.revision < reads.size())
      ++reads[std::size_t(key.revision)];
    if (gated && key.revision == 1) {
      entered = true;
      while (!release.load())
        std::this_thread::sleep_for(1ms);
      // Deliberately uncooperative old read. The existing worker must suppress its late bytes.
      return files->Read(key, {});
    }
    return files->Read(key, token);
  }
};
std::vector<NavMeshCellBinding> Bindings(unsigned count, std::uint64_t revision = 1) {
  std::vector<NavMeshCellBinding> out;
  for (unsigned id = 1; id <= count; ++id)
    out.push_back({id, {id, revision}});
  return out;
}
struct World final {
  Files files;
  StreamingManager manager{{1000000, 0}, 0};
  std::shared_ptr<Source> source;
  NavMeshCellStreamer nav;
  core::JobSystem jobs{2};
  std::uint64_t tick{1};
  explicit World(unsigned count = 1, bool gate = false)
      : source(std::make_shared<Source>(CreateDirectoryNavMeshSource(files.root), gate)),
        nav(source) {
    for (unsigned id = 1; id <= count; ++id) {
      const double x = id - 1;
      Require(
          manager.AddCell({id, 1000 + id, 2000 + id, {{x, -1, 0}, {x + 1, 1, 1}}, 100, 0, 10, 0}),
          "actual Runtime cell registration");
    }
    Require(nav.BindCells(Bindings(count)) &&
                manager.AddOrUpdateSource({90, {.5, 0, .5}, 1000, 1000, 1}) && manager.Update(),
            "bound mapping and granted Runtime demand");
    jobs.Start();
  }
  ~World() {
    source->release = true;
    jobs.Stop();
  }
  void Sync() {
    Require(nav.Synchronize(manager, jobs, tick++), "valid bounded revision synchronization");
    const auto &m = nav.Metrics();
    Require(m.requested <= 2 && m.unloaded <= 2 && m.published <= 2 &&
                m.pending <= MaximumNavLoads &&
                nav.Mesh().ResidentCount() <= MaximumResidentNavTiles,
            "old per-frame/work/resident bounds");
  }
  template <class Predicate> void Until(Predicate ready) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    do {
      Sync();
      if (ready())
        return;
      std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("actual revision streaming deadline");
  }
  NavigationPath Query(Vec3 start, Vec3 goal) {
    const auto from = nav.Locate(start), to = nav.Locate(goal);
    Require(from && to, "current demand-ready endpoints");
    NavigationQueryScheduler query(1);
    const auto t = tick++;
    Require(query.Submit(1, *from, *to, 0, t, nav.Mesh().World().Generation()) &&
                query.Dispatch(jobs, nav.Mesh().World(), t) == 1,
            "actual Core path snapshot");
    jobs.Stop();
    Require(query.Collect(nav.Mesh().World().Generation()) == 1, "actual query collection");
    const auto results = query.DrainResults();
    Require(results.size() == 1 && results[0].path, "current revision path");
    jobs.Start();
    return *results[0].path;
  }
};
void ResidentAndFollower() {
  World world;
  world.files.Write(Square(1, 1));
  world.files.Write(Square(1, 2, .1));
  world.files.Write(Square(1, 3, .1));
  world.Until([&] { return world.nav.IsReady(1); });
  const Vec3 start{.2, 0, .3}, goal{.8, 0, .3}, old_only{.2, 0, .05};
  auto path = world.Query(start, goal);
  Require(world.nav.ResolveRoute(path, start, goal).has_value() && world.nav.Locate(old_only),
          "old geometry and route are actually available");
  NavMeshCharacterFollower follower(world.nav);
  Require(follower.Adopt(path, start, goal), "actual follower source corridor");
  runtime::PhysicsWorld physics;
  Require(physics.AddBody({1, {-10, -1, -10}, {20, 0, 20}}), "actual supporting floor");
  runtime::CharacterController controller{{.05, 1.8, 1, 50, .4, .25}};
  runtime::CharacterState actor;
  actor.position = {start.x, start.y, start.z};
  const auto moving = follower.Tick(actor, .1, physics, controller, world.tick++, {1, .01});
  Require(moving && moving->movement && actor.position.x > start.x,
          "actual old-generation motor movement");
  NavigationQueryScheduler late(1);
  const auto a = world.nav.Locate(start), b = world.nav.Locate(goal);
  Require(a && b, "old ready query endpoints");
  const auto query_tick = world.tick++;
  Require(late.Submit(1, *a, *b, 0, query_tick, world.nav.Mesh().World().Generation()) &&
              late.Dispatch(world.jobs, world.nav.Mesh().World(), query_tick) == 1,
          "late original snapshot");
  world.jobs.Stop();
  world.jobs.Start();
  const auto generation = world.nav.Mesh().World().Generation();
  const auto metrics = world.nav.Metrics();
  Require(world.nav.UpdateRevisions(Bindings(1, 2)) &&
              world.nav.DesiredTile(1) == NavMeshTileKey{1, 2} && !world.nav.IsReady(1) &&
              world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 1} &&
              world.nav.Mesh().World().Generation() == generation &&
              world.nav.Metrics().tick == metrics.tick &&
              world.nav.Metrics().ready == metrics.ready,
          "metadata update masks live readiness but does not rebuild, rewind budget or rewrite "
          "metrics");
  Require(world.nav.Mesh().Resolve(path, start, goal).has_value() &&
              !world.nav.Resolve(path, start, goal) && !world.nav.ResolveRoute(path, start, goal) &&
              !world.nav.Locate(start),
          "owner gates obsolete physical geometry before retirement");
  const auto position = actor.position;
  const auto held = follower.Tick(actor, .1, physics, controller, world.tick++, {1, .01});
  Require(held && held->status == NavMeshFollowStatus::NeedsPath && !held->movement &&
              actor.position == position,
          "actual follower cannot consume superseded geometry");
  world.Sync();
  Require(late.Collect(world.nav.Mesh().World().Generation()) == 1,
          "old query terminal collection");
  const auto stale = late.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "bounded old resident retirement invalidates pending query epoch");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 2} && !world.nav.Locate(old_only) &&
              !world.nav.Resolve(path, start, goal),
          "actual newer geometry admitted and old equal-size path stays stale");
  const Vec3 current{actor.position.x, actor.position.y, actor.position.z};
  const auto fresh = world.Query(current, goal);
  Require(follower.Adopt(fresh, current, goal), "fresh current revision corridor");
  const auto resumed = follower.Tick(actor, .1, physics, controller, world.tick++, {1, .01});
  Require(resumed && resumed->movement && actor.position.x > position.x,
          "real motor resumes only after fresh path");
  const std::array blocker{NavMeshBlocker{77, {-1, -1, -1}, {2, 1, 2}}};
  Require(world.nav.SetBlockers(blocker) && world.nav.IsReady(1) && !world.nav.Locate(start) &&
              world.nav.UpdateRevisions(Bindings(1, 3)),
          "existing overlay plus revision update");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 3} && !world.nav.Locate(start) &&
              world.nav.SetBlockers({}) && world.nav.Locate(start),
          "overlay survives replacement without bypassing readiness");
}
void PendingAndCompleted() {
  {
    World world(1, true);
    for (unsigned revision = 1; revision <= 3; ++revision)
      world.files.Write(Square(1, revision));
    world.Sync();
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!world.source->entered.load()) {
      Require(std::chrono::steady_clock::now() < deadline, "actual gated read started");
      std::this_thread::sleep_for(1ms);
    }
    Require(world.nav.UpdateRevisions(Bindings(1, 2)), "supersede running old read");
    world.Sync();
    Require(world.nav.Metrics().cancelled == 1 && world.nav.Metrics().pending == 1 &&
                !world.nav.Mesh().ResidentCount() && !world.nav.IsReady(1) &&
                !world.nav.IsFailed(1),
            "cancelled reader remains charged without old geometry publication");
    Require(world.nav.UpdateRevisions(Bindings(1, 3)),
            "latest update coalesces while old work retires");
    world.Sync();
    Require(world.nav.Metrics().pending == 1 && world.source->reads[2] == 0,
            "intermediate desired revision is never dispatched");
    world.source->release = true;
    world.Until([&] { return world.nav.IsReady(1); });
    Require(
        world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 3} && world.source->reads[1] == 1 &&
            world.source->reads[2] == 0 && world.source->reads[3] == 1 && !world.nav.IsFailed(1),
        "uncooperative late bytes cannot resurrect obsolete data or poison latest failure state");
  }
  {
    World world;
    world.files.Write(Square(1, 1));
    world.files.Write(Square(1, 2));
    world.Sync();
    world.jobs.Stop(); // Completed decode, deliberately uncollected.
    world.jobs.Start();
    Require(world.nav.UpdateRevisions(Bindings(1, 2)), "replace complete but unpublished old work");
    world.Sync();
    Require(!world.nav.Mesh().ResidentCount() && world.nav.Metrics().published == 0 &&
                !world.nav.IsFailed(1),
            "old completed job is cancelled before topology publication");
    world.Until([&] { return world.nav.IsReady(1); });
    Require(world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 2},
            "only current completed revision publishes");
  }
}
void Model() {
  ResidentAndFollower();
  PendingAndCompleted();
  std::cout << "NAVMESH_REVISIONS files=1 core_jobs=1 immediate_mask=1 bounded_retirement=1 "
               "query_epoch=1 actual_follower=1 new_geometry=1 running_cancel=1 complete_cancel=1 "
               "latest_wins=1 late_suppressed=1 overlay=1 metrics_snapshot=1\n";
}
void Limits() {
  World world;
  world.files.Write(Square(1, 1));
  Require(!world.nav.DesiredTile(0) && !world.nav.DesiredTile(2), "unknown desired keys");
  const auto original = world.nav.DesiredTile(1);
  const std::array unknown{NavMeshCellBinding{1, {1, 2}}, NavMeshCellBinding{2, {2, 2}}};
  const std::array duplicate{NavMeshCellBinding{1, {1, 2}}, NavMeshCellBinding{1, {1, 3}}};
  const std::array remap{NavMeshCellBinding{1, {2, 2}}};
  const auto generation = world.nav.Mesh().World().Generation();
  Require(!world.nav.UpdateRevisions({}) && !world.nav.UpdateRevisions(unknown) &&
              !world.nav.UpdateRevisions(duplicate) && !world.nav.UpdateRevisions(remap) &&
              !world.nav.UpdateRevisions(Bindings(1, 0)) &&
              !world.nav.UpdateRevisions(Bindings(1, 1)) &&
              !world.nav.UpdateRevisions(Bindings(257, 2)) &&
              world.nav.DesiredTile(1) == original &&
              world.nav.Mesh().World().Generation() == generation && !world.nav.Metrics().tick,
          "whole invalid batch preserves keys, failure state, topology and budgets");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.nav.UpdateRevisions(Bindings(1, 2)), "new missing revision");
  world.Until([&] { return world.nav.IsFailed(1) && world.nav.Metrics().pending == 0; });
  Require(!world.nav.IsReady(1), "failed new revision never exposes old resident");
  const std::array failed_batch{NavMeshCellBinding{1, {1, 3}}, NavMeshCellBinding{2, {2, 3}}};
  Require(!world.nav.UpdateRevisions(failed_batch) && world.nav.IsFailed(1) &&
              world.nav.DesiredTile(1) == NavMeshTileKey{1, 2},
          "invalid batch preserves failed revision cache");
  world.files.Write(Square(1, 2));
  Require(world.nav.RetryFailed(1), "explicit retry after content becomes ready");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.nav.UpdateRevisions(Bindings(1, 3)), "new failure does not inherit previous cache");
  world.Until([&] { return world.nav.IsFailed(1) && world.nav.Metrics().pending == 0; });
  world.files.Write(Square(1, 4));
  Require(world.nav.UpdateRevisions(Bindings(1, 4)) && !world.nav.IsFailed(1),
          "new revision explicitly resets failed cache");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.manager.RemoveSource(90) && world.manager.Update(), "remove Runtime demand");
  world.Until([&] { return !world.nav.Mesh().ResidentCount(); });
  const auto reads = world.source->reads[5].load();
  world.files.Write(Square(1, 5));
  Require(world.nav.UpdateRevisions(Bindings(1, 5)), "unselected catalog revision");
  world.Sync();
  Require(!world.nav.Metrics().requested && !world.nav.Metrics().pending && !world.nav.IsReady(1) &&
              world.source->reads[5] == reads,
          "no unsolicited source demand");
  Require(world.manager.AddOrUpdateSource({90, {.5, 0, .5}, 1000, 1000, 1}) &&
              world.manager.Update(),
          "restore granted demand");
  world.Until([&] { return world.nav.IsReady(1); });
  Require(world.nav.Mesh().Resident(1) == NavMeshTileKey{1, 5} && world.source->reads[5] == 1,
          "latest unselected update loads on later demand");
  {
    World saturated(10, true);
    for (unsigned id = 1; id <= 10; ++id) {
      saturated.files.Write(Square(id, 1));
      saturated.files.Write(Square(id, 2));
    }
    for (unsigned i = 0; i < 4; ++i)
      saturated.Sync();
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (saturated.source->reads[1] != 2) {
      Require(std::chrono::steady_clock::now() < deadline,
              "both real workers blocked in old readers");
      std::this_thread::sleep_for(1ms);
    }
    Require(saturated.nav.Metrics().pending == 8 && saturated.nav.UpdateRevisions(Bindings(8, 2)),
            "eight old work slots saturated before revision update");
    saturated.Sync();
    Require(saturated.nav.Metrics().pending == 8 && saturated.nav.Metrics().cancelled == 8 &&
                !saturated.nav.Metrics().requested && saturated.source->reads[2] == 0,
            "cancelled queued/running work stays charged until real retirement");
    saturated.source->release = true;
    saturated.Until([&] { return saturated.nav.Metrics().ready == 10; });
    for (unsigned id = 1; id <= 8; ++id)
      Require(saturated.nav.Mesh().Resident(id) == NavMeshTileKey{id, 2},
              "latest work after pressure clears");
  }
  {
    World maximum(256);
    for (unsigned id = 1; id <= 32; ++id) {
      maximum.files.Write(Square(id, 1));
      maximum.files.Write(Square(id, 2));
    }
    maximum.Until([&] { return maximum.nav.Metrics().ready == 32; });
    Require(maximum.nav.Metrics().desired == 256 && maximum.nav.Metrics().deferred == 224 &&
                maximum.nav.UpdateRevisions(Bindings(256, 2)),
            "maximum catalog batch and full resident quota");
    for (unsigned id = 1; id <= 32; ++id)
      Require(!maximum.nav.IsReady(id), "all replaced residents immediately masked");
    Require(maximum.nav.Mesh().ResidentCount() == 32,
            "metadata update performs no physical retirement");
    maximum.Sync();
    Require(maximum.nav.Metrics().unloaded == 2 &&
                maximum.nav.Mesh().Resident(32) == NavMeshTileKey{32, 1} &&
                !maximum.nav.Locate({31.5, 0, .5}),
            "two-unload budget keeps later old geometry masked");
    maximum.Until([&] {
      Require(maximum.nav.Mesh().ResidentCount() + maximum.nav.Metrics().pending <= 32,
              "physical residents plus current new requests fit quota");
      return maximum.nav.Metrics().ready == 32;
    });
    for (unsigned id = 1; id <= 32; ++id)
      Require(maximum.nav.Mesh().Resident(id) == NavMeshTileKey{id, 2},
              "complete bounded replacement wave");
    Require(maximum.nav.DesiredTile(256) == NavMeshTileKey{256, 2} && !maximum.nav.IsReady(256),
            "deferred catalog is updated without source I/O");
  }
  const auto last = (std::numeric_limits<std::uint64_t>::max)();
  Require(world.nav.UpdateRevisions(Bindings(1, last)) &&
              world.nav.DesiredTile(1) == NavMeshTileKey{1, last} && !world.nav.IsReady(1) &&
              !world.nav.UpdateRevisions(Bindings(1, last)) &&
              !world.nav.UpdateRevisions(Bindings(1, 1)),
          "maximum revision never wraps or downgrades");
  NavMeshCellStreamer unbound(world.source);
  Require(!unbound.UpdateRevisions(Bindings(1, 2)), "unbound replacement refuses");
  std::cout << "NAVMESH_REVISION_LIMITS atomic_batch=1 immutable_mapping=1 monotonic=1 unbound=1 "
               "failed_retry=1 new_failure_epoch=1 demand=1 bindings256=1 residents32=1 "
               "work8=1 frame_budget=1 deferred_mask=1 max_revision=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "limits")
      Limits();
    else
      Model();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
