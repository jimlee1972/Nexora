#include "Nexora/GpuSkinning/PoseSampling.h"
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
std::optional<PackedPoseSampling>
PackPose(std::uint64_t skeleton, const animation::AnimationPoseStorage &storage, double frame) {
  using namespace rhi::pose_sampling;
  const auto joints = storage.JointCount(), frames = storage.FrameCount();
  if (!skeleton || !joints || joints > MaximumJoints || !frames || !std::isfinite(frame) ||
      frame < 0 || frame > frames - 1)
    return std::nullopt;
  const auto bytes = storage.Bytes();
  if (bytes.size() != 16 + std::size_t(joints) * 48 + std::size_t(joints) * frames * 20)
    return std::nullopt;
  auto read = [&](std::size_t offset) {
    std::uint32_t value = 0;
    for (unsigned n = 0; n < 4; ++n)
      value |= std::uint32_t(bytes[offset + n]) << (n * 8);
    return value;
  };
  if (read(0) != 0x3153504eU || read(4) != 1 || read(8) != joints || read(12) != frames)
    return std::nullopt;
  PackedPoseSampling result;
  result.words_.resize(InputWords);
  result.skeleton_ = skeleton;
  result.joints_ = joints;
  result.frame_ = frame;
  const auto left = std::uint32_t(std::floor(frame)), right = std::min(left + 1, frames - 1);
  const std::array<std::uint32_t, 8> header{NEXORA_POSE_INPUT_MAGIC,
                                            NEXORA_POSE_ABI_VERSION,
                                            joints,
                                            InputWords,
                                            OutputWords,
                                            std::bit_cast<std::uint32_t>(float(frame - left)),
                                            0,
                                            0};
  std::ranges::copy(header, result.words_.begin());
  for (std::uint32_t joint = 0; joint < joints; ++joint) {
    const auto base = NEXORA_POSE_HEADER_WORDS + joint * NEXORA_POSE_JOINT_WORDS;
    for (unsigned n = 0; n < 12; ++n) {
      const auto word = read(16 + std::size_t(joint) * 48 + n * 4);
      if (!Scalar(std::bit_cast<float>(word)) ||
          ((n >= 3 && n < 6) && std::bit_cast<float>(word) < 1e-6F))
        return std::nullopt;
      result.words_[base + n] = word;
    }
    for (unsigned side = 0; side < 2; ++side) {
      const auto offset =
          16 + std::size_t(joints) * 48 + (std::size_t(side ? right : left) * joints + joint) * 20;
      for (unsigned n = 0; n < 5; ++n)
        result.words_[base + 12 + side * 5 + n] = read(offset + n * 4);
    }
  }
  return result;
}
struct PoseSamplingPass::Implementation final {
  std::shared_ptr<Pipeline> state;
};
struct SampledPose::Implementation final {
  std::shared_ptr<Pipeline> state;
  std::array<rhi::BufferHandle, 4> buffers{};
  std::uint64_t skeleton{}, submitted{}, retire{};
  std::uint32_t joints{};
  double frame{};
  ~Implementation() {
    auto &device = *state->device;
    if (retire && device.CompletedSubmissionValue() < retire)
      device.WaitForSubmission(retire);
    if (retire)
      device.CollectCompletedSubmissions();
    for (auto buffer : buffers)
      if (buffer.generation)
        device.DestroyBuffer(buffer);
  }
};
PoseSamplingPass::PoseSamplingPass(rhi::Device &device) {
  const auto capabilities = device.Capabilities();
  rhi::GraphicsRequirements requirements;
  requirements.minimum_tiers[static_cast<std::size_t>(rhi::GraphicsFeature::Compute)] = {1, 0};
  if (capabilities.validation_only || capabilities.backend == rhi::Backend::Null ||
      !rhi::CheckGraphicsRequirements(capabilities, requirements).Succeeded())
    throw std::invalid_argument(
        "pose sampling requires an enabled implemented native compute device");
  implementation_ = std::make_unique<Implementation>();
  implementation_->state = std::make_shared<Pipeline>(device);
  rhi::PipelineDescriptor descriptor{
      0x4e58505300010001ULL, 0x4e58505300010002ULL, rhi::TextureFormat::Rgba8Unorm,
      "compressed local pose sampling ABI1", rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::CompressedPoseSampling;
  descriptor.graphics_requirements = requirements;
  implementation_->state->pipeline = device.CreatePipeline(descriptor);
}
PoseSamplingPass::~PoseSamplingPass() = default;
std::unique_ptr<SampledPose> PoseSamplingPass::Dispatch(const PackedPoseSampling &packet) {
  if (packet.Words().size() != rhi::pose_sampling::InputWords || !packet.JointCount() ||
      packet.JointCount() > rhi::pose_sampling::MaximumJoints)
    throw std::invalid_argument("invalid or moved-from pose sampling packet");
  auto work = std::make_unique<SampledPose::Implementation>();
  work->state = implementation_->state;
  work->skeleton = packet.Skeleton();
  work->joints = packet.JointCount();
  work->frame = packet.Frame();
  auto &device = *work->state->device;
  constexpr std::uint32_t guard_words = 16, sentinel = 0xcdcdcdcdU;
  const std::array<std::uint64_t, 4> sizes{
      rhi::pose_sampling::InputBytes, rhi::pose_sampling::OutputBytes + guard_words * 4, 16, 16};
  for (std::size_t n = 0; n < 4; ++n)
    work->buffers[n] = device.CreateBuffer({sizes[n], "pose sampling owned ABI buffer"});
  device.WriteBuffer(work->buffers[0], 0, std::as_bytes(packet.Words()));
  const std::vector<std::uint32_t> output(rhi::pose_sampling::OutputWords + guard_words, sentinel);
  device.WriteBuffer(work->buffers[1], 0, std::as_bytes(std::span(output)));
  const std::array<std::uint32_t, 4> unused{};
  for (unsigned n = 2; n < 4; ++n)
    device.WriteBuffer(work->buffers[n], 0, std::as_bytes(std::span(unused)));
  auto commands = device.CreateCommandList(device.Capabilities().native_queue_handoffs_enabled
                                               ? rhi::QueueType::Compute
                                               : rhi::QueueType::Graphics);
  commands->BindPipeline(work->state->pipeline);
  for (unsigned n = 0; n < 4; ++n)
    commands->BindStorageBuffer(n, work->buffers[n]);
  commands->Dispatch(packet.JointCount());
  try {
    work->submitted = device.Capabilities().owned_deferred_submission_enabled
                          ? device.SubmitOwned(std::move(commands))
                          : device.Submit(*commands);
    if (!work->submitted)
      throw std::runtime_error("pose sampling submission returned zero");
    work->retire = work->submitted;
  } catch (...) {
    device.WaitIdle();
    throw;
  }
  return std::unique_ptr<SampledPose>(new SampledPose(std::move(work)));
}
SampledPose::SampledPose(std::unique_ptr<Implementation> value)
    : implementation_(std::move(value)) {}
SampledPose::~SampledPose() = default;
rhi::BufferHandle SampledPose::Buffer() const noexcept { return implementation_->buffers[1]; }
std::uint32_t SampledPose::JointCount() const noexcept { return implementation_->joints; }
std::uint64_t SampledPose::Skeleton() const noexcept { return implementation_->skeleton; }
double SampledPose::Frame() const noexcept { return implementation_->frame; }
std::uint64_t SampledPose::Submission() const noexcept { return implementation_->submitted; }
bool SampledPose::Ready() const noexcept {
  return implementation_->state->device->CompletedSubmissionValue() >= implementation_->retire;
}
bool SampledPose::RetainUntil(std::uint64_t value) noexcept {
  if (!value || value < implementation_->retire)
    return false;
  implementation_->retire = value;
  return true;
}
} // namespace nexora::gpu_skinning
