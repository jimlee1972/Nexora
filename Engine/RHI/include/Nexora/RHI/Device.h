#pragma once

#include "Nexora/RHI/Api.h"
#include "Nexora/RHI/GpuTiming.h"
#include "Nexora/RHI/IndirectCommand.h"
#include "Nexora/RHI/RayTracing.h"
#include "Nexora/RHI/SampledUpload.h"
#include "Nexora/RHI/SamplerFeedback.h"
#include "Nexora/RHI/ShadingRateImage.h"
#include "Nexora/RHI/Types.h"

#include <cstddef>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace nexora::rhi {
enum class D3D12AdapterPolicy : std::uint8_t { Default, Software, PreferHardware, RequireHardware };
// Only exhausted compatible-hardware discovery produces this error. DXGI/runtime failures
// propagate.
class D3D12HardwareUnavailableError final : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};
#if defined(_MSC_VER) && !defined(NEXORA_RHI_STATIC)
// Keep the exception type exported across DLLs. Its standard base uses the shared MSVC CRT.
#pragma warning(suppress : 4275)
#endif
class NEXORA_RHI_API DeviceLostError final : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};
enum class GpuMemoryStep { Idle, Busy, Pending, Moved, Retired };
enum class GpuBudgetSource {
  Manual,
  AdapterCapacity,
  VulkanBudget,
  DxgiBudget,
  MetalWorkingSet,
  SystemEstimate
};
enum class GpuResidencyMode { ReleaseOnly, D3D12Eviction, MetalPurgeable, VulkanPriority };
enum class GpuAllocationKind { Resource, Auxiliary, Pipeline, Driver };
struct GpuAllocationSite {
  std::uint64_t id{}, offset{}, bytes{};
  GpuAllocationKind kind{};
  std::string source;
  std::uint32_t line{};
  bool relocating{};
};
struct GpuPageProfile {
  std::uint64_t id{}, heap{}, memory_class{}, capacity{}, free_bytes{}, largest_gap{};
  std::vector<GpuAllocationSite> allocations;
  bool deprioritized{};
};
struct GpuMemoryProfile {
  std::uint64_t checkpoint{}, outstanding_count{}, outstanding_bytes{};
  std::vector<GpuPageProfile> pages;
};
struct GpuMemoryMaintenance {
  std::uint32_t microseconds{};
  std::uint32_t fragmentation_percent{20};
};
struct GpuMemoryStatistics final {
  GpuResidencyMode residency_mode{};
  std::uint64_t deprioritized_bytes{}, residency_drops{}, residency_restores{},
      residency_failures{};
  std::uint64_t feedback_reserve_bytes{}, next_pipeline_reserve_bytes{};
  std::uint64_t maintenance_us{}, maintenance_steps{}, maintenance_skips{};
  GpuBudgetSource budget_source{};
  // The residual is a sample, not another allocation. It may include other clients.
  std::uint64_t adapter_budget_bytes{}, adapter_reserved_bytes{}, adapter_refusals{};
  std::uint64_t unassigned_usage_bytes{}, driver_reserve_bytes{}, pipeline_reserve_bytes{};
  TextureHandle pending_texture{};
  BufferHandle pending_buffer{};
  std::uint64_t reported_budget_bytes{}, reported_usage_bytes{}, pending_move_bytes{};
  std::uint64_t budget_bytes{}, reserved_bytes{}, live_bytes{}, peak_bytes{}, over_budget_bytes{};
  std::uint64_t heap_over_budget_bytes{}, auxiliary_bytes{}, pending_alias_count{},
      alias_group_moves{};
  std::uint64_t empty_bytes{}, fragmented_bytes{}, largest_free_range{}, page_count{},
      allocation_count{};
  std::uint64_t reclaimed_bytes{}, budget_refusals{}, relocations{}, moved_bytes{};
  bool adapter_usage_retained{};
};

