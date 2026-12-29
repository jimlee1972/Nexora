#include "ComputeReferenceArtifact.h"
#include "GpuMemory.h"
#include "Nexora/RHI/PoseAdditiveABI.inc"
#include "Nexora/RHI/PoseBlendABI.h"
#include "Nexora/RHI/PosePaletteABI.h"
#include "Nexora/RHI/PoseSamplingABI.h"
#include "Nexora/RHI/SkinningABI.h"
#include "OwnedCommandQueue.h"
#if !defined(__APPLE__)
#error "MetalDevice.mm is only built on Apple platforms"
#endif

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "Nexora/RHI/Capabilities.h"
#include "Nexora/RHI/Device.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace nexora::rhi {
namespace {

std::uint64_t Key(TextureHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

std::uint64_t Key(BufferHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

std::uint64_t Key(PipelineHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

MTLPixelFormat ToPixelFormat(TextureFormat format) {
  switch (format) {
  case TextureFormat::Rgba8Unorm:
    return MTLPixelFormatRGBA8Unorm;
  case TextureFormat::Bgra8Unorm:
    return MTLPixelFormatBGRA8Unorm;
  case TextureFormat::Depth32Float:
    throw std::invalid_argument("Metal triangle backend only supports color textures");
  case TextureFormat::Rgba16Float:
    return MTLPixelFormatRGBA16Float;
  }
  throw std::invalid_argument("unsupported Metal texture format");
}

std::string ErrorDescription(NSError *error) {
  if (!error)
    return "unknown Metal error";
  const auto *message = error.localizedDescription.UTF8String;
  return message ? message : "unknown Metal error";
}

constexpr char kFallbackMetalShader[] = R"(
#include <metal_stdlib>
using namespace metal;
struct FrameConstants { float4x4 transform; };
struct VertexOutput {
  float4 position [[position]];
  float3 color;
};
vertex VertexOutput vertexMain(uint id [[vertex_id]],
                               constant FrameConstants &frame [[buffer(0)]]) {
  const float2 positions[3] = {float2(0.0, -0.5), float2(0.5, 0.5), float2(-0.5, 0.5)};
  const float3 colors[3] = {float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0),
                            float3(0.0, 0.0, 1.0)};
  VertexOutput output;
  output.position = frame.transform * float4(positions[id], 0.0, 1.0);
  output.color = colors[id];
  return output;
}
fragment float4 mipMain(VertexOutput input [[stage_in]], texture2d<float> image [[texture(0)]]) {
  constexpr sampler trilinear(coord::normalized,address::repeat,filter::linear,mip_filter::linear);
  return image.sample(trilinear,input.color.xy);
}
fragment float4 fragmentMain(VertexOutput input [[stage_in]]) {
  return float4(input.color, 1.0);
}
kernel void computeMain(uint3 id [[thread_position_in_grid]]) { (void)id; }
)";

class MetalDevice;

class MetalCommandList final : public CommandList {
public:
  MetalCommandList(MetalDevice &device, QueueType queue);
  ~MetalCommandList() override;

  void Transition(const Barrier &barrier) override;
  void TransitionBuffer(const BufferBarrier &barrier) override;
  void CopyBuffer(BufferHandle, std::uint64_t, BufferHandle, std::uint64_t, std::uint64_t) override;
  void BeginRendering(const RenderingInfo &info) override;
  void BindPipeline(PipelineHandle pipeline) override;
  void BindTexture(std::uint32_t, TextureHandle) override;
  bool needs_mips_{}, bound_mips_{};
  void BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) override;
  void BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset, std::uint32_t stride) override;
  void Draw(std::uint32_t vertex_count, std::uint32_t instance_count) override;
  void Dispatch(std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) override;
  void DrawIndirect(std::uint32_t command_count) override;
  void EndRendering() override;

  [[nodiscard]] bool IsClosed() const noexcept { return !rendering_; }
  [[nodiscard]] bool IsSubmitted() const noexcept { return submitted_; }
  [[nodiscard]] bool BelongsTo(const MetalDevice &device) const noexcept {
    return &device_ == &device;
  }
  [[nodiscard]] std::uint64_t Barriers() const noexcept { return barriers_; }
  [[nodiscard]] std::uint64_t DrawCalls() const noexcept { return draws_; }
  [[nodiscard]] std::uint64_t Dispatches() const noexcept { return dispatches_; }
  [[nodiscard]] std::uint64_t IndirectDraws() const noexcept { return indirect_draws_; }
  void MarkSubmitted() noexcept {
    submitted_ = true;
    memory_pin_.reset();
  }
  void Close();

private:
  friend class MetalDevice;
  std::shared_ptr<int> memory_pin_;
  struct ReferenceBufferSnapshot final {
    BufferHandle handle;
    std::uint64_t revision;
    bool writes{};
  };
  void SnapshotReferenceBuffers();
  std::unordered_map<std::uint64_t, ReferenceBufferSnapshot> reference_buffers_;
  struct TextureSnapshot final {
    TextureHandle handle;
    std::uint64_t revision;
    ResourceState state;
    TextureFormat format;
    std::uint32_t width;
    std::uint32_t height;
    id<MTLTexture> texture;
    std::uint64_t order{};
  };
  TextureSnapshot &SnapshotTexture(TextureHandle texture);
  std::unordered_map<std::uint64_t, TextureSnapshot> texture_snapshots_;
  MetalDevice &device_;
  QueueType queue_type_{QueueType::Graphics};
  std::unordered_map<std::uint64_t, BufferHandle> accesses_, copy_destinations_;
  void Track(BufferHandle handle);
  bool uses_heap_{};
  id<MTLCommandBuffer> command_buffer_{};
  id<MTLCommandBuffer> handoff_gate_{};
  id<MTLRenderCommandEncoder> encoder_{};
  id<MTLComputeCommandEncoder> compute_encoder_{};
  bool rendering_{false};
  bool pipeline_bound_{false};
  PipelineType pipeline_type_{PipelineType::Graphics};
  ComputeShaderVariant compute_shader_{ComputeShaderVariant::GPUDriven};
  GraphicsShaderVariant graphics_shader_{GraphicsShaderVariant::Triangle};
  bool submitted_{false};
  bool closed_{false};
  TextureHandle render_target_{};
  std::uint32_t width_{};
  std::uint32_t height_{};
  std::uint64_t barriers_{};
  std::uint64_t draws_{};
  std::uint64_t dispatches_{};
  std::uint64_t indirect_draws_{};
  id<MTLBuffer> indirect_buffer_{};
  std::uint64_t indirect_offset_{};
  std::uint64_t indirect_size_{};
  std::uint32_t indirect_stride_{};
  std::array<BufferHandle, 4> storage_buffers_{};
  std::array<bool, 4> storage_bound_{};
};

class MetalDevice final : public detail::ManagedDevice {
  struct TextureRecord;
  struct PipelineRecord;
  struct BufferRecord;

public:
  explicit MetalDevice(const DeviceCreationOptions &options);
  ~MetalDevice() override;
  void InitializeNativeTimeline();

  Backend GetBackend() const noexcept override { return Backend::Metal; }
  GraphicsDeviceCapabilities Capabilities() const noexcept override {
    GraphicsDeviceCapabilities result;
    result.backend = Backend::Metal;
    result.independent_compute_recording = true;
    result.independent_graphics_recording = true;
    result.shared_buffer_read_recording = true;
    result.owned_deferred_submission_enabled = owned_deferred_enabled_;
    result.gpu_ordered_owned_dependencies = owned_deferred_enabled_;
    if (@available(macOS 10.14, iOS 12.0, *))
      result.native_submission_timeline_support = CapabilitySupport::Supported;
    else
      result.native_submission_timeline_support = CapabilitySupport::Unsupported;
    result.native_submission_timeline_enabled = timeline_enabled_;
    result.native_queue_handoff_support = result.native_submission_timeline_support;
    result.native_copy_queue_support = result.native_submission_timeline_support;
    result.native_copy_queue_enabled = copy_queue_ != nil;
    result.gpu_memory_reuse_enabled = reuse_;
    if (@available(macOS 10.15, iOS 13.0, *))
      result.texture_heap_aliasing = timeline_enabled_ && queue_handoffs_requested_;
    else
      result.texture_heap_aliasing =
          linear_pages_ && timeline_enabled_ && queue_handoffs_requested_;
    result.independent_queues_enabled = independent_;
    result.native_queue_handoffs_enabled = queue_handoffs_requested_ && timeline_enabled_;
    result.native_submission_timeline = timeline_enabled_
                                            ? NativeSubmissionTimeline::MetalSharedEvent
                                            : NativeSubmissionTimeline::None;
    result.gpu_timing_support =
        gpu_timing_supported_ ? CapabilitySupport::Supported : CapabilitySupport::Unsupported;
    result.gpu_timing_enabled = gpu_timing_enabled_;
    result.dxil_shader_model_support = CapabilitySupport::Unsupported;
    for (const auto feature : {GraphicsFeature::Compute, GraphicsFeature::IndirectDraw})
      result.features[static_cast<std::size_t>(feature)] = {
          CapabilitySupport::Supported, {1, 0}, true, true};
    result.features[static_cast<std::size_t>(GraphicsFeature::ParallelCommandRecording)] = {
        CapabilitySupport::Supported, {1, 0}, false, false};
    return result;
  }
  TextureHandle CreateTexture(const TextureDescriptor &descriptor) override {
    return AllocateTexture(descriptor, false, {});
  }
  TextureHandle CreateHeapTexture(const TextureDescriptor &descriptor,
                                  TextureHandle owner) override {
    return AllocateTexture(descriptor, true, owner);
  }
  unsigned SampledPatchLimit() const noexcept override { return SampledUpload::MaxPatches; }
  bool SupportsSampled(TextureEncoding e) const override {
    if (e == TextureEncoding::Raw)
      return true;
    if (@available(macOS 11.0, iOS 16.4, tvOS 16.4, *))
      return device_.supportsBCTextureCompression;
    return false;
  }
  TextureHandle CreateSampled(const SampledUpload &chain) override;
  TextureHandle AllocateTexture(const TextureDescriptor &, bool, TextureHandle);
  void DestroyTexture(TextureHandle texture) override;
  void ReadTextureForTesting(TextureHandle texture, std::span<std::byte> data) override {
    TransferTexture(texture, data, {}, 0);
  }
  void WriteTextureRgba8(TextureHandle texture, std::span<const std::byte> pixels,
                         std::uint32_t pitch) override {
    if (pixels.empty())
      throw std::invalid_argument("empty texture upload");
    TransferTexture(texture, {}, pixels, pitch);
  }
  struct ColorTransfer {
    detail::GpuPages::Lease charge;
    id<MTLBuffer> staging = nil;
    id<MTLCommandBuffer> commands = nil;
  };
  std::array<ColorTransfer, MaxUploads> transfers_{};
  bool ColorReady() override {
    std::lock_guard lock{mutex_};
    const auto status = transfers_[upload_slot_].commands.status;
    if (status == MTLCommandBufferStatusError) {
      // Mapping commands may already have retired pages from the old window.
      quarantined_ = true;
      throw DeviceLostError("texture upload failed");
    }
    if (status != MTLCommandBufferStatusCompleted)
      return false;
    transfers_[upload_slot_] = {};
    upload_records_[upload_slot_] = nullptr;
    return true;
  }
  void SubmitColor(TextureHandle texture, std::span<const std::byte> pixels, std::uint32_t pitch,
                   bool hdr, const SampledUpload *chain) override {
    TransferTexture(texture, {}, pixels, pitch, hdr, true, chain);
  }
  void WriteTextureRgba16Float(TextureHandle texture, std::span<const std::byte> pixels,
                               std::uint32_t pitch) override {
    if (pixels.empty())
      throw std::invalid_argument("empty HDR upload");
    TransferTexture(texture, {}, pixels, pitch, true);
  }
  void TransferTexture(TextureHandle texture, std::span<std::byte> data,
                       std::span<const std::byte> pixels, std::uint32_t pitch, bool hdr = false,
                       bool deferred = false, const SampledUpload *chain = nullptr);
  BufferHandle CreateBuffer(const BufferDescriptor &descriptor) override;
  detail::BudgetSample SampleBudget() override;
  GpuMemoryStep Advance(bool wait) override;
  void WriteBuffer(BufferHandle buffer, std::uint64_t offset,
                   std::span<const std::byte> data) override;
  void ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                            std::span<std::byte> data) override;
  void DestroyBuffer(BufferHandle buffer) override;
  PipelineHandle CreatePipeline(const PipelineDescriptor &descriptor) override;
  void DestroyPipeline(PipelineHandle pipeline) override;
  std::unique_ptr<CommandList> CreateCommandList(QueueType queue) override;
  std::uint64_t Submit(CommandList &commands) override;
  std::uint64_t SubmitOwned(std::unique_ptr<CommandList> commands) override;
  std::size_t CollectCompletedSubmissions() override;
  [[nodiscard]] std::uint64_t CompletedSubmissionValue() const noexcept override;
  void WaitForSubmission(std::uint64_t value) override;
  void Present(TextureHandle texture) override;
  void WaitIdle() override;
  [[nodiscard]] DeviceDiagnostics Diagnostics() const noexcept override;
  bool RequiresRecreation() const noexcept override {
    std::lock_guard lock{mutex_};
    PollCompletedLocked();
    return completion_failure_ || quarantined_;
  }

