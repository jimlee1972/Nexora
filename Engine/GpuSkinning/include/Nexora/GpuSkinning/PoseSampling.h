#pragma once
#include "Nexora/Animation/Pose.h"
#include "Nexora/GpuSkinning/Skinning.h"
#include "Nexora/RHI/PoseSamplingABI.h"
namespace nexora::gpu_skinning {
// Selects two compressed NPS1 samples, without CPU TRS decoding/interpolation. Owns upload bytes.
class NEXORA_GPU_SKINNING_API PackedPoseSampling final {
public:
  [[nodiscard]] std::span<const std::uint32_t> Words() const noexcept { return words_; }
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }
  [[nodiscard]] double Frame() const noexcept { return frame_; }

private:
  PackedPoseSampling() = default;
  std::vector<std::uint32_t> words_;
  std::uint64_t skeleton_{};
  std::uint32_t joints_{};
  double frame_{};
  friend NEXORA_GPU_SKINNING_API std::optional<PackedPoseSampling>
  PackPose(std::uint64_t, const animation::AnimationPoseStorage &, double);
};
[[nodiscard]] NEXORA_GPU_SKINNING_API std::optional<PackedPoseSampling>
PackPose(std::uint64_t skeleton, const animation::AnimationPoseStorage &storage, double frame);
// Owning local TRS output; no hierarchy, inverse bind, root motion or actor authority.
class NEXORA_GPU_SKINNING_API SampledPose final {
public:
  ~SampledPose();
  SampledPose(const SampledPose &) = delete;
  SampledPose &operator=(const SampledPose &) = delete;
  [[nodiscard]] rhi::BufferHandle Buffer() const noexcept;
  [[nodiscard]] std::uint32_t JointCount() const noexcept;
  [[nodiscard]] std::uint64_t Skeleton() const noexcept;
  [[nodiscard]] double Frame() const noexcept;
  [[nodiscard]] std::uint64_t Submission() const noexcept;
  [[nodiscard]] bool Ready() const noexcept;
  bool RetainUntil(std::uint64_t submission) noexcept;
  static constexpr std::uint32_t JointOffset = NEXORA_POSE_OUTPUT_HEADER_WORDS * 4;
  static constexpr std::uint32_t JointStride = NEXORA_POSE_OUTPUT_JOINT_WORDS * 4;

private:
  struct Implementation;
  explicit SampledPose(std::unique_ptr<Implementation>);
  std::unique_ptr<Implementation> implementation_;
  friend class PoseSamplingPass;
};
// Borrows a healthy implemented native compute device. Same serialization/retirement contract as
// SkinningPass; production dispatch does not read back. Device/code outlive every pass/result.
class NEXORA_GPU_SKINNING_API PoseSamplingPass final {
public:
  explicit PoseSamplingPass(rhi::Device &device);
  ~PoseSamplingPass();
  PoseSamplingPass(const PoseSamplingPass &) = delete;
  PoseSamplingPass &operator=(const PoseSamplingPass &) = delete;
  [[nodiscard]] std::unique_ptr<SampledPose> Dispatch(const PackedPoseSampling &packet);

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::gpu_skinning
