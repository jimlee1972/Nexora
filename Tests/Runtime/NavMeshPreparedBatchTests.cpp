#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <new>
#include <random>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
thread_local long fail_after = -1;
}
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (fail_after == 0) {
    fail_after = -1;
    throw std::bad_alloc();
  }
  if (fail_after > 0)
    --fail_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
#include "../NothrowAllocation.inc"
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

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
template <class Predicate> void Wait(Predicate ready) {
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  while (!ready()) {
    Require(std::chrono::steady_clock::now() < deadline, "actual worker deadline");
    std::this_thread::sleep_for(1ms);
  }
}
NavMeshTile Rect(unsigned id, std::uint64_t revision = 1, double left = -1, double right = -1) {
  if (left < 0)
    left = double(id - 1);
  if (right < 0)
    right = double(id);
  return {{id, revision},
          {{left, 0, 0}, {right, 0, 0}, {right, 0, 1}, {left, 0, 1}},
          {{0, 1, 2}, {0, 2, 3}}};
}
std::vector<NavMeshTile> Tiles(unsigned count, std::uint64_t revision = 1) {
  std::vector<NavMeshTile> tiles;
  for (unsigned id = 1; id <= count; ++id)
    tiles.push_back(Rect(id, revision));
  return tiles;
}
std::vector<NavMeshCellBinding> Bindings(unsigned count, std::uint64_t revision = 1) {
  std::vector<NavMeshCellBinding> bindings;
  for (unsigned id = 1; id <= count; ++id)
    bindings.push_back({id, {id, revision}});
  return bindings;
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() /
             ("nexora-nav-prepared-" + std::to_string(random()));
      if (std::filesystem::create_directory(root))
        return;
    }
    throw std::runtime_error("prepared test directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(const NavMeshTile &tile) const {
    const auto bytes = EncodeNavMeshTile(tile);
    Require(!bytes.empty(), "valid actual NXNM geometry");
    std::ofstream out(
        root / (std::to_string(tile.key.id) + "_" + std::to_string(tile.key.revision) + ".nxnav"),
        std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
    out.close();
    Require(bool(out), "actual file write");
  }
};
struct Source final : INavMeshTileSource {
  std::shared_ptr<const INavMeshTileSource> files;
  mutable std::array<std::atomic<unsigned>, 257> reads{};
  mutable std::array<std::atomic<bool>, 257> cancelled{};
  std::atomic<bool> hold{};
  explicit Source(std::shared_ptr<const INavMeshTileSource> input) : files(std::move(input)) {}
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const core::CancellationToken &token) const override {
    ++reads[key.id];
    while (hold.load()) {
      if (token.IsCancellationRequested())
        cancelled[key.id] = true;
      std::this_thread::sleep_for(1ms);
    }
    // Uncooperative late file bytes must still be suppressed by the real streamer.
    return files->Read(key, {});
  }
};
struct Fixture final {
  Files files;
  StreamingManager manager{{1000000, 0}, 0};
  std::shared_ptr<Source> source{
      std::make_shared<Source>(CreateDirectoryNavMeshSource(files.root))};
  NavMeshCellStreamer nav{source};
  core::JobSystem jobs{2};
  std::uint64_t tick{1};
  explicit Fixture(unsigned count = 3, bool hold = false, bool write = true) {
    for (unsigned id = 1; id <= count; ++id) {
      const double x = id - 1;
      Require(
          manager.AddCell({id, 1000 + id, 2000 + id, {{x, -1, 0}, {x + 1, 1, 1}}, 100, 0, 10, 0}),
          "real Runtime cell registration");
      if (write)
        files.Write(Rect(id));
    }
    Require(nav.BindCells(Bindings(count)) &&
                manager.AddOrUpdateSource({90, {.5, 0, .5}, 1000, 1000, 1}) && manager.Update(),
            "fixed catalog and actual granted Runtime demand");
    source->hold = hold;
    jobs.Start();
  }
  ~Fixture() {
    source->hold = false;
    jobs.Stop();
  }
  void Sync() {
    Require(nav.Synchronize(manager, jobs, tick++), "accepted frame");
    const auto &m = nav.Metrics();
    Require(m.requested <= 2 && m.published <= 2 && m.unloaded <= 2 &&
                m.pending <= MaximumNavLoads &&
                nav.Mesh().ResidentCount() <= MaximumResidentNavTiles,
            "original bounded streaming contract");
  }
  void Drain() {
    source->hold = false;
    jobs.Stop();
    jobs.Start();
    Sync();
    Require(nav.Metrics().pending == 0, "ordinary terminal collection retires cancelled charges");
  }
};
bool SameMetrics(const NavMeshCellStreamingMetrics &a, const NavMeshCellStreamingMetrics &b) {
  return a.tick == b.tick && a.desired == b.desired && a.selected == b.selected &&
         a.deferred == b.deferred && a.ready == b.ready && a.failed == b.failed &&
         a.pending == b.pending && a.requested == b.requested && a.cancelled == b.cancelled &&
         a.unloaded == b.unloaded && a.published == b.published;
}
NavigationPath Path(const NavMeshCellStreamer &nav) {
  const auto a = nav.Locate({.2, 0, .3}), b = nav.Locate({2.8, 0, .3});
  Require(a && b, "demand-ready path endpoints");
  auto path = nav.Mesh().World().FindPath(*a, *b);
  Require(path.has_value(), "actual cross-tile portal path");
  return *path;
}
void Model() {
  Fixture f(3, true);
  f.Sync();
  Wait([&] { return f.source->reads[1] == 1 && f.source->reads[2] == 1; });
  const auto old_metrics = f.nav.Metrics();
  const auto generation = f.nav.Mesh().World().Generation();
  auto bad = Tiles(3);
  bad.back().triangles[0] = {0, 0, 0};
  Require(!f.nav.ApplyPreparedTiles(bad) && !f.source->cancelled[1] && !f.source->cancelled[2] &&
              !f.nav.Mesh().ResidentCount() && SameMetrics(old_metrics, f.nav.Metrics()),
          "geometry failure never cancels pending readers or partially publishes");
  Require(f.nav.ApplyPreparedTiles(Tiles(3)) && f.nav.Mesh().ResidentCount() == 3 &&
              f.nav.Mesh().World().Generation() == generation + 1 &&
              SameMetrics(old_metrics, f.nav.Metrics()) && f.nav.IsReady(1) && f.nav.IsReady(3) &&
              f.source->reads[3] == 0,
          "prepared and pending cells publish once without reads, tick or metric rewrite");
  Wait([&] { return f.source->cancelled[1] && f.source->cancelled[2]; });
  const auto path = Path(f.nav);
  Require(f.nav.Resolve(path, {.2, 0, .3}, {2.8, 0, .3}).has_value(),
          "batch portals resolve through real owner gates");
  NavMeshCharacterFollower follower(f.nav);
  Require(follower.Adopt(path, {.2, 0, .3}, {2.8, 0, .3}), "real follower adoption");
  runtime::PhysicsWorld physics;
  Require(physics.AddBody({1, {-10, -1, -10}, {50, 0, 50}}), "supporting collision floor");
  runtime::CharacterController controller{{.05, 1.8, 1, 50, .4, .25}};
  runtime::CharacterState actor;
  actor.position = {.2, 0, .3};
  const auto held = follower.Tick(actor, .1, physics, controller, f.tick++, {1, .01}, false);
  Require(held && held->status == NavMeshFollowStatus::WaitingForCollision &&
              actor.position.x == .2 && !held->movement,
          "prepared navigation never asserts collision readiness");
  f.Drain();
  Require(f.nav.Mesh().World().Generation() == generation + 1 && f.nav.IsReady(2),
          "late cancelled bytes do not republish or clear prepared readiness");
  NavigationQueryScheduler query(1);
  const auto a = f.nav.Locate({.2, 0, .3}), b = f.nav.Locate({2.8, 0, .3});
  const auto tick = f.tick++;
  Require(a && b && query.Submit(1, *a, *b, 0, tick, f.nav.Mesh().World().Generation()) &&
              query.Dispatch(f.jobs, f.nav.Mesh().World(), tick) == 1,
          "actual old-generation Core snapshot");
  f.jobs.Stop();
  f.jobs.Start();
  Require(f.nav.UpdateRevisions(Bindings(3, 2)), "explicit metadata version fence");
  auto replacement = Tiles(3, 2);
  replacement[0] = Rect(1, 2, 0, 1.25);
  replacement[1] = Rect(2, 2, 1.25, 2.25);
  replacement[2] = Rect(3, 2, 2.25, 3);
  const auto before = f.nav.Mesh().World().Generation();
  Require(f.nav.ApplyPreparedTiles(replacement) &&
              f.nav.Mesh().World().Generation() == before + 1 && f.nav.IsReady(1) &&
              f.nav.IsReady(2) && f.nav.IsReady(3) &&
              !f.nav.Resolve(path, {.2, 0, .3}, {2.8, 0, .3}),
          "seam relocation is one publication and old corridor stays stale");
  Require(query.Collect(f.nav.Mesh().World().Generation()) == 1, "old query collection");
  const auto results = query.DrainResults();
  Require(results.size() == 1 && results[0].status == NavigationResultStatus::Stale,
          "prepared publication invalidates immutable old worker snapshot");
  const auto stale = follower.Tick(actor, .1, physics, controller, f.tick++, {1, .01});
  Require(stale && stale->status == NavMeshFollowStatus::NeedsPath && !stale->movement &&
              actor.position.x == .2,
          "old follower holds after atomic replacement");
  Require(follower.Adopt(Path(f.nav), {.2, 0, .3}, {2.8, 0, .3}), "fresh batch corridor");
  const auto moving = follower.Tick(actor, .1, physics, controller, f.tick++, {1, .01});
  Require(moving && moving->movement && actor.position.x > .2,
          "real collision-authoritative movement resumes on fresh path");
  std::cout << "NAVMESH_PREPARED model=1 atomic_seams=1 pending_charge=1 late_suppressed=1 "
               "query_stale=1 follower=1 collision_separate=1 metrics_snapshot=1\n";
}
void Limits() {
  {
    Fixture separate(2, true);
    separate.Sync();
    Wait([&] { return separate.source->reads[1] == 1 && separate.source->reads[2] == 1; });
    Require(separate.nav.ApplyPreparedTiles(Tiles(1)), "one affected prepared tile");
    Wait([&] { return separate.source->cancelled[1].load(); });
    Require(!separate.source->cancelled[2] && !separate.nav.IsReady(2),
            "unaffected pending read is not cancelled");
    separate.Drain();
    Require(separate.nav.IsReady(1) && separate.nav.IsReady(2) &&
                separate.nav.Metrics().published == 1,
            "unaffected real file publication proceeds normally");
  }
  Fixture f(36, true);
  Require(!f.nav.ApplyPreparedTiles(Tiles(1)), "bound but never selected refuses");
  f.Sync();
  Wait([&] { return f.source->reads[1] == 1 && f.source->reads[2] == 1; });
  const auto metrics = f.nav.Metrics();
  auto duplicate = Tiles(2);
  duplicate[1] = duplicate[0];
  const std::array unknown{Rect(100)};
  const std::array unselected{Rect(33)};
  const std::array newer{Rect(1, 2)};
  Require(!f.nav.ApplyPreparedTiles({}) && !f.nav.ApplyPreparedTiles(Tiles(33)) &&
              !f.nav.ApplyPreparedTiles(duplicate) && !f.nav.ApplyPreparedTiles(unknown) &&
              !f.nav.ApplyPreparedTiles(unselected) && !f.nav.ApplyPreparedTiles(newer) &&
              SameMetrics(metrics, f.nav.Metrics()) && !f.nav.Mesh().ResidentCount() &&
              !f.source->cancelled[1] && !f.source->cancelled[2],
          "whole structural rejection preserves pending reads and frame");
  Require(f.nav.ApplyPreparedTiles(Tiles(32)), "full 32-tile prepared publication");
  const auto full_generation = f.nav.Mesh().World().Generation();
  Require(!f.nav.ApplyPreparedTiles(Tiles(1)) &&
              f.nav.Mesh().World().Generation() == full_generation && f.nav.IsReady(1),
          "equal resident key cannot replace geometry or bypass the raw revision fence");
  f.Drain();
  f.source->hold = true;
  for (unsigned id = 33; id <= 36; ++id)
    Require(f.manager.SetOccupied(id, true), "actual occupied priority change");
  Require(f.manager.Update(), "actual Runtime re-ranking");
  f.Sync();
  Wait([&] { return f.source->reads[33] == 1 && f.source->reads[34] == 1; });
  const std::array unreserved{Rect(35), Rect(36)};
  const std::array reserved{Rect(33), Rect(34)};
  const auto g = f.nav.Mesh().World().Generation();
  Require(f.nav.Mesh().ResidentCount() == 30 && !f.nav.ApplyPreparedTiles(unreserved) &&
              f.nav.Mesh().World().Generation() == g && !f.nav.IsReady(35) &&
              !f.source->cancelled[33] && !f.source->cancelled[34],
          "other pending tiles reserve slots even when physical final set would fit");
  // Cells 33-36 draw demand toward the high IDs. Cells 1-2 have retired;
  // 3-4 remain physically resident but must be hidden from navigation.
  Require(f.nav.ApplyPreparedTiles(reserved) && f.nav.Mesh().ResidentCount() == 32 &&
              f.nav.IsReady(33) && f.nav.IsReady(34) && f.nav.IsReady(31) &&
              f.nav.Mesh().Resident(3) && !f.nav.IsReady(3) && !f.nav.Locate({2.5, 0, .5}),
          "already reserved publications fit; retiring geometry remains masked");
  Wait([&] { return f.source->cancelled[33] && f.source->cancelled[34]; });
  f.source->hold = false;
  f.jobs.Stop();
  f.jobs.Start();
  f.Sync();
  Require(f.nav.ApplyPreparedTiles(unreserved) && f.nav.IsReady(35) && f.nav.IsReady(36),
          "retry after bounded physical retirement");
  std::cout << "NAVMESH_PREPARED_LIMITS structural=1 selected=1 exact_keys=1 capacity=1 "
               "pending_reservations=1 retiring_mask=1 retry=1\n";
}
void Faults() {
  Fixture f(3, false, false);
  Wait([&] {
    f.Sync();
    return f.nav.IsFailed(1) && f.nav.IsFailed(2) && f.nav.IsFailed(3) && !f.nav.Metrics().pending;
  });
  auto invalid = Tiles(3);
  invalid[2].triangles[0] = {0, 0, 0};
  const auto metrics = f.nav.Metrics();
  Require(!f.nav.ApplyPreparedTiles(invalid) && f.nav.IsFailed(1) && f.nav.IsFailed(3) &&
              SameMetrics(metrics, f.nav.Metrics()) && !f.nav.Mesh().ResidentCount(),
          "invalid geometry preserves current failure latches");
  Require(f.nav.ApplyPreparedTiles(Tiles(3)) && !f.nav.IsFailed(1) && !f.nav.IsFailed(3) &&
              f.nav.IsReady(1) && SameMetrics(metrics, f.nav.Metrics()),
          "successful explicit recovery clears latches but keeps old metrics");
  const auto path = Path(f.nav);
  Require(f.nav.UpdateRevisions(Bindings(3, 2)), "explicit revision demand");
  auto replacement = Tiles(3, 2);
  replacement[0] = Rect(1, 2, 0, 1.25);
  replacement[1] = Rect(2, 2, 1.25, 2.25);
  replacement[2] = Rect(3, 2, 2.25, 3);
  const auto generation = f.nav.Mesh().World().Generation();
  long failed = 0;
  bool committed = false;
  for (long allowance = 0; allowance < 100000; ++allowance) {
    fail_after = allowance;
    try {
      committed = f.nav.ApplyPreparedTiles(replacement);
    } catch (const std::bad_alloc &) {
      ++failed;
    }
    fail_after = -1;
    if (committed)
      break;
    Require(f.nav.Mesh().World().Generation() == generation &&
                f.nav.Mesh().Resident(1) == NavMeshTileKey{1, 1} &&
                f.nav.Mesh().Resident(2) == NavMeshTileKey{2, 1} &&
                f.nav.Mesh().Resident(3) == NavMeshTileKey{3, 1} &&
                f.nav.Mesh().Resolve(path, {.2, 0, .3}, {2.8, 0, .3}).has_value() &&
                !f.nav.IsReady(1) && !f.nav.IsReady(3) && !f.nav.IsFailed(1) &&
                f.nav.DesiredTile(2) == NavMeshTileKey{2, 2} &&
                SameMetrics(metrics, f.nav.Metrics()) && replacement[0].vertices[1].x == 1.25,
            "every injected failure retains old physical topology, gates, keys, inputs and frame");
  }
  Require(committed && failed > 10 && f.nav.Mesh().World().Generation() == generation + 1 &&
              f.nav.IsReady(1) && f.nav.IsReady(3),
          "same immutable prepared input eventually commits after exhaustive allocation sweep");
  std::cout << "NAVMESH_PREPARED_FAULTS geometry=1 failure_latches=1 allocation_sweep=" << failed
            << " rollback=1 same_input_retry=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "faults")
      Faults();
    else
      throw std::runtime_error("unknown mode");
    return 0;
  } catch (const std::exception &error) {
    fail_after = -1;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