private:
  friend class MetalCommandList;
  std::uint64_t SubmitInternal(CommandList &commands, bool wait);
  std::uint64_t PollCompletedLocked() const noexcept;
  void FinishSubmission(MetalCommandList &commands, std::uint64_t value);
  void ReleaseCompletedLocked(std::uint64_t completed);
  void Require(bool condition, const char *message);
  TextureRecord &ValidateTextureLocked(TextureHandle texture);
  PipelineRecord &ValidatePipeline(PipelineHandle pipeline);
  BufferRecord &ValidateBuffer(BufferHandle buffer);
  BufferRecord &ValidateBufferLocked(BufferHandle buffer);
  void LoadShaderLibrary();

  id<MTLDevice> device_{};
  id<MTLCommandQueue> queue_{}, relocation_queue_{};
  id<MTLCommandBuffer> relocation_{};
  id<MTLTexture> replacement_{};
  id<MTLCommandQueue> compute_queue_{}, copy_queue_{};
  bool independent_{}, reuse_{}, linear_pages_{};
  detail::RetiredResources<id<MTLBuffer>, id<MTLTexture>> retired_;
  std::uint64_t last_graphics_{};
  bool queue_handoffs_requested_{};
  QueueType last_native_queue_{QueueType::Graphics};
  id<MTLLibrary> library_{};
  id<MTLLibrary> compute_library_{};
  bool canonical_compute_{};
  bool gpu_timing_supported_{};
  bool gpu_timing_enabled_{};
  id<MTLFunction> vertex_function_{};
  id<MTLFunction> fragment_function_{};
  id<MTLFunction> compute_function_{};
  detail::GpuPages::Lease uniform_charge_;
  id<MTLBuffer> uniform_buffer_{};
  mutable std::mutex mutex_;
  core::HandlePool<TextureTag> texture_pool_;
  core::HandlePool<BufferTag> buffer_pool_;
  core::HandlePool<PipelineTag> pipeline_pool_;
  std::unordered_map<std::uint64_t, TextureRecord> textures_;
  std::unordered_map<std::uint64_t, BufferRecord> buffers_;
  std::unordered_map<std::uint64_t, PipelineRecord> pipelines_;
  detail::QueueWindow overlap_;
  DeviceDiagnostics diagnostics_{};
  std::uint64_t submitted_submission_{};
  mutable std::uint64_t completed_submission_{};
  mutable std::uint64_t completion_failure_{};
  bool owned_deferred_enabled_{};
  bool timeline_requested_{}, timeline_enabled_{};
  std::array<id<MTLSharedEvent>, 3> timelines_{};
  mutable std::uint64_t timeline_queries_{};
  struct Completion final {
    std::uint64_t value{};
    id<MTLCommandBuffer> buffer{};
    id<MTLCommandBuffer> dependency{};
    std::size_t lane{};
  };
  std::array<Completion, Device::MaximumOwnedSubmissions + 1> completions_{};
  detail::OwnedCommandQueue owned_commands_;
};

struct MetalTexturePage {
  id<MTLHeap> heap{};
  id<MTLBuffer> linear{};
};
struct MetalSibling {
  id<MTLTexture> texture{};
};
static id<MTLTexture> PlaceTexture(const detail::GpuPages::Lease &range, MTLTextureDescriptor *desc,
                                   std::uint64_t pitch) {
  auto &page = range->Storage<MetalTexturePage>();
  if (page.linear) {
    if (@available(macOS 10.13, iOS 11.0, *))
      return [page.linear newTextureWithDescriptor:desc offset:range->offset bytesPerRow:pitch];
  } else if (@available(macOS 10.15, iOS 13.0, *))
    return [page.heap newTextureWithDescriptor:desc offset:range->offset];
  return nil;
}
struct MetalDevice::TextureRecord final {
  detail::GpuPages::Lease slice;
  TextureDescriptor descriptor;
  id<MTLTexture> texture{};
  ResourceState logical_state{ResourceState::Undefined};
  std::uint64_t revision{};
  id<MTLHeap> heap{};
  std::uint64_t last_use{}, pitch{};
  bool sampled{};
  id<MTLTexture> sparseParent{};
  unsigned base{};
  std::uint64_t tileWidth{}, tileHeight{};
};

struct MetalDevice::PipelineRecord final {
  detail::GpuPages::Lease reserve;
  PipelineDescriptor descriptor;
  id<MTLRenderPipelineState> pipeline{};
  id<MTLComputePipelineState> compute_pipeline{};
};

struct MetalBufferPage {
  id<MTLBuffer> buffer{};
};
struct MetalDevice::BufferRecord final {
  detail::GpuPages::Lease slice;
  std::uint64_t Offset() const noexcept { return slice ? slice->offset : 0; }
  BufferDescriptor descriptor;
  id<MTLBuffer> buffer{};
  std::uint64_t revision{};
  std::size_t lane{};
  std::uint64_t last_use{};
};

MetalDevice::MetalDevice(const DeviceCreationOptions &options) {
  ConfigureMemory(options);
  if (pages_.Automatic()) {
    if (@available(macOS 10.13, iOS 11.0, *)) {
      pages_.Residency(
          GpuResidencyMode::MetalPurgeable, nullptr,
          [](void *, std::uint64_t kind, void *storage, bool restore) noexcept {
            const auto state = restore ? MTLPurgeableStateNonVolatile : MTLPurgeableStateVolatile;
            if (kind == 1)
              [static_cast<MetalBufferPage *>(storage)->buffer setPurgeableState:state];
            else if (kind == 3)
              [static_cast<MetalTexturePage *>(storage)->linear setPurgeableState:state];
            else if (@available(macOS 10.15, iOS 13.0, *))
              [static_cast<MetalTexturePage *>(storage)->heap setPurgeableState:state];
            else
              return false;
            return true;
          });
    }
  }
  owned_deferred_enabled_ = options.enable_owned_deferred_submission;
  timeline_requested_ = options.enable_native_submission_timeline;
  queue_handoffs_requested_ = options.enable_native_queue_handoffs;
  independent_ = options.enable_independent_queues;
  if (@available(macOS 10.13, iOS 11.0, *))
    reuse_ = options.enable_gpu_memory_reuse;
  @autoreleasepool {
    device_ = MTLCreateSystemDefaultDevice();
    if (!device_)
      throw std::runtime_error("Metal has no default device");
    if (@available(macOS 10.15, iOS 13.0, *))
      linear_pages_ = options.metal_linear_texture_pages;
    else if (@available(macOS 10.13, iOS 11.0, *))
      linear_pages_ = pages_.Enabled();
    if (@available(macOS 10.13, iOS 11.0, *)) {
      if (linear_pages_) {
        for (auto format : {MTLPixelFormatRGBA8Unorm, MTLPixelFormatBGRA8Unorm}) {
          const auto alignment = [device_ minimumLinearTextureAlignmentForPixelFormat:format];
          if (!alignment || (alignment & (alignment - 1)))
            linear_pages_ = false;
        }
      }
    }
    if (options.metal_linear_texture_pages && !linear_pages_)
      throw std::runtime_error("Metal linear texture pages unavailable");
    if (pages_.Automatic()) {
      GpuAdapterKey adapter{};
      if (@available(macOS 10.13, iOS 11.0, tvOS 11.0, *))
        adapter = GpuAdapterKey::Metal(device_.registryID);
      pages_.Join(SharedGpuBudget(adapter));
      RefreshGpuMemoryBudget();
    }
    driver_reserve_ = pages_.InitializeReserves(options);
    if (pages_.Enabled()) {
      relocation_queue_ = [device_ newCommandQueue];
      if (!relocation_queue_)
        throw std::runtime_error("Metal maintenance queue unavailable");
    }
    queue_ =
        queue_handoffs_requested_
            ? [device_
                  newCommandQueueWithMaxCommandBufferCount:2 *
                                                           (Device::MaximumOwnedSubmissions + 1)]
            : [device_ newCommandQueue];
    if (!queue_)
      throw std::runtime_error("Metal command queue creation failed");
    if (queue_handoffs_requested_) {
      compute_queue_ = [device_
          newCommandQueueWithMaxCommandBufferCount:2 * (Device::MaximumOwnedSubmissions + 1)];
      if (!compute_queue_ || compute_queue_ == queue_)
        throw std::runtime_error("distinct native Metal queues were not created");
      if (options.enable_native_copy_queue) {
        copy_queue_ = [device_
            newCommandQueueWithMaxCommandBufferCount:2 * (Device::MaximumOwnedSubmissions + 1)];
        if (!copy_queue_ || copy_queue_ == queue_ || copy_queue_ == compute_queue_)
          throw std::runtime_error("distinct Metal Copy queue unavailable");
      }
    }
    if (@available(macOS 10.15, iOS 10.3, *))
      gpu_timing_supported_ = true;
    gpu_timing_enabled_ = options.enable_gpu_timing && gpu_timing_supported_;
    uniform_charge_ = pages_.Auxiliary(64);
    uniform_buffer_ = [device_ newBufferWithLength:64 options:MTLResourceStorageModeShared];
    if (!uniform_buffer_)
      throw std::runtime_error("Metal uniform buffer creation failed");
    const float identity[16] = {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F,
                                0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};
    std::memcpy(uniform_buffer_.contents, identity, sizeof(identity));
    LoadShaderLibrary();
  }
}

