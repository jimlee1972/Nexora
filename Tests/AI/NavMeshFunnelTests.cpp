#include "Nexora/AI/NavMeshStreaming.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::ai;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
bool Near(Vec3 a, Vec3 b, double tolerance = 1e-8) {
  return std::abs(a.x - b.x) < tolerance && std::abs(a.y - b.y) < tolerance &&
         std::abs(a.z - b.z) < tolerance;
}
double Length(const NavMeshSurfacePath &path) {
  double length = 0;
  for (std::size_t i = 1; i < path.waypoints.size(); ++i) {
    const auto a = path.waypoints[i - 1], b = path.waypoints[i];
    length += std::hypot(b.x - a.x, b.y - a.y, b.z - a.z);
  }
  return length;
}
NavMeshTile Cells(std::span<const std::pair<int, int>> cells, double offset = 0, double scale = 1,
                  bool ridge = false) {
  NavMeshTile tile{{1, 1}, {}, {}};
  for (auto [x, z] : cells) {
    const auto index = static_cast<std::uint16_t>(tile.vertices.size());
    for (auto [dx, dz] : {std::pair{0, 0}, {1, 0}, {1, 1}, {0, 1}}) {
      const auto px = static_cast<double>(x + dx), pz = static_cast<double>(z + dz);
      tile.vertices.push_back({offset + scale * px,
                               ridge ? scale * (1 - .25 * std::abs(px - 2)) : 0,
                               offset + scale * pz});
    }
    tile.triangles.push_back(
        {index, static_cast<std::uint16_t>(index + 1), static_cast<std::uint16_t>(index + 2)});
    tile.triangles.push_back(
        {index, static_cast<std::uint16_t>(index + 2), static_cast<std::uint16_t>(index + 3)});
  }
  return tile;
}
NavigationPath Route(const StreamedNavMesh &mesh, Vec3 start, Vec3 goal) {
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  Require(from && to, "analytic endpoints locate");
  const auto path = mesh.World().FindPath(*from, *to);
  Require(path.has_value(), "actual triangle graph corridor");
  return *path;
}
// Independent barycentric surface oracle: unlike Locate this allows no 0.5-height snap.
bool OnSurface(const NavMeshTile &tile, Vec3 p) {
  for (const auto &face : tile.triangles) {
    const auto a = tile.vertices[face[0]], b = tile.vertices[face[1]], c = tile.vertices[face[2]];
    const double dx = b.x - a.x, dz = b.z - a.z, ex = c.x - a.x, ez = c.z - a.z;
    const auto determinant = dx * ez - dz * ex;
    const auto u = ((p.x - a.x) * ez - (p.z - a.z) * ex) / determinant;
    const auto v = (dx * (p.z - a.z) - dz * (p.x - a.x)) / determinant;
    if (u >= -1e-8 && v >= -1e-8 && u + v <= 1 + 1e-8 &&
        std::abs(p.y - (a.y + u * (b.y - a.y) + v * (c.y - a.y))) < 1e-7)
      return true;
  }
  return false;
}
void Surface(const NavMeshTile &tile, const NavMeshSurfacePath &path) {
  Require(!path.waypoints.empty(), "owning output is nonempty");
  for (const auto point : path.waypoints)
    Require(OnSurface(tile, point), "each output waypoint lies on an actual source face");
  for (std::size_t i = 1; i < path.waypoints.size(); ++i) {
    const auto a = path.waypoints[i - 1], b = path.waypoints[i];
    Require(a != b, "no duplicate consecutive 3D waypoint");
    for (unsigned j = 0; j <= 32; ++j) {
      const auto t = static_cast<double>(j) / 32;
      Require(
          OnSurface(tile, {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)}),
          "interior samples follow the real surface without cutting an absent cell");
    }
  }
}
void Analytic() {
  const std::vector<std::pair<int, int>> strip{{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
  for (const auto [offset, scale] : {std::pair{0.0, 1.0}, {500000.0, .01}, {-500000.0, 100.0}}) {
    StreamedNavMesh mesh;
    const auto tile = Cells(strip, offset, scale);
    Require(mesh.Publish(tile), "flat strip geometry admitted");
    const Vec3 start{offset + scale * .2, .1, offset + scale * .3};
    const Vec3 goal{offset + scale * 4.8, .1, offset + scale * .7};
    const auto route = Route(mesh, start, goal);
    const auto midpoints = mesh.Resolve(route, start, goal);
    const auto smooth = mesh.ResolveFunnel(route, start, goal);
    Require(smooth && midpoints && smooth->waypoints.size() == 2 &&
                smooth->generation == route.generation && Length(*smooth) < Length(*midpoints),
            "flat strip pulls to the analytic straight line and improves the existing route");
    Require(Near(smooth->waypoints.front(), {start.x, 0, start.z}) &&
                Near(smooth->waypoints.back(), {goal.x, 0, goal.z}),
            "projected endpoints preserved at large offsets and different scales");
    Surface(tile, *smooth);
    const auto again = mesh.ResolveFunnel(route, start, goal);
    Require(again && again->waypoints == smooth->waypoints, "deterministic repeated resolution");
    auto reverse_route = route;
    std::ranges::reverse(reverse_route.nodes);
    const auto reverse = mesh.ResolveFunnel(reverse_route, goal, start);
    Require(reverse && reverse->waypoints.size() == 2 &&
                Near(reverse->waypoints[0], smooth->waypoints[1]) &&
                Near(reverse->waypoints[1], smooth->waypoints[0]),
            "oriented portal endpoints reverse correctly");
    Surface(tile, *reverse);
  }
  for (const bool u_shape : {false, true}) {
    const std::vector<std::pair<int, int>> cells =
        u_shape ? std::vector<std::pair<int, int>>{{0, 0}, {1, 0}, {2, 0}, {0, 1},
                                                   {0, 2}, {2, 1}, {2, 2}}
                : std::vector<std::pair<int, int>>{{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}};
    const auto tile = Cells(cells);
    StreamedNavMesh mesh;
    Require(mesh.Publish(tile), "concave walkable corridor admitted");
    const Vec3 start = u_shape ? Vec3{.5, 0, 2.8} : Vec3{.2, 0, .5};
    const Vec3 goal{2.5, 0, 2.8};
    const std::vector<Vec3> expected = u_shape
                                           ? std::vector<Vec3>{start, {1, 0, 1}, {2, 0, 1}, goal}
                                           : std::vector<Vec3>{start, {2, 0, 1}, goal};
    auto route = Route(mesh, start, goal);
    const auto result = mesh.ResolveFunnel(route, start, goal);
    Require(result && result->waypoints.size() == expected.size(), "analytic L/U corner count");
    for (std::size_t i = 0; i < expected.size(); ++i)
      Require(Near(result->waypoints[i], expected[i]), "analytic obstacle corner is exact");
    Surface(tile, *result);
    std::ranges::reverse(route.nodes);
    const auto reverse = mesh.ResolveFunnel(route, goal, start);
    Require(reverse && reverse->waypoints.size() == expected.size(), "reverse concave corridor");
    for (std::size_t i = 0; i < expected.size(); ++i)
      Require(Near(reverse->waypoints[i], expected[expected.size() - i - 1]),
              "reverse concave analytic corners");
    Surface(tile, *reverse);
  }
}
void SlopesVerticesAndBounds() {
  std::vector<std::pair<int, int>> cells;
  for (int x = 0; x < 5; ++x)
    cells.emplace_back(x, 0);
  const auto tile = Cells(cells, 0, 1, true);
  StreamedNavMesh mesh;
  Require(mesh.Publish(tile), "piecewise affine ridge admitted");
  const Vec3 start{.2, .55, .3}, goal{4.8, .3, .7};
  const auto route = Route(mesh, start, goal);
  const auto result = mesh.ResolveFunnel(route, start, goal);
  Require(result && result->waypoints.size() == 3 &&
              Near(result->waypoints[1], {2, 1, .3 + (1.8 / 4.6) * .4}),
          "XZ straight line retains the real terrain ridge instead of cutting through it");
  Surface(tile, *result);
  const auto flat = Cells(cells);
  StreamedNavMesh planar;
  Require(planar.Publish(flat), "flat vertex fixture");
  const Vec3 a{0, 0, 0}, b{5, 0, 1};
  const auto vertices = planar.ResolveFunnel(Route(planar, a, b), a, b);
  Require(vertices && vertices->waypoints.size() == 2, "boundary endpoint and collinear contacts");
  Surface(flat, *vertices);
  const Vec3 point{.75, 0, .2};
  const auto node = planar.Locate(point);
  Require(node.has_value(), "same-face point");
  const NavigationPath single{{*node}, planar.World().Generation()};
  const auto still = planar.ResolveFunnel(single, point, point);
  Require(still && still->waypoints.size() == 1 && Near(still->waypoints[0], point),
          "same-point corridor has one owning waypoint");
  const auto local = planar.ResolveFunnel(single, point, {.8, .2, .1});
  Require(local && local->waypoints.size() == 2, "same-triangle segment needs no portals");
  cells.clear();
  for (int x = 0; x < 250; ++x)
    cells.emplace_back(x, 0);
  const auto long_tile = Cells(cells);
  StreamedNavMesh long_mesh;
  Require(long_mesh.Publish(long_tile), "near maximum triangle/vertex tile");
  const Vec3 long_start{.2, 0, .3}, long_goal{249.8, 0, .7};
  const auto long_route = Route(long_mesh, long_start, long_goal);
  Require(long_route.nodes.size() > 490, "long corridor exercises hundreds of portals");
  const auto straight = long_mesh.ResolveFunnel(long_route, long_start, long_goal);
  Require(straight && straight->waypoints.size() == 2, "bounded long corridor pulls straight");
  Surface(long_tile, *straight);
}
void CrossTileAndInvalid() {
  StreamedNavMesh mesh;
  const auto left = Cells(std::vector<std::pair<int, int>>{{0, 0}});
  auto right = Cells(std::vector<std::pair<int, int>>{{1, 0}});
  right.key.id = 2;
  Require(mesh.Publish(left) && mesh.Publish(right), "cross-tile exact seam");
  const Vec3 start{.2, 0, .3}, goal{1.8, 0, .7};
  const auto route = Route(mesh, start, goal);
  const auto result = mesh.ResolveFunnel(route, start, goal);
  Require(result && result->waypoints.size() == 2, "cross-tile funnel uses full shared edge");
  const auto generation = mesh.World().Generation();
  auto bad = route;
  bad.generation = 0;
  Require(!mesh.ResolveFunnel(bad, start, goal), "wrong generation rejected");
  bad = route;
  bad.nodes.clear();
  Require(!mesh.ResolveFunnel(bad, start, goal), "empty corridor rejected");
  bad = route;
  bad.nodes.insert(bad.nodes.begin() + 1, bad.nodes.front());
  Require(!mesh.ResolveFunnel(bad, start, goal), "repeated triangle rejected");
  bad = route;
  bad.nodes[1] = 99;
  Require(!mesh.ResolveFunnel(bad, start, goal), "missing node rejected");
  bad = route;
  bad.nodes.erase(bad.nodes.begin() + 1);
  Require(!mesh.ResolveFunnel(bad, start, goal), "nonadjacent corridor rejected");
  bad = route;
  bad.nodes.resize(MaximumResidentNavTiles * MaximumNavTileTriangles + 1, route.nodes.front());
  Require(!mesh.ResolveFunnel(bad, start, goal), "oversized corridor refused before allocation");
  Require(!mesh.ResolveFunnel(route, {1.5, 0, .2}, goal) &&
              !mesh.ResolveFunnel(route, start, {1.8, 2, .7}) &&
              !mesh.ResolveFunnel(route, {std::numeric_limits<double>::quiet_NaN(), 0, 0}, goal),
          "mismatched, unsnappable and nonfinite endpoints rejected");
  Require(mesh.World().Generation() == generation &&
              mesh.ResolveFunnel(route, start, goal)->waypoints == result->waypoints,
          "refused resolutions leave mesh and previous owning output intact");
  Require(mesh.Unload(2) && !mesh.ResolveFunnel(route, start, goal) &&
              result->generation == generation && result->waypoints.size() == 2,
          "old graph rejected after unload while copied result remains independent");
}
} // namespace
int main() {
  try {
    Analytic();
    SlopesVerticesAndBounds();
    CrossTileAndInvalid();
    std::cout << "NavMesh funnel analytic/surface/reverse/bounds/generation cases passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
