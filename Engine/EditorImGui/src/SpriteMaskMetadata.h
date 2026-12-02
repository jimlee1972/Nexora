#pragma once
#include "Nexora/Presentation/SpriteMask.h"
#include <cstring>
#include <imgui.h>
#include <optional>
namespace nexora::editor::imgui::detail {
// Private owning draw-list metadata. Flattening reads bytes and never executes this callback.
inline void SpriteMaskCallback(const ImDrawList *, const ImDrawCmd *) {}
inline std::optional<Nexora::Presentation::SpriteMaskStack>
ReadSpriteMask(const ImDrawCmd &command) {
  using Nexora::Presentation::SpriteMaskStack;
  if (command.UserCallback != SpriteMaskCallback ||
      command.UserCallbackDataSize != sizeof(SpriteMaskStack) || !command.UserCallbackData)
    return {};
  SpriteMaskStack stack;
  std::memcpy(&stack, command.UserCallbackData, sizeof(stack));
  return Nexora::Presentation::ValidateSpriteMask(stack) ? std::optional(stack) : std::nullopt;
}
} // namespace nexora::editor::imgui::detail