void MetalDevice::InitializeNativeTimeline() {
  if (!timeline_requested_)
    return;
  @autoreleasepool {
    if (@available(macOS 10.14, iOS 12.0, *)) {
      auto event = [device_ newSharedEvent];
      if (!event)
        throw std::runtime_error("Metal shared submission event creation failed");
      timelines_[0] = event;
      if (independent_)
        for (unsigned i = 1; i < (copy_queue_ ? 3U : 2U); ++i) {
          timelines_[i] = [device_ newSharedEvent];
          if (!timelines_[i])
            throw std::runtime_error("Metal queue event unavailable");
        }
      timeline_enabled_ = true;
      diagnostics_.native_submission_timeline = NativeSubmissionTimeline::MetalSharedEvent;
    } else
      throw std::runtime_error("Metal native submission timeline is unsupported");
  }
}

void MetalDevice::LoadShaderLibrary() {
  std::string source = kFallbackMetalShader;
  if (const auto *path = std::getenv("NEXORA_SLANG_METAL_PATH"); path && *path != '\0') {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
      throw std::runtime_error(std::string("cannot open Metal shader artifact: ") + path);
    const auto size = file.tellg();
    if (size <= 0)
      throw std::runtime_error("Metal shader artifact is empty");
    source.resize(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(source.data(), size);
  }
  NSString *source_string = [[NSString alloc] initWithBytes:source.data()
                                                     length:source.size()
                                                   encoding:NSUTF8StringEncoding];
  NSError *error = nil;
  library_ = [device_ newLibraryWithSource:source_string options:nil error:&error];
  if (!library_)
    throw std::runtime_error("Metal shader library compilation failed: " + ErrorDescription(error));
  vertex_function_ = [library_ newFunctionWithName:@"vertexMain"];
  fragment_function_ = [library_ newFunctionWithName:@"fragmentMain"];
  compute_function_ = [library_ newFunctionWithName:@"computeMain"];
  if (!vertex_function_ || !fragment_function_)
    throw std::runtime_error("Metal shader library has no canonical triangle entry points");
  if (const auto *path = std::getenv("NEXORA_SLANG_COMPUTE_METAL_PATH"); path && *path != '\0') {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() <= 0)
      throw std::runtime_error("Metal compute artifact is missing or empty");
    std::string compute_source(static_cast<std::size_t>(file.tellg()), '\0');
    file.seekg(0);
    if (!file.read(compute_source.data(), static_cast<std::streamsize>(compute_source.size())))
      throw std::runtime_error("cannot read Metal compute artifact");
    NSString *text = [[NSString alloc] initWithBytes:compute_source.data()
                                              length:compute_source.size()
                                            encoding:NSUTF8StringEncoding];
    if (!text)
      throw std::runtime_error("Metal compute artifact is not UTF-8");
    NSError *compute_error = nil;
    compute_library_ = [device_ newLibraryWithSource:text options:nil error:&compute_error];
    if (!compute_library_)
      throw std::runtime_error("Metal GPU-driven shader compilation failed: " +
                               ErrorDescription(compute_error));
    compute_function_ = [compute_library_ newFunctionWithName:@"computeMain"];
    if (!compute_function_)
      throw std::runtime_error("Metal GPU-driven artifact has no computeMain entry point");
    canonical_compute_ = true;
  }
  if (!compute_function_) {
    NSString *compute_source = @"#include <metal_stdlib>\nusing namespace metal;\n"
                                "kernel void computeMain(uint3 id [[thread_position_in_grid]]) "
                                "{ (void)id; }";
    NSError *compute_error = nil;
    id<MTLLibrary> compute_library = [device_ newLibraryWithSource:compute_source
                                                           options:nil
                                                             error:&compute_error];
    if (!compute_library)
      throw std::runtime_error("Metal compute shader compilation failed: " +
                               ErrorDescription(compute_error));
    compute_function_ = [compute_library newFunctionWithName:@"computeMain"];
    if (!compute_function_)
      throw std::runtime_error("Metal fallback compute shader has no computeMain entry point");
  }
}

