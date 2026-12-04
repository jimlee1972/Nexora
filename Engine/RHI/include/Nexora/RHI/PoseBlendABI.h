#pragma once
#include "Nexora/RHI/PoseBlendABI.inc"
#include "Nexora/RHI/PoseSamplingABI.h"
namespace nexora::rhi::pose_blend {
inline constexpr std::uint32_t InputWords = NEXORA_POSE_BLEND_INPUT_WORDS;
inline constexpr std::uint64_t InputBytes = std::uint64_t{InputWords} * 4;
} // namespace nexora::rhi::pose_blend
