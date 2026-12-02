#pragma once
#include "Nexora/TwoD/Scene.h"

namespace nexora::twod::detail {
[[nodiscard]] std::optional<SceneSorting>
CollectSceneSorting(const runtime::World &, runtime::Id, const std::map<runtime::Id, Sprite> &,
                    const std::map<runtime::Id, SortingGroupSettings> &);
}