TextureHandle MetalDevice::CreateSampled(const SampledUpload &chain) {
  @autoreleasepool {
    const auto &d = chain.descriptor;
    auto format = ToPixelFormat(d.format);
    if (chain.encoding != TextureEncoding::Raw) {
      if (@available(macOS 11.0, iOS 16.4, tvOS 16.4, *))
        format = chain.encoding == TextureEncoding::BC1 ? MTLPixelFormatBC1_RGBA
                                                        : MTLPixelFormatBC3_RGBA;
      else
        throw std::invalid_argument("unsupported Metal BC texture");
    }
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                    width:d.width
                                                                                   height:d.height
                                                                                mipmapped:YES];
    desc.usage = MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModePrivate;
    TextureRecord rec;
    rec.sampled = true;
    rec.descriptor = d;
    rec.logical_state = d.initial_state;
    if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *)) {
      if (chain.SparseRequested() && [device_ supportsFamily:MTLGPUFamilyApple6]) {
        auto tile = [device_ sparseTileSizeWithTextureType:MTLTextureType2D
                                               pixelFormat:format
                                               sampleCount:1];
        const auto page = device_.sparseTileSizeInBytes;
        if (page && tile.width && tile.height) {
          auto *full = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                          width:chain.virtualWidth
                                                                         height:chain.virtualHeight
                                                                      mipmapped:YES];
          full.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
          full.storageMode = MTLStorageModePrivate;
          auto *heap = [[MTLHeapDescriptor alloc] init];
          heap.type = MTLHeapTypeSparse;
          heap.storageMode = MTLStorageModePrivate;
          // Probe the driver's packed tail with one page before sizing the backing heap.
          heap.size = page;
          auto probe = [device_ newHeapWithDescriptor:heap];
          auto layout = [probe newTextureWithDescriptor:full];
          if (layout && layout.firstMipmapInTail) {
            const auto tail = layout.firstMipmapInTail;
            auto bytes = layout.tailSizeInBytes;
            for (unsigned i = 0; i < chain.count && chain.base + i < tail; ++i) {
              const auto level = chain.Coverage(i, tile.width, tile.height);
              bytes += page * ((level.width + tile.width - 1) / tile.width) *
                       ((level.height + tile.height - 1) / tile.height);
            }
            layout = nil;
            probe = nil;
            if (bytes && bytes < [device_ heapTextureSizeAndAlignWithDescriptor:full].size) {
              const auto size = [device_ heapTextureSizeAndAlignWithDescriptor:full].size;
              const unsigned spare =
                  chain.reserve && chain.base < tail
                      ? static_cast<unsigned>((std::min)(decltype(bytes)(chain.reserve->capacity),
                                                         (size - bytes) / page))
                      : 0;
              bytes += spare * page;
              heap.size = bytes;
              auto charge = pages_.Charge(bytes);
              auto backing = [device_ newHeapWithDescriptor:heap];
              auto parent = [backing newTextureWithDescriptor:full];
              auto view = [parent newTextureViewWithPixelFormat:format
                                                    textureType:MTLTextureType2D
                                                         levels:NSMakeRange(chain.base, chain.count)
                                                         slices:NSMakeRange(0, 1)];
              if (view) {
                rec.slice = std::move(charge);
                rec.heap = backing;
                rec.sparseParent = parent;
                rec.texture = view;
                rec.base = chain.base;
                if (chain.reserve && chain.base < tail)
                  *chain.reserve = {static_cast<unsigned>(tile.width),
                                    static_cast<unsigned>(tile.height), spare};
                rec.tileWidth = tile.width;
                rec.tileHeight = tile.height;
              }
            }
          }
        }
      }
    }
    if (!rec.texture) {
      if (@available(macOS 10.13, iOS 10.0, *)) {
        rec.slice = pages_.Charge([device_ heapTextureSizeAndAlignWithDescriptor:desc].size);
      } else
        throw std::runtime_error("Metal mip storage unavailable");
      rec.texture = [device_ newTextureWithDescriptor:desc];
      if (!rec.texture)
        throw std::runtime_error("Metal mip allocation failed");
    }
    std::lock_guard lock{mutex_};
    auto h = texture_pool_.Create();
    try {
      textures_.emplace(Key(h), std::move(rec));
    } catch (...) {
      (void)texture_pool_.Destroy(h);
      throw;
    }
    return h;
  }
}
TextureHandle MetalDevice::AllocateTexture(const TextureDescriptor &descriptor, bool placed,
                                           TextureHandle owner) {
  @autoreleasepool {
    if (descriptor.width == 0 || descriptor.height == 0)
      throw std::invalid_argument("invalid texture extent");
    MTLTextureDescriptor *texture_descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:ToPixelFormat(descriptor.format)
                                                           width:descriptor.width
                                                          height:descriptor.height
                                                       mipmapped:NO];
    texture_descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    texture_descriptor.storageMode = MTLStorageModePrivate;
    detail::GpuPages::Lease charge;
    id<MTLTexture> texture = nil;
    id<MTLHeap> heap = nil;
    std::uint64_t pitch{};
    if (placed &&
        (!Capabilities().texture_heap_aliasing || !detail::HeapCompatible(descriptor, descriptor)))
      throw std::invalid_argument("invalid Metal placement request");
    if (placed && owner.IsValid()) {
      std::lock_guard lock{mutex_};
      auto &root = ValidateTextureLocked(owner);
      Require((root.heap || (root.slice && root.slice->alias)) &&
                  detail::HeapCompatible(descriptor, root.descriptor),
              "incompatible Metal heap slot");
      heap = root.heap;
      charge = root.slice;
      pitch = root.pitch;
    } else if (pages_.Enabled()) {
      if (linear_pages_) {
        if (@available(macOS 10.13, iOS 11.0, *)) {
          const std::uint64_t alignment = [device_
              minimumLinearTextureAlignmentForPixelFormat:ToPixelFormat(descriptor.format)];
          if (!alignment || (alignment & (alignment - 1)))
            throw std::runtime_error("invalid Metal linear alignment");
          pitch = (std::uint64_t(descriptor.width) *
                       (descriptor.format == TextureFormat::Rgba16Float ? 8 : 4) +
                   alignment - 1) &
                  ~(alignment - 1);
          if (pitch > UINT64_MAX / descriptor.height)
            throw GpuBudgetExceeded{};
          charge = pages_.Allocate(pitch * descriptor.height, alignment, 3, [&](auto bytes) {
            auto page = std::make_shared<MetalTexturePage>();
            page->linear = [device_ newBufferWithLength:bytes
                                                options:MTLResourceStorageModePrivate];
            if (!page->linear)
              throw std::runtime_error("Metal linear page allocation failed");
            return page;
          });
        }
      } else if (@available(macOS 10.15, iOS 13.0, *)) {
        const auto req = [device_ heapTextureSizeAndAlignWithDescriptor:texture_descriptor];
        charge = pages_.Allocate(req.size, req.align, 2, [&](auto bytes) {
          auto page = std::make_shared<MetalTexturePage>();
          MTLHeapDescriptor *h = [[MTLHeapDescriptor alloc] init];
          h.type = MTLHeapTypePlacement;
          h.storageMode = MTLStorageModePrivate;
          h.hazardTrackingMode = MTLHazardTrackingModeTracked;
          h.size = bytes;
          page->heap = [device_ newHeapWithDescriptor:h];
          if (!page->heap)
            throw std::runtime_error("Metal texture page allocation failed");
          return page;
        });
        if (placed)
          heap = charge->Storage<MetalTexturePage>().heap;
      } else {
        const auto row = (std::uint64_t(descriptor.width) *
                              (descriptor.format == TextureFormat::Rgba16Float ? 8 : 4) +
                          255) &
                         ~std::uint64_t{255};
        if (row > UINT64_MAX / descriptor.height)
          throw GpuBudgetExceeded{};
        charge = pages_.Charge(row * descriptor.height);
      }
      charge->alias = placed;
    } else if (placed) {
      if (@available(macOS 10.15, iOS 13.0, *)) {
        MTLHeapDescriptor *desc = [[MTLHeapDescriptor alloc] init];
        desc.type = MTLHeapTypePlacement;
        desc.storageMode = MTLStorageModePrivate;
        desc.hazardTrackingMode = MTLHazardTrackingModeTracked;
        desc.size = [device_ heapTextureSizeAndAlignWithDescriptor:texture_descriptor].size;
        heap = [device_ newHeapWithDescriptor:desc];
      }
    }
    if (charge && (pitch || charge->IsPaged())) {
      texture = PlaceTexture(charge, texture_descriptor, pitch);
      if (!texture)
        throw std::runtime_error("Metal texture placement failed");
    } else if (placed) {
      if (@available(macOS 10.15, iOS 13.0, *))
        texture = [heap newTextureWithDescriptor:texture_descriptor offset:0];
    } else if (reuse_ && !pages_.Enabled()) {
      std::lock_guard lock{mutex_};
      texture = retired_.TakeTexture(descriptor, diagnostics_);
    }
    if (!placed && !texture)
      texture = [device_ newTextureWithDescriptor:texture_descriptor];
    if (!texture)
      throw std::runtime_error("Metal texture creation failed");
    TextureRecord record{
        std::move(charge), descriptor, texture, descriptor.initial_state, 0, heap, 0, pitch};
    std::lock_guard lock{mutex_};
    const auto handle = texture_pool_.Create();
    try {
      textures_.emplace(Key(handle), std::move(record));
    } catch (...) {
      (void)texture_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
}

void MetalDevice::TransferTexture(TextureHandle texture, std::span<std::byte> data,
                                  std::span<const std::byte> pixels, std::uint32_t pitch, bool hdr,
                                  bool deferred, const SampledUpload *chain) {
  const bool upload = !pixels.empty();
  @autoreleasepool {
    if (!deferred)
      WaitIdle();
    detail::GpuPages::Lease readback_charge;
    id<MTLBuffer> staging = nil;
    id<MTLCommandBuffer> commands = nil;
    std::size_t row_bytes{};
    std::size_t row_pitch{};
    std::uint32_t height{};
    {
      std::lock_guard lock{mutex_};
      auto &record = ValidateTextureLocked(texture);
      Require(record.sampled == bool(chain), "immutable sampled texture");
      Require(((!upload || hdr) && record.descriptor.format == TextureFormat::Rgba16Float) ||
                  (!hdr && (record.descriptor.format == TextureFormat::Rgba8Unorm ||
                            record.descriptor.format == TextureFormat::Bgra8Unorm)),
              "Metal texture readback requires a color format");
      Require(record.logical_state != ResourceState::Undefined,
              "reading a Metal texture with undefined contents");
      row_bytes = static_cast<std::size_t>(record.descriptor.width) *
                  (record.descriptor.format == TextureFormat::Rgba16Float ? 8 : 4);
      height = record.descriptor.height;
      if (upload) {
        if (!chain)
          Require(!record.heap && !record.last_use &&
                      record.logical_state == ResourceState::ShaderRead && pitch == row_bytes &&
                      pixels.size() == row_bytes * height,
                  "expected tightly packed color for a fresh shader-read texture");
      } else
        Require(data.size() == row_bytes * height, "invalid texture readback size");
      row_pitch = (row_bytes + 255) & ~std::size_t{255};
      const auto align = [](std::size_t pitch) { return (pitch + 255) & ~std::size_t{255}; };
      auto total = row_pitch * height;
      if (chain) {
        total = 0;
        for (unsigned i = 0; i < chain->CopyCount(); ++i) {
          if (chain->patch) {
            const auto layout = chain->Patch(i);
            total += align(layout.pitch) * layout.rows;
          } else
            total += align(chain->levels[i].pitch) * chain->levels[i].rows;
        }
      }
      readback_charge = pages_.Auxiliary(total);
      staging = [device_ newBufferWithLength:total options:MTLResourceStorageModeShared];
      const bool copy = deferred && copy_queue_;
      commands = [(copy ? copy_queue_ : queue_) commandBuffer];
      if (!staging || !commands)
        throw std::runtime_error("Metal texture readback allocation failed");
      if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *)) {
        if (record.sparseParent) {
          if (chain->Recycling()) {
            auto unmap = [commands resourceStateCommandEncoder];
            if (!unmap)
              throw std::runtime_error("Metal sparse unmap encoder unavailable");
            for (const auto &item : chain->patches) {
              const auto old = item.release;
              if (!old.Full())
                [unmap updateTextureMapping:record.sparseParent
                                       mode:MTLSparseTextureMappingModeUnmap
                                     region:MTLRegionMake2D(old.x / record.tileWidth,
                                                            old.y / record.tileHeight, 1, 1)
                                   mipLevel:record.base
                                      slice:0];
            }
            [unmap endEncoding];
          }
          auto states = [commands resourceStateCommandEncoder];
          if (!states)
            throw std::runtime_error("Metal sparse mapping encoder unavailable");
          const auto tail = record.sparseParent.firstMipmapInTail;
          for (unsigned i = 0; i < chain->CopyCount() && record.base + chain->Mip(i) < tail; ++i) {
            const auto level = chain->patch
                                   ? chain->patches[i].region
                                   : chain->Coverage(i, record.tileWidth, record.tileHeight);
            const auto region =
                MTLRegionMake2D(level.x / record.tileWidth, level.y / record.tileHeight,
                                (level.width + record.tileWidth - 1) / record.tileWidth,
                                (level.height + record.tileHeight - 1) / record.tileHeight);
            [states updateTextureMapping:record.sparseParent
                                    mode:MTLSparseTextureMappingModeMap
                                  region:region
                                mipLevel:record.base + chain->Mip(i)
                                   slice:0];
          }
          if (!chain->patch && record.sparseParent.tailSizeInBytes)
            [states updateTextureMapping:record.sparseParent
                                    mode:MTLSparseTextureMappingModeMap
                                  region:MTLRegionMake2D(0, 0, 1, 1)
                                mipLevel:tail
                                   slice:0];
          [states endEncoding];
        }
      }
      id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
      if (!blit)
        throw std::runtime_error("Metal texture readback encoder creation failed");
      if (chain) {
        std::size_t offset{};
        for (unsigned i = 0; i < chain->CopyCount(); ++i) {
          const unsigned mip = chain->Mip(i);
          const auto &level = chain->levels[mip];
          SampledRegion box{0, 0, level.width, level.height};
          auto stride = align(level.pitch);
          unsigned rows = level.rows;
          auto *destination = static_cast<std::byte *>(staging.contents) + offset;
          if (chain->patch) {
            box = chain->patches[i].region;
            const auto layout = chain->Patch(i);
            stride = align(layout.pitch);
            rows = layout.rows;
            detail::StagePatch(destination, stride, layout, record.descriptor.format);
          } else {
            if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *))
              if (record.sparseParent && record.base + mip < record.sparseParent.firstMipmapInTail)
                box = chain->Coverage(mip, record.tileWidth, record.tileHeight);
            const auto block = chain->encoding == TextureEncoding::Raw ? 1u : 4u;
            const auto unit = level.pitch / ((level.width + block - 1) / block);
            const auto rowBytes = ((box.width + block - 1) / block) * unit;
            for (unsigned y = 0; y < (box.height + block - 1) / block; ++y) {
              const auto src = (box.y / block + y) * level.pitch + box.x / block * unit;
              detail::StageColor(destination + y * stride, stride,
                                 level.bytes.subspan(src, rowBytes), rowBytes,
                                 record.descriptor.format);
            }
          }
          const auto imageBytes = stride * rows;
          id<MTLTexture> target = record.sparseParent ? record.sparseParent : record.texture;
          [blit copyFromBuffer:staging
                     sourceOffset:offset
                sourceBytesPerRow:stride
              sourceBytesPerImage:imageBytes
                       sourceSize:MTLSizeMake(box.width, box.height, 1)
                        toTexture:target
                 destinationSlice:0
                 destinationLevel:record.base + mip
                destinationOrigin:MTLOriginMake(box.x, box.y, 0)];
          offset += imageBytes;
        }
      } else if (upload) {
        detail::StageColor(static_cast<std::byte *>(staging.contents), row_pitch, pixels, pitch,
                           record.descriptor.format);
        [blit copyFromBuffer:staging
                   sourceOffset:0
              sourceBytesPerRow:row_pitch
            sourceBytesPerImage:row_pitch * height
                     sourceSize:MTLSizeMake(record.descriptor.width, height, 1)
                      toTexture:record.texture
               destinationSlice:0
               destinationLevel:0
              destinationOrigin:MTLOriginMake(0, 0, 0)];
      } else
        [blit copyFromTexture:record.texture
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(record.descriptor.width, height, 1)
                            toBuffer:staging
                   destinationOffset:0
              destinationBytesPerRow:row_pitch
            destinationBytesPerImage:row_pitch * height];
      [blit endEncoding];
      [commands commit];
      ++record.revision;
      if (deferred) {
        if (copy)
          ++diagnostics_.native_copy_queue_submissions;
        transfers_[upload_slot_] = {std::move(readback_charge), staging, commands};
        upload_records_[upload_slot_] = &record;
        if (chain && chain->SparseRequested()) {
          if (record.sparseParent) {
            ++diagnostics_.sparse_mip_uploads;
            if (copy)
              ++diagnostics_.sparse_copy_queue_uploads;
          } else
            ++diagnostics_.dense_mip_fallbacks;
        }
        return;
      }
    }
    [commands waitUntilCompleted];
    if (commands.status == MTLCommandBufferStatusError)
      throw DeviceLostError("Metal texture transfer failed: " + ErrorDescription(commands.error));
    if (upload)
      return;
    for (std::uint32_t row = 0; row < height; ++row)
      std::memcpy(data.data() + row * row_bytes,
                  static_cast<const std::byte *>(staging.contents) + row * row_pitch, row_bytes);
    std::lock_guard lock{mutex_};
    ++diagnostics_.readbacks;
  }
}

void MetalDevice::DestroyTexture(TextureHandle texture) {
  std::lock_guard lock{mutex_};
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "destroying invalid Metal texture");
  const auto &record = found->second;
  if (record.sampled || record.slice || reuse_ || independent_ || record.heap)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Metal texture in flight");
  if (@available(macOS 10.13, iOS 11.0, *))
    if (!record.sampled && reuse_ && !record.heap && !record.slice)
      retired_.PutTexture(record.texture, record.descriptor, record.logical_state,
                          record.texture.allocatedSize, diagnostics_);
  textures_.erase(found);
  Require(texture_pool_.Destroy(texture), "destroying stale Metal texture");
}

