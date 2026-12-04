#include "Nexora/GpuSkinning/Skinning.h"
#include "Nexora/RHI/Capabilities.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace nexora::gpu_skinning {
namespace {
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
              std::endian::native == std::endian::little);
bool Scalar(float value) { return std::isfinite(value) && std::abs(value) <= 1e6F; }
struct Pipeline final {
  rhi::Device *device;
  rhi::PipelineHandle pipeline{};
  explicit Pipeline(rhi::Device &value) : device(&value) {}
  ~Pipeline() {
    if (pipeline.generation)
      device->DestroyPipeline(pipeline);
  }
};
} // namespace
std::optional<PackedSkinning> Pack(std::uint64_t skeleton, std::span<const SkinVertex> vertices,
                                   const animation::CharacterPoseFrame &frame) {
  using namespace rhi::skinning;
  const auto count = frame.skinning_matrices.size();
  if (!skeleton || skeleton != frame.skeleton || vertices.empty() ||
      vertices.size() > MaximumVertices || !count || count > MaximumJoints ||
      frame.joints.size() != count)
    return std::nullopt;
  PackedSkinning result;
  result.words_.resize(InputWords);
  result.skeleton_ = skeleton;
  result.vertices_ = static_cast<std::uint32_t>(vertices.size());
  result.joints_ = static_cast<std::uint32_t>(count);
  const std::array<std::uint32_t, 8> header{NEXORA_SKIN_INPUT_MAGIC,
                                            NEXORA_SKIN_ABI_VERSION,
                                            result.vertices_,
                                            result.joints_,
                                            InputWords,
                                            OutputWords,
                                            0,
                                            0};
  std::ranges::copy(header, result.words_.begin());
  auto put = [&](std::size_t at, float value) {
    result.words_[at] = std::bit_cast<std::uint32_t>(value == 0 ? 0.F : value);
  };
  for (std::size_t bone = 0; bone < count; ++bone) {
    const auto &m = frame.skinning_matrices[bone];
    if (!std::ranges::all_of(m, Scalar) || m[12] != 0 || m[13] != 0 || m[14] != 0 || m[15] != 1)
      return std::nullopt;
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9],
                 i = m[10];
    const std::array<double, 9> cofactor{e * i - f * h, f * g - d * i, d * h - e * g,
                                         c * h - b * i, a * i - c * g, b * g - a * h,
                                         b * f - c * e, c * d - a * f, a * e - b * d};
    const double determinant = a * cofactor[0] + b * cofactor[1] + c * cofactor[2];
    if (!std::isfinite(determinant) || determinant == 0)
      return std::nullopt;
    const auto base = NEXORA_SKIN_HEADER_WORDS + bone * NEXORA_SKIN_JOINT_WORDS;
    for (std::size_t n = 0; n < 16; ++n)
      put(base + n, m[n]);
    for (std::size_t n = 0; n < 9; ++n) {
      const double normal = cofactor[n] / determinant;
      if (!std::isfinite(normal) || std::abs(normal) > 1e6)
        return std::nullopt;
      put(base + 16 + (n / 3) * 4 + n % 3, static_cast<float>(normal));
    }
  }
  for (std::size_t vertex = 0; vertex < vertices.size(); ++vertex) {
    const auto &v = vertices[vertex];
    if (!std::ranges::all_of(v.position, Scalar) || !std::ranges::all_of(v.normal, Scalar))
      return std::nullopt;
    const double length = std::hypot(double(v.normal[0]), double(v.normal[1]), double(v.normal[2]));
    if (length <= 1e-10)
      return std::nullopt;
    double sum = 0;
    for (std::size_t n = 0; n < 4; ++n) {
      if (!std::isfinite(v.weights[n]) || v.weights[n] < 0 || v.weights[n] > 1 ||
          (v.weights[n] > 0 && v.joints[n] >= count))
        return std::nullopt;
      sum += v.weights[n];
    }
    if (std::abs(sum - 1) > 1e-4)
      return std::nullopt;
    const auto at = NEXORA_SKIN_VERTEX_OFFSET + vertex * NEXORA_SKIN_VERTEX_WORDS;
    for (std::size_t n = 0; n < 3; ++n) {
      put(at + n, v.position[n]);
      put(at + 3 + n, static_cast<float>(v.normal[n] / length));
    }
    for (std::size_t n = 0; n < 4; ++n) {
      result.words_[at + 6 + n] = v.weights[n] == 0 ? 0 : v.joints[n];
      put(at + 10 + n, static_cast<float>(v.weights[n] / sum));
    }
  }
  return result;
}
struct SkinningPass::Implementation final {
  std::shared_ptr<Pipeline> state;
};
struct SkinnedMesh::Implementation final {
  std::shared_ptr<Pipeline> state;
  std::array<rhi::BufferHandle, 4> buffers{};
  std::uint64_t skeleton{}, submitted{}, retire{};
  std::uint32_t vertices{};
  ~Implementation() {
    auto &device = *state->device;
    if (retire && device.CompletedSubmissionValue() < retire)
      device.WaitForSubmission(retire);
    for (auto buffer : buffers)
      if (buffer.generation)
        device.DestroyBuffer(buffer);
  }
};
SkinningPass::SkinningPass(rhi::Device &device) {
  const auto capabilities = device.Capabilities();
  rhi::GraphicsRequirements requirements;
  requirements.minimum_tiers[static_cast<std::size_t>(rhi::GraphicsFeature::Compute)] = {1, 0};
  if (capabilities.validation_only || capabilities.backend == rhi::Backend::Null ||
      !rhi::CheckGraphicsRequirements(capabilities, requirements).Succeeded())
    throw std::invalid_argument("skinning requires an enabled implemented native compute device");
  implementation_ = std::make_unique<Implementation>();
  implementation_->state = std::make_shared<Pipeline>(device);
  rhi::PipelineDescriptor descriptor{0x4e58534b00010001ULL, 0x4e58534b00010002ULL,
                                     rhi::TextureFormat::Rgba8Unorm, "linear blend skinning ABI1",
                                     rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::LinearBlendSkinning;
  descriptor.graphics_requirements = requirements;
  implementation_->state->pipeline = device.CreatePipeline(descriptor);
}
SkinningPass::~SkinningPass() = default;
std::unique_ptr<SkinnedMesh> SkinningPass::Dispatch(const PackedSkinning &packet) {
  if (packet.Words().size() != rhi::skinning::InputWords || !packet.VertexCount() ||
      packet.VertexCount() > rhi::skinning::MaximumVertices)
    throw std::invalid_argument("invalid or moved-from skinning packet");
  auto work = std::make_unique<SkinnedMesh::Implementation>();
  work->state = implementation_->state;
  work->skeleton = packet.Skeleton();
  work->vertices = packet.VertexCount();
  auto &device = *work->state->device;
  constexpr std::uint32_t guard_words = 16, sentinel = 0xcdcdcdcdU;
  const std::array<std::uint64_t, 4> sizes{rhi::skinning::InputBytes,
                                           rhi::skinning::OutputBytes + guard_words * 4, 16, 16};
  for (std::size_t n = 0; n < 4; ++n)
    work->buffers[n] = device.CreateBuffer({sizes[n], "skinning owned ABI buffer"});
  device.WriteBuffer(work->buffers[0], 0, std::as_bytes(packet.Words()));
  const std::vector<std::uint32_t> output(rhi::skinning::OutputWords + guard_words, sentinel);
  device.WriteBuffer(work->buffers[1], 0, std::as_bytes(std::span(output)));
  const std::array<std::uint32_t, 4> unused{};
  for (unsigned n = 2; n < 4; ++n)
    device.WriteBuffer(work->buffers[n], 0, std::as_bytes(std::span(unused)));
  auto commands = device.CreateCommandList(rhi::QueueType::Graphics);
  commands->BindPipeline(work->state->pipeline);
  for (unsigned n = 0; n < 4; ++n)
    commands->BindStorageBuffer(n, work->buffers[n]);
  commands->Dispatch(packet.VertexCount());
  try {
    work->submitted = device.Submit(*commands);
    if (!work->submitted)
      throw std::runtime_error("skinning submission returned zero");
    work->retire = work->submitted;
  } catch (...) {
    device.WaitIdle();
    throw;
  }
  return std::unique_ptr<SkinnedMesh>(new SkinnedMesh(std::move(work)));
}
SkinnedMesh::SkinnedMesh(std::unique_ptr<Implementation> value)
    : implementation_(std::move(value)) {}
SkinnedMesh::~SkinnedMesh() = default;
rhi::BufferHandle SkinnedMesh::Buffer() const noexcept { return implementation_->buffers[1]; }
std::uint32_t SkinnedMesh::VertexCount() const noexcept { return implementation_->vertices; }
std::uint64_t SkinnedMesh::Skeleton() const noexcept { return implementation_->skeleton; }
std::uint64_t SkinnedMesh::Submission() const noexcept { return implementation_->submitted; }
bool SkinnedMesh::Ready() const noexcept {
  return implementation_->state->device->CompletedSubmissionValue() >= implementation_->retire;
}
bool SkinnedMesh::RetainUntil(std::uint64_t value) noexcept {
  if (!value || value < implementation_->retire)
    return false;
  implementation_->retire = value;
  return true;
}
} // namespace nexora::gpu_skinning
