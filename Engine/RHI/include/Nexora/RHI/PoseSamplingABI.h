#pragma once
#include "Nexora/RHI/PoseSamplingABI.inc"
#include <cstdint>
namespace nexora::rhi::pose_sampling {
inline constexpr std::uint32_t MaximumJoints = NEXORA_POSE_MAX_JOINTS;
inline constexpr std::uint32_t InputWords = NEXORA_POSE_INPUT_WORDS;
inline constexpr std::uint32_t OutputWords = NEXORA_POSE_OUTPUT_WORDS;
inline constexpr std::uint64_t InputBytes = std::uint64_t{InputWords} * 4;
inline constexpr std::uint64_t OutputBytes = std::uint64_t{OutputWords} * 4;
} // namespace nexora::rhi::pose_sampling
