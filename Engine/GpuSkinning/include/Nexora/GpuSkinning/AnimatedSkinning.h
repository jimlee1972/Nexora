#pragma once
#include "Nexora/GpuSkinning/AdditivePose.h"
#include "Nexora/GpuSkinning/PoseBlending.h"
#include "Nexora/GpuSkinning/PoseSampling.h"
#include "Nexora/RHI/PosePaletteABI.h"
namespace nexora::gpu_skinning {
class NEXORA_GPU_SKINNING_API PackedAnimatedMesh final {
public:
  [[nodiscard]] std::span<const std::uint32_t> Words() const noexcept { return words_; }
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }
  [[nodiscard]] std::uint32_t VertexCount() const noexcept { return vertices_; }

private:
  PackedAnimatedMesh() = default;
  std::vector<std::uint32_t> words_;
  std::uint64_t skeleton_{};
  std::uint32_t joints_{}, vertices_{};
  friend NEXORA_GPU_SKINNING_API std::optional<PackedAnimatedMesh>
  PackAnimatedMesh(std::uint64_t, std::span<const std::int32_t>, std::span<const math::Matrix4>,
                   std::span<const SkinVertex>, math::Vector3);
};
// Owns validated topological parents, affine inverse binds and canonicalized vertex inputs.
// Root translation replaces sampled root translation, matching CharacterPoseRuntime in-place
// policy.
[[nodiscard]] NEXORA_GPU_SKINNING_API std::optional<PackedAnimatedMesh>
PackAnimatedMesh(std::uint64_t skeleton, std::span<const std::int32_t> parents,
                 std::span<const math::Matrix4> inverse_bind, std::span<const SkinVertex> vertices,
                 math::Vector3 root_translation = {});
class NEXORA_GPU_SKINNING_API AnimatedMesh final {
public:
  ~AnimatedMesh();
  AnimatedMesh(const AnimatedMesh &) = delete;
  AnimatedMesh &operator=(const AnimatedMesh &) = delete;
  [[nodiscard]] rhi::BufferHandle Buffer() const noexcept;
  [[nodiscard]] rhi::BufferHandle PoseBuffer() const noexcept;
  [[nodiscard]] rhi::BufferHandle PaletteBuffer() const noexcept;
  [[nodiscard]] std::uint64_t Skeleton() const noexcept;
  [[nodiscard]] std::uint32_t JointCount() const noexcept;
  [[nodiscard]] std::uint32_t VertexCount() const noexcept;
  [[nodiscard]] double Frame() const noexcept;
  [[nodiscard]] std::optional<PoseBlendFrameInfo> Blend() const noexcept;
  [[nodiscard]] std::optional<AdditivePoseFrameInfo> Additive() const noexcept;
  [[nodiscard]] std::uint64_t Submission() const noexcept;
  [[nodiscard]] bool Ready() const noexcept;
  // Every later same-device GPU consumer of any borrowed buffer must retain the actual fence.
  bool RetainUntil(std::uint64_t submission) noexcept;
  static constexpr std::uint32_t VertexOffset = SkinnedMesh::VertexOffset;
  static constexpr std::uint32_t VertexStride = SkinnedMesh::VertexStride;

private:
  struct Implementation;
  explicit AnimatedMesh(std::unique_ptr<Implementation>);
  std::unique_ptr<Implementation> implementation_;
  friend class AnimatedSkinningPass;
};
// Single dispatch: three GPU stages/two buffer dependencies. Blended dispatch: five/four.
// No production readback or CPU pose/palette/deformation; device/code outlive every pass/result.
class NEXORA_GPU_SKINNING_API AnimatedSkinningPass final {
public:
  explicit AnimatedSkinningPass(rhi::Device &device);
  ~AnimatedSkinningPass();
  AnimatedSkinningPass(const AnimatedSkinningPass &) = delete;
  AnimatedSkinningPass &operator=(const AnimatedSkinningPass &) = delete;
  [[nodiscard]] std::unique_ptr<AnimatedMesh> Dispatch(const PackedAnimatedMesh &mesh,
                                                       const PackedPoseSampling &pose);

  [[nodiscard]] std::unique_ptr<AnimatedMesh> DispatchBlended(const PackedAnimatedMesh &mesh,
                                                              const PackedPoseSampling &primary,
                                                              const PackedPoseSampling &secondary,
                                                              const PackedPoseBlend &blend);

  [[nodiscard]] std::unique_ptr<AnimatedMesh> DispatchAdditive(const PackedAnimatedMesh &mesh,
                                                               const PackedPoseSampling &base,
                                                               const PackedPoseSampling &overlay,
                                                               const PackedAdditivePose &additive);

private:
  [[nodiscard]] std::unique_ptr<AnimatedMesh>
  DispatchInternal(const PackedAnimatedMesh &, const PackedPoseSampling &,
                   const PackedPoseSampling *, const PackedPoseBlend *, const PackedAdditivePose *);
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::gpu_skinning