#if defined(_MSC_VER) && !defined(NEXORA_RHI_STATIC)
// Keep the exception type exported across DLLs. Its standard base uses the shared MSVC CRT.
#pragma warning(suppress : 4275)
#endif
class NEXORA_RHI_API GpuBudgetExceeded final : public std::length_error {
public:
  GpuBudgetExceeded() : std::length_error("GPU resource budget exhausted") {}
};

struct DeviceCreationOptions final {
  // Best effort, default off. Unsupported/failed observations remain explicitly unavailable.
  bool enable_gpu_timing{};
  // Optional bounded native allocator reuse; unsupported backends keep it disabled.
  bool enable_recording_resource_reuse{};
  // D3D12-only optional route; unknown/unsupported SDK/runtime keeps legacy barriers.
  bool enable_enhanced_barriers{};
  // Explicit isolated experimental runtime; requires a separately compiled preview build.
  bool enable_d3d12_preview_runtime{};
  // Default preserves ordinary hardware preference and isolated preview WARP selection.
  D3D12AdapterPolicy d3d12_adapter_policy{D3D12AdapterPolicy::Default};
  // Explicit bounded ownership transfer; native completion retires command allocations.
  bool enable_owned_deferred_submission{};
  // Strict opt-in native completion timeline. Unavailable implementations refuse creation.
  bool enable_native_submission_timeline{};
  // Strict opt-in ordered Graphics/Compute handoffs across distinct native queues.
  // Requires an explicit native timeline. Independent mode may also span Vulkan families.
  bool enable_native_queue_handoffs{};
  // Independent mode requires owned submission and native handoffs. Copy needs a third queue.
  bool enable_independent_queues{};
  bool enable_native_copy_queue{};
  bool enable_gpu_memory_reuse{};
  // Strict Vulkan admission. At least two distinct families must participate.
  bool enable_cross_family_queues{};
  // Nonzero opts into bounded native pages for buffers and accounting for image allocations.
  std::uint64_t gpu_memory_budget_bytes{};
  std::uint64_t gpu_buffer_page_bytes{4ULL << 20};
  // A nonzero manual budget also caps automatic detection.
  bool auto_gpu_memory_budget{};
  bool metal_linear_texture_pages{};
  // Policy estimates for opaque native storage on budgeted devices.
  std::uint64_t gpu_driver_reserve_bytes{};
  std::uint64_t gpu_pipeline_reserve_bytes{64ULL << 10};
  bool calibrate_gpu_reserves{true};
};
struct DeviceDiagnostics final {
  std::uint64_t submitted_command_lists{};
  std::uint64_t barriers{};
  std::uint64_t draw_calls{};
  std::uint64_t presents{};
  std::uint64_t validation_errors{};
  std::uint64_t compute_dispatches{};
  std::uint64_t indirect_draw_calls{};
  std::uint64_t readbacks{};
  SubmissionGpuTiming gpu_timing{};
  QueueOverlap queue_overlap{};
  std::uint64_t ray_dispatch_calls{};
  std::uint64_t inline_ray_dispatch_calls{};
  std::uint64_t sampler_feedback_dispatch_calls{};
  std::uint64_t ser_ray_dispatch_calls{};
  std::uint64_t opacity_ray_dispatch_calls{};
  std::uint64_t command_pool_creations{};
  std::uint64_t command_pool_reuses{};
  std::uint64_t cached_command_pools{};
  std::uint64_t descriptor_pool_creations{};
  std::uint64_t descriptor_pool_reuses{};
  std::uint64_t cached_descriptor_pools{};
  std::uint64_t enhanced_buffer_barriers{};
  std::uint64_t enhanced_texture_barriers{};

