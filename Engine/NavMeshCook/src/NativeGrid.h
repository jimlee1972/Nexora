#pragma once
#include "Nexora/NavMeshCook/Cook.h"

namespace nexora::navmesh_cook::detail {
struct NativeGrid final {
  std::array<double, 3> origin{}, step{};
  std::array<unsigned, 3> cells{};
};
// Reuses the exact native admission/narrowing policy; no SDK types escape this private boundary.
std::optional<NativeGrid> GridFor(const CookProfile &profile);
} // namespace nexora::navmesh_cook::detail