BufferHandle MetalDevice::CreateBuffer(const BufferDescriptor &descriptor) {
  if (descriptor.size == 0)
    throw std::invalid_argument("invalid Metal buffer size");
  id<MTLBuffer> buffer = nil;
  detail::GpuPages::Lease slice;
  if (pages_.Enabled()) {
    if (descriptor.size > UINT64_MAX - 255)
      throw GpuBudgetExceeded{};
    slice = pages_.Allocate(
        (descriptor.size + 255) & ~std::uint64_t{255}, 256, 1, [&](std::uint64_t bytes) {
          auto page = std::make_shared<MetalBufferPage>();
          page->buffer = [device_ newBufferWithLength:bytes options:MTLResourceStorageModeShared];
          if (!page->buffer)
            throw std::runtime_error("Metal buffer page allocation failed");
          return page;
        });
    buffer = slice->Storage<MetalBufferPage>().buffer;
  } else if (reuse_) {
    std::lock_guard lock{mutex_};
    buffer = retired_.TakeBuffer(descriptor.size, diagnostics_);
  }
  if (!buffer)
    buffer = [device_ newBufferWithLength:descriptor.size options:MTLResourceStorageModeShared];
  if (!buffer)
    throw std::runtime_error("Metal buffer creation failed");
  std::lock_guard lock{mutex_};
  const auto handle = buffer_pool_.Create();
  try {
    buffers_.emplace(Key(handle), BufferRecord{std::move(slice), descriptor, buffer});
  } catch (...) {
    (void)buffer_pool_.Destroy(handle);
    throw;
  }
  return handle;
}

detail::BudgetSample MetalDevice::SampleBudget() {
  if (@available(macOS 10.13, iOS 16.0, *)) {
    auto bytes = device_.recommendedMaxWorkingSetSize;
    if (bytes)
      return {GpuBudgetSource::MetalWorkingSet, bytes, device_.currentAllocatedSize};
  }
  const auto estimate = [NSProcessInfo processInfo].physicalMemory / 4;
  if (estimate)
    return {GpuBudgetSource::SystemEstimate, estimate, 0};
  throw std::runtime_error("Metal working set unavailable");
}
GpuMemoryStep MetalDevice::Advance(bool wait) {
  @autoreleasepool {
    std::lock_guard lock{mutex_};
    auto completed = PollCompletedLocked();
    Require(!completion_failure_, "Metal relocation unavailable");
    return Step(
        buffers_, textures_, completed,
        [&](TextureRecord *t, BufferRecord *b) {
          auto cmd = [relocation_queue_ commandBuffer];
          if (!cmd)
            throw std::runtime_error("Metal relocation command buffer unavailable");
          id<MTLTexture> target = nil;
          if (t) {
            auto &d = t->descriptor;
            auto desc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:ToPixelFormat(d.format)
                                                                   width:d.width
                                                                  height:d.height
                                                               mipmapped:NO];
            desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            desc.storageMode = MTLStorageModePrivate;
            target = PlaceTexture(destination_, desc, t->pitch);
            for (auto &m : aliases_) {
              auto sibling = std::make_shared<MetalSibling>();
              sibling->texture = PlaceTexture(destination_, desc, t->pitch);
              if (!sibling->texture)
                throw std::runtime_error("Metal alias sibling unavailable");
              m.native = sibling;
            }
            if (!target)
              throw std::runtime_error("Metal relocation texture unavailable");
          }
          auto blit = [cmd blitCommandEncoder];
          if (!blit)
            throw std::runtime_error("Metal relocation encoder unavailable");
          if (t) {
            if (preserve_texture_ && t->logical_state != ResourceState::Undefined)
              [blit copyFromTexture:t->texture
                        sourceSlice:0
                        sourceLevel:0
                       sourceOrigin:MTLOriginMake(0, 0, 0)
                         sourceSize:MTLSizeMake(t->descriptor.width, t->descriptor.height, 1)
                          toTexture:target
                   destinationSlice:0
                   destinationLevel:0
                  destinationOrigin:MTLOriginMake(0, 0, 0)];
          } else {
            [blit copyFromBuffer:b->buffer
                     sourceOffset:b->Offset()
                         toBuffer:destination_->Storage<MetalBufferPage>().buffer
                destinationOffset:destination_->offset
                             size:destination_->bytes];
          }
          [blit endEncoding];
          replacement_ = target;
          relocation_ = cmd;
          [cmd commit];
        },
        [&](TextureRecord *t, BufferRecord *b) {
          if (wait)
            [relocation_ waitUntilCompleted];
          auto status = relocation_.status;
          if (status == MTLCommandBufferStatusError)
            throw DeviceLostError("Metal relocation failed");
          if (status != MTLCommandBufferStatusCompleted)
            return false;
          if (t) {
            t->texture = replacement_;
            if (destination_->alias)
              t->heap = destination_->Storage<MetalTexturePage>().heap;
            for (auto &m : aliases_) {
              auto &other = *static_cast<TextureRecord *>(m.record);
              other.texture = static_cast<MetalSibling *>(m.native.get())->texture;
              other.heap = t->heap;
            }
          } else {
            b->buffer = destination_->Storage<MetalBufferPage>().buffer;
            b->lane = 0;
          }
          relocation_ = nil;
          replacement_ = nil;
          return true;
        });
  }
}

void MetalDevice::WriteBuffer(BufferHandle buffer, std::uint64_t offset,
                              std::span<const std::byte> data) {
  std::lock_guard lock{mutex_};
  auto &record = ValidateBufferLocked(buffer);
  Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
          "Metal buffer upload exceeds allocation");
  if (pages_.Enabled() || independent_ || reuse_)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Metal buffer in flight");
  std::memcpy(static_cast<std::byte *>(record.buffer.contents) + record.Offset() + offset,
              data.data(), data.size());
  ++record.revision;
}

void MetalDevice::ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                                       std::span<std::byte> data) {
  WaitIdle();
  std::lock_guard lock{mutex_};
  auto &record = ValidateBufferLocked(buffer);
  Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
          "Metal buffer readback exceeds allocation");
  if (data.empty())
    return;
  // These buffers are shared, hazard-tracked allocations. Queue completion makes GPU writes
  // visible to the CPU; no managed/private-storage synchronization or production readback.
  std::memcpy(data.data(),
              static_cast<const std::byte *>(record.buffer.contents) + record.Offset() + offset,
              data.size());
  ++diagnostics_.readbacks;
}

void MetalDevice::DestroyBuffer(BufferHandle buffer) {
  std::lock_guard lock{mutex_};
  const auto found = buffers_.find(Key(buffer));
  if (found != buffers_.end())
    CheckAccess(&found->second);
  Require(buffer_pool_.Contains(buffer) && found != buffers_.end(),
          "destroying invalid Metal buffer");
  const auto &record = found->second;
  if (pages_.Enabled() || independent_ || reuse_)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Metal buffer in flight");
  if (@available(macOS 10.13, iOS 11.0, *))
    if (reuse_ && !record.slice)
      retired_.PutBuffer(record.buffer, record.descriptor.size, record.buffer.allocatedSize,
                         diagnostics_);
  buffers_.erase(found);
  Require(buffer_pool_.Destroy(buffer), "destroying stale Metal buffer");
}

PipelineHandle MetalDevice::CreatePipeline(const PipelineDescriptor &descriptor) {
  @autoreleasepool {
    RequirePipelineCapabilities(Capabilities(), descriptor);
    if (descriptor.layout_hash == 0 || descriptor.shader_hash == 0)
      throw std::invalid_argument("pipeline hashes must be non-zero");
    NSError *error = nil;
    PipelineRecord record{pages_.ReservePipeline(), descriptor};
    if (descriptor.type == PipelineType::Compute) {
      id<MTLFunction> selected_compute = compute_function_;
      if (descriptor.compute_shader != ComputeShaderVariant::GPUDriven) {
        const auto *environment =
            detail::ComputeReferenceEnvironment(descriptor.compute_shader, Backend::Metal);
        const auto *path = std::getenv(environment);
        if (!path || !*path)
          throw std::runtime_error("required compute reference Metal artifact is unset");
        NSString *source = [NSString stringWithContentsOfFile:[NSString stringWithUTF8String:path]
                                                     encoding:NSUTF8StringEncoding
                                                        error:&error];
        if (!source || source.length == 0)
          throw std::runtime_error("compute reference Metal artifact is missing or empty");
        MTLCompileOptions *reference_options = [MTLCompileOptions new];
        // Keep explicit NaN/Inf rejection valid, including on the older supported Metal SDKs.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        reference_options.fastMathEnabled = NO;
#pragma clang diagnostic pop
        id<MTLLibrary> library = [device_ newLibraryWithSource:source
                                                       options:reference_options
                                                         error:&error];
        if (!library)
          throw std::runtime_error("compute reference Metal compilation failed: " +
                                   ErrorDescription(error));
        selected_compute = [library newFunctionWithName:@"computeMain"];
        if (!selected_compute)
          throw std::runtime_error("compute reference Metal entry is missing");
      }
      record.compute_pipeline = [device_ newComputePipelineStateWithFunction:selected_compute
                                                                       error:&error];
      if (!record.compute_pipeline)
        throw std::runtime_error("Metal compute pipeline creation failed: " +
                                 ErrorDescription(error));
    } else {
      MTLRenderPipelineDescriptor *pipeline_descriptor = [MTLRenderPipelineDescriptor new];
      pipeline_descriptor.vertexFunction = vertex_function_;
      pipeline_descriptor.fragmentFunction = fragment_function_;
      if (descriptor.sample_mips) {
        auto lib =
            [device_ newLibraryWithSource:[NSString stringWithUTF8String:kFallbackMetalShader]
                                  options:nil
                                    error:&error];
        pipeline_descriptor.vertexFunction = [lib newFunctionWithName:@"vertexMain"];
        pipeline_descriptor.fragmentFunction = [lib newFunctionWithName:@"mipMain"];
        if (!pipeline_descriptor.vertexFunction || !pipeline_descriptor.fragmentFunction)
          throw std::runtime_error("missing Metal mip functions");
      }
      if (descriptor.graphics_shader == GraphicsShaderVariant::PreTessellatedPatch) {
        const auto *path = std::getenv("NEXORA_SLANG_PRETESSELLATED_METAL_PATH");
        if (!path || !*path)
          throw std::runtime_error("required pre-tessellated Metal artifact is unset");
        NSString *source = [NSString stringWithContentsOfFile:[NSString stringWithUTF8String:path]
                                                     encoding:NSUTF8StringEncoding
                                                        error:&error];
        if (!source || source.length == 0)
          throw std::runtime_error("pre-tessellated Metal artifact is missing or empty");
        id<MTLLibrary> fallback_library = [device_ newLibraryWithSource:source
                                                                options:nil
                                                                  error:&error];
        if (!fallback_library)
          throw std::runtime_error("pre-tessellated Metal compilation failed: " +
                                   ErrorDescription(error));
        pipeline_descriptor.vertexFunction =
            [fallback_library newFunctionWithName:@"preTessellatedVertexMain"];
        pipeline_descriptor.fragmentFunction =
            [fallback_library newFunctionWithName:@"fragmentMain"];
        if (!pipeline_descriptor.vertexFunction || !pipeline_descriptor.fragmentFunction)
          throw std::runtime_error("pre-tessellated Metal entry functions are missing");
      }

      pipeline_descriptor.colorAttachments[0].pixelFormat = ToPixelFormat(descriptor.color_format);
      pipeline_descriptor.colorAttachments[0].blendingEnabled = NO;
      record.pipeline = [device_ newRenderPipelineStateWithDescriptor:pipeline_descriptor
                                                                error:&error];
      if (!record.pipeline)
        throw std::runtime_error("Metal pipeline creation failed: " + ErrorDescription(error));
    }
    std::lock_guard lock{mutex_};
    const auto handle = pipeline_pool_.Create();
    pipelines_.emplace(Key(handle), std::move(record));
    return handle;
  }
}