  std::uint64_t coarse_shading_draw_calls{};
  std::uint64_t shading_rate_image_draw_calls{};
  std::uint64_t mesh_dispatch_calls{};
  std::uint64_t work_graph_dispatch_calls{};
  std::uint64_t ray_scene_refits{};
  std::uint64_t ray_scene_rebuilds{};
  std::uint64_t ray_scene_compactions{};
  std::uint64_t ray_compaction_buffer_bytes_before{};
  std::uint64_t ray_compaction_buffer_bytes_after{};
  std::uint64_t ray_scene_transform_updates{};
  std::uint64_t owned_deferred_submissions{};
  std::uint64_t owned_deferred_retirements{};
  std::uint64_t owned_deferred_pending{};
  std::uint64_t synchronous_submission_waits{};
  NativeSubmissionTimeline native_submission_timeline{NativeSubmissionTimeline::None};
  std::uint64_t native_timeline_signals{}, native_timeline_queries{},
      native_timeline_wait_requests{};
  std::uint64_t native_graphics_queue_submissions{}, native_compute_queue_submissions{},
      native_queue_gpu_waits{};
  std::uint64_t sparse_mip_uploads{}, dense_mip_fallbacks{};
  std::uint64_t native_copy_queue_submissions{}, gpu_memory_reuses{}, cached_gpu_bytes{};
  // Subset of sparse_mip_uploads recorded on an independent native copy queue.
  std::uint64_t sparse_copy_queue_uploads{};
};
class NEXORA_RHI_API CommandList {
public:
  virtual ~CommandList() = default;
  virtual void Transition(const Barrier &barrier) = 0;
  virtual void TransitionBuffer(const BufferBarrier &) {
    throw std::logic_error("buffer barriers are unsupported");
  }
  virtual void BeginRendering(const RenderingInfo &info) = 0;
  virtual void BindPipeline(PipelineHandle pipeline) = 0;
  virtual void BindVertexBuffer(BufferHandle, std::uint64_t = 0) {
    throw std::logic_error("vertex-buffer binding is unsupported");
  }
  virtual void BindIndexBuffer(BufferHandle, IndexFormat, std::uint64_t = 0) {
    throw std::logic_error("index-buffer binding is unsupported");
  }
  virtual void BindTexture(std::uint32_t, TextureHandle) {
    throw std::logic_error("texture binding is unsupported");
  }
  virtual void BindConstantBuffer(std::uint32_t, BufferHandle, std::uint64_t = 0) {
    throw std::logic_error("constant-buffer binding is unsupported");
  }
  virtual void BindStorageBuffer(std::uint32_t, BufferHandle) {
    throw std::logic_error("storage-buffer binding is unsupported");
  }
  virtual void BindIndirectBuffer(BufferHandle, std::uint64_t = 0, std::uint32_t = 0) {
    throw std::logic_error("indirect-buffer binding is unsupported");
  }
  virtual void BindShadingRateImage(ShadingRateImageHandle) {
    throw std::logic_error("shading-rate images are unsupported");
  }
  virtual void SetScissor(const ScissorRect &) {
    throw std::logic_error("scissor rectangles are unsupported");
  }
  virtual void Draw(std::uint32_t vertex_count, std::uint32_t instance_count = 1) = 0;
  virtual void DrawIndexed(std::uint32_t, std::uint32_t = 1, std::uint32_t = 0, std::int32_t = 0,
                           std::uint32_t = 0) {
    throw std::logic_error("indexed drawing is unsupported");
  }
  virtual void Dispatch(std::uint32_t, std::uint32_t = 1, std::uint32_t = 1) {
    throw std::logic_error("compute dispatch is unsupported");
  }
  virtual void DrawIndirect(std::uint32_t) {
    throw std::logic_error("indirect drawing is unsupported");
  }
  virtual void DispatchMesh(std::uint32_t, std::uint32_t = 1, std::uint32_t = 1) {
    throw std::logic_error("mesh dispatch is unsupported");
  }
  virtual void BindWorkGraph(WorkGraphHandle) {
    throw std::logic_error("work graphs are unsupported");
  }
  virtual void DispatchWorkGraph(WorkGraphInput) {
    throw std::logic_error("work graphs are unsupported");
  }
  virtual void TraceRays(RayProgramHandle, RaySceneHandle, BufferHandle, BufferHandle,
                         std::uint32_t) {
    throw std::logic_error("ray tracing is unsupported");
  }
  virtual void DispatchSamplerFeedback(SamplerFeedbackProgramHandle, BufferHandle, BufferHandle,
                                       std::uint32_t) {
    throw std::logic_error("sampler feedback is unsupported");
  }
  virtual void EndRendering() = 0;
  // Record a byte range between distinct buffers on a native Copy list.
  virtual void CopyBuffer(BufferHandle, std::uint64_t, BufferHandle, std::uint64_t, std::uint64_t) {
    throw std::logic_error("buffer copy is unsupported");
  }
};

