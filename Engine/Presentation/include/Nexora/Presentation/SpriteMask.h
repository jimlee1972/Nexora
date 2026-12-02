#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace Nexora::Presentation {
inline constexpr std::uint32_t kMaximumSpriteMaskLayers = 8;
inline constexpr std::uint32_t kMaximumSpriteMaskStacks = 4096;
struct SpriteMaskLayer final {
  // Fragment pixel coordinates -> original Atlas UV; W stores the half-texel inset.
  std::array<float, 4> u{}, v{};
  std::array<float, 4> rectangle{0, 0, 1, 1};
  // Hard alpha cutoff, opacity, flags (exclude=1, soft alpha=2, nearest=4), reserved zero.
  std::array<float, 4> parameters{.5F, 1, 0, 0};
};
static_assert(sizeof(SpriteMaskLayer) == 64);
struct SpriteMaskStack final {
  std::uint32_t count{}, interaction{}; // None=0, inside=1, outside=2.
  std::array<SpriteMaskLayer, kMaximumSpriteMaskLayers> layers{};
  std::array<std::uint64_t, kMaximumSpriteMaskLayers> textures{};
};
struct SpriteMaskConstants final {
  std::array<std::uint32_t, 4> meta{};
  std::array<SpriteMaskLayer, kMaximumSpriteMaskLayers> layers{};
};
static_assert(sizeof(SpriteMaskConstants) == 528);
[[nodiscard]] inline bool ValidateSpriteMask(const SpriteMaskStack &stack) noexcept {
  if (stack.count > kMaximumSpriteMaskLayers || stack.interaction > 2 ||
      (!stack.interaction && stack.count))
    return false;
  for (unsigned i = 0; i < stack.count; ++i) {
    const auto &layer = stack.layers[i];
    if (!stack.textures[i])
      return false;
    for (const auto &row : {layer.u, layer.v}) {
      for (auto value : row)
        if (!std::isfinite(value) || std::abs(value) > 1e12F)
          return false;
      if (row[3] <= 0 || row[3] > .5F)
        return false;
    }
    for (auto value : layer.rectangle)
      if (!std::isfinite(value) || value < 0 || value > 1)
        return false;
    if (layer.rectangle[0] >= layer.rectangle[2] || layer.rectangle[1] >= layer.rectangle[3] ||
        2 * layer.u[3] > layer.rectangle[2] - layer.rectangle[0] + 1e-7F ||
        2 * layer.v[3] > layer.rectangle[3] - layer.rectangle[1] + 1e-7F)
      return false;
    for (auto value : layer.parameters)
      if (!std::isfinite(value))
        return false;
    if (layer.parameters[0] < 0 || layer.parameters[0] > 1 || layer.parameters[1] < 0 ||
        layer.parameters[1] > 1 || layer.parameters[2] < 0 || layer.parameters[2] > 7 ||
        layer.parameters[2] != std::floor(layer.parameters[2]) || layer.parameters[3] != 0)
      return false;
  }
  return true;
}
[[nodiscard]] inline SpriteMaskConstants SpriteMaskUniform(const SpriteMaskStack *stack) noexcept {
  SpriteMaskConstants value;
  if (stack) {
    value.meta = {stack->count, stack->interaction, 0, 0};
    value.layers = stack->layers;
  }
  return value;
}
} // namespace Nexora::Presentation
