#include "Nexora/GpuSkinning/AnimatedSkinning.h"
#include "Nexora/RHI/Capabilities.h"
#include "VertexPacking.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
namespace nexora::gpu_skinning {
namespace {
bool Scalar(float v) { return std::isfinite(v) && std::abs(v) <= 1e6F; }
struct Pipelines final {
  rhi::Device *device;
  std::array<rhi::PipelineHandle, 5> handles{};
  explicit Pipelines(rhi::Device &d) : device(&d) {}
  ~Pipelines() {
    for (auto h : handles)
      if (h.generation)
        device->DestroyPipeline(h);
  }
};
} // namespace
std::optional<PackedAnimatedMesh> PackAnimatedMesh(std::uint64_t skeleton,
                                                   std::span<const std::int32_t> parents,
                                                   std::span<const math::Matrix4> inverse,
                                                   std::span<const SkinVertex> vertices,
                                                   math::Vector3 root) {
  const auto count = parents.size();
  if (!skeleton || !count || count > rhi::skinning::MaximumJoints || inverse.size() != count ||
      parents[0] != -1 || !Scalar(root.x) || !Scalar(root.y) || !Scalar(root.z))
    return std::nullopt;
  PackedAnimatedMesh result;
  result.words_.resize(rhi::pose_palette::InputWords);
  result.skeleton_ = skeleton;
  result.joints_ = std::uint32_t(count);
  result.vertices_ = std::uint32_t(vertices.size());
  const std::array<std::uint32_t, 8> header{NEXORA_PALETTE_INPUT_MAGIC,
                                            NEXORA_PALETTE_ABI_VERSION,
                                            result.joints_,
                                            result.vertices_,
                                            rhi::pose_palette::InputWords,
                                            rhi::skinning::InputWords,
                                            rhi::pose_sampling::OutputWords,
                                            0};
  std::ranges::copy(header, result.words_.begin());
  auto put = [&](std::size_t at, float value) {
    result.words_[at] = std::bit_cast<std::uint32_t>(value == 0 ? 0.F : value);
  };
  put(8, root.x);
  put(9, root.y);
  put(10, root.z);
  std::array<std::uint32_t, rhi::skinning::MaximumJoints> depth{};
  for (std::size_t j = 0; j < count; ++j) {
    if (j && (parents[j] < 0 || std::size_t(parents[j]) >= j))
      return std::nullopt;
    depth[j] = j ? depth[std::size_t(parents[j])] + 1 : 1;
    if (depth[j] > rhi::pose_palette::MaximumDepth)
      return std::nullopt;
    const auto &m = inverse[j].values;
    if (!std::ranges::all_of(m, Scalar) || m[12] != 0 || m[13] != 0 || m[14] != 0 || m[15] != 1)
      return std::nullopt;
    const double determinant = double(m[0]) * (double(m[5]) * m[10] - double(m[6]) * m[9]) -
                               double(m[1]) * (double(m[4]) * m[10] - double(m[6]) * m[8]) +
                               double(m[2]) * (double(m[4]) * m[9] - double(m[5]) * m[8]);
    if (!std::isfinite(determinant) || determinant == 0)
      return std::nullopt;
    const auto at = NEXORA_PALETTE_HEADER_WORDS + j * NEXORA_PALETTE_JOINT_WORDS;
    result.words_[at] = std::bit_cast<std::uint32_t>(parents[j]);
    for (unsigned n = 0; n < 16; ++n)
      put(at + 4 + n, m[n]);
  }
  if (!detail::PackVertices(vertices, count, result.words_, NEXORA_PALETTE_VERTEX_OFFSET))
    return std::nullopt;
  return result;
}
struct AnimatedSkinningPass::Implementation final {
  std::shared_ptr<Pipelines> state;
};
struct AnimatedMesh::Implementation final {
  std::shared_ptr<Pipelines> state;
  std::array<rhi::BufferHandle, 11> buffers{};
  std::uint64_t skeleton{}, submitted{}, retire{};
  std::uint32_t joints{}, vertices{};
  double frame{};
  std::optional<PoseBlendFrameInfo> blend{};
  std::optional<AdditivePoseFrameInfo> additive{};
  ~Implementation() {
    auto &d = *state->device;
    if (retire && d.CompletedSubmissionValue() < retire)
      d.WaitForSubmission(retire);
    if (retire)
      d.CollectCompletedSubmissions();
    for (auto b : buffers)
      if (b.generation)
        d.DestroyBuffer(b);
  }
};
AnimatedSkinningPass::AnimatedSkinningPass(rhi::Device &device) {
  const auto caps = device.Capabilities();
  rhi::GraphicsRequirements requirements;
  requirements.minimum_tiers[std::size_t(rhi::GraphicsFeature::Compute)] = {1, 0};
  if (caps.validation_only || caps.backend == rhi::Backend::Null ||
      !rhi::CheckGraphicsRequirements(caps, requirements).Succeeded())
    throw std::invalid_argument("animated skinning requires implemented native compute");
  implementation_ = std::make_unique<Implementation>();
  implementation_->state = std::make_shared<Pipelines>(device);
  constexpr std::array variants{rhi::ComputeShaderVariant::CompressedPoseSampling,
                                rhi::ComputeShaderVariant::PoseHierarchyPalette,
                                rhi::ComputeShaderVariant::LinearBlendSkinning};
  for (unsigned n = 0; n < 3; ++n) {
    rhi::PipelineDescriptor desc{0x4e58504100010001ULL + n, 0x4e58504100010011ULL + n,
                                 rhi::TextureFormat::Rgba8Unorm, "animated skinning stage",
                                 rhi::PipelineType::Compute};
    desc.compute_shader = variants[n];
    desc.graphics_requirements = requirements;
    implementation_->state->handles[n] = device.CreatePipeline(desc);
  }
}
AnimatedSkinningPass::~AnimatedSkinningPass() = default;
std::unique_ptr<AnimatedMesh> AnimatedSkinningPass::Dispatch(const PackedAnimatedMesh &mesh,
                                                             const PackedPoseSampling &pose) {
  return DispatchInternal(mesh, pose, nullptr, nullptr, nullptr);
}
std::unique_ptr<AnimatedMesh> AnimatedSkinningPass::DispatchBlended(
    const PackedAnimatedMesh &mesh, const PackedPoseSampling &primary,
    const PackedPoseSampling &secondary, const PackedPoseBlend &blend) {
  return DispatchInternal(mesh, primary, &secondary, &blend, nullptr);
}
std::unique_ptr<AnimatedMesh> AnimatedSkinningPass::DispatchAdditive(
    const PackedAnimatedMesh &mesh, const PackedPoseSampling &base,
    const PackedPoseSampling &overlay, const PackedAdditivePose &additive) {
  return DispatchInternal(mesh, base, &overlay, nullptr, &additive);
}
std::unique_ptr<AnimatedMesh> AnimatedSkinningPass::DispatchInternal(
    const PackedAnimatedMesh &mesh, const PackedPoseSampling &pose,
    const PackedPoseSampling *secondary, const PackedPoseBlend *blend,
    const PackedAdditivePose *additive) {
  if (mesh.Words().size() != rhi::pose_palette::InputWords ||
      pose.Words().size() != rhi::pose_sampling::InputWords || !mesh.Skeleton() ||
      mesh.Skeleton() != pose.Skeleton() || !mesh.JointCount() ||
      mesh.JointCount() != pose.JointCount() || !mesh.VertexCount() ||
      mesh.VertexCount() > rhi::skinning::MaximumVertices)
    throw std::invalid_argument("invalid or mismatched animated mesh/pose packet");
  if (secondary && (secondary->Words().size() != rhi::pose_sampling::InputWords ||
                    (blend ? blend->Words().size() != rhi::pose_blend::InputWords
                           : additive->Words().size() != NEXORA_POSE_ADDITIVE_INPUT_WORDS) ||
                    secondary->Skeleton() != mesh.Skeleton() ||
                    (blend ? blend->Skeleton() : additive->Skeleton()) != mesh.Skeleton() ||
                    secondary->JointCount() != mesh.JointCount() ||
                    (blend ? blend->JointCount() : additive->JointCount()) != mesh.JointCount()))
    throw std::invalid_argument("invalid or mismatched secondary pose/blend packet");
  // Existing single-clip dispatch never requests the optional fourth shader artifact.
  const unsigned combination_pipeline = additive ? 4U : 3U;
  if (secondary && !implementation_->state->handles[combination_pipeline].generation) {
    rhi::PipelineDescriptor desc{additive ? 0x4e58504400010001ULL : 0x4e58504200010001ULL,
                                 additive ? 0x4e58504400010011ULL : 0x4e58504200010011ULL,
                                 rhi::TextureFormat::Rgba8Unorm, "masked pose blend",
                                 rhi::PipelineType::Compute};
    desc.compute_shader = additive ? rhi::ComputeShaderVariant::PoseMaskedAdditive
                                   : rhi::ComputeShaderVariant::PoseMaskedBlend;
    implementation_->state->handles[combination_pipeline] =
        implementation_->state->device->CreatePipeline(desc);
  }
  auto work = std::make_unique<AnimatedMesh::Implementation>();
  work->state = implementation_->state;
  work->skeleton = mesh.Skeleton();
  work->joints = mesh.JointCount();
  work->vertices = mesh.VertexCount();
  work->frame = pose.Frame();
  if (blend)
    work->blend = PoseBlendFrameInfo{secondary->Frame(), blend->Factor()};
  if (additive)
    work->additive = AdditivePoseFrameInfo{secondary->Frame(), additive->Factor()};
  auto &d = *work->state->device;
  constexpr unsigned guard = 16;
  constexpr std::uint32_t sentinel = 0xcdcdcdcdU;
  const std::array<std::uint64_t, 11> sizes{
      rhi::pose_sampling::InputBytes,
      rhi::pose_sampling::OutputBytes + guard * 4,
      rhi::pose_palette::InputBytes,
      rhi::skinning::InputBytes + guard * 4,
      rhi::skinning::OutputBytes + guard * 4,
      16,
      16,
      rhi::pose_sampling::InputBytes,
      rhi::pose_sampling::OutputBytes + guard * 4,
      rhi::pose_sampling::OutputBytes + guard * 4,
      additive ? std::uint64_t{NEXORA_POSE_ADDITIVE_INPUT_WORDS} * 4 : rhi::pose_blend::InputBytes};
  for (unsigned n = 0; n < (secondary ? 11U : 7U); ++n)
    work->buffers[n] = d.CreateBuffer({sizes[n], "animated skinning owned buffer"});
  d.WriteBuffer(work->buffers[0], 0, std::as_bytes(pose.Words()));
  d.WriteBuffer(work->buffers[2], 0, std::as_bytes(mesh.Words()));
  for (unsigned n : {1U, 3U, 4U}) {
    const std::vector<std::uint32_t> init(std::size_t(sizes[n] / 4), sentinel);
    d.WriteBuffer(work->buffers[n], 0, std::as_bytes(std::span(init)));
  }
  if (secondary) {
    d.WriteBuffer(work->buffers[7], 0, std::as_bytes(secondary->Words()));
    d.WriteBuffer(work->buffers[10], 0, std::as_bytes(blend ? blend->Words() : additive->Words()));
    for (unsigned n : {8U, 9U}) {
      const std::vector<std::uint32_t> init(std::size_t(sizes[n] / 4), sentinel);
      d.WriteBuffer(work->buffers[n], 0, std::as_bytes(std::span(init)));
    }
  }
  const std::array<std::uint32_t, 4> zero{};
  for (unsigned n : {5U, 6U})
    d.WriteBuffer(work->buffers[n], 0, std::as_bytes(std::span(zero)));
  auto commands = d.CreateCommandList(d.Capabilities().native_queue_handoffs_enabled
                                          ? rhi::QueueType::Compute
                                          : rhi::QueueType::Graphics);
  auto stage = [&](unsigned pipeline, std::array<unsigned, 4> bindings, unsigned groups) {
    commands->BindPipeline(work->state->handles[pipeline]);
    for (unsigned n = 0; n < 4; ++n)
      commands->BindStorageBuffer(n, work->buffers[bindings[n]]);
    commands->Dispatch(groups);
  };
  stage(0, {0, 1, 5, 6}, work->joints);
  unsigned local_pose = 1;
  if (secondary) {
    stage(0, {7, 8, 5, 6}, work->joints);
    commands->TransitionBuffer(
        {work->buffers[1], rhi::BufferAccess::StorageReadWrite, rhi::BufferAccess::ShaderRead});
    commands->TransitionBuffer({work->buffers[8], rhi::BufferAccess::StorageReadWrite,
                                rhi::BufferAccess::StorageReadWrite});
    stage(combination_pipeline, {1, 9, 8, 10}, work->joints);
    local_pose = 9;
  }
  commands->TransitionBuffer({work->buffers[local_pose], rhi::BufferAccess::StorageReadWrite,
                              rhi::BufferAccess::StorageReadWrite});
  stage(1, {2, 3, local_pose, 5}, std::max(work->joints, work->vertices));
  commands->TransitionBuffer(
      {work->buffers[3], rhi::BufferAccess::StorageReadWrite, rhi::BufferAccess::ShaderRead});
  stage(2, {3, 4, 5, 6}, work->vertices);
  try {
    work->submitted = d.Capabilities().owned_deferred_submission_enabled
                          ? d.SubmitOwned(std::move(commands))
                          : d.Submit(*commands);
    if (!work->submitted)
      throw std::runtime_error("animated skinning submission returned zero");
    work->retire = work->submitted;
  } catch (...) {
    d.WaitIdle();
    throw;
  }
  return std::unique_ptr<AnimatedMesh>(new AnimatedMesh(std::move(work)));
}
AnimatedMesh::AnimatedMesh(std::unique_ptr<Implementation> p) : implementation_(std::move(p)) {}
AnimatedMesh::~AnimatedMesh() = default;
rhi::BufferHandle AnimatedMesh::Buffer() const noexcept { return implementation_->buffers[4]; }
rhi::BufferHandle AnimatedMesh::PoseBuffer() const noexcept {
  return implementation_->buffers[(implementation_->blend || implementation_->additive) ? 9 : 1];
}
rhi::BufferHandle AnimatedMesh::PaletteBuffer() const noexcept {
  return implementation_->buffers[3];
}
std::uint64_t AnimatedMesh::Skeleton() const noexcept { return implementation_->skeleton; }
std::uint32_t AnimatedMesh::JointCount() const noexcept { return implementation_->joints; }
std::uint32_t AnimatedMesh::VertexCount() const noexcept { return implementation_->vertices; }
double AnimatedMesh::Frame() const noexcept { return implementation_->frame; }
std::optional<PoseBlendFrameInfo> AnimatedMesh::Blend() const noexcept {
  return implementation_->blend;
}
std::optional<AdditivePoseFrameInfo> AnimatedMesh::Additive() const noexcept {
  return implementation_->additive;
}
std::uint64_t AnimatedMesh::Submission() const noexcept { return implementation_->submitted; }
bool AnimatedMesh::Ready() const noexcept {
  return implementation_->state->device->CompletedSubmissionValue() >= implementation_->retire;
}
bool AnimatedMesh::RetainUntil(std::uint64_t value) noexcept {
  if (!value || value < implementation_->retire)
    return false;
  implementation_->retire = value;
  return true;
}
} // namespace nexora::gpu_skinning
