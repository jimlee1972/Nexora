#pragma once
#include "Nexora/GpuSkinning/PoseSampling.h"
#include "Nexora/RHI/PoseAdditiveABI.inc"
namespace nexora::gpu_skinning {
class NEXORA_GPU_SKINNING_API PackedAdditivePose final {
public:
  [[nodiscard]] std::span<const std::uint32_t> Words() const noexcept { return words_; }
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }
  [[nodiscard]] float Factor() const noexcept { return factor_; }

private:
  PackedAdditivePose() = default;
  std::vector<std::uint32_t> words_;
  std::uint64_t skeleton_{};
  std::uint32_t joints_{};
  float factor_{};
  friend NEXORA_GPU_SKINNING_API std::optional<PackedAdditivePose>
  PackAdditivePose(std::uint64_t, std::span<const animation::JointPose>, std::span<const float>,
                   float);
};
// Owns one reference local pose and per-joint masks, in the existing GPU numeric envelope.
// Empty masks mean all ones; factor/masks are finite [0,1]. No CPU sampling or clocks.
[[nodiscard]] NEXORA_GPU_SKINNING_API std::optional<PackedAdditivePose>
PackAdditivePose(std::uint64_t skeleton, std::span<const animation::JointPose> reference,
                 std::span<const float> mask = {}, float factor = 1);
struct AdditivePoseFrameInfo final {
  double overlay_frame{};
  float factor{};
};
} // namespace nexora::gpu_skinning
