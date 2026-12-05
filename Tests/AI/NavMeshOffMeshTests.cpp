#include "Nexora/AI/NavMeshStreaming.h"
#include <algorithm>
#include <chrono>
#include <cmath>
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
NavMeshTile Square(NavMeshTileId id, double x) {
  return {
      {id, 1}, {{x, 0, 0}, {x + 1, 0, 0}, {x + 1, 0, 1}, {x, 0, 1}}, {{{0, 1, 2}}, {{0, 2, 3}}}};
}
NavMeshOffMeshLink Link() { return {7, 1, 2, {.8, .2, .3}, {3.2, .1, .7}, 37, false}; }
NavigationPath Path(const StreamedNavMesh &mesh, Vec3 from, Vec3 to) {
  const auto a = mesh.Locate(from), b = mesh.Locate(to);
  Require(a && b, "actual surface endpoint lookup");
  const auto path = mesh.World().FindPath(*a, *b);
  Require(path.has_value(), "actual triangle/anchor graph search");
  return *path;
}
void Surface(const NavMeshSurfacePath &path, double left) {
  Require(!path.waypoints.empty(), "owning surface leg");
  const auto valid = [&](Vec3 p) {
    return p.x >= left - 1e-9 && p.x <= left + 1 + 1e-9 && p.z >= -1e-9 && p.z <= 1 + 1e-9 &&
           std::abs(p.y) < 1e-9;
  };
  for (const auto p : path.waypoints)
    Require(valid(p), "independent rectangular surface/height oracle");
  for (std::size_t i = 1; i < path.waypoints.size(); ++i)
    for (unsigned sample = 0; sample <= 16; ++sample) {
      const auto a = path.waypoints[i - 1], b = path.waypoints[i];
      const auto t = static_cast<double>(sample) / 16;
      Require(valid({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)}),
              "no walking segment crosses the disconnected gap");
    }
}
void Route(const StreamedNavMesh &mesh, const NavigationPath &path, Vec3 from, Vec3 to,
           bool reverse = false) {
  Require(!mesh.Resolve(path, from, to) && !mesh.ResolveFunnel(path, from, to),
          "legacy surface APIs never flatten a gameplay transition into a teleport");
  const auto route = mesh.ResolveRoute(path, from, to);
  Require(route && route->generation == path.generation && route->legs.size() == 2 &&
              route->legs[0].next && !route->legs[1].next,
          "typed surface/action/surface result");
  const auto &link = *route->legs[0].next;
  Require(link.id == 7 && link.action == 37 && link.reverse == reverse &&
              link.from_tile == (reverse ? 2U : 1U) && link.to_tile == (reverse ? 1U : 2U) &&
              link.from == route->legs[0].surface.waypoints.back() &&
              link.to == route->legs[1].surface.waypoints.front() && std::abs(link.from.y) < 1e-9 &&
              std::abs(link.to.y) < 1e-9,
          "explicit action, direction, residency identities and canonical snapped handoffs");
  Surface(route->legs[0].surface, reverse ? 3 : 0);
  Surface(route->legs[1].surface, reverse ? 0 : 3);
}
void DirectionsAndEpochs() {
  StreamedNavMesh mesh;
  const Vec3 a{.2, .1, .2}, b{3.8, .1, .8};
  auto link = Link();
  Require(mesh.SetOffMeshLinks(std::span(&link, 1)) && mesh.Publish(Square(1, 0)),
          "catalog can precede streamed geometry");
  Require(!mesh.Locate(b), "missing destination remains closed");
  Require(mesh.Publish(Square(2, 3)), "both endpoint surfaces activate the link");
  const auto path = Path(mesh, a, b);
  Route(mesh, path, a, b);
  Require(!mesh.World().FindPath(*mesh.Locate(b), *mesh.Locate(a)), "one-way traversal enforced");
  const auto generation = mesh.World().Generation();
  Require(mesh.SetOffMeshLinks(std::span(&link, 1)) && mesh.World().Generation() == generation,
          "identical catalog is a no-op");
  link.bidirectional = true;
  Require(mesh.SetOffMeshLinks(std::span(&link, 1)) &&
              mesh.World().Generation() == generation + 1 && !mesh.ResolveRoute(path, a, b),
          "policy replacement invalidates old scheduled paths");
  Route(mesh, Path(mesh, b, a), b, a, true);
  const auto current = Path(mesh, a, b);
  const auto owning = mesh.ResolveRoute(current, a, b);
  std::vector<NavNodeId> anchors;
  for (auto id : current.nodes)
    if ((id & 1023U) > MaximumNavTileTriangles)
      anchors.push_back(id);
  Require(anchors.size() == 2, "explicit stable connector pair");
  Require(mesh.Unload(2) && !mesh.ResolveRoute(current, a, b) &&
              std::ranges::all_of(anchors, [&](auto id) { return !mesh.World().FindNode(id); }),
          "unload removes both anchors and invalidates copied graph output");
  Require(owning && owning->legs[0].next->action == 37, "owning route survives graph retirement");
  Require(mesh.Publish(Square(2, 3)), "reload activates preserved catalog");
  const auto reloaded = Path(mesh, a, b);
  for (auto id : anchors)
    Require(std::ranges::find(reloaded.nodes, id) != reloaded.nodes.end(),
            "stable anchor IDs on reload");
  Require(mesh.SetOffMeshLinks({}) && !mesh.World().FindPath(*mesh.Locate(a), *mesh.Locate(b)),
          "explicit catalog removal closes the gap");
}
void AtomicityAndMalformed() {
  StreamedNavMesh mesh;
  Require(mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 3)), "disconnected geometry");
  const Vec3 a{.2, 0, .2}, b{3.8, 0, .8};
  Require(!mesh.World().FindPath(*mesh.Locate(a), *mesh.Locate(b)), "no implicit gap healing");
  const auto good = Link();
  Require(mesh.SetOffMeshLinks(std::span(&good, 1)), "admitted host catalog");
  const auto path = Path(mesh, a, b);
  const auto generation = mesh.World().Generation();
  const auto reject = [&](NavMeshOffMeshLink bad) {
    Require(!mesh.SetOffMeshLinks(std::span(&bad, 1)) && mesh.World().Generation() == generation,
            "invalid link preserves catalog/topology/generation");
    Route(mesh, path, a, b);
  };
  auto bad = good;
  bad.id = 0;
  reject(bad);
  bad = good;
  bad.id = 256;
  reject(bad);
  bad = good;
  bad.action = 0;
  reject(bad);
  bad = good;
  bad.from_tile = 0;
  reject(bad);
  bad = good;
  bad.to_tile = 1U << 22U;
  reject(bad);
  bad = good;
  bad.from.x = std::numeric_limits<double>::quiet_NaN();
  reject(bad);
  bad = good;
  bad.to.z = 1000001;
  reject(bad);
  bad = good;
  bad.to.y = 2;
  reject(bad);
  bad = good;
  bad.from.x = 99;
  reject(bad);
  bad = good;
  bad.to_tile = 1;
  bad.to = bad.from;
  reject(bad);
  const std::array duplicate{good, good};
  Require(!mesh.SetOffMeshLinks(duplicate), "duplicate global IDs rejected");
  std::vector<NavMeshOffMeshLink> oversized(MaximumOffMeshLinks + 1, good);
  Require(!mesh.SetOffMeshLinks(oversized), "catalog quota before copying input");
  auto moved = Square(2, 100);
  moved.key.revision = 2;
  Require(!mesh.Publish(moved) && mesh.Resident(2)->revision == 1 &&
              mesh.World().Generation() == generation,
          "invalid loaded endpoint refuses new geometry atomically");
  auto malformed = path;
  malformed.nodes.erase(malformed.nodes.begin() + 1);
  Require(!mesh.ResolveRoute(malformed, a, b), "partial anchor pattern cannot teleport");
  malformed = path;
  malformed.nodes.push_back(path.nodes.front());
  Require(!mesh.ResolveRoute(malformed, a, b), "repeated route nodes rejected");
  malformed = path;
  malformed.nodes.resize(MaximumNavRouteNodes + 1, path.nodes.front());
  Require(!mesh.ResolveRoute(malformed, a, b), "route-node bound before allocation");
  malformed = path;
  std::ranges::reverse(malformed.nodes);
  Require(!mesh.ResolveRoute(malformed, b, a), "forged reverse one-way connector rejected");
  Require(!mesh.ResolveRoute(path, {99, 0, 0}, b), "endpoint face mismatch rejected");
  const auto triangle = *mesh.Locate(a);
  const auto plain = mesh.ResolveRoute({{triangle}, generation}, a, a);
  Require(plain && plain->legs.size() == 1 && !plain->legs[0].next &&
              plain->legs[0].surface.waypoints.size() == 1,
          "ordinary same-point routes remain surface-only");
}
void CapacityAndIslands() {
  StreamedNavMesh mesh;
  Require(mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 3)), "capacity surfaces");
  std::vector<NavMeshOffMeshLink> catalog;
  for (std::size_t i = 1; i <= MaximumOffMeshLinks; ++i) {
    auto link = Link();
    link.id = static_cast<NavMeshLinkId>(i);
    catalog.push_back(link);
  }
  Require(mesh.SetOffMeshLinks(catalog), "all255 links admitted");
  catalog.clear();
  const Vec3 a{.2, 0, .2}, b{3.8, 0, .8};
  const auto route = mesh.ResolveRoute(Path(mesh, a, b), a, b);
  Require(route && route->legs[0].next->id == 1,
          "copied catalog and deterministic equal-cost link tie");
  auto tile = Square(1, 0);
  const auto island = Square(1, 3);
  tile.vertices.insert(tile.vertices.end(), island.vertices.begin(), island.vertices.end());
  for (auto face : island.triangles) {
    for (auto &index : face)
      index = static_cast<std::uint16_t>(index + 4);
    tile.triangles.push_back(face);
  }
  StreamedNavMesh islands;
  auto link = Link();
  link.to_tile = 1;
  Require(islands.Publish(tile) && islands.SetOffMeshLinks(std::span(&link, 1)) &&
              islands.ResolveRoute(Path(islands, a, b), a, b),
          "same-tile island link needs no region self-edge");
  StreamedNavMesh large;
  constexpr NavMeshTileId maximum = (1U << 22U) - 1;
  link = Link();
  link.id = 255;
  link.from_tile = maximum;
  link.to_tile = maximum - 1;
  Require(large.Publish(Square(maximum, 0)) && large.Publish(Square(maximum - 1, 3)) &&
              large.SetOffMeshLinks(std::span(&link, 1)),
          "maximum tile and link IDs do not collide/overflow");
  const auto high = large.ResolveRoute(Path(large, a, b), a, b);
  Require(high && high->legs[0].next->id == 255, "maximum stable ID handoff");
}
void ChainedTransitions() {
  StreamedNavMesh mesh;
  auto first = Link();
  first.bidirectional = true;
  const NavMeshOffMeshLink second{8, 2, 3, {3.8, 0, .3}, {6.2, 0, .7}, 38, true};
  const std::array links{first, second};
  Require(mesh.SetOffMeshLinks(links) && mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 3)) &&
              mesh.Publish(Square(3, 6)),
          "two explicit transitions across three disconnected surfaces");
  const Vec3 a{.2, 0, .2}, b{6.8, 0, .8};
  for (bool reverse : {false, true}) {
    const auto from = reverse ? b : a, to = reverse ? a : b;
    const auto route = mesh.ResolveRoute(Path(mesh, from, to), from, to);
    Require(route && route->legs.size() == 3 && route->legs[0].next && route->legs[1].next &&
                !route->legs[2].next && route->legs[0].next->action == (reverse ? 38U : 37U) &&
                route->legs[1].next->action == (reverse ? 37U : 38U),
            "multiple action boundaries retain traversal order in either direction");
    for (std::size_t i = 0; i < route->legs.size(); ++i) {
      Surface(route->legs[i].surface,
              reverse ? 6 - 3 * static_cast<double>(i) : 3 * static_cast<double>(i));
      if (i + 1 < route->legs.size())
        Require(route->legs[i].next->reverse == reverse &&
                    route->legs[i].next->from == route->legs[i].surface.waypoints.back() &&
                    route->legs[i].next->to == route->legs[i + 1].surface.waypoints.front(),
                "each action exactly joins independent adjacent surface legs");
    }
  }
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
      Require(released.wait_for(8s) == std::future_status::ready, "bounded snapshot worker gate");
    };
    job = pool.Submit(std::move(d));
    Require(entered.get_future().wait_for(3s) == std::future_status::ready,
            "real Core gate entered");
  }
  ~Gate() {
    release.set_value();
    pool.Wait(job);
  }
};
void AsyncGeneration() {
  StreamedNavMesh mesh;
  const auto link = Link();
  Require(mesh.Publish(Square(1, 0)) && mesh.Publish(Square(2, 3)) &&
              mesh.SetOffMeshLinks(std::span(&link, 1)),
          "async graph");
  const Vec3 a{.2, 0, .2}, b{3.8, 0, .8};
  const auto from = *mesh.Locate(a), to = *mesh.Locate(b);
  nexora::core::JobSystem jobs(1);
  jobs.Start();
  NavigationQueryScheduler queries(1);
  {
    Gate gate(jobs);
    Require(queries.Submit(1, from, to, 0, 1, mesh.World().Generation()) &&
                queries.Dispatch(jobs, mesh.World(), 1) == 1,
            "actual immutable linked-world query job");
    Require(mesh.SetOffMeshLinks({}), "policy changes while snapshot is queued");
  }
  jobs.Stop();
  Require(queries.Collect(mesh.World().Generation()) == 1, "collect old linked snapshot");
  const auto stale = queries.DrainResults();
  Require(stale.size() == 1 && stale[0].status == NavigationResultStatus::Stale && !stale[0].path,
          "old snapshot cannot publish a removed link");
  Require(mesh.SetOffMeshLinks(std::span(&link, 1)), "re-enable explicit traversal policy");
  jobs.Start();
  Require(queries.Submit(1, from, to, 0, 2, mesh.World().Generation()) &&
              queries.Dispatch(jobs, mesh.World(), 2) == 1,
          "current-generation query");
  jobs.Stop();
  Require(queries.Collect(mesh.World().Generation()) == 1, "collect live linked world");
  const auto results = queries.DrainResults();
  Require(results.size() == 1 && results[0].path, "current linked path publishes");
  Route(mesh, *results[0].path, a, b);
}
} // namespace
int main() {
  try {
    DirectionsAndEpochs();
    AtomicityAndMalformed();
    CapacityAndIslands();
    ChainedTransitions();
    AsyncGeneration();
    std::cout
        << "NAVMESH_OFFMESH directions=1 typed_handoffs=1 atomic=1 streaming_epochs=1 quota=255\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
