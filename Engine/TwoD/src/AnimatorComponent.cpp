#include "Nexora/TwoD/AnimatorComponent.h"
#include "Nexora/Runtime/GameAnimatorComponent.h"
#include <algorithm>
namespace nexora::twod {
std::vector<AssetId> AnimationGraphClips(const AnimationGraph &graph) {
  if (!ValidateAnimationGraph(graph))
    return {};
  std::vector<AssetId> clips;
  for (const auto &state : graph.states)
    clips.push_back(state.clip.id);
  std::ranges::sort(
      clips, [](auto a, auto b) { return a.high != b.high ? a.high < b.high : a.low < b.low; });
  clips.erase(std::unique(clips.begin(), clips.end()), clips.end());
  return clips;
}
Bytes EncodeAnimatorComponent(const AnimationGraph &graph) {
  const auto bytes = EncodeAnimationGraph(graph);
  return bytes.empty() ? Bytes{} : runtime::EncodeGameAnimator2D(AnimationGraphClips(graph), bytes);
}
std::optional<AnimationGraph>
DecodeAnimatorComponent(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes,
                        const std::function<std::shared_ptr<const Clip>(AssetId)> &clips) {
  const auto view = runtime::ReadGameAnimator2D(type, name, bytes);
  if (!view)
    return {};
  auto graph = DecodeAnimationGraph(view->graph);
  if (!graph || AnimationGraphClips(*graph) != view->clips)
    return {};
  if (clips)
    for (auto &state : graph->states) {
      const auto clip = clips(state.clip.id);
      if (!clip || clip->id != state.clip.id || !ValidateClip(*clip))
        return {};
      state.clip = *clip;
    }
  return ValidateAnimationGraph(*graph) ? graph : std::nullopt;
}
} // namespace nexora::twod
