#include "Nexora/NavMeshCook/Cook.h"
#include "NativeGrid.h"
#include <Recast.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace nexora::navmesh_cook {
namespace {
bool Finite(ai::Vec3 p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
         std::abs(p.x) <= 100000 && std::abs(p.y) <= 100000 && std::abs(p.z) <= 100000;
}
bool Between(float value, float minimum, float maximum) {
  return std::isfinite(value) && value >= minimum && value <= maximum;
}
std::optional<rcConfig> Configure(const CookProfile &p) {
  if (!Finite(p.minimum) || !Finite(p.maximum) || !Between(p.cell_size, .05F, 2) ||
      !Between(p.cell_height, .025F, 1) || !Between(p.agent_height, .1F, 10) ||
      !Between(p.agent_radius, 0, 5) || !Between(p.maximum_climb, 0, 4) ||
      p.maximum_climb >= p.agent_height || !Between(p.maximum_slope, 0, 45))
    return std::nullopt;
  rcConfig c{};
  c.cs = p.cell_size;
  c.ch = p.cell_height;
  c.bmin[0] = static_cast<float>(p.minimum.x);
  c.bmin[1] = static_cast<float>(p.minimum.y);
  c.bmin[2] = static_cast<float>(p.minimum.z);
  const std::array<double, 3> maximum{p.maximum.x, p.maximum.y, p.maximum.z};
  std::array<int, 3> cells{};
  for (unsigned i = 0; i < 3; ++i) {
    c.bmax[i] = static_cast<float>(maximum[i]);
    const double size = i == 1 ? c.ch : c.cs;
    const double count = std::ceil((double(c.bmax[i]) - c.bmin[i]) / size);
    const unsigned limit = i == 1 ? MaximumHeightCells : MaximumGridSide;
    if (!std::isfinite(count) || count < 2 || count > limit)
      return std::nullopt;
    cells[i] = static_cast<int>(count);
    // Close partial cells explicitly. No multi-tile seam or border-padding contract is inferred.
    c.bmax[i] = static_cast<float>(double(c.bmin[i]) + count * size);
    if (!std::isfinite(c.bmax[i]) || c.bmax[i] <= c.bmin[i])
      return std::nullopt;
  }
  c.width = cells[0];
  c.height = cells[2];
  c.walkableHeight = static_cast<int>(std::ceil(double(p.agent_height) / c.ch));
  c.walkableRadius = static_cast<int>(std::ceil(double(p.agent_radius) / c.cs));
  c.walkableClimb = static_cast<int>(std::floor(double(p.maximum_climb) / c.ch));
  if (c.walkableHeight < 3 || c.walkableHeight > 255 || c.walkableRadius > 32 ||
      c.walkableClimb > 64)
    return std::nullopt;
  c.walkableSlopeAngle = p.maximum_slope;
  c.maxEdgeLen = 0;
  c.maxSimplificationError = 0; // Preserve raster boundary; never round away agent clearance.
  c.maxVertsPerPoly = 3;
  return c;
}
} // namespace
std::optional<detail::NativeGrid> detail::GridFor(const CookProfile &profile) {
  const auto config = Configure(profile);
  if (!config)
    return std::nullopt;
  NativeGrid grid;
  for (unsigned i = 0; i < 3; ++i) {
    grid.origin[i] = config->bmin[i];
    grid.step[i] = i == 1 ? config->ch : config->cs;
    // X/Z use the configured field dimensions; Y retains the same admitted voxel extent.
    grid.cells[i] =
        i == 0 ? static_cast<unsigned>(config->width)
        : i == 2
            ? static_cast<unsigned>(config->height)
            : static_cast<unsigned>(std::ceil(
                  (double(static_cast<float>(profile.maximum.y)) - config->bmin[1]) / config->ch));
  }
  return grid;
}
CookResult Cook(ai::NavMeshTileKey key, std::span<const ai::Vec3> vertices,
                std::span<const std::array<std::uint32_t, 3>> triangles, const CookProfile &p) {
  if (!key.id || key.id >= (1U << 22U) || !key.revision || vertices.size() < 3 ||
      vertices.size() > MaximumInputVertices || triangles.empty() ||
      triangles.size() > MaximumInputTriangles)
    return {CookError::InvalidInput, {}};
  const auto configuration = Configure(p);
  if (!configuration)
    return {CookError::InvalidProfile, {}};
  const auto &c = *configuration;
  std::vector<float> native_vertices;
  native_vertices.reserve(vertices.size() * 3);
  for (const auto v : vertices) {
    if (!Finite(v) || v.x < p.minimum.x || v.x > p.maximum.x || v.y < p.minimum.y ||
        v.y > p.maximum.y || v.z < p.minimum.z || v.z > p.maximum.z)
      return {CookError::InvalidInput, {}};
    for (const auto component : {v.x, v.y, v.z})
      native_vertices.push_back(static_cast<float>(component));
  }
  std::vector<int> indices;
  indices.reserve(triangles.size() * 3);
  for (const auto triangle : triangles) {
    for (const auto index : triangle) {
      if (index >= vertices.size())
        return {CookError::InvalidInput, {}};
      indices.push_back(static_cast<int>(index));
    }
    // Reject collapsed triangles after the same float narrowing that the SDK will receive.
    std::array<double, 3> a{}, b{};
    for (unsigned i = 0; i < 3; ++i) {
      a[i] = double(native_vertices[3 * triangle[1] + i]) - native_vertices[3 * triangle[0] + i];
      b[i] = double(native_vertices[3 * triangle[2] + i]) - native_vertices[3 * triangle[0] + i];
    }
    const std::array<double, 3> n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                                  a[0] * b[1] - a[1] * b[0]};
    if (std::hypot(n[0], n[1], n[2]) <= 1e-10)
      return {CookError::InvalidInput, {}};
  }
  rcContext context(false);
  const auto vertex_count = static_cast<int>(vertices.size());
  const auto triangle_count = static_cast<int>(triangles.size());
  std::unique_ptr<rcHeightfield, decltype(&rcFreeHeightField)> field(rcAllocHeightfield(),
                                                                     rcFreeHeightField);
  std::unique_ptr<rcCompactHeightfield, decltype(&rcFreeCompactHeightfield)> compact(
      rcAllocCompactHeightfield(), rcFreeCompactHeightfield);
  std::unique_ptr<rcContourSet, decltype(&rcFreeContourSet)> contours(rcAllocContourSet(),
                                                                      rcFreeContourSet);
  std::unique_ptr<rcPolyMesh, decltype(&rcFreePolyMesh)> mesh(rcAllocPolyMesh(), rcFreePolyMesh);
  if (!field || !compact || !contours || !mesh ||
      !rcCreateHeightfield(&context, *field, c.width, c.height, c.bmin, c.bmax, c.cs, c.ch))
    return {CookError::NativeFailure, {}};
  std::vector<unsigned char> areas(triangles.size(), RC_NULL_AREA);
  rcMarkWalkableTriangles(&context, c.walkableSlopeAngle, native_vertices.data(), vertex_count,
                          indices.data(), triangle_count, areas.data());
  if (!rcRasterizeTriangles(&context, native_vertices.data(), vertex_count, indices.data(),
                            areas.data(), triangle_count, *field, c.walkableClimb))
    return {CookError::NativeFailure, {}};
  rcFilterLowHangingWalkableObstacles(&context, c.walkableClimb, *field);
  rcFilterLedgeSpans(&context, c.walkableHeight, c.walkableClimb, *field);
  rcFilterWalkableLowHeightSpans(&context, c.walkableHeight, *field);
  if (!rcBuildCompactHeightfield(&context, c.walkableHeight, c.walkableClimb, *field, *compact))
    return {CookError::NativeFailure, {}};
  field.reset();
  if (!compact->spanCount)
    return {CookError::EmptySurface, {}};
  if (!rcErodeWalkableArea(&context, c.walkableRadius, *compact))
    return {CookError::NativeFailure, {}};
  if (std::ranges::none_of(std::span(compact->areas, static_cast<std::size_t>(compact->spanCount)),
                           [](auto area) { return area != RC_NULL_AREA; }))
    return {CookError::EmptySurface, {}};
  if (!rcBuildRegionsMonotone(&context, *compact, 0, 0, 0) ||
      !rcBuildContours(&context, *compact, c.maxSimplificationError, c.maxEdgeLen, *contours))
    return {CookError::NativeFailure, {}};
  if (!contours->nconts)
    return {CookError::EmptySurface, {}};
  if (!rcBuildPolyMesh(&context, *contours, c.maxVertsPerPoly, *mesh))
    return {CookError::NativeFailure, {}};
  if (!mesh->npolys || !mesh->nverts)
    return {CookError::EmptySurface, {}};
  if (mesh->npolys > static_cast<int>(ai::MaximumNavTileTriangles) ||
      mesh->nverts > static_cast<int>(ai::MaximumNavTileVertices))
    return {CookError::Capacity, {}};
  ai::NavMeshTile tile{key, {}, {}};
  tile.vertices.reserve(static_cast<std::size_t>(mesh->nverts));
  tile.triangles.reserve(static_cast<std::size_t>(mesh->npolys));
  for (int i = 0; i < mesh->nverts; ++i) {
    const auto at = static_cast<std::size_t>(i) * 3;
    tile.vertices.push_back({double(mesh->bmin[0]) + mesh->verts[at] * double(mesh->cs),
                             double(mesh->bmin[1]) + mesh->verts[at + 1] * double(mesh->ch),
                             double(mesh->bmin[2]) + mesh->verts[at + 2] * double(mesh->cs)});
  }
  for (int i = 0; i < mesh->npolys; ++i) {
    const auto at = static_cast<std::size_t>(i) * 6;
    std::array<std::uint16_t, 3> t{mesh->polys[at], mesh->polys[at + 1], mesh->polys[at + 2]};
    if (std::ranges::any_of(t, [&](auto n) { return n >= tile.vertices.size(); }))
      return {CookError::IncompatibleSurface, {}};
    const auto a = tile.vertices[t[0]], b = tile.vertices[t[1]], d = tile.vertices[t[2]];
    if ((b.x - a.x) * (d.z - a.z) - (b.z - a.z) * (d.x - a.x) < 0)
      std::swap(t[1], t[2]);
    tile.triangles.push_back(t);
  }
  // Existing NXNM and manifold/45-degree topology gates remain authoritative, not SDK success.
  const auto encoded = ai::EncodeNavMeshTile(tile);
  if (encoded.empty() || !ai::DecodeNavMeshTile(encoded))
    return {CookError::IncompatibleSurface, {}};
  ai::StreamedNavMesh validation;
  if (!validation.Publish(tile))
    return {CookError::IncompatibleTopology, {}};
  return {CookError::None, std::move(tile)};
}
} // namespace nexora::navmesh_cook
