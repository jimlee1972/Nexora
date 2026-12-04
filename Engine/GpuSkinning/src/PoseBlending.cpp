#include "Nexora/GpuSkinning/PoseBlending.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace nexora::gpu_skinning {
std::optional<PackedPoseBlend> PackPoseBlend(std::uint64_t skeleton, std::span<const float> mask,
                                             float factor) {
  auto weight = [](float value) { return std::isfinite(value) && value >= 0 && value <= 1; };
  if (!skeleton || mask.empty() || mask.size() > rhi::pose_sampling::MaximumJoints ||
      !weight(factor) || !std::ranges::all_of(mask, weight))
    return std::nullopt;
  PackedPoseBlend result;
  result.words_.resize(rhi::pose_blend::InputWords);
  result.skeleton_ = skeleton;
  result.joints_ = std::uint32_t(mask.size());
  result.factor_ = factor == 0 ? 0.F : factor;
  const std::array<std::uint32_t, 8> header{NEXORA_POSE_BLEND_MAGIC,
                                            NEXORA_POSE_BLEND_ABI_VERSION,
                                            result.joints_,
                                            rhi::pose_blend::InputWords,
                                            rhi::pose_sampling::OutputWords,
                                            std::bit_cast<std::uint32_t>(result.factor_),
                                            0,
                                            0};
  std::ranges::copy(header, result.words_.begin());
  for (std::size_t j = 0; j < mask.size(); ++j)
    result.words_[NEXORA_POSE_BLEND_HEADER_WORDS + j] =
        std::bit_cast<std::uint32_t>(mask[j] == 0 ? 0.F : mask[j]);
  return result;
}
} // namespace nexora::gpu_skinning