class NEXORA_RHI_API Device {
public:
  virtual ~Device() = default;
  [[nodiscard]] virtual Backend GetBackend() const noexcept = 0;
  // Poll at an owner-thread boundary. A failed completion cannot be used as a fence.
  [[nodiscard]] virtual bool RequiresRecreation() const noexcept { return false; }
  // Immutable construction-time snapshot; unknown support fails closed. No compiler is probed.
  [[nodiscard]] virtual GraphicsDeviceCapabilities Capabilities() const noexcept {
    GraphicsDeviceCapabilities capabilities;
    capabilities.backend = GetBackend();
    return capabilities;
  }
  [[nodiscard]] virtual ShadingRateImageHandle
  CreateShadingRateImage(const ShadingRateImageDescriptor &, std::span<const std::uint8_t>) {
    throw std::logic_error("shading-rate image creation is unsupported");
  }
  virtual void DestroyShadingRateImage(ShadingRateImageHandle) {
    throw std::logic_error("shading-rate image destruction is unsupported");
  }
  [[nodiscard]] virtual TextureHandle CreateTexture(const TextureDescriptor &descriptor) = 0;
  virtual void WriteTextureRgba8(TextureHandle, std::span<const std::byte>, std::uint32_t) {
    throw std::logic_error("texture uploads are unsupported");
  }
  virtual void WriteTextureRgba16Float(TextureHandle, std::span<const std::byte>, std::uint32_t) {
    throw std::logic_error("half-float uploads are unsupported");
  }
  static std::uint32_t ColorPitch(const TextureDescriptor &d, std::size_t bytes) {
    const auto stride = d.format == TextureFormat::Rgba16Float ? 8U : 4U;
    if ((d.format != TextureFormat::Rgba8Unorm && d.format != TextureFormat::Bgra8Unorm &&
         d.format != TextureFormat::Rgba16Float) ||
        d.initial_state != ResourceState::ShaderRead || !d.width || !d.height ||
        d.width > UINT32_MAX / stride || std::uint64_t(d.width) * stride * d.height != bytes)
      throw std::invalid_argument("invalid shader color payload");
    return d.width * stride;
  }

