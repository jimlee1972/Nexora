#pragma once
#include "Nexora/AI/NavMeshStreaming.h"

#if defined(NEXORA_NAVMESH_COOK_STATIC)
#define NEXORA_NAVMESH_COOK_API
#elif defined(_WIN32)
#if defined(NEXORA_NAVMESH_COOK_EXPORTS)
#define NEXORA_NAVMESH_COOK_API __declspec(dllexport)
#else
#define NEXORA_NAVMESH_COOK_API __declspec(dllimport)
#endif
#else
#define NEXORA_NAVMESH_COOK_API __attribute__((visibility("default")))
#endif

namespace nexora::navmesh_cook {
inline constexpr std::size_t MaximumInputVertices = 4096, MaximumInputTriangles = 4096;
inline constexpr unsigned MaximumGridSide = 128, MaximumHeightCells = 256;
inline constexpr std::size_t MaximumAtlasTiles = ai::MaximumResidentNavTiles;
struct CookProfile final {
  ai::Vec3 minimum{0, -1, 0}, maximum{16, 6, 16};
  float cell_size{.25F}, cell_height{.1F};
  float agent_height{1.8F}, agent_radius{.25F}, maximum_climb{.2F}, maximum_slope{40};
};
enum class CookError : std::uint8_t {
  None,
  InvalidInput,
  InvalidProfile,
  EmptySurface,
  NativeFailure,
  Capacity,
  IncompatibleSurface,
  IncompatibleTopology
};
struct CookResult final {
  CookError error{CookError::InvalidInput};
  std::optional<ai::NavMeshTile> tile;
};
// Synchronous bounded single-domain Recast bake. Borrowed inputs need only outlive this call;
// output owns NXNM-compatible triangles. No global allocator changes, I/O, jobs, callbacks or live
// mesh publication. Standard allocation exceptions may propagate; errors contain no partial tile.
[[nodiscard]] NEXORA_NAVMESH_COOK_API CookResult
Cook(ai::NavMeshTileKey key, std::span<const ai::Vec3> vertices,
     std::span<const std::array<std::uint32_t, 3>> triangles, const CookProfile &profile = {});

struct CookAtlasResult final {
  CookError error{CookError::InvalidInput};
  std::vector<ai::NavMeshTile> tiles;
  std::vector<ai::NavMeshTileKey> empty_cells;
};
// One existing bounded Cook domain, cut into a row-major X/Z grid (1..8 per axis, <=32 cells).
// Keys are unique valid tile IDs; grid divisions must align to whole native voxels. Exact lattice
// clipping preserves shared 3D endpoints. No independent Recast borders or larger cook domain.
// Success owns every nonempty tile and identifies empty cells; failure returns no partial batch.
[[nodiscard]] NEXORA_NAVMESH_COOK_API CookAtlasResult
CookAtlas(std::span<const ai::NavMeshTileKey> keys, unsigned columns, unsigned rows,
          std::span<const ai::Vec3> vertices,
          std::span<const std::array<std::uint32_t, 3>> triangles, const CookProfile &profile = {});
} // namespace nexora::navmesh_cook
