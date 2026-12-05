#pragma once
#include "Nexora/RHI/SkinningABI.inc"
#include <array>
#include <cstdint>
namespace nexora::rhi::skinning {
inline constexpr std::uint32_t MaximumVertices = NEXORA_SKIN_MAX_VERTICES;
inline constexpr std::uint32_t MaximumJoints = NEXORA_SKIN_MAX_JOINTS;
inline constexpr std::uint32_t InputWords = NEXORA_SKIN_INPUT_WORDS;
inline constexpr std::uint32_t OutputWords = NEXORA_SKIN_OUTPUT_WORDS;
inline constexpr std::uint64_t InputBytes = std::uint64_t{InputWords} * 4;
inline constexpr std::uint64_t OutputBytes = std::uint64_t{OutputWords} * 4;
template <class Handle>
[[nodiscard]] constexpr bool DistinctBindings(const std::array<Handle, 4> &buffers) noexcept {
  for (unsigned i = 0; i < 4; ++i)
    for (unsigned j = 0; j < i; ++j)
      if (buffers[i] == buffers[j])
        return false;
  return true;
}
} // namespace nexora::rhi::skinning