void MetalDevice::DestroyPipeline(PipelineHandle pipeline) {
  std::lock_guard lock{mutex_};
  const auto found = pipelines_.find(Key(pipeline));
  Require(pipeline_pool_.Contains(pipeline) && found != pipelines_.end(),
          "destroying invalid Metal pipeline");
  pipelines_.erase(found);
  Require(pipeline_pool_.Destroy(pipeline), "destroying stale Metal pipeline");
}

std::unique_ptr<CommandList> MetalDevice::CreateCommandList(QueueType queue) {
  if (!IsValidQueue(queue) || (queue == QueueType::Copy && !copy_queue_))
    throw std::invalid_argument("Metal backend only supports graphics and compute queues");
  auto list = std::make_unique<MetalCommandList>(*this, queue);
  list->memory_pin_ = recording_pin_;
  return list;
}

void MetalDevice::Require(bool condition, const char *message) {
  if (condition)
    return;
  ++diagnostics_.validation_errors;
  throw std::logic_error(message);
}

MetalDevice::TextureRecord &MetalDevice::ValidateTextureLocked(TextureHandle texture) {
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "command list references invalid Metal texture");
  return found->second;
}

MetalDevice::PipelineRecord &MetalDevice::ValidatePipeline(PipelineHandle pipeline) {
  std::lock_guard lock{mutex_};
  const auto found = pipelines_.find(Key(pipeline));
  Require(pipeline_pool_.Contains(pipeline) && found != pipelines_.end(),
          "binding invalid Metal pipeline");
  return found->second;
}

MetalDevice::BufferRecord &MetalDevice::ValidateBuffer(BufferHandle buffer) {
  std::lock_guard lock{mutex_};
  return ValidateBufferLocked(buffer);
}

MetalDevice::BufferRecord &MetalDevice::ValidateBufferLocked(BufferHandle buffer) {
  const auto found = buffers_.find(Key(buffer));
  if (found != buffers_.end())
    CheckAccess(&found->second);
  Require(buffer_pool_.Contains(buffer) && found != buffers_.end(),
          "operation references invalid Metal buffer");
  return found->second;
}

std::uint64_t MetalDevice::SubmitInternal(CommandList &commands, bool wait) {
  @autoreleasepool {
    auto *validated = dynamic_cast<MetalCommandList *>(&commands);
    std::uint64_t value{};
    {
      std::lock_guard lock{mutex_};
      Require(validated != nullptr, "command list belongs to another device");
      Require(validated->BelongsTo(*this), "command list belongs to another device");
      Require(validated->IsClosed(), "cannot submit an open command list");
      Require(!validated->IsSubmitted(), "command list was already submitted");
      for (const auto &entry : validated->texture_snapshots_) {
        Require(ValidateTextureLocked(entry.second.handle).revision == entry.second.revision,
                "stale Metal texture recording snapshot");
      }
      for (const auto &entry : validated->reference_buffers_) {
        Require(ValidateBufferLocked(entry.second.handle).revision == entry.second.revision,
                "stale Metal modern-reference buffer snapshot");
      }
      Require(!owned_commands_.Poisoned() && !completion_failure_,
              "submission queue requires drain or device recovery");
      Require(submitted_submission_ != (std::numeric_limits<std::uint64_t>::max)(),
              "submission value exhausted");
      const auto completion = std::find_if(completions_.begin(), completions_.end(),
                                           [](const auto &entry) { return !entry.value; });
      Require(completion != completions_.end(), "native completion capacity exhausted");
      validated->Close();
      const auto target_queue =
          queue_handoffs_requested_ ? validated->queue_type_ : QueueType::Graphics;
      const auto lane = independent_ ? static_cast<std::size_t>(target_queue) : 0U;
      detail::QueueValues required{};
      for (const auto &entry : validated->accesses_) {
        const auto &record = ValidateBufferLocked(entry.second);
        if (independent_)
          required[record.lane] = std::max(required[record.lane], record.last_use);
      }
      if (!independent_ && queue_handoffs_requested_ && target_queue != last_native_queue_)
        required[0] = submitted_submission_;
      // Placement aliases have different resource identities. Join the preceding graphics
      // command buffer explicitly even when both encoders belong to the same queue.
      if (validated->uses_heap_)
        required[0] = std::max(required[0], last_graphics_);
      id<MTLCommandBuffer> dependency = nil;
      if (@available(macOS 10.14, iOS 12.0, *)) {
        for (std::size_t i = 0; i < required.size(); ++i)
          if (required[i] && (!independent_ || i != lane || validated->uses_heap_)) {
            dependency = validated->handoff_gate_;
            if (!dependency)
              throw std::runtime_error("Metal queue handoff gate unavailable");
            [dependency encodeWaitForEvent:timelines_[i] value:required[i]];
            ++diagnostics_.native_queue_gpu_waits;
          }
        if (timeline_enabled_)
          [validated->command_buffer_ encodeSignalEvent:timelines_[lane]
                                                  value:submitted_submission_ + 1];
      }
      // Commit the wait before the already recorded encoders.
      if (dependency)
        [dependency commit];
      [validated->command_buffer_ commit];
      last_native_queue_ = target_queue;
      if (queue_handoffs_requested_) {
        if (target_queue == QueueType::Copy)
          ++diagnostics_.native_copy_queue_submissions;
        else if (target_queue == QueueType::Compute)
          ++diagnostics_.native_compute_queue_submissions;
        else
          ++diagnostics_.native_graphics_queue_submissions;
      }
      if (timeline_enabled_)
        ++diagnostics_.native_timeline_signals;
      for (const auto &entry : validated->texture_snapshots_) {
        auto &texture = textures_.at(entry.first);
        texture.logical_state = entry.second.state;
        texture.last_use = submitted_submission_ + 1;
        if (texture.slice)
          texture.slice->Use(entry.first, texture.last_use, entry.second.order);
        ++texture.revision;
      }
      for (const auto &entry : validated->reference_buffers_)
        if (entry.second.writes)
          ++buffers_.at(entry.first).revision;
      validated->MarkSubmitted();
      ++diagnostics_.submitted_command_lists;
      diagnostics_.barriers += validated->Barriers();
      diagnostics_.draw_calls += validated->DrawCalls();
      diagnostics_.compute_dispatches += validated->Dispatches();
      diagnostics_.indirect_draw_calls += validated->IndirectDraws();
      value = ++submitted_submission_;
      for (const auto &entry : validated->accesses_) {
        auto &record = buffers_.at(entry.first);
        record.lane = lane;
        record.last_use = value;
        if (validated->copy_destinations_.contains(entry.first))
          ++record.revision;
      }
      if (target_queue == QueueType::Graphics)
        last_graphics_ = value;
      completion->lane = lane;
      completion->value = value;
      completion->buffer = validated->command_buffer_;
      completion->dependency = dependency;
      validated->handoff_gate_ = nil;
    }
    if (wait) {
      {
        std::lock_guard lock{mutex_};
        ++diagnostics_.synchronous_submission_waits;
      }
      WaitForSubmission(value);
      FinishSubmission(*validated, value);
    }
    return value;
  }
}

std::uint64_t MetalDevice::Submit(CommandList &commands) { return SubmitInternal(commands, true); }

std::uint64_t MetalDevice::SubmitOwned(std::unique_ptr<CommandList> commands) {
  auto *validated = dynamic_cast<MetalCommandList *>(commands.get());
  {
    std::lock_guard lock{mutex_};
    Require(owned_deferred_enabled_, "owned deferred submission was not enabled");
    Require(validated && validated->BelongsTo(*this),
            "owned command list belongs to another device");
    Require(validated->IsClosed() && !validated->IsSubmitted(),
            "owned command list is open or already submitted");
  }
  CollectCompletedSubmissions();
  const auto slot = owned_commands_.Reserve(std::move(commands));
  try {
    const auto value = SubmitInternal(owned_commands_.Commands(slot), false);
    owned_commands_.Publish(slot, value);
    std::lock_guard lock{mutex_};
    ++diagnostics_.owned_deferred_submissions;
    diagnostics_.owned_deferred_pending = owned_commands_.Size();
    return value;
  } catch (...) {
    owned_commands_.Reject(slot, validated->IsSubmitted());
    std::lock_guard lock{mutex_};
    diagnostics_.owned_deferred_pending = owned_commands_.Size();
    throw;
  }
}

void MetalDevice::FinishSubmission(MetalCommandList &commands, std::uint64_t value) {
  std::optional<double> measured;
  const bool succeeded =
      value && commands.command_buffer_.status == MTLCommandBufferStatusCompleted;
  if (succeeded && gpu_timing_enabled_) {
    if (@available(macOS 10.15, iOS 10.3, *)) {
      const double begin = commands.command_buffer_.GPUStartTime;
      const double end = commands.command_buffer_.GPUEndTime;
      const double duration = (end - begin) * 1000;
      if (std::isfinite(begin) && begin > 0 && std::isfinite(end) && end >= begin &&
          std::isfinite(duration))
        measured = duration;
    }
  }
  std::lock_guard lock{mutex_};
  if (measured && independent_ && commands.queue_type_ != QueueType::Copy) {
    if (@available(macOS 10.15, iOS 10.3, *)) {
      const double start = commands.command_buffer_.GPUStartTime * 1000;
      overlap_.Add(diagnostics_.queue_overlap, commands.queue_type_ == QueueType::Compute, start,
                   start + *measured);
    }
  }
  if (succeeded && gpu_timing_enabled_)
    detail::PublishGpuTiming(diagnostics_.gpu_timing, GpuTimingSource::MetalCommandBuffer, value,
                             measured);
}

std::uint64_t MetalDevice::PollCompletedLocked() const noexcept {
  detail::QueueValues timeline_values{};
  if (timeline_enabled_) {
    ++timeline_queries_;
    if (@available(macOS 10.14, iOS 12.0, *))
      for (std::size_t i = 0; i < timelines_.size(); ++i)
        if (timelines_[i])
          timeline_values[i] = timelines_[i].signaledValue;
  }
  for (;;) {
    if (completed_submission_ == submitted_submission_)
      break;
    const auto next = completed_submission_ + 1;
    const auto at = std::find_if(completions_.begin(), completions_.end(),
                                 [next](const auto &entry) { return entry.value == next; });
    if (at == completions_.end())
      break;
    const auto status = at->buffer.status;
    const auto dependency_status =
        at->dependency ? at->dependency.status : MTLCommandBufferStatusCompleted;
    if (status == MTLCommandBufferStatusCompleted &&
        dependency_status == MTLCommandBufferStatusCompleted &&
        (!timeline_enabled_ || timeline_values[at->lane] >= next))
      completed_submission_ = next;
    else {
      if (status == MTLCommandBufferStatusError || dependency_status == MTLCommandBufferStatusError)
        completion_failure_ = next;
      break;
    }
  }
  return completed_submission_;
}