  static constexpr std::size_t MaxUploads = 8;
  virtual bool SupportsSampled(TextureEncoding) const { return false; }

protected:
  std::size_t upload_slot_{};
  // A batch has one mapping/copy completion ticket. The default preserves
  // the single-page SubmitColor contract for external adapters.
  virtual unsigned SampledPatchLimit() const noexcept { return 1; }
  // Extend physical backing without changing the image or existing mappings.
  // Called only for an idle texture. False selects replacement on fixed heaps.
  virtual bool GrowSampledPages(TextureHandle, unsigned, unsigned) { return false; }
  virtual TextureHandle CreateSampled(const SampledUpload &) {
    throw std::logic_error("sampled textures unsupported");
  }

private:
  friend class GpuResidency;
  struct Ticket {
    TextureHandle handle{};
    std::uint64_t serial{};
  };
  std::array<Ticket, MaxUploads> uploads_{};
  std::uint64_t upload_serial_{};
  virtual void SubmitColor(TextureHandle, std::span<const std::byte>, std::uint32_t, bool,
                           const SampledUpload *) {
    throw std::logic_error("deferred uploads unsupported");
  }
  virtual bool ColorReady() { return true; }
  virtual TextureHandle CreateUploadTexture(const TextureDescriptor &d) { return CreateTexture(d); }
  std::uint64_t Begin(TextureDescriptor d, std::span<const std::byte> bytes,
                      const SampledUpload *chain, TextureHandle existing = {}) {
    const auto pitch = chain ? chain->levels[0].pitch : ColorPitch(d, bytes.size());
    for (upload_slot_ = 0; upload_slot_ < MaxUploads; ++upload_slot_)
      if (!uploads_[upload_slot_].serial)
        break;
    if (upload_slot_ == MaxUploads)
      return 0;
    if (upload_serial_ == UINT64_MAX)
      throw std::overflow_error("upload serial exhausted");
    if (GetBackend() == Backend::Vulkan)
      d.initial_state = ResourceState::Undefined;
    auto handle =
        existing.IsValid() ? existing : (chain ? CreateSampled(*chain) : CreateUploadTexture(d));
    if (!handle.IsValid())
      throw std::runtime_error("invalid upload texture");
    try {
      SubmitColor(handle, bytes, pitch, d.format == TextureFormat::Rgba16Float, chain);
    } catch (const DeviceLostError &) {
      throw;
    } catch (...) {
      if (!existing.IsValid())
        DestroyTexture(handle);
      throw;
    }
    uploads_[upload_slot_] = {handle, ++upload_serial_};
    return upload_serial_;
  }

public:
  // Owner thread. Zero means all transfer slots are busy.
  [[nodiscard]] std::uint64_t BeginColorUpload(TextureDescriptor d,
                                               std::span<const std::byte> bytes) {
    return Begin(d, bytes, nullptr);
  }
  [[nodiscard]] std::uint64_t BeginSampledUpload(const TextureDescriptor &d, TextureEncoding e,
                                                 std::span<const std::span<const std::byte>> data,
                                                 unsigned first = 0, unsigned width = 0,
                                                 unsigned height = 0, SampledRegion area = {}) {
    SampledUpload chain(d, e, data, first, width, height, area);
    if (!SupportsSampled(e))
      throw std::invalid_argument("unsupported native texture encoding");
    return Begin(d, chain.levels[0].bytes, &chain);
  }
  [[nodiscard]] TextureHandle PollColorUpload(std::uint64_t serial) {
    for (upload_slot_ = 0; upload_slot_ < MaxUploads; ++upload_slot_) {
      auto &ticket = uploads_[upload_slot_];
      if (serial && ticket.serial == serial) {
        if (!ColorReady())
          return {};
        auto result = ticket.handle;
        ticket = {};
        return result;
      }
    }
    throw std::logic_error("stale color upload");
  }
  virtual void DestroyTexture(TextureHandle texture) = 0;
  [[nodiscard]] virtual BufferHandle CreateBuffer(const BufferDescriptor &) {
    throw std::logic_error("buffer creation is unsupported");
  }
  virtual void WriteBuffer(BufferHandle, std::uint64_t, std::span<const std::byte>) {
    throw std::logic_error("buffer uploads are unsupported");
  }
  virtual void DestroyBuffer(BufferHandle) {
    throw std::logic_error("buffer destruction is unsupported");
  }
  // Explicitly test-only: production rendering must not introduce synchronous readback.
  virtual void ReadBufferForTesting(BufferHandle, std::uint64_t, std::span<std::byte>) {
    throw std::logic_error("buffer readback is unsupported");
  }
  // Explicitly test-only. Waits for the device to go idle, then copies the whole texture into
  // `data` as tightly packed rows of 4-byte pixels (`width * height * 4` bytes, the format's native
  // channel order). The texture keeps its resource state.
  virtual void ReadTextureForTesting(TextureHandle, std::span<std::byte>) {
    throw std::logic_error("texture readback is unsupported");
  }
  [[nodiscard]] virtual PipelineHandle CreatePipeline(const PipelineDescriptor &descriptor) = 0;
  virtual void DestroyPipeline(PipelineHandle pipeline) = 0;
  [[nodiscard]] virtual WorkGraphHandle CreateWorkGraph(const WorkGraphDescriptor &) {
    throw std::logic_error("work graphs are unsupported");
  }
  virtual void DestroyWorkGraph(WorkGraphHandle) {
    throw std::logic_error("work graphs are unsupported");
  }
  [[nodiscard]] virtual RaySceneHandle CreateRayScene(std::span<const RayTriangle>) {
    throw std::logic_error("ray tracing scenes are unsupported");
  }
  [[nodiscard]] virtual RaySceneHandle
  CreateRaySceneWithOptions(std::span<const RayTriangle> triangles,
                            const RaySceneCreationOptions &options) {
    if (options.allow_compaction)
      throw std::logic_error("ray tracing scene compaction is unsupported");
    return CreateRayScene(triangles);
  }
  [[nodiscard]] virtual RaySceneHandle
  CreateInstancedRayScene(std::span<const RayTriangle>, std::span<const RayInstanceTransform>,
                          const RaySceneCreationOptions & = {}) {
    throw std::logic_error("instanced ray tracing scenes are unsupported");
  }
  [[nodiscard]] virtual RaySceneHandle CreateOpacityMicromapScene(std::span<const RayTriangle>,
                                                                  std::span<const std::uint8_t>) {
    throw std::logic_error("opacity micromap scenes are unsupported");
  }
  // Same triangle count/topology; caller-serialized. Previously recorded lists retain old geometry.
  virtual void UpdateRayScene(RaySceneHandle, std::span<const RayTriangle>) {
    throw std::logic_error("ray tracing scene updates are unsupported");
  }
  // Absolute instance transform; caller-serialized. Earlier lists retain their scene snapshot.
  virtual void SetRaySceneTransform(RaySceneHandle, const RayInstanceTransform &) {
    throw std::logic_error("ray tracing instance transforms are unsupported");
  }
  // Replace all absolute transforms without changing instance count; caller-serialized.
  virtual void SetRaySceneTransforms(RaySceneHandle, std::span<const RayInstanceTransform>) {
    throw std::logic_error("ray tracing instance transform sets are unsupported");
  }
  // Explicit full native build; supports bounded count changes and retains older snapshots.
  virtual void RebuildRayScene(RaySceneHandle, std::span<const RayTriangle>) {
    throw std::logic_error("ray tracing scene rebuilds are unsupported");
  }
  // Explicit synchronous construction, including native compacted-size metadata readback.
  virtual void CompactRayScene(RaySceneHandle) {
    throw std::logic_error("ray tracing scene compaction is unsupported");
  }
  virtual void DestroyRayScene(RaySceneHandle) {
    throw std::logic_error("ray tracing scenes are unsupported");
  }
  [[nodiscard]] virtual RayProgramHandle CreateRayProgram(const RayProgramDescriptor &) {
    throw std::logic_error("ray tracing programs are unsupported");
  }
  virtual void DestroyRayProgram(RayProgramHandle) {
    throw std::logic_error("ray tracing programs are unsupported");
  }
  [[nodiscard]] virtual SamplerFeedbackProgramHandle
  CreateSamplerFeedbackProgram(const SamplerFeedbackProgramDescriptor &) {
    throw std::logic_error("sampler feedback programs are unsupported");
  }
  virtual void DestroySamplerFeedbackProgram(SamplerFeedbackProgramHandle) {
    throw std::logic_error("sampler feedback programs are unsupported");
  }
  [[nodiscard]] virtual std::unique_ptr<CommandList> CreateCommandList(QueueType queue) = 0;
  // Returns a monotonically increasing completion value. Resources referenced by the command list
  // remain in use until CompletedSubmissionValue reaches that value.
  virtual std::uint64_t Submit(CommandList &commands) = 0;
  static constexpr std::size_t MaximumOwnedSubmissions = 64;
  // Consumes ownership even on refusal. Requires explicit capability admission. Referenced
  // assets remain caller-owned through completion/collection; accepted commands retire on
  // collection.
  virtual std::uint64_t SubmitOwned(std::unique_ptr<CommandList>) {
    throw std::logic_error("owned deferred submissions are unsupported");
  }
  // Caller-serialized, nonblocking completion poll and command-object retirement.
  virtual std::size_t CollectCompletedSubmissions() { return 0; }
  [[nodiscard]] virtual std::uint64_t CompletedSubmissionValue() const noexcept = 0;
  virtual void WaitForSubmission(std::uint64_t value) = 0;
  virtual void Present(TextureHandle texture) = 0;
  virtual void WaitIdle() = 0;
  [[nodiscard]] virtual DeviceDiagnostics Diagnostics() const noexcept = 0;
  [[nodiscard]] virtual GpuMemoryStatistics GpuMemoryUsage() const { return {}; }
  virtual void RefreshGpuMemoryBudget() { throw std::logic_error("automatic budget disabled"); }
  // Includes every member of a pending alias group.
  virtual bool IsTextureMoving(TextureHandle texture) const {
    return texture.IsValid() && GpuMemoryUsage().pending_texture == texture;
  }
  // Coordinator only. Transfer ownership of a completed resource, including one being
  // relocated. Never use the handle again after a successful handoff.
  virtual void RetireTexture(TextureHandle texture) { DestroyTexture(texture); }
  virtual void RetireBuffer(BufferHandle buffer) { DestroyBuffer(buffer); }
  // Moved and Retired both complete a move. Retired releases surrendered handles only.
  // Other members of the group remain valid.
  [[nodiscard]] virtual GpuMemoryProfile ProfileGpuMemory(std::uint64_t = 0) const { return {}; }
  // Only idle, non-aliased pool textures are candidates for automatic relocation.
  virtual GpuMemoryStep MaintainIdleResources(std::span<const TextureHandle> textures,
                                              std::span<const BufferHandle>,
                                              GpuMemoryMaintenance policy) {
    return MaintainIdleTextures(textures, policy);
  }
  virtual GpuMemoryStep MaintainIdleTextures(std::span<const TextureHandle>, GpuMemoryMaintenance) {
    return GpuMemoryStep::Idle;
  }
  virtual GpuMemoryStep MaintainGpuMemory(GpuMemoryMaintenance) { return GpuMemoryStep::Idle; }
  virtual GpuMemoryStep PumpGpuMemory() { throw std::logic_error("GPU compaction disabled"); }
  virtual void SetGpuMemoryBudget(std::uint64_t) { throw std::logic_error("GPU budget disabled"); }
  virtual std::uint64_t TrimGpuMemory() { return 0; }
  // Coordinator maintenance point. Drains submitted GPU work. Release recording lists first.
  virtual std::uint64_t DefragmentGpuMemory(std::uint64_t = UINT64_MAX) {
    throw std::logic_error("GPU compaction disabled");
  }
  // Graphics-only, single-use render targets. A valid owner selects the same heap offset.
  // Keep all handles alive through completion. Never overlap their use intervals.
  [[nodiscard]] virtual TextureHandle CreateHeapTexture(const TextureDescriptor &, TextureHandle) {
    throw std::logic_error("native texture heap aliasing unavailable");
  }
};

[[nodiscard]] NEXORA_RHI_API std::unique_ptr<Device> CreateValidationDevice();
[[nodiscard]] NEXORA_RHI_API std::unique_ptr<Device> CreateDevice(Backend backend);
[[nodiscard]] NEXORA_RHI_API std::unique_ptr<Device>
CreateDeviceWithOptions(Backend backend, const DeviceCreationOptions &options);
[[nodiscard]] NEXORA_RHI_API bool IsBackendAvailable(Backend backend) noexcept;
} // namespace nexora::rhi
