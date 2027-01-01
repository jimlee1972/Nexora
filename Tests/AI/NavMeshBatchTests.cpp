#include "Nexora/AI/NavMeshStreaming.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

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

using namespace nexora::ai;
using nexora::core::JobSystem;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
bool Near(Vec3 a, Vec3 b) {
  return std::abs(a.x - b.x) < 1e-8 && std::abs(a.y - b.y) < 1e-8 && std::abs(a.z - b.z) < 1e-8;
}
NavMeshTile Rect(NavMeshTileId id, std::uint64_t revision, double left, double right,
                 double bottom = 0, double top = 1, double y = 0) {
  return {{id, revision},
          {{left, y, bottom}, {right, y, bottom}, {right, y, top}, {left, y, top}},
          {{{0, 1, 2}}, {{0, 2, 3}}}};
}
struct Geometry {
  double x{}, z{}, scale{1}, y{};
  explicit Geometry(std::uint64_t seed)
      : x(double(seed % 17) - 8), z(double((seed >> 8) % 13) - 6), scale(double(1U << (seed % 4))),
        y(double(seed % 5) * .125) {}
  NavMeshTile Tile(NavMeshTileId id, std::uint64_t revision, double left, double right) const {
    return Rect(id, revision, x + scale * left, x + scale * right, z, z + scale, y);
  }
  Vec3 Start() const { return {x + scale * .25, y + .125, z + scale * .75}; }
  Vec3 Goal() const { return {x + scale * 2.75, y + .125, z + scale * .25}; }
};
std::optional<NavigationPath> Path(const StreamedNavMesh &mesh, Vec3 start, Vec3 goal) {
  const auto a = mesh.Locate(start), b = mesh.Locate(goal);
  return a && b ? mesh.World().FindPath(*a, *b) : std::nullopt;
}
void Bits(std::ostream &out, Vec3 p) {
  out << "[\"" << std::bit_cast<std::uint64_t>(p.x) << "\",\"" << std::bit_cast<std::uint64_t>(p.y)
      << "\",\"" << std::bit_cast<std::uint64_t>(p.z) << "\"]";
}
std::string Snapshot(const StreamedNavMesh &mesh, unsigned maximum_id = 8, bool generation = true) {
  std::ostringstream out;
  out << "{\"generation\":" << (generation ? mesh.World().Generation() : 0) << ",\"tiles\":[";
  bool comma = false;
  for (NavMeshTileId id = 1; id <= maximum_id; ++id)
    if (auto key = mesh.Resident(id)) {
      if (comma)
        out << ',';
      comma = true;
      out << '[' << id << ',' << key->revision << ']';
    }
  out << "],\"nodes\":[";
  comma = false;
  for (NavMeshTileId id = 1; id <= maximum_id; ++id)
    for (std::uint32_t slot = 1; slot <= MaximumNavTileTriangles + 2 * MaximumOffMeshLinks; ++slot)
      if (const auto *node = mesh.World().FindNode((id << 10U) | slot)) {
        if (comma)
          out << ',';
        comma = true;
        out << '[' << node->id << ',' << node->region << ',';
        Bits(out, node->position);
        out << ",[";
        for (std::size_t n = 0; n < node->neighbours.size(); ++n) {
          if (n)
            out << ',';
          out << node->neighbours[n];
        }
        out << "]]";
      }
  out << "]}";
  return out.str();
}
void Flat(const StreamedNavMesh &mesh, const Geometry &g) {
  const auto path = Path(mesh, g.Start(), g.Goal());
  Require(path.has_value(), "cross-tile graph remains connected");
  const auto funnel = mesh.ResolveFunnel(*path, g.Start(), g.Goal());
  Require(funnel && funnel->waypoints.size() == 2 &&
              funnel->generation == mesh.World().Generation() &&
              Near(funnel->waypoints.front(), {g.Start().x, g.y, g.Start().z}) &&
              Near(funnel->waypoints.back(), {g.Goal().x, g.y, g.Goal().z}),
          "actual exact-seam funnel matches flat analytic segment");
  const auto mid = mesh.Resolve(*path, g.Start(), g.Goal());
  Require(mid.has_value(), "retained surface corridor resolves");
  for (const auto &resolved : {*funnel, *mid})
    for (std::size_t i = 1; i < resolved.waypoints.size(); ++i)
      for (unsigned k = 0; k <= 16; ++k) {
        const auto t = double(k) / 16;
        const auto a = resolved.waypoints[i - 1], b = resolved.waypoints[i];
        const Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        Require(p.x >= g.x - 1e-8 && p.x <= g.x + 3 * g.scale + 1e-8 && p.z >= g.z - 1e-8 &&
                    p.z <= g.z + g.scale + 1e-8 && std::abs(p.y - g.y) < 1e-8 && mesh.Locate(p),
                "every segment stays on analytic resident surface");
      }
}
void Catalogs() {
  StreamedNavMesh mesh;
  std::array initial{Rect(1, 1, 0, 1), Rect(2, 1, 3, 4)};
  Require(mesh.ApplyTiles(initial), "disconnected batch admitted");
  const std::array links{NavMeshOffMeshLink{1, 1, 2, {.8, 0, .5}, {3.2, 0, .5}, 7, true, 0}};
  Require(mesh.SetOffMeshLinks(links), "explicit off-mesh catalog");
  const Vec3 start{.2, 0, .3}, goal{3.8, 0, .7};
  auto query = [&] {
    auto p = Path(mesh, start, goal);
    Require(p.has_value(), "authored link connectivity");
    auto r = mesh.ResolveRoute(*p, start, goal);
    Require(r && r->legs.size() == 2 && r->legs[0].next && r->legs[0].next->id == 1 &&
                r->legs[0].next->action == 7,
            "actual traversal identity retained through transaction");
  };
  query();
  auto updates = initial;
  for (auto &t : updates)
    t.key.revision = 2;
  const auto old = mesh.World().Generation();
  Require(mesh.ApplyTiles(updates) && mesh.World().Generation() == old + 1,
          "link graph rebuilt once");
  query();
  const auto before = Snapshot(mesh);
  auto invalid = updates;
  invalid[0].key.revision = 3;
  for (auto &v : invalid[0].vertices)
    v.x += 20;
  Require(!mesh.ApplyTiles(std::span(invalid).first(1)) && Snapshot(mesh) == before,
          "invalid final loaded link endpoint preserves complete graph/catalog");
  query();
  const std::array<NavMeshTileId, 1> remove{1};
  Require(mesh.ApplyTiles({}, remove), "endpoint removed atomically");
  Require(!Path(mesh, start, goal), "retained link dormant with missing endpoint");
  Require(mesh.ApplyTiles(std::span(initial).first(1)),
          "explicit unload permits host-chosen earlier revision");
  query();
  const std::array boxes{NavMeshBlocker{1, {3.1, -1, -.1}, {4.1, 1, 1.1}}};
  Require(mesh.SetBlockers(boxes), "persistent availability overlay");
  Require(!mesh.Locate(goal), "blocked surface unavailable");
  auto right = Rect(2, 3, 3, 4);
  Require(mesh.ApplyTiles(std::span(&right, 1)) && !mesh.Locate(goal),
          "batch retains blocker catalog");
  const auto generation = mesh.World().Generation();
  Require(mesh.SetBlockers(boxes) && mesh.World().Generation() == generation,
          "same overlay remains semantic no-op");
  Require(mesh.SetBlockers({}), "overlay clearing");
  query();
}
void Model() {
  for (std::uint64_t n = 0; n < 256; ++n) {
    Geometry g(n == 255 ? UINT64_MAX : n * 7919);
    StreamedNavMesh atomic, legacy, permuted;
    std::array initial{g.Tile(1, 1, 0, 1), g.Tile(2, 1, 1, 3)};
    Require(atomic.ApplyTiles(initial) && legacy.Publish(initial[0]) && legacy.Publish(initial[1]),
            "batch versus accepted single publication controls");
    std::ranges::reverse(initial);
    Require(permuted.ApplyTiles(initial), "input permutation admitted");
    Require(Snapshot(atomic, 8, false) == Snapshot(legacy, 8, false) &&
                Snapshot(atomic) == Snapshot(permuted),
            "complete canonical nodes/revisions independent of batch order");
    Flat(atomic, g);
    const auto old_path = Path(atomic, g.Start(), g.Goal());
    const auto saved = *old_path;
    const auto generation = atomic.World().Generation();
    std::array moved{g.Tile(1, 2, 0, 2), g.Tile(2, 2, 2, 3)};
    Require(legacy.Publish(moved[0]) && !Path(legacy, g.Start(), g.Goal()),
            "single-tile seam relocation exposes intermediate disconnection");
    Require(atomic.ApplyTiles(moved) && atomic.World().Generation() == generation + 1,
            "atomic seam relocation has one publication");
    Require(!atomic.Resolve(saved, g.Start(), g.Goal()) &&
                !atomic.ResolveFunnel(saved, g.Start(), g.Goal()) && saved.nodes == old_path->nodes,
            "old owning path stays intact but generation becomes stale");
    Require(legacy.Publish(moved[1]) && Snapshot(atomic, 8, false) == Snapshot(legacy, 8, false),
            "final graph equals complete sequential control");
    Flat(atomic, g);
    const std::array<NavMeshTileId, 1> remove{2};
    const std::array replacement{g.Tile(3, 1, 2, 3)};
    const auto before = atomic.World().Generation();
    Require(atomic.ApplyTiles(replacement, remove) && atomic.World().Generation() == before + 1 &&
                !atomic.Resident(2) && atomic.Resident(3),
            "atomic update and unload compose one final resident set");
    Flat(atomic, g);
  }
  Catalogs();
  std::cout << "NAVMESH_BATCH_MODEL cohorts256=1 exact_seam_relocation=1 one_generation=1 "
               "no_intermediate_disconnect=1 "
               "single_api_controls=1 canonical_permutations=1 complete_graph=1 "
               "analytic_surface_funnel=1 "
               "stale_owning_paths=1 mixed_updates_unloads=1 offmesh_catalog=1 dormant_links=1 "
               "blocker_catalog=1\n";
}
void Reject(StreamedNavMesh &mesh, std::span<const NavMeshTile> updates,
            std::span<const NavMeshTileId> removals = {}) {
  const auto before = Snapshot(mesh, 64);
  fail_after = 0;
  const bool accepted = mesh.ApplyTiles(updates, removals);
  fail_after = -1;
  Require(!accepted && Snapshot(mesh, 64) == before,
          "structural refusal allocates nothing and preserves every resident/node/generation");
}
void AllocationFaults() {
  unsigned faults = 0;
  bool success = false;
  for (long allowance = 0; allowance < 2048; ++allowance) {
    StreamedNavMesh mesh;
    for (NavMeshTileId id = 1; id <= 3; ++id)
      Require(mesh.Publish(Rect(id, 1, double(id - 1), double(id))),
              "fault baseline from old APIs");
    const std::array links{NavMeshOffMeshLink{1, 1, 2, {.25, 0, .75}, {1.75, 0, .25}, 7, true, 0}};
    const std::array boxes{NavMeshBlocker{1, {100, -1, 0}, {101, 1, 1}}};
    Require(mesh.SetOffMeshLinks(links) && mesh.SetBlockers(boxes), "fault baseline catalogs");
    const auto before = Snapshot(mesh);
    const auto path = Path(mesh, {.25, 0, .75}, {2.75, 0, .25});
    Require(path.has_value(), "old route held through allocation sweep");
    std::array updates{Rect(1, 2, 0, .75), Rect(2, 2, .75, 2), Rect(4, 1, 2, 3)};
    const auto copied = updates;
    const std::array<NavMeshTileId, 1> removals{3};
    const auto generation = mesh.World().Generation();
    bool threw = false, accepted = false;
    fail_after = allowance;
    try {
      accepted = mesh.ApplyTiles(updates, removals);
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    for (std::size_t i = 0; i < updates.size(); ++i)
      Require(updates[i].key == copied[i].key && updates[i].vertices == copied[i].vertices &&
                  updates[i].triangles == copied[i].triangles,
              "borrowed input preserved even on exception");
    if (threw) {
      ++faults;
      Require(Snapshot(mesh) == before &&
                  mesh.ResolveRoute(*path, {.25, 0, .75}, {2.75, 0, .25}).has_value(),
              "all failed transaction allocations preserve topology/revisions/active portals/links "
              "and old path");
      Require(mesh.SetBlockers(boxes) && mesh.SetOffMeshLinks(links) &&
                  mesh.World().Generation() == generation,
              "failed batch preserves both catalogs without republishing");
      Require(mesh.ApplyTiles(updates, removals),
              "same borrowed input can retry after complete rollback");
    } else {
      Require(accepted, "allocation sweep reaches success");
      success = true;
    }
    Require(mesh.World().Generation() == generation + 1 && !mesh.Resident(3) && mesh.Resident(4) &&
                !mesh.Resolve(*path, {.25, 0, .75}, {2.75, 0, .25}),
            "one eventual committed generation and stale old path");
    if (success)
      break;
  }
  Require(success && faults >= 32, "all successive actual validation/copy/rebuild/topology "
                                   "allocation faults counted until success");
}
void Limits() {
  StreamedNavMesh mesh;
  std::array initial{Rect(1, 1, 0, 1), Rect(2, 1, 1, 3)};
  Require(mesh.ApplyTiles(initial), "limits initial batch");
  Reject(mesh, {});
  auto update = Rect(1, 1, 0, 1);
  Reject(mesh, std::span(&update, 1));
  update.key.revision = 0;
  Reject(mesh, std::span(&update, 1));
  update.key = {0, 2};
  Reject(mesh, std::span(&update, 1));
  update.key = {1U << 22U, 2};
  Reject(mesh, std::span(&update, 1));
  std::array duplicate{Rect(1, 2, 0, 1), Rect(1, 3, 0, 1)};
  Reject(mesh, duplicate);
  const std::array<NavMeshTileId, 2> double_remove{1, 1};
  Reject(mesh, {}, double_remove);
  const std::array<NavMeshTileId, 1> missing{3}, overlap{1};
  Reject(mesh, {}, missing);
  update = Rect(1, 2, 0, 1);
  Reject(mesh, std::span(&update, 1), overlap);
  std::array<NavMeshTile, 33> too_many{};
  std::array<NavMeshTileId, 33> too_many_removals{};
  Reject(mesh, too_many);
  Reject(mesh, {}, too_many_removals);
  for (unsigned kind = 0; kind < 7; ++kind) {
    std::array bad{Rect(1, 2, 0, 1), Rect(2, 2, 1, 3)};
    if (kind == 0)
      bad[1].vertices[0].x = std::numeric_limits<double>::quiet_NaN();
    if (kind == 1)
      bad[1].triangles[0] = {0, 2, 1};
    if (kind == 2)
      bad[1].triangles[0] = {0, 0, 1};
    if (kind == 3)
      bad[1].triangles[0] = {0, 1, 99};
    if (kind == 4)
      bad[1].triangles.push_back(bad[1].triangles[0]);
    if (kind == 5)
      bad[1].vertices[2].y = 10;
    if (kind == 6)
      bad[1].vertices.resize(MaximumNavTileVertices + 1);
    const auto before = Snapshot(mesh);
    Require(!mesh.ApplyTiles(bad) && Snapshot(mesh) == before,
            "one invalid member rejects whole valid-prefix batch");
  }
  auto coincident = Rect(3, 1, 0, 1);
  const auto before = Snapshot(mesh);
  Require(!mesh.ApplyTiles(std::span(&coincident, 1)) && Snapshot(mesh) == before,
          "nonmanifold final graph is not partially committed");
  StreamedNavMesh capacity;
  std::vector<NavMeshTile> all;
  std::vector<NavMeshTileId> removals;
  for (NavMeshTileId id = 1; id <= MaximumResidentNavTiles; ++id) {
    all.push_back(Rect(id, 1, double(id - 1), double(id)));
    removals.push_back(id);
  }
  Require(capacity.ApplyTiles(all) && capacity.ResidentCount() == 32, "actual32 resident batch");
  auto overflow = Rect(33, 1, 32, 33);
  Reject(capacity, std::span(&overflow, 1));
  std::vector<NavMeshTile> swap;
  for (NavMeshTileId id = 33; id <= 64; ++id)
    swap.push_back(Rect(id, 1, double(id - 33), double(id - 32)));
  const auto generation = capacity.World().Generation();
  Require(capacity.ApplyTiles(swap, removals) && capacity.ResidentCount() == 32 &&
              capacity.World().Generation() == generation + 1 && !capacity.Resident(1) &&
              capacity.Resident(64),
          "full-capacity replacement removes before adding without transient quota failure");
  std::vector<NavMeshTileId> clear;
  for (NavMeshTileId id = 33; id <= 64; ++id)
    clear.push_back(id);
  Require(capacity.ApplyTiles({}, clear) && !capacity.ResidentCount(),
          "all resident removals form one empty topology");
  NavMeshTile maximum{{(1U << 22U) - 1, UINT64_MAX}, {}, {}};
  for (unsigned z = 0; z <= 16; ++z)
    for (unsigned x = 0; x <= 16; ++x)
      maximum.vertices.push_back({double(x), 0, double(z)});
  for (unsigned z = 0; z < 16; ++z)
    for (unsigned x = 0; x < 16; ++x) {
      const auto a = std::uint16_t(z * 17 + x);
      maximum.triangles.push_back({a, std::uint16_t(a + 1), std::uint16_t(a + 18)});
      maximum.triangles.push_back({a, std::uint16_t(a + 18), std::uint16_t(a + 17)});
    }
  maximum.vertices.resize(1024);
  StreamedNavMesh bound;
  Require(bound.ApplyTiles(std::span(&maximum, 1)) &&
              bound.Resident(maximum.key.id) == maximum.key &&
              bound.World().FindNode((maximum.key.id << 10U) | 512),
          "actual1024vertex512face/maxID/MAXrevision tile admitted");
  const auto max_generation = bound.World().Generation();
  Require(!bound.ApplyTiles(std::span(&maximum, 1)) && bound.World().Generation() == max_generation,
          "MAX resident revision never wraps");
  AllocationFaults();
  std::cout
      << "NAVMESH_BATCH_LIMITS bounds32_32=1 structural_noalloc=1 duplicates_disjoint=1 "
         "revisions=1 "
         "invalid_member_atomic=1 nonmanifold_atomic=1 full_capacity_swap=1 empty_final_graph=1 "
         "vertices1024_faces512=1 max_id_revision=1 counted_allocation_sweep=1 "
         "full_old_graph_catalogs=1 "
         "old_route_preserved=1 borrowed_inputs_preserved=1 same_input_retry=1 one_generation=1\n";
}
struct Gate {
  std::promise<void> entered, release;
  std::shared_future<void> ready{entered.get_future().share()},
      released{release.get_future().share()};
  std::atomic<bool> opened{};
  void Open() {
    if (!opened.exchange(true))
      release.set_value();
  }
  void Block() {
    entered.set_value();
    Require(released.wait_for(8s) == std::future_status::ready, "native gate timeout");
  }
  ~Gate() { Open(); }
};
struct Guard {
  std::shared_ptr<Gate> gate;
  ~Guard() { gate->Open(); }
};
void Started(const std::shared_ptr<Gate> &g) {
  Require(g->ready.wait_for(3s) == std::future_status::ready, "actual worker entered gate");
}
nexora::core::JobHandle Block(JobSystem &jobs, const std::shared_ptr<Gate> &gate) {
  nexora::core::JobDescriptor d;
  d.debug_name = "NavMeshBatch.Gate";
  d.function = [gate](const auto &) { gate->Block(); };
  return jobs.Submit(std::move(d));
}
void Drain(JobSystem &jobs) {
  jobs.Stop();
  jobs.Start();
} // Fixture barrier only.
struct Files {
  std::filesystem::path root;
  Files() {
    std::random_device r;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() / ("nexora-batch-" + std::to_string(r()));
      std::error_code e;
      if (std::filesystem::create_directory(root, e))
        return;
    }
    throw std::runtime_error("temporary source directory");
  }
  ~Files() {
    std::error_code e;
    std::filesystem::remove_all(root, e);
  }
  void Write(const NavMeshTile &tile) {
    const auto bytes = EncodeNavMeshTile(tile);
    Require(!bytes.empty(), "actual cooked input");
    std::ofstream f(
        root / (std::to_string(tile.key.id) + "_" + std::to_string(tile.key.revision) + ".nxnav"),
        std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
    Require(bool(f), "actual NXNM file written");
  }
};
struct Probe {
  std::atomic<unsigned> reads{}, main_reads{}, alive{};
  std::atomic<bool> cancelled{};
  const std::thread::id caller{std::this_thread::get_id()};
};
struct Source final : INavMeshTileSource {
  std::shared_ptr<const INavMeshTileSource> files;
  std::shared_ptr<Probe> probe;
  std::shared_ptr<Gate> gate;
  Source(std::shared_ptr<const INavMeshTileSource> f, std::shared_ptr<Probe> p,
         std::shared_ptr<Gate> g = {})
      : files(std::move(f)), probe(std::move(p)), gate(std::move(g)) {
    ++probe->alive;
  }
  ~Source() override { --probe->alive; }
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const nexora::core::CancellationToken &token) const override {
    ++probe->reads;
    if (std::this_thread::get_id() == probe->caller)
      ++probe->main_reads;
    if (gate && key.id == 1 && key.revision == 5) {
      gate->Block();
      probe->cancelled = token.IsCancellationRequested();
    }
    return files->Read(key, token);
  }
};
std::vector<NavMeshLoadResult> Collect(NavMeshStreamer &stream) {
  while (stream.Collect()) {
  }
  return stream.DrainResults();
}
NavMeshLoadStatus Status(const std::vector<NavMeshLoadResult> &r, NavMeshLoadId id) {
  const auto at = std::ranges::find_if(r, [id](const auto &v) { return v.id == id; });
  Require(at != r.end(), "owning historical load status");
  return at->status;
}
void Jobs() {
  Files files;
  for (NavMeshTileId id = 1; id <= 4; ++id)
    files.Write(Rect(id, 1, double(id - 1), double(id)));
  files.Write(Rect(1, 5, 0, 1));
  const auto directory = CreateDirectoryNavMeshSource(files.root);
  Require(bool(directory), "real directory source");
  const std::array initial{Rect(1, 1, 0, 1), Rect(2, 1, 1, 2)};
  const std::array updates{Rect(1, 3, 0, 1)};
  const std::array<NavMeshTileId, 1> remove{2};
  JobSystem jobs{2};
  jobs.Start();
  // Failed validation and a real geometry-validation allocation fault preserve old work flags.
  for (bool allocation : {false, true}) {
    auto p = std::make_shared<Probe>();
    NavMeshStreamer stream(std::make_shared<Source>(directory, p));
    Require(stream.ApplyTiles(initial), "raw batch initial stream");
    const auto a = stream.Request({1, 5}), b = stream.Request({3, 1});
    const auto before = Snapshot(stream.Mesh());
    bool threw = false, accepted = false;
    if (allocation) {
      fail_after = 0;
      try {
        accepted = stream.ApplyTiles(updates, remove);
      } catch (const std::bad_alloc &) {
        threw = true;
      }
      fail_after = -1;
    } else
      accepted = stream.ApplyTiles(std::span(initial).first(1));
    Require(!accepted && threw == allocation && Snapshot(stream.Mesh()) == before &&
                p->reads == 0 && stream.PendingCount() == 2,
            "failed batch neither reads nor cancels tracked work");
    Require(stream.Dispatch(jobs, 7) == 2, "both original jobs remain dispatchable after failure");
    Drain(jobs);
    const auto result = Collect(stream);
    Require(Status(result, a) == NavMeshLoadStatus::Loaded &&
                Status(result, b) == NavMeshLoadStatus::Loaded && p->main_reads == 0,
            "original newer file publishes after rejected transaction");
  }
  // Completed-uncollected work, including a newer revision, cannot resurrect affected IDs.
  {
    auto p = std::make_shared<Probe>();
    NavMeshStreamer stream(std::make_shared<Source>(directory, p));
    Require(stream.ApplyTiles(initial), "completed setup");
    const auto a = stream.Request({1, 5}), b = stream.Request({3, 1});
    Require(stream.Dispatch(jobs, 11) == 2, "actual two file jobs");
    Drain(jobs);
    const auto reads = p->reads.load();
    Require(stream.ApplyTiles(updates, remove) && stream.PendingCount() == 2 && p->reads == reads,
            "commit cancels affected completed work without reads or eager charge release");
    const auto c = stream.Request({4, 1});
    Require(c == b + 1 && stream.Dispatch(jobs, 11) == 0,
            "batch preserves next ID and already consumed dispatch budget");
    const auto result = Collect(stream);
    Require(Status(result, a) == NavMeshLoadStatus::Cancelled &&
                Status(result, b) == NavMeshLoadStatus::Loaded &&
                stream.Mesh().Resident(1) == NavMeshTileKey{1, 3} && !stream.Mesh().Resident(2),
            "affected-only terminal cancellation beats newer decoded result");
    Require(stream.Dispatch(jobs, 12) == 1, "later tick dispatches unaffected next ID");
    Drain(jobs);
    const auto later = Collect(stream);
    Require(Status(later, c) == NavMeshLoadStatus::Loaded && result.size() == 2,
            "load result history remains owning");
  }
  for (bool running : {false, true}) {
    JobSystem single{1};
    single.Start();
    auto gate = std::make_shared<Gate>();
    Guard guard{gate};
    auto p = std::make_shared<Probe>();
    auto source = std::make_shared<Source>(directory, p, running ? gate : nullptr);
    NavMeshStreamer stream(source);
    Require(stream.ApplyTiles(initial), "gated batch initial set");
    std::optional<nexora::core::JobHandle> blocker;
    if (!running) {
      blocker = Block(single, gate);
      Started(gate);
    }
    const auto a = stream.Request({1, 5}), b = stream.Request({3, 1});
    Require(stream.Dispatch(single, 3) == 2, "actual queued or running file work");
    if (running)
      Started(gate);
    const auto before_reads = p->reads.load();
    const auto generation = stream.Mesh().World().Generation();
    Require(stream.ApplyTiles(updates, remove) &&
                stream.Mesh().World().Generation() == generation + 1 &&
                stream.PendingCount() == 2 && p->reads == before_reads,
            "atomic publication precedes affected token cancellation while charges remain");
    gate->Open();
    Drain(single);
    const auto result = Collect(stream);
    Require(Status(result, a) == NavMeshLoadStatus::Cancelled &&
                Status(result, b) == NavMeshLoadStatus::Loaded &&
                stream.Mesh().Resident(1) == NavMeshTileKey{1, 3},
            "no queued/running old result resurrection");
    Require(!running || p->cancelled, "actual running reader observes cancellation");
    (void)blocker;
  }
  // A real scheduled query owns its original topology; only current-generation admission changes.
  {
    JobSystem single{1};
    single.Start();
    auto gate = std::make_shared<Gate>();
    Guard guard{gate};
    auto blocker = Block(single, gate);
    Started(gate);
    StreamedNavMesh mesh;
    Geometry g(0);
    std::array old{g.Tile(1, 1, 0, 1), g.Tile(2, 1, 1, 3)};
    Require(mesh.ApplyTiles(old), "old scheduler graph");
    const auto a = *mesh.Locate(g.Start()), b = *mesh.Locate(g.Goal());
    NavigationQueryScheduler scheduler{1};
    const auto request = scheduler.Submit(1, a, b, 0, 0, mesh.World().Generation());
    Require(request && scheduler.Dispatch(single, mesh.World(), 0) == 1,
            "actual immutable snapshot query queued");
    std::array next{g.Tile(1, 2, 0, 2), g.Tile(2, 2, 2, 3)};
    Require(mesh.ApplyTiles(next), "current graph advances once while old snapshot queued");
    gate->Open();
    Drain(single);
    Require(scheduler.Collect(mesh.World().Generation()) == 1, "nonblocking stale collection");
    auto stale = scheduler.DrainResults();
    Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale &&
                !stale[0].path && scheduler.Stats().stale == 1,
            "old owning query cannot adopt after batch");
    Require(scheduler.Submit(1, *mesh.Locate(g.Start()), *mesh.Locate(g.Goal()), 0, 1,
                             mesh.World().Generation()) &&
                scheduler.Dispatch(single, mesh.World(), 1) == 1,
            "new current snapshot query");
    Drain(single);
    Require(scheduler.Collect(mesh.World().Generation()) == 1, "current result collection");
    const auto result = scheduler.DrainResults();
    Require(result.size() == 1 && result[0].status == NavigationResultStatus::Completed &&
                result[0].path && mesh.ResolveFunnel(*result[0].path, g.Start(), g.Goal()),
            "new scheduled path resolves actual updated portals");
    (void)blocker;
  }
  {
    auto gate = std::make_shared<Gate>();
    Guard guard{gate};
    auto p = std::make_shared<Probe>();
    {
      NavMeshStreamer stream(std::make_shared<Source>(directory, p, gate));
      Require(stream.Request({1, 5}) && stream.Dispatch(jobs, 0) == 1,
              "owner-first real source job");
      Started(gate);
      Require(stream.ApplyTiles(initial), "newly authored batch cancels affected in-flight source");
    }
    Require(p->alive == 1, "owner destruction does not wait or destroy captured immutable source");
    gate->Open();
    Drain(jobs);
    Require(p->alive == 0 && p->cancelled,
            "source retires after actual worker completion without owner borrow");
  }
  static_assert(noexcept(std::declval<nexora::core::CancellationSource &>().Cancel()));
  std::cout
      << "NAVMESH_BATCH_JOBS actual_directory_files=1 source_worker_only=1 "
         "failed_batch_work_preserved=1 "
         "publication_allocation_failure=1 affected_only=1 queued_running_completed_cancel=1 "
         "newer_revision_cancel=1 "
         "charged_until_collect=1 no_source_read_submit_wait=1 dispatch_clock_ids=1 "
         "owning_result_history=1 "
         "actual_scheduler_snapshot=1 stale_generation=1 current_funnel=1 owner_first_lifetime=1\n";
}
void Emit(const StreamedNavMesh &mesh, const Geometry &g, unsigned n, unsigned op, bool ok) {
  const auto state = Snapshot(mesh);
  std::cout << "{\"n\":" << n << ",\"op\":" << op << ",\"ok\":" << (ok ? "true" : "false") << ','
            << state.substr(1, state.size() - 2) << ",\"path\":";
  const auto p = Path(mesh, g.Start(), g.Goal());
  if (!p)
    std::cout << "null,\"funnel\":null}\n";
  else {
    std::cout << '[';
    for (std::size_t i = 0; i < p->nodes.size(); ++i) {
      if (i)
        std::cout << ',';
      std::cout << p->nodes[i];
    }
    std::cout << "],\"funnel\":";
    auto f = mesh.ResolveFunnel(*p, g.Start(), g.Goal());
    Require(f.has_value(), "actual process funnel");
    std::cout << '[' << std::setprecision(17);
    for (std::size_t i = 0; i < f->waypoints.size(); ++i) {
      if (i)
        std::cout << ',';
      const auto v = f->waypoints[i];
      std::cout << '[' << v.x << ',' << v.y << ',' << v.z << ']';
    }
    std::cout << "]}\n";
  }
}
void Wire() {
  std::uint64_t seed{};
  unsigned n = 0;
  while (std::cin >> seed) {
    Geometry g(seed);
    StreamedNavMesh mesh;
    unsigned op = 0;
    auto apply = [&](std::span<const NavMeshTile> updates,
                     std::span<const NavMeshTileId> removes = {}) {
      const bool ok = mesh.ApplyTiles(updates, removes);
      Emit(mesh, g, n, op++, ok);
    };
    std::array first{g.Tile(1, 1, 0, 1), g.Tile(2, 1, 1, 3)};
    if (seed & 1)
      std::ranges::reverse(first);
    apply(first);
    std::array move{g.Tile(1, 2, 0, 2), g.Tile(2, 2, 2, 3)};
    apply(move);
    apply(std::span(move).first(1));
    const std::array<NavMeshTileId, 1> remove2{2};
    apply({}, remove2);
    const std::array add3{g.Tile(3, 1, 2, 3)};
    apply(add3);
    const std::array duplicate{g.Tile(1, 3, 0, 2), g.Tile(1, 4, 0, 2)};
    apply(duplicate);
    const std::array swap{g.Tile(4, 1, 0, 2), g.Tile(5, 1, 2, 3)};
    const std::array<NavMeshTileId, 2> old{1, 3};
    apply(swap, old);
    const std::array maximum{g.Tile(4, UINT64_MAX - 1, 0, 2), g.Tile(5, UINT64_MAX - 1, 2, 3)};
    apply(maximum);
    const std::array final_revision{g.Tile(4, UINT64_MAX, 0, 2)};
    apply(final_revision);
    apply(std::span(swap).first(1));
    const std::array replace{g.Tile(6, 1, 0, 2), g.Tile(7, 1, 2, 3)};
    const std::array<NavMeshTileId, 2> remove45{4, 5};
    apply(replace, remove45);
    apply({});
    const std::array<NavMeshTileId, 1> missing{8};
    apply({}, missing);
    std::array invalid{g.Tile(6, 2, 0, 2)};
    invalid[0].triangles[0] = {0, 2, 1};
    apply(invalid);
    const std::array latest{g.Tile(6, 3, 0, 1.5), g.Tile(7, 2, 1.5, 3)};
    apply(latest);
    const std::array<NavMeshTileId, 2> clear{6, 7};
    apply({}, clear);
    Require(op == 16, "complete actual batch operation transcript");
    ++n;
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "jobs")
      Jobs();
    else if (mode == "wire")
      Wire();
    else
      throw std::invalid_argument("unknown NavMesh batch mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