void MetalDevice::ReleaseCompletedLocked(std::uint64_t completed) {
  for (auto &entry : completions_)
    if (entry.value && entry.value <= completed) {
      entry.buffer = nil;
      entry.dependency = nil;
      entry.value = 0;
    }
}

std::uint64_t MetalDevice::CompletedSubmissionValue() const noexcept {
  std::lock_guard lock{mutex_};
  return PollCompletedLocked();
}

std::size_t MetalDevice::CollectCompletedSubmissions() {
  std::uint64_t completed{};
  {
    std::lock_guard lock{mutex_};
    completed = PollCompletedLocked();
    if (completion_failure_)
      throw DeviceLostError("Metal submission completion failed");
    ReleaseCompletedLocked(completed);
  }
  const auto retired =
      owned_commands_.Collect(completed, [this](CommandList &commands, std::uint64_t value) {
        FinishSubmission(static_cast<MetalCommandList &>(commands), value);
      });
  std::lock_guard lock{mutex_};
  diagnostics_.owned_deferred_retirements += retired;
  diagnostics_.owned_deferred_pending = owned_commands_.Size();
  return retired;
}

void MetalDevice::WaitForSubmission(std::uint64_t value) {
  @autoreleasepool {
    std::array<id<MTLCommandBuffer>, Device::MaximumOwnedSubmissions + 1> pending{};
    std::size_t count = 0;
    {
      std::lock_guard lock{mutex_};
      Require(value <= submitted_submission_, "waiting for an unknown Metal submission");
      if (timeline_enabled_ && value)
        ++diagnostics_.native_timeline_wait_requests;
      PollCompletedLocked();
      for (const auto &entry : completions_)
        if (entry.value > completed_submission_ && entry.value <= value)
          pending[count++] = entry.buffer;
    }
    for (std::size_t i = 0; i < count; ++i) {
      [pending[i] waitUntilCompleted];
      if (pending[i].status == MTLCommandBufferStatusError)
        throw DeviceLostError("Metal command buffer failed: " + ErrorDescription(pending[i].error));
    }
    CollectCompletedSubmissions();
  }
}

void MetalDevice::Present(TextureHandle texture) {
  std::lock_guard lock{mutex_};
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "presenting invalid Metal texture");
  Require(found->second.logical_state == ResourceState::Present,
          "present texture is not in Present state");
  ++diagnostics_.presents;
}

void MetalDevice::WaitIdle() {
  @autoreleasepool {
    if (copy_queue_) {
      for (auto &transfer : transfers_)
        if (transfer.commands) {
          [transfer.commands waitUntilCompleted];
          if (transfer.commands.status == MTLCommandBufferStatusError)
            throw DeviceLostError("Metal copy upload failed");
        }
    }
    id<MTLCommandBuffer> command_buffer = [queue_ commandBuffer];
    if (!command_buffer)
      throw std::runtime_error("Metal idle command buffer creation failed");
    [command_buffer commit];
    [command_buffer waitUntilCompleted];
    if (command_buffer.status == MTLCommandBufferStatusError)
      throw DeviceLostError("Metal idle command buffer failed: " +
                            ErrorDescription(command_buffer.error));
    std::array<id<MTLCommandBuffer>, Device::MaximumOwnedSubmissions + 1> pending{};
    std::size_t count = 0;
    {
      std::lock_guard lock{mutex_};
      for (const auto &entry : completions_)
        if (entry.value)
          pending[count++] = entry.buffer;
    }
    bool failed = false;
    for (std::size_t i = 0; i < count; ++i) {
      [pending[i] waitUntilCompleted];
      failed = failed || pending[i].status == MTLCommandBufferStatusError;
    }
    {
      std::lock_guard lock{mutex_};
      for (const auto &entry : completions_)
        if (entry.value &&
            (entry.buffer.status == MTLCommandBufferStatusError ||
             (entry.dependency && entry.dependency.status == MTLCommandBufferStatusError))) {
          failed = true;
          if (!completion_failure_ || entry.value < completion_failure_)
            completion_failure_ = entry.value;
        }
      completed_submission_ = submitted_submission_;
      ReleaseCompletedLocked(completed_submission_);
    }
    DrainMove();
    const auto retired = owned_commands_.Drain([this](CommandList &commands, std::uint64_t value) {
      FinishSubmission(static_cast<MetalCommandList &>(commands), value);
    });
    {
      std::lock_guard lock{mutex_};
      diagnostics_.owned_deferred_retirements += retired;
      diagnostics_.owned_deferred_pending = 0;
    }
    if (failed)
      throw DeviceLostError("Metal submission failed; native queue drained");
  }
}

MetalDevice::~MetalDevice() {
  [relocation_ waitUntilCompleted];
  try {
    WaitIdle();
  } catch (...) {
    // General device-loss recovery is separate; ARC keeps native command buffers retained.
  }
}

DeviceDiagnostics MetalDevice::Diagnostics() const noexcept {
  std::lock_guard lock{mutex_};
  auto result = diagnostics_;
  result.native_timeline_queries = timeline_queries_;
  return result;
}

MetalCommandList::MetalCommandList(MetalDevice &device, QueueType queue)
    : device_(device), queue_type_(queue) {
  @autoreleasepool {
    id<MTLCommandQueue> native_queue =
        queue == QueueType::Copy                                           ? device_.copy_queue_
        : device_.queue_handoffs_requested_ && queue == QueueType::Compute ? device_.compute_queue_
                                                                           : device_.queue_;
    if (device_.queue_handoffs_requested_) {
      // Reserve the empty gate while allocating/recording, never when publishing owned work.
      handoff_gate_ = [native_queue commandBuffer];
      if (!handoff_gate_)
        throw std::runtime_error("Metal queue handoff reservation failed");
    }
    command_buffer_ = [native_queue commandBuffer];
    if (!command_buffer_)
      throw std::runtime_error("Metal command buffer creation failed");
  }
}

MetalCommandList::~MetalCommandList() {
  @autoreleasepool {
    if (encoder_)
      [encoder_ endEncoding];
    if (compute_encoder_)
      [compute_encoder_ endEncoding];
    encoder_ = nil;
    compute_encoder_ = nil;
    command_buffer_ = nil;
    indirect_buffer_ = nil;
    texture_snapshots_.clear();
  }
}

MetalCommandList::TextureSnapshot &MetalCommandList::SnapshotTexture(TextureHandle handle) {
  std::lock_guard lock{device_.mutex_};
  const auto &texture = device_.ValidateTextureLocked(handle);
  uses_heap_ |= texture.heap != nil || (texture.slice && texture.slice->alias);
  const auto key = Key(handle);
  auto entry = texture_snapshots_.find(key);
  if (entry == texture_snapshots_.end())
    entry = texture_snapshots_
                .emplace(key, TextureSnapshot{handle, texture.revision, texture.logical_state,
                                              texture.descriptor.format, texture.descriptor.width,
                                              texture.descriptor.height, texture.texture,
                                              texture_snapshots_.size()})
                .first;
  device_.Require(entry->second.revision == texture.revision,
                  "Metal texture changed during command recording");
  return entry->second;
}

void MetalCommandList::Transition(const Barrier &barrier) {
  {
    std::lock_guard lock{device_.mutex_};
    if (device_.ValidateTextureLocked(barrier.texture).sampled)
      throw std::logic_error("immutable sampled texture");
  }
  if (device_.queue_handoffs_requested_ && queue_type_ != QueueType::Graphics)
    throw std::logic_error("native compute lists admit buffer compute only");
  @autoreleasepool {
    if (submitted_ || closed_)
      throw std::logic_error("cannot record a submitted command list");
    if (rendering_)
      throw std::logic_error("Metal barriers cannot occur inside rendering");
    if (!IsValidTextureBarrier(barrier))
      throw std::invalid_argument("invalid Metal texture barrier");
    auto &texture = SnapshotTexture(barrier.texture);
    if (texture.state != barrier.before) {
      std::lock_guard lock{device_.mutex_};
      device_.Require(false, "Metal barrier before-state mismatch");
    }
    if (barrier.before == barrier.after)
      return;
    texture.state = barrier.after;
    // Metal's hazard tracking orders accesses across encoders and command buffers. The
    // render-graph state transition remains explicit for validation and diagnostics.
    ++barriers_;
  }
}

void MetalCommandList::Track(BufferHandle handle) {
  if (device_.pages_.Enabled() || device_.independent_ || device_.reuse_)
    accesses_.try_emplace(Key(handle), handle);
}

void MetalCommandList::CopyBuffer(BufferHandle source, std::uint64_t from, BufferHandle destination,
                                  std::uint64_t to, std::uint64_t size) {
  @autoreleasepool {
    if (queue_type_ != QueueType::Copy || submitted_ || closed_ || source == destination || !size)
      throw std::logic_error("invalid Metal buffer copy");
    const auto &src = device_.ValidateBuffer(source);
    const auto &dst = device_.ValidateBuffer(destination);
    if (from > src.descriptor.size || size > src.descriptor.size - from ||
        to > dst.descriptor.size || size > dst.descriptor.size - to)
      throw std::out_of_range("Metal copy range");
    Track(source);
    Track(destination);
    copy_destinations_.try_emplace(Key(destination), destination);
    auto blit = [command_buffer_ blitCommandEncoder];
    if (!blit)
      throw std::runtime_error("Metal blit encoder unavailable");
    [blit copyFromBuffer:src.buffer
             sourceOffset:src.Offset() + from
                 toBuffer:dst.buffer
        destinationOffset:dst.Offset() + to
                     size:size];
    [blit endEncoding];
  }
}

void MetalCommandList::TransitionBuffer(const BufferBarrier &barrier) {
  @autoreleasepool {
    if (submitted_ || closed_ || rendering_)
      throw std::logic_error("buffer barriers require an open command list outside rendering");
    if (!IsValidBufferBarrier(barrier))
      throw std::invalid_argument("invalid buffer barrier");
    (void)device_.ValidateBuffer(barrier.buffer);
    Track(barrier.buffer);
    // Tracked shared buffers are synchronized across encoder boundaries on the native queue.
    if (compute_encoder_) {
      [compute_encoder_ endEncoding];
      compute_encoder_ = nil;
      pipeline_bound_ = false;
    }
    ++barriers_;
  }
}

void MetalCommandList::BeginRendering(const RenderingInfo &info) {
  if (device_.queue_handoffs_requested_ && queue_type_ != QueueType::Graphics)
    throw std::logic_error("native compute command lists cannot render");
  @autoreleasepool {
    if (submitted_ || closed_ || rendering_ || info.width == 0 || info.height == 0)
      throw std::logic_error("invalid Metal BeginRendering");
    if (compute_encoder_) {
      [compute_encoder_ endEncoding];
      compute_encoder_ = nil;
    }
    const auto &target = SnapshotTexture(info.color_target);
    if (target.state != ResourceState::RenderTarget || info.width > target.width ||
        info.height > target.height)
      throw std::logic_error("invalid Metal render target state/extent");
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target.texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
    encoder_ = [command_buffer_ renderCommandEncoderWithDescriptor:pass];
    if (!encoder_)
      throw std::runtime_error("Metal render encoder creation failed");
    render_target_ = info.color_target;
    width_ = info.width;
    height_ = info.height;
    rendering_ = true;
    pipeline_bound_ = false;
  }
}

