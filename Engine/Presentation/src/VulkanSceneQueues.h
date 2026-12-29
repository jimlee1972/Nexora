#pragma once
#include <cstdint>
#include <span>
namespace Nexora::Presentation::detail {
struct SurfaceQueueFamily {
  std::uint32_t count{};
  bool graphics{}, compute{}, transfer{};
};
struct SurfaceQueue {
  std::uint32_t family{}, index{};
  bool operator==(const SurfaceQueue &) const = default;
};
struct SceneQueues {
  SurfaceQueue graphics, compute, copy;
};
// Start with the present family. Prefer a compute-only family, then a spare
// universal queue. Transfer can share compute when only two queues exist.
inline SceneQueues SelectSceneQueues(std::span<const SurfaceQueueFamily> families,
                                     std::uint32_t present, bool skin) noexcept {
  const SurfaceQueue graphics{present, 0};
  SceneQueues selected{graphics, graphics, graphics};
  if (skin) {
    int best = 0;
    for (std::uint32_t i = 0; i < families.size(); ++i) {
      const auto &f = families[i];
      const std::uint32_t index = i == present ? 1 : 0;
      if (!f.compute || f.count <= index)
        continue;
      const int score = !f.graphics ? 3 : i == present ? 2 : 1;
      if (score > best) {
        selected.compute = {i, index};
        best = score;
      }
    }
  }
  int best = 0;
  for (std::uint32_t i = 0; i < families.size(); ++i) {
    const auto &f = families[i];
    if (!f.transfer && !f.compute && !f.graphics)
      continue;
    std::uint32_t index = i == present ? 1 : 0;
    if (selected.compute == SurfaceQueue{i, index})
      ++index;
    if (f.count <= index)
      continue;
    const int score = !f.graphics ? (!f.compute ? 4 : 3) : i == present ? 2 : 1;
    if (score > best) {
      selected.copy = {i, index};
      best = score;
    }
  }
  if (!best)
    selected.copy = selected.compute;
  return selected;
}
} // namespace Nexora::Presentation::detail
