#pragma once
#include "Nexora/RHI/PosePaletteABI.inc"
#include "Nexora/RHI/SkinningABI.h"
namespace nexora::rhi::pose_palette {
inline constexpr std::uint32_t MaximumDepth = NEXORA_PALETTE_MAX_DEPTH;
inline constexpr std::uint32_t InputWords = NEXORA_PALETTE_INPUT_WORDS;
inline constexpr std::uint64_t InputBytes = std::uint64_t{InputWords} * 4;
} // namespace nexora::rhi::pose_palette
