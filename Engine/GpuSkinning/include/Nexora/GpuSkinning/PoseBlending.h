#pragma once
#include "Nexora/GpuSkinning/PoseSampling.h"
#include "Nexora/RHI/PoseBlendABI.h"
namespace nexora::gpu_skinning {
class NEXORA_GPU_SKINNING_API PackedPoseBlend final {
public:
  [[nodiscard]] std::span<const std::uint32_t> Words() const noexcept { return words_; }
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }
  [[nodiscard]] float Factor() const noexcept { return factor_; }

private:
  PackedPoseBlend() = default;
  std::vector<std::uint32_t> words_;
  std::uint64_t skeleton_{};
  std::uint32_t joints_{};
  float factor_{};
  friend NEXORA_GPU_SKINNING_API std::optional<PackedPoseBlend>
  PackPoseBlend(std::uint64_t, std::span<const float>, float);
};
// Owns1..256 finite per-joint masks and a finite factor in[0,1]. No pose/clock/actor work.
[[nodiscard]] NEXORA_GPU_SKINNING_API std::optional<PackedPoseBlend>
PackPoseBlend(std::uint64_t skeleton, std::span<const float> mask, float factor = 1);
struct PoseBlendFrameInfo final {
  double secondary_frame{};
  float factor{};
};
} // namespace nexora::gpu_skinning