void MetalCommandList::BindTexture(std::uint32_t binding, TextureHandle handle) {
  if (binding || !rendering_ || !pipeline_bound_ || !needs_mips_ || submitted_ || closed_)
    throw std::logic_error("expected mip texture at fragment slot zero");
  if (SnapshotTexture(handle).state != ResourceState::ShaderRead)
    throw std::logic_error("invalid sampled state");
  std::lock_guard lock{device_.mutex_};
  const auto &record = device_.ValidateTextureLocked(handle);
  if (!record.sampled)
    throw std::invalid_argument("expected a sampled mip chain");
  [encoder_ setFragmentTexture:record.texture atIndex:0];
  bound_mips_ = true;
}
void MetalCommandList::BindPipeline(PipelineHandle pipeline) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  @autoreleasepool {
    if (submitted_ || closed_)
      throw std::logic_error("cannot bind a pipeline on a submitted Metal command list");
    auto &record = device_.ValidatePipeline(pipeline);
    pipeline_type_ = record.descriptor.type;
    compute_shader_ = record.descriptor.compute_shader;
    needs_mips_ = record.descriptor.sample_mips;
    bound_mips_ = false;
    graphics_shader_ = record.descriptor.graphics_shader;
    if ((pipeline_type_ == PipelineType::Graphics) != rendering_)
      throw std::logic_error("Metal pipeline type does not match rendering state");
    if (pipeline_type_ == PipelineType::Compute) {
      if (!compute_encoder_)
        compute_encoder_ = [command_buffer_ computeCommandEncoder];
      if (!compute_encoder_)
        throw std::runtime_error("Metal compute encoder creation failed");
      [compute_encoder_ setComputePipelineState:record.compute_pipeline];
      for (std::uint32_t index = 0; index < storage_buffers_.size(); ++index) {
        if (storage_bound_[index]) {
          auto &buffer = device_.ValidateBuffer(storage_buffers_[index]);
          [compute_encoder_ setBuffer:buffer.buffer offset:buffer.Offset() atIndex:index];
        }
      }
    } else {
      const auto &target = SnapshotTexture(render_target_);
      if (record.descriptor.color_format != target.format) {
        std::lock_guard lock{device_.mutex_};
        device_.Require(false, "Metal pipeline format does not match render target");
      }
      [encoder_ setRenderPipelineState:record.pipeline];
      [encoder_ setVertexBuffer:device_.uniform_buffer_ offset:0 atIndex:0];
    }
    pipeline_bound_ = true;
  }
}

void MetalCommandList::BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  @autoreleasepool {
    if (submitted_ || closed_ || rendering_ || binding >= storage_buffers_.size())
      throw std::logic_error("invalid Metal storage-buffer binding");
    auto &record = device_.ValidateBuffer(buffer);
    Track(buffer);
    storage_buffers_[binding] = buffer;
    storage_bound_[binding] = true;
    if (compute_encoder_)
      [compute_encoder_ setBuffer:record.buffer offset:record.Offset() atIndex:binding];
  }
}

void MetalCommandList::BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset,
                                          std::uint32_t stride) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  @autoreleasepool {
    if (submitted_ || closed_ || stride != GPUDrivenIndirectCommandStride ||
        offset % alignof(std::uint32_t) != 0)
      throw std::logic_error("invalid Metal indirect-buffer binding");
    auto &record = device_.ValidateBuffer(buffer);
    Track(buffer);
    if (offset > record.descriptor.size ||
        record.descriptor.size - offset < DrawIndirectArgumentSize)
      throw std::logic_error("Metal indirect-buffer binding exceeds allocation");
    indirect_buffer_ = record.buffer;
    indirect_offset_ = record.Offset() + offset;
    indirect_size_ = record.Offset() + record.descriptor.size;
    indirect_stride_ = stride;
  }
}

void MetalCommandList::Draw(std::uint32_t vertex_count, std::uint32_t instance_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  @autoreleasepool {
    if (submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
        !IsBuiltinGeometryDrawValid(PrimitiveTopology::TriangleList, graphics_shader_,
                                    vertex_count) ||
        instance_count == 0)
      throw std::logic_error("invalid Metal draw");
    [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle
                 vertexStart:0
                 vertexCount:vertex_count
               instanceCount:instance_count
                baseInstance:0];
    ++draws_;
  }
}

void MetalCommandList::SnapshotReferenceBuffers() {
  if (!UsesImmutableComputeBuffers(compute_shader_))
    return;
  std::lock_guard lock{device_.mutex_};
  for (std::size_t slot = 0; slot < storage_buffers_.size(); ++slot) {
    if (!storage_bound_[slot])
      throw std::logic_error("modern reference requires all four storage bindings");
    const auto handle = storage_buffers_[slot];
    const auto &record = device_.ValidateBufferLocked(handle);
    auto &snapshot = reference_buffers_
                         .try_emplace(Key(handle), ReferenceBufferSnapshot{handle, record.revision})
                         .first->second;
    device_.Require(snapshot.revision == record.revision,
                    "modern reference buffer changed during recording");
    snapshot.writes |= slot != 0;
  }
}

void MetalCommandList::Dispatch(std::uint32_t groups_x, std::uint32_t groups_y,
                                std::uint32_t groups_z) {
  @autoreleasepool {
    if (submitted_ || closed_ || rendering_ || !pipeline_bound_ ||
        pipeline_type_ != PipelineType::Compute || !compute_encoder_ || groups_x == 0 ||
        groups_y == 0 || groups_z == 0)
      throw std::logic_error("invalid Metal dispatch");
    if (device_.canonical_compute_ || UsesImmutableComputeBuffers(compute_shader_)) {
      for (std::size_t index = 0; index < storage_bound_.size(); ++index) {
        if (!storage_bound_[index])
          throw std::logic_error("Metal GPU-driven dispatch requires all storage bindings");
        (void)device_.ValidateBuffer(storage_buffers_[index]);
      }
    }
    if (IsModernComputeReference(compute_shader_) &&
        (groups_x != 1 || groups_y != 1 || groups_z != 1 ||
         storage_buffers_[0] == storage_buffers_[1] ||
         device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < 128 ||
         device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < 32))
      throw std::logic_error(
          "modern reference requires one group and distinct 128/32-byte buffers");
    if (compute_shader_ == ComputeShaderVariant::LinearBlendSkinning &&
        (groups_x > skinning::MaximumVertices || groups_y != 1 || groups_z != 1 ||
         !skinning::DistinctBindings(storage_buffers_) ||
         device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < skinning::InputBytes ||
         device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < skinning::OutputBytes))
      throw std::logic_error("skinning requires bounded X dispatch and distinct fixed ABI buffers");
    if (compute_shader_ == ComputeShaderVariant::CompressedPoseSampling &&
        (groups_x > pose_sampling::MaximumJoints || groups_y != 1 || groups_z != 1 ||
         !skinning::DistinctBindings(storage_buffers_) ||
         device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < pose_sampling::InputBytes ||
         device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < pose_sampling::OutputBytes))
      throw std::logic_error(
          "pose sampling requires bounded X dispatch and distinct fixed ABI buffers");
    if (compute_shader_ == ComputeShaderVariant::PoseHierarchyPalette &&
        (groups_x > skinning::MaximumVertices || groups_y != 1 || groups_z != 1 ||
         !skinning::DistinctBindings(storage_buffers_) ||
         device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < pose_palette::InputBytes ||
         device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < skinning::InputBytes ||
         device_.ValidateBuffer(storage_buffers_[2]).descriptor.size < pose_sampling::OutputBytes))
      throw std::logic_error(
          "pose palette requires bounded X dispatch and distinct fixed ABI buffers");
    if ((compute_shader_ == ComputeShaderVariant::PoseMaskedBlend ||
         compute_shader_ == ComputeShaderVariant::PoseMaskedAdditive) &&
        (groups_x > pose_sampling::MaximumJoints || groups_y != 1 || groups_z != 1 ||
         !skinning::DistinctBindings(storage_buffers_) ||
         device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < pose_sampling::OutputBytes ||
         device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < pose_sampling::OutputBytes ||
         device_.ValidateBuffer(storage_buffers_[2]).descriptor.size < pose_sampling::OutputBytes ||
         device_.ValidateBuffer(storage_buffers_[3]).descriptor.size <
             (compute_shader_ == ComputeShaderVariant::PoseMaskedAdditive
                  ? std::uint64_t{NEXORA_POSE_ADDITIVE_INPUT_WORDS} * 4
                  : pose_blend::InputBytes)))
      throw std::logic_error(
          "pose blend requires bounded X dispatch and four distinct fixed ABI buffers");
    SnapshotReferenceBuffers();
    const MTLSize threadsPerGroup = MTLSizeMake(1, 1, 1);
    const MTLSize threadgroups = MTLSizeMake(groups_x, groups_y, groups_z);
    [compute_encoder_ dispatchThreadgroups:threadgroups threadsPerThreadgroup:threadsPerGroup];
    ++dispatches_;
  }
}

void MetalCommandList::DrawIndirect(std::uint32_t command_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  @autoreleasepool {
    if (!SupportsBuiltinIndirectDraw(PrimitiveTopology::TriangleList, graphics_shader_) ||
        submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
        pipeline_type_ != PipelineType::Graphics || !indirect_buffer_ ||
        indirect_stride_ != GPUDrivenIndirectCommandStride || command_count == 0)
      throw std::logic_error("invalid Metal indirect draw");
    if (!IndirectDrawRangeFits(indirect_size_, indirect_offset_, indirect_stride_, command_count))
      throw std::logic_error("Metal indirect draw reads past the bound indirect buffer");
    for (std::uint32_t command = 0; command < command_count; ++command) {
      [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle
                indirectBuffer:indirect_buffer_
          indirectBufferOffset:indirect_offset_ +
                               static_cast<std::uint64_t>(command) * indirect_stride_];
    }
    draws_ += command_count;
    ++indirect_draws_;
  }
}

void MetalCommandList::EndRendering() {
  @autoreleasepool {
    if (submitted_ || closed_ || !rendering_)
      throw std::logic_error("Metal EndRendering without BeginRendering");
    [encoder_ endEncoding];
    encoder_ = nil;
    rendering_ = false;
  }
}

void MetalCommandList::Close() {
  if (closed_)
    return;
  if (rendering_)
    throw std::logic_error("cannot close a Metal command list during rendering");
  if (compute_encoder_) {
    [compute_encoder_ endEncoding];
    compute_encoder_ = nil;
  }
  closed_ = true;
}

} // namespace

std::unique_ptr<Device> CreateMetalDevice(const DeviceCreationOptions &options) {
  auto device = std::make_unique<MetalDevice>(options);
  device->InitializeNativeTimeline();
  return device;
}
} // namespace nexora::rhi
