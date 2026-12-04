#pragma once
#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/RHI/Device.h"
#include "Nexora/RHI/SkinningABI.h"
#include <memory>
#if defined(NEXORA_GPU_SKINNING_STATIC)
#define NEXORA_GPU_SKINNING_API
#elif defined(_WIN32)
#if defined(NEXORA_GPU_SKINNING_EXPORTS)
#define NEXORA_GPU_SKINNING_API __declspec(dllexport)
#else
#define NEXORA_GPU_SKINNING_API __declspec(dllimport)
#endif
#else
#define NEXORA_GPU_SKINNING_API __attribute__((visibility("default")))
#endif
namespace nexora::gpu_skinning {
struct SkinVertex final {
  std::array<float, 3> position{}, normal{0, 0, 1};
  std::array<std::uint32_t, 4> joints{};
  std::array<float, 4> weights{1, 0, 0, 0};
};
// Immutable owning native-upload packet. Copy owns bytes; moved-from packets cannot dispatch.
class NEXORA_GPU_SKINNING_API PackedSkinning final {
public:
  [[nodiscard]] std::span<const std::uint32_t> Words() const noexcept { return words_; }
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t VertexCount() const noexcept { return vertices_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }

private:
  PackedSkinning() = default;
  std::vector<std::uint32_t> words_;
  std::uint64_t skeleton_{};
  std::uint32_t vertices_{}, joints_{};
  friend NEXORA_GPU_SKINNING_API std::optional<PackedSkinning>
  Pack(std::uint64_t, std::span<const SkinVertex>, const animation::CharacterPoseFrame &);
};
// Accepts finite affine matrices and four normalized nonnegative weights per vertex. No pose
// sampling/root-motion/event authority. All source bytes may be released after this call.
[[nodiscard]] NEXORA_GPU_SKINNING_API std::optional<PackedSkinning>
Pack(std::uint64_t skeleton, std::span<const SkinVertex> vertices,
     const animation::CharacterPoseFrame &frame);
class NEXORA_GPU_SKINNING_API SkinnedMesh final {
public:
  ~SkinnedMesh();
  SkinnedMesh(const SkinnedMesh &) = delete;
  SkinnedMesh &operator=(const SkinnedMesh &) = delete;
  [[nodiscard]] rhi::BufferHandle Buffer() const noexcept;
  [[nodiscard]] std::uint32_t VertexCount() const noexcept;
  [[nodiscard]] std::uint64_t Skeleton() const noexcept;
  [[nodiscard]] std::uint64_t Submission() const noexcept;
  [[nodiscard]] bool Ready() const noexcept;
  // Must be called for every later submitted consumer of Buffer(), on the same device.
  // Only actual positive same-device submission values; keep this owner alive while recording.
  bool RetainUntil(std::uint64_t submission) noexcept;
  static constexpr std::uint32_t VertexOffset = NEXORA_SKIN_OUTPUT_HEADER_WORDS * 4;
  static constexpr std::uint32_t VertexStride = NEXORA_SKIN_OUTPUT_VERTEX_WORDS * 4;

private:
  struct Implementation;
  explicit SkinnedMesh(std::unique_ptr<Implementation>);
  std::unique_ptr<Implementation> implementation_;
  friend class SkinningPass;
};
// Borrows a healthy native device, which outlives this pass and every returned mesh. Caller-
// serialized, synchronous by default; explicit owned mode may return pending work. Retirement may
// wait and collect native commands before freeing assets. Validation cannot emulate it.
class NEXORA_GPU_SKINNING_API SkinningPass final {
public:
  explicit SkinningPass(rhi::Device &device);
  ~SkinningPass();
  SkinningPass(const SkinningPass &) = delete;
  SkinningPass &operator=(const SkinningPass &) = delete;
  [[nodiscard]] std::unique_ptr<SkinnedMesh> Dispatch(const PackedSkinning &packet);

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::gpu_skinning
