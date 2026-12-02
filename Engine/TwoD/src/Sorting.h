#pragma once
#include "Nexora/TwoD/Scene.h"

namespace nexora::twod::detail {
// One rank per original instance, computed before invoking external resolvers.
std::optional<std::vector<std::size_t>> SpriteSortRanks(std::span<const SpriteInstance>,
                                                        const SpriteSorting &);
} // namespace nexora::twod::detail
