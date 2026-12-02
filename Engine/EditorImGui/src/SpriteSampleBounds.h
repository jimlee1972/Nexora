#pragma once
#include <array>
#include <cmath>
#include <cstring>
#include <imgui.h>
#include <optional>
namespace nexora::editor::imgui::detail {
// Encoded metadata only. Native flattening consumes the owned bytes; no callback executes.
inline void SpriteSampleBoundsCallback(const ImDrawList *, const ImDrawCmd *) {}
inline std::optional<std::array<float, 4>> ReadSpriteSampleBounds(const ImDrawCmd &command) {
  if (command.UserCallback != SpriteSampleBoundsCallback ||
      command.UserCallbackDataSize != sizeof(std::array<float, 4>) || !command.UserCallbackData)
    return {};
  std::array<float, 4> bounds{};
  std::memcpy(bounds.data(), command.UserCallbackData, sizeof(bounds));
  for (float value : bounds)
    if (!std::isfinite(value) || value < 0 || value > 1)
      return {};
  if (bounds[0] > bounds[2] || bounds[1] > bounds[3])
    return {};
  return bounds;
}
} // namespace nexora::editor::imgui::detail
