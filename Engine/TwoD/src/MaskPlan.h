#pragma once
#include "Nexora/TwoD/Scene.h"
#include <map>
namespace nexora::twod::detail {
[[nodiscard]] std::optional<SceneSpriteMasks>
CollectSceneMasks(const runtime::World &, runtime::Id, const std::map<runtime::Id, Sprite> &,
                  const std::map<runtime::Id, SpriteMaskSettings> &);
struct MaskPlan final {
  struct Stack {
    SpriteMaskInteraction interaction;
    std::vector<runtime::Id> chain;
  };
  std::map<runtime::Id, SpriteMaskInstance> masks;
  std::vector<Stack> stacks;
  std::map<std::uint64_t, std::size_t> members;
};
[[nodiscard]] std::optional<MaskPlan> PrepareSpriteMasks(const SpriteMasks &,
                                                         std::span<const SpriteInstance>);
[[nodiscard]] std::optional<
    std::vector<std::shared_ptr<const Nexora::Presentation::SpriteMaskStack>>>
ResolveSpriteMasks(const MaskPlan &, const Camera &,
                   const std::function<const AtlasBinding *(AssetId)> &,
                   const SpriteAssetResolver &);
} // namespace nexora::twod::detail
