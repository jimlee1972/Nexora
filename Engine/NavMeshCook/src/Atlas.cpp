#include "NativeGrid.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace nexora::navmesh_cook {
namespace {
struct Unsupported final {};
using Integer = std::int64_t;
Integer Add(Integer a, Integer b) {
  constexpr auto maximum = std::numeric_limits<Integer>::max();
  if ((b > 0 && a > maximum - b) || (b < 0 && a < -maximum - b))
    throw Unsupported{};
  return a + b;
}
Integer Multiply(Integer a, Integer b) {
  constexpr auto maximum = std::numeric_limits<Integer>::max();
  if (a == std::numeric_limits<Integer>::min() || b == std::numeric_limits<Integer>::min())
    throw Unsupported{};
  if (a && b && std::abs(a) > maximum / std::abs(b))
    throw Unsupported{};
  return a * b;
}
struct Fraction final {
  Integer n{}, d{1};
  Fraction(Integer numerator = 0, Integer denominator = 1) : n(numerator), d(denominator) {
    if (!d || n == std::numeric_limits<Integer>::min() || d == std::numeric_limits<Integer>::min())
      throw Unsupported{};
    if (d < 0) {
      n = -n;
      d = -d;
    }
    const auto divisor = std::gcd(n, d);
    n /= divisor;
    d /= divisor;
  }
  bool operator==(const Fraction &) const = default;
  double Value() const { return double(n) / double(d); }
};
Fraction operator+(Fraction a, Fraction b) {
  const auto g = std::gcd(a.d, b.d);
  return {Add(Multiply(a.n, b.d / g), Multiply(b.n, a.d / g)), Multiply(a.d / g, b.d)};
}
Fraction operator-(Fraction a, Fraction b) { return a + Fraction{-b.n, b.d}; }
Fraction operator*(Fraction a, Fraction b) {
  const auto x = std::gcd(a.n, b.d), y = std::gcd(b.n, a.d);
  return {Multiply(a.n / x, b.n / y), Multiply(a.d / y, b.d / x)};
}
Fraction operator/(Fraction a, Fraction b) { return a * Fraction{b.d, b.n}; }
struct Point final {
  Fraction x, z;
  unsigned edges{};
};
bool Same(const Point &a, const Point &b) { return a.x == b.x && a.z == b.z; }
Fraction Area(const Point &a, const Point &b, const Point &c) {
  return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}
Fraction Area(const std::vector<Point> &p) {
  Fraction area;
  for (std::size_t i = 1; i + 1 < p.size(); ++i)
    area = area + Area(p[0], p[i], p[i + 1]);
  return area;
}
using LatticePoint = std::array<Integer, 3>;
using Triangle = std::array<LatticePoint, 3>;
void Append(std::vector<Point> &polygon, Point point) {
  if (!polygon.empty() && Same(polygon.back(), point))
    polygon.back().edges |= point.edges;
  else
    polygon.push_back(point);
}
Point Crossing(const Point &a, const Point &b, unsigned axis, Integer boundary,
               const Triangle &source) {
  const auto &ac = axis == 0 ? a.x : a.z;
  const auto &bc = axis == 0 ? b.x : b.z;
  if (ac == Fraction{boundary})
    return a;
  if (bc == Fraction{boundary})
    return b;
  const unsigned common = a.edges & b.edges;
  if (common) {
    unsigned edge = 0;
    while (!(common & (1U << edge)))
      ++edge;
    const auto &p = source[edge], &q = source[(edge + 1) % 3];
    const auto coordinate = axis == 0 ? 0U : 2U;
    const Fraction t{boundary - p[coordinate], q[coordinate] - p[coordinate]};
    return {Fraction{p[0]} + t * Fraction{q[0] - p[0]}, Fraction{p[2]} + t * Fraction{q[2] - p[2]},
            common};
  }
  // A non-source polygon edge lies on a previous rectangular cut. Its perpendicular crossing
  // is an integer cell corner; never interpolate already rounded world-space endpoints.
  if (axis == 0 && a.z == b.z)
    return {Fraction{boundary}, a.z, 0};
  if (axis == 1 && a.x == b.x)
    return {a.x, Fraction{boundary}, 0};
  throw Unsupported{};
}
std::vector<Point> Clip(std::vector<Point> polygon, unsigned axis, Integer boundary, bool lower,
                        const Triangle &source) {
  if (polygon.empty())
    return {};
  const auto inside = [&](const Point &p) {
    const auto difference = (axis == 0 ? p.x : p.z) - Fraction{boundary};
    return lower ? difference.n >= 0 : difference.n <= 0;
  };
  std::vector<Point> result;
  result.reserve(8);
  auto previous = polygon.back();
  bool previous_inside = inside(previous);
  for (const auto current : polygon) {
    const bool current_inside = inside(current);
    if (previous_inside != current_inside)
      Append(result, Crossing(previous, current, axis, boundary, source));
    if (current_inside)
      Append(result, current);
    previous = current;
    previous_inside = current_inside;
  }
  if (result.size() > 1 && Same(result.front(), result.back())) {
    result.front().edges |= result.back().edges;
    result.pop_back();
  }
  if (result.size() > 7)
    throw Unsupported{};
  return result;
}
Fraction Height(const Triangle &t, const Point &p) {
  const Integer dx1 = t[1][0] - t[0][0], dz1 = t[1][2] - t[0][2], dx2 = t[2][0] - t[0][0],
                dz2 = t[2][2] - t[0][2], dy1 = t[1][1] - t[0][1], dy2 = t[2][1] - t[0][1];
  const Fraction u = p.x - Fraction{t[0][0]}, v = p.z - Fraction{t[0][2]};
  return Fraction{t[0][1]} +
         (u * Fraction{dy1 * dz2 - dy2 * dz1} + v * Fraction{dx1 * dy2 - dx2 * dy1}) /
             Fraction{dx1 * dz2 - dx2 * dz1};
}
using VertexKey = std::array<std::pair<Integer, Integer>, 3>;
struct Cell final {
  ai::NavMeshTile tile;
  std::map<VertexKey, std::uint16_t> vertices;
};
bool Emit(Cell &cell, const std::array<Point, 3> &points, const Triangle &source,
          const detail::NativeGrid &grid) {
  if (cell.tile.triangles.size() == ai::MaximumNavTileTriangles)
    return false;
  std::array<std::uint16_t, 3> indices{};
  for (unsigned i = 0; i < 3; ++i) {
    const std::array<Fraction, 3> coordinates{points[i].x, Height(source, points[i]), points[i].z};
    VertexKey key;
    for (unsigned c = 0; c < 3; ++c)
      key[c] = {coordinates[c].n, coordinates[c].d};
    const auto known = cell.vertices.find(key);
    if (known != cell.vertices.end()) {
      indices[i] = known->second;
      continue;
    }
    if (cell.tile.vertices.size() == ai::MaximumNavTileVertices)
      return false;
    std::array<double, 3> world{};
    for (unsigned c = 0; c < 3; ++c) {
      world[c] = grid.origin[c] + coordinates[c].Value() * grid.step[c];
      if (world[c] == 0)
        world[c] = 0; // Canonical positive zero for independently interned seam vertices.
    }
    indices[i] = static_cast<std::uint16_t>(cell.tile.vertices.size());
    cell.vertices.emplace(key, indices[i]);
    cell.tile.vertices.push_back({world[0], world[1], world[2]});
  }
  cell.tile.triangles.push_back(indices);
  return true;
}
bool Triangulate(Cell &cell, std::vector<Point> polygon, const Triangle &source,
                 const detail::NativeGrid &grid) {
  while (polygon.size() > 3) {
    const auto total = Area(polygon);
    bool emitted = false;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
      const auto before = (i + polygon.size() - 1) % polygon.size(),
                 after = (i + 1) % polygon.size();
      const auto ear = Area(polygon[before], polygon[i], polygon[after]);
      // Keeping positive remaining area preserves collinear seam vertices; a triangle fan could
      // consume the last corner and silently replace two boundary edges with a T-junction.
      if (ear.n <= 0 || (total - ear).n <= 0)
        continue;
      if (!Emit(cell, {polygon[before], polygon[i], polygon[after]}, source, grid))
        return false;
      polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(i));
      emitted = true;
      break;
    }
    if (!emitted)
      throw Unsupported{};
  }
  if (polygon.size() != 3 || Area(polygon).n <= 0)
    throw Unsupported{};
  return Emit(cell, {polygon[0], polygon[1], polygon[2]}, source, grid);
}
CookAtlasResult Partition(std::span<const ai::NavMeshTileKey> keys, unsigned columns, unsigned rows,
                          const ai::NavMeshTile &whole, const detail::NativeGrid &grid) {
  std::vector<LatticePoint> lattice;
  lattice.reserve(whole.vertices.size());
  for (const auto v : whole.vertices) {
    const std::array<double, 3> world{v.x, v.y, v.z};
    LatticePoint point{};
    for (unsigned c = 0; c < 3; ++c) {
      const double value = std::round((world[c] - grid.origin[c]) / grid.step[c]);
      const auto limit = grid.cells[c] + (c == 1 ? 1U : 0U);
      if (!std::isfinite(value) || value < 0 || value > limit)
        return {CookError::IncompatibleSurface, {}, {}};
      point[c] = static_cast<Integer>(value);
      if (grid.origin[c] + double(point[c]) * grid.step[c] != world[c])
        return {CookError::IncompatibleSurface, {}, {}};
    }
    lattice.push_back(point);
  }
  std::vector<Cell> cells(keys.size());
  for (std::size_t i = 0; i < keys.size(); ++i)
    cells[i].tile.key = keys[i];
  const auto width = grid.cells[0] / columns, depth = grid.cells[2] / rows;
  for (const auto t : whole.triangles) {
    const Triangle source{lattice[t[0]], lattice[t[1]], lattice[t[2]]};
    const std::vector<Point> original{{Fraction{source[0][0]}, Fraction{source[0][2]}, 5},
                                      {Fraction{source[1][0]}, Fraction{source[1][2]}, 3},
                                      {Fraction{source[2][0]}, Fraction{source[2][2]}, 6}};
    Fraction covered;
    for (unsigned z = 0; z < rows; ++z)
      for (unsigned x = 0; x < columns; ++x) {
        auto p = Clip(original, 0, Integer(x) * width, true, source);
        p = Clip(std::move(p), 0, Integer(x + 1) * width, false, source);
        p = Clip(std::move(p), 1, Integer(z) * depth, true, source);
        p = Clip(std::move(p), 1, Integer(z + 1) * depth, false, source);
        if (p.size() < 3)
          continue;
        const auto area = Area(p);
        if (area.n == 0)
          continue;
        if (area.n < 0)
          throw Unsupported{};
        covered = covered + area;
        if (!Triangulate(cells[z * columns + x], std::move(p), source, grid))
          return {CookError::Capacity, {}, {}};
      }
    if (!(covered == Area(original)))
      throw Unsupported{};
  }
  CookAtlasResult result{CookError::None, {}, {}};
  ai::StreamedNavMesh validation;
  for (auto &cell : cells) {
    if (cell.tile.triangles.empty()) {
      result.empty_cells.push_back(cell.tile.key);
      continue;
    }
    const auto bytes = ai::EncodeNavMeshTile(cell.tile);
    if (bytes.empty() || !ai::DecodeNavMeshTile(bytes))
      return {CookError::IncompatibleSurface, {}, {}};
    if (!validation.Publish(cell.tile))
      return {CookError::IncompatibleTopology, {}, {}};
    result.tiles.push_back(std::move(cell.tile));
  }
  return result;
}
} // namespace
CookAtlasResult CookAtlas(std::span<const ai::NavMeshTileKey> keys, unsigned columns, unsigned rows,
                          std::span<const ai::Vec3> vertices,
                          std::span<const std::array<std::uint32_t, 3>> triangles,
                          const CookProfile &profile) {
  if (!columns || columns > 8 || !rows || rows > 8 || columns * rows > MaximumAtlasTiles ||
      keys.size() != columns * rows)
    return {CookError::InvalidInput, {}, {}};
  std::set<ai::NavMeshTileId> ids;
  for (const auto key : keys)
    if (!key.id || key.id >= (1U << 22U) || !key.revision || !ids.insert(key.id).second)
      return {CookError::InvalidInput, {}, {}};
  const auto grid = detail::GridFor(profile);
  if (!grid || grid->cells[0] % columns || grid->cells[2] % rows)
    return {CookError::InvalidProfile, {}, {}};
  auto whole = Cook(keys.front(), vertices, triangles, profile);
  if (whole.error != CookError::None)
    return {whole.error, {}, {}};
  if (keys.size() == 1)
    return {CookError::None, {std::move(*whole.tile)}, {}};
  try {
    return Partition(keys, columns, rows, *whole.tile, *grid);
  } catch (const Unsupported &) {
    return {CookError::IncompatibleSurface, {}, {}};
  }
}
} // namespace nexora::navmesh_cook
