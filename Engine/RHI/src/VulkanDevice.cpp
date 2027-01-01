#include "ComputeReferenceArtifact.h"
#include "EnvironmentValue.h"
#include "GpuMemory.h"
#include "Nexora/RHI/PoseAdditiveABI.inc"
#include "Nexora/RHI/PoseBlendABI.h"
#include "Nexora/RHI/PosePaletteABI.h"
#include "Nexora/RHI/PoseSamplingABI.h"
#include "Nexora/RHI/SkinningABI.h"
#include "Nexora/RHI/SpirvArtifact.h"
#include "Nexora/RHI/VulkanClock.h"
#include "Nexora/RHI/VulkanTransfer.h"
#include "OwnedCommandQueue.h"
#if !defined(NEXORA_ENABLE_NATIVE_BACKENDS)
#error "VulkanDevice.cpp requires NEXORA_ENABLE_NATIVE_BACKENDS"
#endif

#define VK_NO_PROTOTYPES
#include "Nexora/RHI/Capabilities.h"
#include "Nexora/RHI/Device.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace nexora::rhi {
namespace {

template <typename Function, typename Pointer> Function FunctionCast(Pointer pointer) {
  static_assert(sizeof(Function) == sizeof(Pointer));
  Function function{};
  std::memcpy(&function, &pointer, sizeof(function));
  return function;
}

[[noreturn]] void ThrowVulkan(VkResult result, const char *operation) {
  const auto message =
      std::string(operation) + " failed with VkResult " + std::to_string(static_cast<int>(result));
  if (result == VK_ERROR_DEVICE_LOST)
    throw DeviceLostError(message);
  throw std::runtime_error(message);
}

void Check(VkResult result, const char *operation) {
  if (result != VK_SUCCESS)
    ThrowVulkan(result, operation);
}

std::uint64_t Key(TextureHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

std::uint64_t Key(PipelineHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

std::uint64_t Key(BufferHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

VkFormat ToFormat(TextureFormat format) {
  switch (format) {
  case TextureFormat::Rgba8Unorm:
    return VK_FORMAT_R8G8B8A8_UNORM;
  case TextureFormat::Bgra8Unorm:
    return VK_FORMAT_B8G8R8A8_UNORM;
  case TextureFormat::Depth32Float:
    throw std::invalid_argument("Vulkan triangle backend only supports color textures");
  case TextureFormat::Rgba16Float:
    return VK_FORMAT_R16G16B16A16_SFLOAT;
  }
  throw std::invalid_argument("unsupported Vulkan texture format");
}

VkImageLayout ToLayout(ResourceState state) {
  switch (state) {
  case ResourceState::Undefined:
    return VK_IMAGE_LAYOUT_UNDEFINED;
  case ResourceState::CopySource:
    return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  case ResourceState::CopyDestination:
    return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  case ResourceState::ShaderRead:
    return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  case ResourceState::RenderTarget:
    return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  case ResourceState::Present:
    return VK_IMAGE_LAYOUT_GENERAL;
  }
  throw std::invalid_argument("unsupported Vulkan resource state");
}

struct StageAccess final {
  VkPipelineStageFlags stages{};
  VkAccessFlags access{};
};

StageAccess StageFor(ResourceState state) {
  switch (state) {
  case ResourceState::Undefined:
    return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0};
  case ResourceState::CopySource:
    return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT};
  case ResourceState::CopyDestination:
    return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
  case ResourceState::ShaderRead:
    return {VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
  case ResourceState::RenderTarget:
    return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
  case ResourceState::Present:
    return {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT};
  }
  throw std::invalid_argument("unsupported Vulkan resource state");
}

class VulkanLoader final {
public:
  VulkanLoader() {
#if defined(_WIN32)
    library_ = LoadLibraryA("vulkan-1.dll");
#else
    library_ = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!library_)
      library_ = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!library_)
      throw std::runtime_error("Vulkan loader library was not found");
    get_instance_proc_addr_ = Global<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    if (!get_instance_proc_addr_)
      throw std::runtime_error("vkGetInstanceProcAddr was not found");
  }

  ~VulkanLoader() {
#if defined(_WIN32)
    if (library_)
      FreeLibrary(library_);
#else
    if (library_)
      dlclose(library_);
#endif
  }

  VulkanLoader(const VulkanLoader &) = delete;
  VulkanLoader &operator=(const VulkanLoader &) = delete;

  template <typename Function> Function Global(const char *name) const {
#if defined(_WIN32)
    return FunctionCast<Function>(GetProcAddress(library_, name));
#else
    return FunctionCast<Function>(dlsym(library_, name));
#endif
  }

  template <typename Function> Function Instance(VkInstance instance, const char *name) const {
    return FunctionCast<Function>(get_instance_proc_addr_(instance, name));
  }

private:
#if defined(_WIN32)
  HMODULE library_{};
#else
  void *library_{};
#endif
  PFN_vkGetInstanceProcAddr get_instance_proc_addr_{};
};

struct VulkanFunctions final {
  PFN_vkGetInstanceProcAddr GetInstanceProcAddr{};
  PFN_vkCreateInstance CreateInstance{};
  PFN_vkEnumerateInstanceVersion EnumerateInstanceVersion{};
  PFN_vkDestroyInstance DestroyInstance{};
  PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices{};
  PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties{};
  PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties{};
  PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties{};
  PFN_vkGetPhysicalDeviceFeatures2 GetPhysicalDeviceFeatures2{};
  PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties{};
  PFN_vkCreateSemaphore CreateSemaphore{};
  PFN_vkDestroySemaphore DestroySemaphore{};
  PFN_vkGetSemaphoreCounterValue GetSemaphoreCounterValue{};
  PFN_vkWaitSemaphores WaitSemaphores{};
  PFN_vkCreateDevice CreateDevice{};
  PFN_vkGetDeviceProcAddr GetDeviceProcAddr{};
  PFN_vkDestroyDevice DestroyDevice{};
  PFN_vkGetDeviceQueue GetDeviceQueue{};
  PFN_vkCreateCommandPool CreateCommandPool{};
  PFN_vkDestroyCommandPool DestroyCommandPool{};
  PFN_vkAllocateCommandBuffers AllocateCommandBuffers{};
  PFN_vkFreeCommandBuffers FreeCommandBuffers{};
  PFN_vkBeginCommandBuffer BeginCommandBuffer{};
  PFN_vkEndCommandBuffer EndCommandBuffer{};
  PFN_vkResetCommandPool ResetCommandPool{};
  PFN_vkQueueSubmit QueueSubmit{};
  PFN_vkQueueWaitIdle QueueWaitIdle{};
  PFN_vkDeviceWaitIdle DeviceWaitIdle{};
  PFN_vkCreateFence CreateFence{};
  PFN_vkDestroyFence DestroyFence{};
  PFN_vkWaitForFences WaitForFences{};
  PFN_vkGetFenceStatus GetFenceStatus{};
  PFN_vkResetFences ResetFences{};
  PFN_vkCreateImage CreateImage{};
  PFN_vkDestroyImage DestroyImage{};
  PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements{};
  PFN_vkQueueBindSparse QueueBindSparse{};
  PFN_vkGetImageSparseMemoryRequirements GetImageSparseMemoryRequirements{};
  PFN_vkGetPhysicalDeviceImageFormatProperties GetPhysicalDeviceImageFormatProperties{};
  PFN_vkGetPhysicalDeviceSparseImageFormatProperties GetPhysicalDeviceSparseImageFormatProperties{};
  PFN_vkAllocateMemory AllocateMemory{};
  PFN_vkFreeMemory FreeMemory{};
  PFN_vkBindImageMemory BindImageMemory{};
  PFN_vkCreateImageView CreateImageView{};
  PFN_vkDestroyImageView DestroyImageView{};
  PFN_vkCreateBuffer CreateBuffer{};
  PFN_vkDestroyBuffer DestroyBuffer{};
  PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements{};
  PFN_vkBindBufferMemory BindBufferMemory{};
  PFN_vkMapMemory MapMemory{};
  PFN_vkUnmapMemory UnmapMemory{};
  PFN_vkCreateShaderModule CreateShaderModule{};
  PFN_vkDestroyShaderModule DestroyShaderModule{};
  PFN_vkCreateSampler CreateSampler{};
  PFN_vkDestroySampler DestroySampler{};
  PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout{};
  PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout{};
  PFN_vkCreateDescriptorPool CreateDescriptorPool{};
  PFN_vkDestroyDescriptorPool DestroyDescriptorPool{};
  PFN_vkResetDescriptorPool ResetDescriptorPool{};
  PFN_vkAllocateDescriptorSets AllocateDescriptorSets{};
  PFN_vkUpdateDescriptorSets UpdateDescriptorSets{};
  PFN_vkCreatePipelineLayout CreatePipelineLayout{};
  PFN_vkDestroyPipelineLayout DestroyPipelineLayout{};
  PFN_vkCreateRenderPass CreateRenderPass{};
  PFN_vkDestroyRenderPass DestroyRenderPass{};
  PFN_vkCreateFramebuffer CreateFramebuffer{};
  PFN_vkDestroyFramebuffer DestroyFramebuffer{};
  PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines{};
  PFN_vkCreateComputePipelines CreateComputePipelines{};
  PFN_vkDestroyPipeline DestroyPipeline{};
  PFN_vkCmdPipelineBarrier CmdPipelineBarrier{};
  PFN_vkCmdCopyBuffer CmdCopyBuffer{};
  PFN_vkCmdCopyImage CmdCopyImage{};
  PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer{};
  PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage{};
  PFN_vkCmdBeginRenderPass CmdBeginRenderPass{};
  PFN_vkCmdEndRenderPass CmdEndRenderPass{};
  PFN_vkCmdBindPipeline CmdBindPipeline{};
  PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets{};
  PFN_vkCmdSetViewport CmdSetViewport{};
  PFN_vkCmdSetScissor CmdSetScissor{};
  PFN_vkCmdDraw CmdDraw{};
  PFN_vkCmdDrawIndirect CmdDrawIndirect{};
  PFN_vkCreateQueryPool CreateQueryPool{};
  PFN_vkDestroyQueryPool DestroyQueryPool{};
  PFN_vkGetQueryPoolResults GetQueryPoolResults{};
  PFN_vkCmdResetQueryPool CmdResetQueryPool{};
  PFN_vkCmdWriteTimestamp CmdWriteTimestamp{};
  PFN_vkCmdDispatch CmdDispatch{};
};

template <typename Function> Function RequireFunction(Function function, const char *name) {
  if (!function)
    throw std::runtime_error(std::string("Vulkan function was not found: ") + name);
  return function;
}

class VulkanDevice;

class VulkanCommandList final : public CommandList {
public:
  VulkanCommandList(VulkanDevice &device, QueueType queue);
  ~VulkanCommandList() override;

  void Transition(const Barrier &barrier) override;
  void TransitionBuffer(const BufferBarrier &barrier) override;
  void BeginRendering(const RenderingInfo &info) override;
  void BindPipeline(PipelineHandle pipeline) override;
  void BindTexture(std::uint32_t, TextureHandle) override;
  bool needs_mips_{}, bound_mips_{};
  void BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) override;
  void BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset, std::uint32_t stride) override;
  void Draw(std::uint32_t vertex_count, std::uint32_t instance_count) override;
  void DrawIndirect(std::uint32_t command_count) override;
  void Dispatch(std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) override;
  void EndRendering() override;

  [[nodiscard]] bool IsClosed() const noexcept { return !rendering_; }
  [[nodiscard]] bool IsSubmitted() const noexcept { return submitted_; }
  [[nodiscard]] bool BelongsTo(const VulkanDevice &device) const noexcept {
    return &device_ == &device;
  }
  [[nodiscard]] std::uint64_t Barriers() const noexcept { return barriers_; }
  [[nodiscard]] std::uint64_t DrawCalls() const noexcept { return draws_; }
  [[nodiscard]] std::uint64_t IndirectDraws() const noexcept { return indirect_draws_; }
  [[nodiscard]] std::uint64_t Dispatches() const noexcept { return dispatches_; }
  void MarkSubmitted() noexcept {
    submitted_ = true;
    memory_pin_.reset();
  }
  void Close();

private:
  friend class VulkanDevice;
  std::shared_ptr<int> memory_pin_;
  [[nodiscard]] VkDescriptorSet SnapshotComputeBindings();
  static constexpr std::uint32_t ComputeSetsPerPool = 32;
  std::array<BufferHandle, 4> storage_buffers_{};
  std::array<bool, 4> storage_bound_{};
  std::vector<VkDescriptorPool> compute_descriptor_pools_;
  std::uint32_t compute_sets_in_last_pool_{ComputeSetsPerPool};
  std::size_t compute_pool_index_{};
  VulkanDevice &device_;
  void CopyBuffer(BufferHandle source, std::uint64_t source_offset, BufferHandle destination,
                  std::uint64_t destination_offset, std::uint64_t size) override;
  std::unordered_map<std::uint64_t, BufferHandle> accesses_;
  std::unordered_set<std::uint64_t> copy_destinations_;
  void Track(BufferHandle handle);
  QueueType queue_type_{QueueType::Graphics};
  VkCommandPool command_pool_{VK_NULL_HANDLE};
  VkCommandBuffer command_buffer_{VK_NULL_HANDLE};
  VkQueryPool timestamps_{VK_NULL_HANDLE};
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
    VkImage image;
    VkImageView view;
    bool placed;
    std::uint64_t order{};
  };
  TextureSnapshot &SnapshotTexture(TextureHandle texture);
  std::unordered_map<std::uint64_t, TextureSnapshot> texture_snapshots_;
  std::vector<VkFramebuffer> framebuffers_;
  bool rendering_{false};
  bool pipeline_bound_{false};
  PipelineType pipeline_type_{PipelineType::Graphics};
  ComputeShaderVariant compute_shader_{ComputeShaderVariant::GPUDriven};
  PrimitiveTopology topology_{PrimitiveTopology::TriangleList};
  GraphicsShaderVariant graphics_shader_{GraphicsShaderVariant::Triangle};
  bool submitted_{false};
  std::uint64_t completed_token_{};
  std::chrono::steady_clock::time_point submitted_at_{};
  bool closed_{false};
  TextureHandle render_target_{};
  std::uint32_t width_{};
  std::uint32_t height_{};
  std::uint64_t barriers_{};
  std::uint64_t draws_{};
  std::uint64_t indirect_draws_{};
  std::uint64_t dispatches_{};
  VkBuffer indirect_buffer_{VK_NULL_HANDLE};
  detail::GpuPages::Lease indirect_charge_;
  VkDeviceMemory indirect_memory_{VK_NULL_HANDLE};
  VkBuffer bound_indirect_buffer_{VK_NULL_HANDLE};
  VkDeviceSize bound_indirect_offset_{};
  VkDeviceSize bound_indirect_size_{};
  std::uint32_t bound_indirect_stride_{DrawIndirectArgumentSize};
};

class VulkanDevice final : public detail::ManagedDevice {
  struct TextureRecord;
  struct BufferRecord;
  struct PipelineRecord;

public:
  explicit VulkanDevice(const DeviceCreationOptions &options);
  ~VulkanDevice() override;
  void ReleaseNativeObjects() noexcept;
  void InitializeNativeTimeline();

  Backend GetBackend() const noexcept override { return Backend::Vulkan; }
  GraphicsDeviceCapabilities Capabilities() const noexcept override { return capabilities_; }
  TextureHandle CreateTexture(const TextureDescriptor &descriptor) override {
    return AllocateTexture(descriptor, false, {});
  }
  TextureHandle CreateHeapTexture(const TextureDescriptor &descriptor,
                                  TextureHandle owner) override {
    return AllocateTexture(descriptor, true, owner);
  }
  unsigned SampledPatchLimit() const noexcept override { return SampledUpload::MaxPatches; }
  bool SupportsSampled(TextureEncoding e) const override {
    return e == TextureEncoding::Raw || bc_;
  }
  bool GrowSampledPages(TextureHandle, unsigned, unsigned) override;
  TextureHandle CreateSampled(const SampledUpload &chain) override {
    auto d = chain.descriptor;
    d.initial_state = ResourceState::Undefined;
    return AllocateTexture(d, false, {}, &chain);
  }
  TextureHandle CreateUploadTexture(const TextureDescriptor &d) override {
    return AllocateTexture(d, false, {}, nullptr, true);
  }
  TextureHandle AllocateTexture(const TextureDescriptor &, bool, TextureHandle,
                                const SampledUpload * = nullptr, bool uploading = false);
  void DestroyTexture(TextureHandle texture) override;
  VkBuffer NewBuffer(VkDeviceSize bytes);
  VkImageView NewView(VkImage image, VkFormat format, unsigned count = 1, unsigned base = 0);
  struct Relocation {
    VkCommandBuffer commands{};
    VkFence fence{};
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    VkImage image{};
    VkImageView view{};
  } relocation_;
  void FreeRelocation();
  BufferHandle CreateBuffer(const BufferDescriptor &descriptor) override;
  detail::BudgetSample SampleBudget() override;
  GpuMemoryStep Advance(bool wait) override;
  void WriteBuffer(BufferHandle buffer, std::uint64_t offset,
                   std::span<const std::byte> data) override;
  void ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                            std::span<std::byte> data) override;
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
    VkBuffer staging{};
    VkDeviceMemory memory{};
    VkCommandBuffer commands{};
    VkFence fence{};
    VkSemaphore handoff{};
    VkSemaphore bound{};
    VkCommandPool pool{};
  };
  std::array<ColorTransfer, MaxUploads> transfers_{};
  void FreeUpload() noexcept {
    if (!transfers_[upload_slot_].fence)
      return;
    functions_.DestroyFence(device_, transfers_[upload_slot_].fence, nullptr);
    auto &pending = transfers_[upload_slot_];
    functions_.FreeCommandBuffers(device_, pending.pool, 1, &pending.commands);
    if (pending.bound)
      functions_.DestroySemaphore(device_, pending.bound, nullptr);
    if (pending.handoff) {
      functions_.DestroySemaphore(device_, pending.handoff, nullptr);
      functions_.DestroyCommandPool(device_, pending.pool, nullptr);
    }
    functions_.DestroyBuffer(device_, transfers_[upload_slot_].staging, nullptr);
    functions_.FreeMemory(device_, transfers_[upload_slot_].memory, nullptr);
    transfers_[upload_slot_] = {};
  }
  bool ColorReady() override {
    std::lock_guard lock{mutex_};
    const auto status = functions_.GetFenceStatus(device_, transfers_[upload_slot_].fence);
    if (status == VK_NOT_READY)
      return false;
    Check(status, "vkGetFenceStatus(upload)");
    FreeUpload();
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
  friend class VulkanCommandList;
  std::uint64_t SubmitInternal(CommandList &commands, bool wait);
  void FinishSubmission(VulkanCommandList &commands, std::uint64_t value);
  std::uint64_t PollCompletedLocked() const noexcept;
  void ReleaseCompletedFencesLocked(std::uint64_t completed);
  struct CommandAllocation final {
    VkCommandPool pool{VK_NULL_HANDLE};
    VkCommandBuffer commands{VK_NULL_HANDLE};
    std::array<VkDescriptorPool, 2> descriptors{};
    std::size_t descriptor_count{};
  };
  CommandAllocation AcquireCommandAllocation(std::uint32_t family);
  void ReleaseCommandAllocation(CommandAllocation allocation, bool reusable,
                                std::span<VkDescriptorPool> descriptors) noexcept;
  // Fixed storage: retirement never allocates or grows an unbounded cache.
  std::array<CommandAllocation, 8> idle_command_allocations_{};
  std::size_t idle_command_allocation_count_{};
  void LoadInstanceFunctions();
  void LoadDeviceFunctions();
  void SelectPhysicalDevice();
  void CreateCoreObjects();
  void CreateRenderPasses();
  VkRenderPass NewColorPass(VkFormat format) const;
  mutable std::once_flag hdr_once_;
  mutable VkRenderPass hdr_pass_{VK_NULL_HANDLE};
  void CreateUniformResources();
  void LoadShaderModule();
  void TransitionTextureImmediately(TextureRecord &texture, ResourceState state);
  void Require(bool condition, const char *message);
  TextureRecord &ValidateTextureLocked(TextureHandle texture);
  PipelineRecord &ValidatePipeline(PipelineHandle pipeline);
  BufferRecord &ValidateBuffer(BufferHandle buffer);
  BufferRecord &ValidateBufferLocked(BufferHandle buffer);
  VkFramebuffer CreateFramebuffer(VkImageView view, VkRenderPass render_pass, std::uint32_t width,
                                  std::uint32_t height);
  void DestroyFramebuffer(VkFramebuffer framebuffer);
  VkRenderPass RenderPassFor(TextureFormat format) const;
  std::uint32_t FindMemoryType(std::uint32_t type_bits, VkMemoryPropertyFlags properties) const;
  void DestroyTextureRecord(TextureRecord &texture);
  void DestroyBufferRecord(BufferRecord &buffer);
  void DestroyPipelineRecord(PipelineRecord &pipeline);
  PipelineHandle StorePipeline(PipelineRecord record);

  VulkanLoader loader_;
  VulkanFunctions functions_{};
  VkInstance instance_{VK_NULL_HANDLE};
  VkPhysicalDevice physical_device_{VK_NULL_HANDLE};
  PFN_vkGetPhysicalDeviceMemoryProperties2 budget_query_{};
#ifdef VK_EXT_pageable_device_local_memory
  bool pageable_{};
  PFN_vkSetDeviceMemoryPriorityEXT set_priority_{};
  std::array<bool, VK_MAX_MEMORY_TYPES> local_types_{};
#endif
  std::array<std::uint32_t, VK_MAX_MEMORY_TYPES> allocation_heaps_{};
  void InitializeBudgetQuery();
  GraphicsDeviceCapabilities capabilities_;
  bool gpu_timing_requested_{};
  bool timeline_requested_{}, timeline_feature_enabled_{}, timeline_extension_required_{};
  bool queue_handoffs_requested_{};
  QueueType last_native_queue_{QueueType::Graphics};
  std::uint32_t instance_api_{VK_API_VERSION_1_1};
  mutable std::uint64_t timeline_queries_{};
  std::array<unsigned, 3> timestamp_bits_{};
  bool calibrated_timestamps_{};
  double timestamp_period_ns_{};
  VkDevice device_{VK_NULL_HANDLE};
  VkQueue graphics_queue_{VK_NULL_HANDLE};
  VkQueue compute_queue_{VK_NULL_HANDLE};
  VkQueue copy_queue_{VK_NULL_HANDLE};
  VkQueue sparse_queue_{VK_NULL_HANDLE};
  std::uint32_t sparse_family_{UINT32_MAX};
  detail::VulkanTransferGrid transfer_grid_{};
  std::array<VkSemaphore, 3> timelines_{};
  VkSemaphore move_timeline_{};
  std::uint64_t move_signal_{};
  struct CachedMemory {
    VkDeviceMemory memory{};
    VkDeviceSize size{};
    std::uint32_t type{};
    bool image{};
  };
  VkDeviceMemory AcquireMemory(const VkMemoryAllocateInfo &info, bool image);
  void RecycleLocked(VkDeviceMemory &memory, VkDeviceSize size, std::uint32_t type, bool image);
  std::array<CachedMemory, 32> free_memory_{};
  std::uint32_t graphics_queue_family_{};
  std::array<std::uint32_t, 3> families_{}, indices_{}, unique_families_{};
  std::uint32_t family_count_{};
  VkCommandPool immediate_command_pool_{VK_NULL_HANDLE};
  bool bc_{}, sparse_{};
  VkSampler trilinear_{};
  VkDescriptorSetLayout sampled_layout_{};
  VkDescriptorSetLayout descriptor_set_layout_{VK_NULL_HANDLE};
  VkDescriptorPool descriptor_pool_{VK_NULL_HANDLE};
  VkDescriptorSet descriptor_set_{VK_NULL_HANDLE};
  VkBuffer uniform_buffer_{VK_NULL_HANDLE};
  detail::GpuPages::Lease uniform_charge_;
  VkDeviceMemory uniform_memory_{VK_NULL_HANDLE};
  VkShaderModule shader_module_{VK_NULL_HANDLE};
  VkShaderModule compute_shader_module_{VK_NULL_HANDLE};
  VkPipelineLayout pipeline_layout_{VK_NULL_HANDLE};
  VkDescriptorSetLayout compute_descriptor_set_layout_{VK_NULL_HANDLE};
  VkPipelineLayout compute_pipeline_layout_{VK_NULL_HANDLE};
  VkRenderPass rgba_render_pass_{VK_NULL_HANDLE};
  VkRenderPass bgra_render_pass_{VK_NULL_HANDLE};
  mutable std::mutex mutex_;
  core::HandlePool<TextureTag> texture_pool_;
  core::HandlePool<BufferTag> buffer_pool_;
  core::HandlePool<PipelineTag> pipeline_pool_;
  std::unordered_map<std::uint64_t, TextureRecord> textures_;
  std::unordered_map<std::uint64_t, BufferRecord> buffers_;
  std::unordered_map<std::uint64_t, PipelineRecord> pipelines_;
  detail::QueueWindow overlap_;
  detail::VulkanClock queue_clock_;
  DeviceDiagnostics diagnostics_{};
  std::uint64_t submitted_submission_{};
  mutable std::uint64_t completed_submission_{};
  mutable std::uint64_t completion_failure_{};
  struct Completion final {
    std::uint64_t value{};
    VkFence fence{VK_NULL_HANDLE};
    std::size_t queue{};
  };
  std::array<Completion, Device::MaximumOwnedSubmissions + 1> completions_{};
  detail::OwnedCommandQueue owned_commands_;
};

struct VulkanBufferPage final {
  VkDevice device{};
  VkDeviceMemory memory{};
  void *mapped{};
  PFN_vkFreeMemory release{};
  PFN_vkUnmapMemory unmap{};
  ~VulkanBufferPage() {
    if (mapped)
      unmap(device, memory);
    if (memory)
      release(device, memory, nullptr);
  }
};
struct VulkanDevice::BufferRecord final {
  detail::GpuPages::Lease slice;
  std::byte *Data() const {
    return static_cast<std::byte *>(slice->Storage<VulkanBufferPage>().mapped) + slice->offset;
  }
  BufferDescriptor descriptor;
  VkDeviceSize allocation_size{};
  std::uint32_t memory_type{};
  std::size_t last_queue{};
  std::uint64_t move_wait{};
  std::uint64_t last_use{};
  VkBuffer buffer{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  std::uint64_t revision{};
};

struct VulkanDevice::TextureRecord final {
  detail::GpuPages::Lease sampled_charge;
  VkDescriptorPool sampled_pool{};
  VkDescriptorSet sampled_set{};
  struct Heap;
  struct Mapping {
    struct Extension {
      unsigned first;
      detail::GpuPages::Lease charge;
      std::shared_ptr<Heap> memory;
    };
    std::vector<Extension> extensions;
    unsigned capacity{};
    VkDeviceSize spareOffset{}, pageBytes{};
    VkExtent3D tile{};
    std::vector<VkSparseImageMemoryBind> levels;
    std::vector<VkSparseMemoryBind> opaque;
  };
  std::shared_ptr<Mapping> mapping;
  unsigned base{};
  struct Heap {
    VulkanDevice *owner{};
    VkDeviceMemory allocation{};
    ~Heap() {
      if (allocation && owner->device_)
        owner->functions_.FreeMemory(owner->device_, allocation, nullptr);
    }
  };
  detail::GpuPages::Lease slice;
  std::shared_ptr<Heap> heap;
  TextureDescriptor descriptor;
  VkDeviceSize allocation_size{};
  std::uint32_t memory_type{};
  std::uint64_t last_use{};
  VkImage image{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkImageView view{VK_NULL_HANDLE};
  ResourceState logical_state{ResourceState::Undefined};
  std::uint64_t revision{};
};

struct VulkanDevice::PipelineRecord final {
  detail::GpuPages::Lease reserve;
  PipelineDescriptor descriptor;
  VkPipeline pipeline{VK_NULL_HANDLE};
  VkRenderPass render_pass{VK_NULL_HANDLE};
};

void VulkanDevice::LoadInstanceFunctions() {
  functions_.DestroyInstance = RequireFunction(
      loader_.Instance<PFN_vkDestroyInstance>(instance_, "vkDestroyInstance"), "vkDestroyInstance");
  functions_.EnumeratePhysicalDevices = RequireFunction(
      loader_.Instance<PFN_vkEnumeratePhysicalDevices>(instance_, "vkEnumeratePhysicalDevices"),
      "vkEnumeratePhysicalDevices");
  functions_.GetPhysicalDeviceQueueFamilyProperties =
      RequireFunction(loader_.Instance<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
                          instance_, "vkGetPhysicalDeviceQueueFamilyProperties"),
                      "vkGetPhysicalDeviceQueueFamilyProperties");
  functions_.GetPhysicalDeviceMemoryProperties =
      RequireFunction(loader_.Instance<PFN_vkGetPhysicalDeviceMemoryProperties>(
                          instance_, "vkGetPhysicalDeviceMemoryProperties"),
                      "vkGetPhysicalDeviceMemoryProperties");
  functions_.GetPhysicalDeviceProperties =
      RequireFunction(loader_.Instance<PFN_vkGetPhysicalDeviceProperties>(
                          instance_, "vkGetPhysicalDeviceProperties"),
                      "vkGetPhysicalDeviceProperties");
  functions_.GetPhysicalDeviceSparseImageFormatProperties =
      RequireFunction(loader_.Instance<PFN_vkGetPhysicalDeviceSparseImageFormatProperties>(
                          instance_, "vkGetPhysicalDeviceSparseImageFormatProperties"),
                      "vkGetPhysicalDeviceSparseImageFormatProperties");
  functions_.GetPhysicalDeviceImageFormatProperties =
      RequireFunction(loader_.Instance<PFN_vkGetPhysicalDeviceImageFormatProperties>(
                          instance_, "vkGetPhysicalDeviceImageFormatProperties"),
                      "vkGetPhysicalDeviceImageFormatProperties");
  functions_.GetPhysicalDeviceFeatures2 = RequireFunction(
      loader_.Instance<PFN_vkGetPhysicalDeviceFeatures2>(instance_, "vkGetPhysicalDeviceFeatures2"),
      "vkGetPhysicalDeviceFeatures2");
  if (timeline_requested_ || pages_.Automatic())
    functions_.EnumerateDeviceExtensionProperties =
        RequireFunction(loader_.Instance<PFN_vkEnumerateDeviceExtensionProperties>(
                            instance_, "vkEnumerateDeviceExtensionProperties"),
                        "vkEnumerateDeviceExtensionProperties");
  functions_.CreateDevice = RequireFunction(
      loader_.Instance<PFN_vkCreateDevice>(instance_, "vkCreateDevice"), "vkCreateDevice");
  functions_.GetDeviceProcAddr =
      RequireFunction(loader_.Instance<PFN_vkGetDeviceProcAddr>(instance_, "vkGetDeviceProcAddr"),
                      "vkGetDeviceProcAddr");
}

void VulkanDevice::LoadDeviceFunctions() {
#define LOAD_DEVICE(member, symbol)                                                                \
  functions_.member = RequireFunction(                                                             \
      FunctionCast<decltype(functions_.member)>(functions_.GetDeviceProcAddr(device_, symbol)),    \
      symbol)
  LOAD_DEVICE(DestroyDevice, "vkDestroyDevice");
  LOAD_DEVICE(GetDeviceQueue, "vkGetDeviceQueue");
  LOAD_DEVICE(CreateCommandPool, "vkCreateCommandPool");
  LOAD_DEVICE(DestroyCommandPool, "vkDestroyCommandPool");
  LOAD_DEVICE(AllocateCommandBuffers, "vkAllocateCommandBuffers");
  LOAD_DEVICE(FreeCommandBuffers, "vkFreeCommandBuffers");
  LOAD_DEVICE(BeginCommandBuffer, "vkBeginCommandBuffer");
  LOAD_DEVICE(EndCommandBuffer, "vkEndCommandBuffer");
  LOAD_DEVICE(ResetCommandPool, "vkResetCommandPool");
  LOAD_DEVICE(QueueSubmit, "vkQueueSubmit");
  LOAD_DEVICE(QueueWaitIdle, "vkQueueWaitIdle");
  LOAD_DEVICE(QueueBindSparse, "vkQueueBindSparse");
  LOAD_DEVICE(GetImageSparseMemoryRequirements, "vkGetImageSparseMemoryRequirements");
  LOAD_DEVICE(DeviceWaitIdle, "vkDeviceWaitIdle");
  LOAD_DEVICE(CreateFence, "vkCreateFence");
  LOAD_DEVICE(DestroyFence, "vkDestroyFence");
  LOAD_DEVICE(WaitForFences, "vkWaitForFences");
  LOAD_DEVICE(GetFenceStatus, "vkGetFenceStatus");
  LOAD_DEVICE(ResetFences, "vkResetFences");
  LOAD_DEVICE(CreateImage, "vkCreateImage");
  LOAD_DEVICE(DestroyImage, "vkDestroyImage");
  LOAD_DEVICE(GetImageMemoryRequirements, "vkGetImageMemoryRequirements");
  LOAD_DEVICE(AllocateMemory, "vkAllocateMemory");
  LOAD_DEVICE(FreeMemory, "vkFreeMemory");
  LOAD_DEVICE(BindImageMemory, "vkBindImageMemory");
  LOAD_DEVICE(CreateImageView, "vkCreateImageView");
  LOAD_DEVICE(DestroyImageView, "vkDestroyImageView");
  LOAD_DEVICE(CreateBuffer, "vkCreateBuffer");
  LOAD_DEVICE(DestroyBuffer, "vkDestroyBuffer");
  LOAD_DEVICE(GetBufferMemoryRequirements, "vkGetBufferMemoryRequirements");
  LOAD_DEVICE(BindBufferMemory, "vkBindBufferMemory");
  LOAD_DEVICE(MapMemory, "vkMapMemory");
  LOAD_DEVICE(UnmapMemory, "vkUnmapMemory");
  LOAD_DEVICE(CreateShaderModule, "vkCreateShaderModule");
  LOAD_DEVICE(DestroyShaderModule, "vkDestroyShaderModule");
  LOAD_DEVICE(CreateSampler, "vkCreateSampler");
  LOAD_DEVICE(DestroySampler, "vkDestroySampler");
  LOAD_DEVICE(CreateDescriptorSetLayout, "vkCreateDescriptorSetLayout");
  LOAD_DEVICE(DestroyDescriptorSetLayout, "vkDestroyDescriptorSetLayout");
  LOAD_DEVICE(CreateDescriptorPool, "vkCreateDescriptorPool");
  LOAD_DEVICE(DestroyDescriptorPool, "vkDestroyDescriptorPool");
  LOAD_DEVICE(ResetDescriptorPool, "vkResetDescriptorPool");
  LOAD_DEVICE(AllocateDescriptorSets, "vkAllocateDescriptorSets");
  LOAD_DEVICE(UpdateDescriptorSets, "vkUpdateDescriptorSets");
  LOAD_DEVICE(CreatePipelineLayout, "vkCreatePipelineLayout");
  LOAD_DEVICE(DestroyPipelineLayout, "vkDestroyPipelineLayout");
  LOAD_DEVICE(CreateRenderPass, "vkCreateRenderPass");
  LOAD_DEVICE(DestroyRenderPass, "vkDestroyRenderPass");
  LOAD_DEVICE(CreateFramebuffer, "vkCreateFramebuffer");
  LOAD_DEVICE(DestroyFramebuffer, "vkDestroyFramebuffer");
  LOAD_DEVICE(CreateGraphicsPipelines, "vkCreateGraphicsPipelines");
  LOAD_DEVICE(CreateComputePipelines, "vkCreateComputePipelines");
  LOAD_DEVICE(DestroyPipeline, "vkDestroyPipeline");
  LOAD_DEVICE(CmdPipelineBarrier, "vkCmdPipelineBarrier");
  LOAD_DEVICE(CmdCopyBuffer, "vkCmdCopyBuffer");
  LOAD_DEVICE(CmdCopyImage, "vkCmdCopyImage");
  LOAD_DEVICE(CmdCopyImageToBuffer, "vkCmdCopyImageToBuffer");
  LOAD_DEVICE(CmdCopyBufferToImage, "vkCmdCopyBufferToImage");
  LOAD_DEVICE(CmdBeginRenderPass, "vkCmdBeginRenderPass");
  LOAD_DEVICE(CmdEndRenderPass, "vkCmdEndRenderPass");
  LOAD_DEVICE(CmdBindPipeline, "vkCmdBindPipeline");
  LOAD_DEVICE(CmdBindDescriptorSets, "vkCmdBindDescriptorSets");
  LOAD_DEVICE(CmdSetViewport, "vkCmdSetViewport");
  LOAD_DEVICE(CmdSetScissor, "vkCmdSetScissor");
  LOAD_DEVICE(CmdDraw, "vkCmdDraw");
  LOAD_DEVICE(CmdDrawIndirect, "vkCmdDrawIndirect");
  LOAD_DEVICE(CreateQueryPool, "vkCreateQueryPool");
  LOAD_DEVICE(DestroyQueryPool, "vkDestroyQueryPool");
  LOAD_DEVICE(GetQueryPoolResults, "vkGetQueryPoolResults");
  LOAD_DEVICE(CmdResetQueryPool, "vkCmdResetQueryPool");
  LOAD_DEVICE(CmdWriteTimestamp, "vkCmdWriteTimestamp");
  LOAD_DEVICE(CmdDispatch, "vkCmdDispatch");
#undef LOAD_DEVICE
}

VulkanDevice::VulkanDevice(const DeviceCreationOptions &options)
    : gpu_timing_requested_(options.enable_gpu_timing),
      timeline_requested_(options.enable_native_submission_timeline) {
  ConfigureMemory(options);
  queue_handoffs_requested_ = options.enable_native_queue_handoffs;
  capabilities_.texture_heap_aliasing = true;
  capabilities_.independent_queues_enabled = options.enable_independent_queues;
  capabilities_.cross_family_queues_enabled = options.enable_cross_family_queues;
  capabilities_.native_copy_queue_enabled = options.enable_native_copy_queue;
  capabilities_.gpu_memory_reuse_enabled = options.enable_gpu_memory_reuse;
  capabilities_.recording_resource_reuse_enabled = options.enable_recording_resource_reuse;
  capabilities_.owned_deferred_submission_enabled = options.enable_owned_deferred_submission;
  capabilities_.gpu_ordered_owned_dependencies = options.enable_owned_deferred_submission;
  const auto shader_path = detail::EnvironmentValue("NEXORA_SLANG_SPIRV_PATH");
  if (shader_path.empty())
    throw std::runtime_error("NEXORA_SLANG_SPIRV_PATH is required for the Vulkan backend");
  std::ifstream shader_file(shader_path, std::ios::binary | std::ios::ate);
  if (!shader_file)
    throw std::runtime_error(std::string("cannot open Vulkan shader artifact: ") + shader_path);
  functions_.GetInstanceProcAddr = RequireFunction(
      loader_.Global<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr"), "vkGetInstanceProcAddr");
  if (timeline_requested_) {
    const auto enumerate =
        loader_.Global<PFN_vkEnumerateInstanceVersion>("vkEnumerateInstanceVersion");
    std::uint32_t available = VK_API_VERSION_1_0;
    if (enumerate && enumerate(&available) == VK_SUCCESS && available >= VK_API_VERSION_1_2)
      instance_api_ = VK_API_VERSION_1_2;
  }
  const VkApplicationInfo application_info{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                           nullptr,
                                           "Nexora",
                                           VK_MAKE_VERSION(0, 1, 0),
                                           "Nexora",
                                           VK_MAKE_VERSION(0, 1, 0),
                                           instance_api_};
  const VkInstanceCreateInfo instance_info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                           nullptr,
                                           0,
                                           &application_info,
                                           0,
                                           nullptr,
                                           0,
                                           nullptr};
  const auto create_instance =
      RequireFunction(loader_.Global<PFN_vkCreateInstance>("vkCreateInstance"), "vkCreateInstance");
  Check(create_instance(&instance_info, nullptr, &instance_), "vkCreateInstance");
  try {
    LoadInstanceFunctions();
    SelectPhysicalDevice();
    if (pages_.Automatic()) {
      InitializeBudgetQuery();
      RefreshGpuMemoryBudget();
    }
    driver_reserve_ = pages_.InitializeReserves(options);
  } catch (...) {
    const auto destroy =
        functions_.DestroyInstance
            ? functions_.DestroyInstance
            : loader_.Instance<PFN_vkDestroyInstance>(instance_, "vkDestroyInstance");
    if (destroy)
      destroy(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    throw;
  }
  try {
    CreateCoreObjects();
  } catch (...) {
    if (device_ != VK_NULL_HANDLE) {
      if (immediate_command_pool_ != VK_NULL_HANDLE && functions_.DestroyCommandPool)
        functions_.DestroyCommandPool(device_, immediate_command_pool_, nullptr);
      if (functions_.DestroyDevice)
        functions_.DestroyDevice(device_, nullptr);
      device_ = VK_NULL_HANDLE;
    }
    functions_.DestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    throw;
  }
  try {
    CreateRenderPasses();
    CreateUniformResources();
    LoadShaderModule();
  } catch (...) {
    ReleaseNativeObjects();
    throw;
  }
}

void VulkanDevice::InitializeNativeTimeline() {
  if (!timeline_requested_)
    return;
  if (!timeline_feature_enabled_)
    throw std::runtime_error("Vulkan native submission timeline is unsupported");
  const auto load = [this]<typename F>(F &function, const char *core, const char *extension) {
    const auto *name = timeline_extension_required_ ? extension : core;
    function = RequireFunction(FunctionCast<F>(functions_.GetDeviceProcAddr(device_, name)), name);
  };
  load(functions_.CreateSemaphore, "vkCreateSemaphore", "vkCreateSemaphore");
  load(functions_.DestroySemaphore, "vkDestroySemaphore", "vkDestroySemaphore");
  load(functions_.GetSemaphoreCounterValue, "vkGetSemaphoreCounterValue",
       "vkGetSemaphoreCounterValueKHR");
  load(functions_.WaitSemaphores, "vkWaitSemaphores", "vkWaitSemaphoresKHR");
  const VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr,
                                       VK_SEMAPHORE_TYPE_TIMELINE, 0};
  const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type, 0};
  VkSemaphore semaphore = VK_NULL_HANDLE;
  Check(functions_.CreateSemaphore(device_, &info, nullptr, &semaphore),
        "vkCreateSemaphore(submission timeline)");
  timelines_[0] = semaphore;
  if (pages_.Enabled() && queue_handoffs_requested_) {
    VkSemaphore moves{};
    Check(functions_.CreateSemaphore(device_, &info, nullptr, &moves),
          "vkCreateSemaphore(relocation)");
    move_timeline_ = moves;
  }
  if (capabilities_.independent_queues_enabled)
    for (unsigned i = 1; i < (capabilities_.native_copy_queue_enabled ? 3U : 2U); ++i) {
      VkSemaphore lane{};
      Check(functions_.CreateSemaphore(device_, &info, nullptr, &lane), "vkCreateSemaphore(queue)");
      timelines_[i] = lane;
    }
  capabilities_.native_submission_timeline_enabled = true;
  capabilities_.native_submission_timeline = NativeSubmissionTimeline::VulkanSemaphore;
  diagnostics_.native_submission_timeline = NativeSubmissionTimeline::VulkanSemaphore;
}

// Distinct queue indices are assigned in lane order within each family. Compute and
// graphics queues implicitly support transfer even if the explicit transfer bit is absent.
constexpr std::optional<std::array<std::uint32_t, 3>>
SplitFamilies(std::span<const VkQueueFamilyProperties> queues, std::uint32_t graphics, bool copy) {
  constexpr auto universal = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
  if (graphics >= queues.size() || (queues[graphics].queueFlags & universal) != universal ||
      !queues[graphics].queueCount)
    return {};
  std::optional<std::array<std::uint32_t, 3>> best;
  int score = -1;
  for (std::uint32_t c = 0; c < queues.size(); ++c) {
    if (!(queues[c].queueFlags & VK_QUEUE_COMPUTE_BIT) ||
        queues[c].queueCount <= unsigned(c == graphics))
      continue;
    for (std::uint32_t t = 0; t < (copy ? queues.size() : 1U); ++t) {
      if (c == graphics && (!copy || t == graphics))
        continue;
      if (copy && (!(queues[t].queueFlags & (VK_QUEUE_TRANSFER_BIT | universal)) ||
                   queues[t].queueCount <= unsigned(t == graphics) + unsigned(t == c)))
        continue;
      const int priority = 2 * !(queues[c].queueFlags & VK_QUEUE_GRAPHICS_BIT) +
                           (copy && !(queues[t].queueFlags & universal));
      if (priority > score) {
        score = priority;
        best = std::array{graphics, c, copy ? t : graphics};
      }
    }
  }
  return best;
}

static_assert([] {
  std::array<VkQueueFamilyProperties, 3> families{};
  families[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
  families[0].queueCount = 3;
  if (SplitFamilies(families, 0, true))
    return false;
  families[0].queueCount = 1;
  families[1].queueCount = 1;
  families[1].queueFlags = VK_QUEUE_COMPUTE_BIT;
  if (!SplitFamilies(families, 0, false) || SplitFamilies(families, 0, true))
    return false;
  families[1].queueCount = 2;
  if (SplitFamilies(families, 0, true) != std::array{0U, 1U, 1U})
    return false;
  families[2].queueCount = 1;
  families[2].queueFlags = VK_QUEUE_TRANSFER_BIT;
  return SplitFamilies(families, 0, true) == std::array{0U, 1U, 2U};
}());

void VulkanDevice::SelectPhysicalDevice() {
  std::uint32_t count = 0;
  Check(functions_.EnumeratePhysicalDevices(instance_, &count, nullptr),
        "vkEnumeratePhysicalDevices(count)");
  if (count == 0)
    throw std::runtime_error("Vulkan reported no physical devices");
  std::vector<VkPhysicalDevice> devices(count);
  Check(functions_.EnumeratePhysicalDevices(instance_, &count, devices.data()),
        "vkEnumeratePhysicalDevices");
  for (unsigned pass = 0; pass < (timeline_requested_ ? 2U : 1U); ++pass) {
    for (const auto candidate : devices) {
      VkPhysicalDeviceProperties properties{};
      functions_.GetPhysicalDeviceProperties(candidate, &properties);
      if (properties.apiVersion < VK_API_VERSION_1_1)
        continue;
      const bool core_timeline = timeline_requested_ && instance_api_ >= VK_API_VERSION_1_2 &&
                                 properties.apiVersion >= VK_API_VERSION_1_2;
      bool extension_timeline = false;
      if (timeline_requested_ && !core_timeline) {
        std::uint32_t extensions_count = 0;
        Check(functions_.EnumerateDeviceExtensionProperties(candidate, nullptr, &extensions_count,
                                                            nullptr),
              "vkEnumerateDeviceExtensionProperties(count)");
        std::vector<VkExtensionProperties> extensions(extensions_count);
        Check(functions_.EnumerateDeviceExtensionProperties(candidate, nullptr, &extensions_count,
                                                            extensions.data()),
              "vkEnumerateDeviceExtensionProperties");
        extension_timeline = std::ranges::any_of(extensions, [](const auto &e) {
          return std::strcmp(e.extensionName, VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME) == 0;
        });
      }
      VkPhysicalDeviceTimelineSemaphoreFeatures timeline{
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, nullptr, VK_FALSE};
      VkPhysicalDeviceShaderDrawParametersFeatures draw_parameters{
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES,
          core_timeline || extension_timeline ? &timeline : nullptr, VK_FALSE};
      VkPhysicalDeviceFeatures2 features{
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &draw_parameters, {}};
      functions_.GetPhysicalDeviceFeatures2(candidate, &features);
      if (!draw_parameters.shaderDrawParameters || !features.features.multiDrawIndirect)
        continue;
      const bool timeline_available =
          (core_timeline || extension_timeline) && timeline.timelineSemaphore;
      if (timeline_requested_ && pass == 0 && !timeline_available)
        continue;
      std::uint32_t queue_count = 0;
      functions_.GetPhysicalDeviceQueueFamilyProperties(candidate, &queue_count, nullptr);
      std::vector<VkQueueFamilyProperties> queues(queue_count);
      functions_.GetPhysicalDeviceQueueFamilyProperties(candidate, &queue_count, queues.data());
      for (std::uint32_t index = 0; index < queue_count; ++index) {
        if ((queues[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
          const bool universal = (queues[index].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
          bool queue_handoffs = timeline_available && queues[index].queueCount >= 2 && universal;
          bool copy = queue_handoffs && queues[index].queueCount >= 3;
          families_.fill(index);
          const auto split =
              universal && timeline_available ? SplitFamilies(queues, index, false) : std::nullopt;
          const auto split_copy =
              universal && timeline_available ? SplitFamilies(queues, index, true) : std::nullopt;
          if (capabilities_.cross_family_queues_enabled) {
            const auto &selection = capabilities_.native_copy_queue_enabled ? split_copy : split;
            if (!selection)
              continue;
            families_ = *selection;
            queue_handoffs = true;
            copy = split_copy.has_value();
          }
          if (timeline_requested_) {
            capabilities_.cross_family_queue_support =
                split ? CapabilitySupport::Supported : CapabilitySupport::Unsupported;
            capabilities_.cross_family_copy_support =
                split_copy ? CapabilitySupport::Supported : CapabilitySupport::Unsupported;
          }
          if (capabilities_.native_copy_queue_enabled && !copy)
            continue;
          capabilities_.native_copy_queue_support = !timeline_requested_
                                                        ? CapabilitySupport::Unknown
                                                    : copy ? CapabilitySupport::Supported
                                                           : CapabilitySupport::Unsupported;
          if (queue_handoffs_requested_ && !queue_handoffs)
            continue;
          bc_ = features.features.textureCompressionBC;
          sparse_family_ =
              detail::SparseBindingFamily(queues, families_, VK_QUEUE_SPARSE_BINDING_BIT);
          sparse_ = features.features.sparseBinding && features.features.sparseResidencyImage2D &&
                    sparse_family_ != UINT32_MAX;
          const auto grid = queues[families_[2]].minImageTransferGranularity;
          transfer_grid_ = {grid.width, grid.height};
          physical_device_ = candidate;
          timeline_feature_enabled_ = timeline_available;
          timeline_extension_required_ = timeline_available && !core_timeline;
          if (timeline_requested_)
            capabilities_.native_submission_timeline_support =
                timeline_available ? CapabilitySupport::Supported : CapabilitySupport::Unsupported;
          graphics_queue_family_ = index;
          capabilities_.native_queue_handoff_support =
              !timeline_requested_ ? CapabilitySupport::Unknown
              : queue_handoffs     ? CapabilitySupport::Supported
                                   : CapabilitySupport::Unsupported;
          capabilities_.native_queue_handoffs_enabled = queue_handoffs_requested_;
          capabilities_.backend = Backend::Vulkan;
          capabilities_.software_device = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
          capabilities_.vendor_id = properties.vendorID;
          capabilities_.device_id = properties.deviceID;
          capabilities_.driver_version = properties.driverVersion;
          capabilities_.dxil_shader_model_support = CapabilitySupport::Unsupported;
          const bool compute = (queues[index].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
          capabilities_.independent_graphics_recording = true;
          capabilities_.shared_buffer_read_recording = true;
          for (std::size_t lane = 0; lane < families_.size(); ++lane) {
            const auto &family = queues[families_[lane]];
            // A transfer-only command buffer cannot reset its query pool.
            timestamp_bits_[lane] =
                (family.queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) &&
                        family.timestampValidBits <= 64
                    ? family.timestampValidBits
                    : 0;
          }
          timestamp_period_ns_ = properties.limits.timestampPeriod;
          capabilities_.gpu_timing_support =
              timestamp_bits_[0] == 0 ? CapabilitySupport::Unsupported
              : timestamp_bits_[0] <= 64 && std::isfinite(timestamp_period_ns_) &&
                      timestamp_period_ns_ > 0
                  ? CapabilitySupport::Supported
                  : CapabilitySupport::Unknown;
          capabilities_.gpu_timing_enabled =
              gpu_timing_requested_ &&
              capabilities_.gpu_timing_support == CapabilitySupport::Supported;
          capabilities_.independent_compute_recording = compute;
          capabilities_.features[static_cast<std::size_t>(GraphicsFeature::Compute)] = {
              compute ? CapabilitySupport::Supported : CapabilitySupport::Unsupported,
              compute ? FeatureVersion{1, 0} : FeatureVersion{}, compute, true};
          capabilities_.features[static_cast<std::size_t>(GraphicsFeature::IndirectDraw)] = {
              CapabilitySupport::Supported, {1, 0}, true, true};
          const bool tessellation = features.features.tessellationShader == VK_TRUE;
          capabilities_.features[static_cast<std::size_t>(GraphicsFeature::Tessellation)] = {
              tessellation ? CapabilitySupport::Supported : CapabilitySupport::Unsupported,
              tessellation ? FeatureVersion{1, 0} : FeatureVersion{}, tessellation, true};
          capabilities_
              .features[static_cast<std::size_t>(GraphicsFeature::ParallelCommandRecording)] = {
              CapabilitySupport::Supported, {1, 0}, false, false};
          return;
        }
      }
    }
  }
  if (capabilities_.cross_family_queues_enabled)
    throw std::runtime_error("Vulkan cross-family queue topology unavailable");
  if (capabilities_.native_copy_queue_enabled)
    throw std::runtime_error("Vulkan Copy requires three queues in one graphics/compute family");
  if (queue_handoffs_requested_)
    throw std::runtime_error(
        "Vulkan native handoffs require two queues in one graphics/compute family with timelines");
  throw std::runtime_error("Vulkan requires a Vulkan 1.1 graphics device with shaderDrawParameters "
                           "and multiDrawIndirect");
}

void VulkanDevice::CreateCoreObjects() {
  constexpr float priorities[]{1.0F, 1.0F, 1.0F};
  std::array<VkDeviceQueueCreateInfo, 4> infos{};
  const auto lanes = capabilities_.native_copy_queue_enabled ? 3U
                     : queue_handoffs_requested_             ? 2U
                                                             : 1U;
  for (unsigned i = 0; i < lanes; ++i) {
    unsigned slot = 0;
    while (slot < family_count_ && unique_families_[slot] != families_[i])
      ++slot;
    if (slot == family_count_) {
      unique_families_[family_count_++] = families_[i];
      infos[slot] = {
          VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, families_[i], 0, priorities};
    }
    indices_[i] = infos[slot].queueCount++;
  }
  // Default preserves Vulkan1.1; opt-in uses core1.2 or the admitted KHR timeline feature.
  VkPhysicalDeviceTimelineSemaphoreFeatures timeline{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, nullptr, VK_TRUE};
  VkPhysicalDeviceShaderDrawParametersFeatures draw_parameters{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES,
      timeline_feature_enabled_ ? &timeline : nullptr, VK_TRUE};
  VkPhysicalDeviceFeatures features{};
  features.textureCompressionBC = bc_;
  features.sparseBinding = features.sparseResidencyImage2D = sparse_;
  features.multiDrawIndirect = VK_TRUE;
  features.tessellationShader =
      capabilities_.features[static_cast<std::size_t>(GraphicsFeature::Tessellation)].enabled;
  const char *extension = VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME;
  VkDeviceCreateInfo device_info{};
  device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  device_info.pNext = &draw_parameters;
  device_info.queueCreateInfoCount = family_count_;
  // Only families that read or write contents belong to the sharing list.
  if (sparse_ && std::find(unique_families_.begin(), unique_families_.begin() + family_count_,
                           sparse_family_) == unique_families_.begin() + family_count_) {
    infos[device_info.queueCreateInfoCount++] = {
        VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, sparse_family_, 1, priorities};
  }
  device_info.pQueueCreateInfos = infos.data();
  device_info.pEnabledFeatures = &features;
  std::array<const char *, 4> extensions{};
  if (timeline_feature_enabled_ && timeline_extension_required_)
    extensions[device_info.enabledExtensionCount++] = extension;
#ifdef VK_EXT_pageable_device_local_memory
  VkPhysicalDeviceMemoryPriorityFeaturesEXT priority{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT, &draw_parameters, VK_TRUE};
  VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT pageable{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT, &priority,
      VK_TRUE};
  if (pageable_) {
    extensions[device_info.enabledExtensionCount++] = VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME;
    extensions[device_info.enabledExtensionCount++] =
        VK_EXT_PAGEABLE_DEVICE_LOCAL_MEMORY_EXTENSION_NAME;
    device_info.pNext = &pageable;
  }
#endif
  if (capabilities_.independent_queues_enabled && capabilities_.gpu_timing_enabled &&
      timestamp_bits_[0] && timestamp_bits_[1]) {
    auto enumerate = functions_.EnumerateDeviceExtensionProperties;
    std::uint32_t count{};
    if (enumerate(physical_device_, nullptr, &count, nullptr) == VK_SUCCESS) {
      std::vector<VkExtensionProperties> available(count);
      if (enumerate(physical_device_, nullptr, &count, available.data()) == VK_SUCCESS)
        if (const auto *clock = detail::VulkanClockExtension(available)) {
          extensions[device_info.enabledExtensionCount++] = clock;
          calibrated_timestamps_ = true;
        }
    }
  }
  device_info.ppEnabledExtensionNames = extensions.data();
  auto created = functions_.CreateDevice(physical_device_, &device_info, nullptr, &device_);
  if (created == VK_ERROR_EXTENSION_NOT_PRESENT && calibrated_timestamps_) {
    --device_info.enabledExtensionCount;
    calibrated_timestamps_ = false;
    created = functions_.CreateDevice(physical_device_, &device_info, nullptr, &device_);
  }
  if (created != VK_SUCCESS && created != VK_ERROR_DEVICE_LOST && sparse_) {
    sparse_ = false;
    features.sparseBinding = features.sparseResidencyImage2D = VK_FALSE;
    device_info.queueCreateInfoCount = family_count_;
    created = functions_.CreateDevice(physical_device_, &device_info, nullptr, &device_);
  }
  Check(created, "vkCreateDevice");
  LoadDeviceFunctions();
#ifdef VK_EXT_pageable_device_local_memory
  if (pageable_) {
    set_priority_ = FunctionCast<PFN_vkSetDeviceMemoryPriorityEXT>(
        functions_.GetDeviceProcAddr(device_, "vkSetDeviceMemoryPriorityEXT"));
    if (set_priority_)
      pages_.Residency(GpuResidencyMode::VulkanPriority, this,
                       [](void *context, std::uint64_t kind, void *storage, bool restore) noexcept {
                         auto &self = *static_cast<VulkanDevice *>(context);
                         if (!self.local_types_[(kind - 1) % VK_MAX_MEMORY_TYPES])
                           return false;
                         auto memory = kind > VK_MAX_MEMORY_TYPES
                                           ? static_cast<TextureRecord::Heap *>(storage)->allocation
                                           : static_cast<VulkanBufferPage *>(storage)->memory;
                         self.set_priority_(self.device_, memory, restore ? 0.5F : 0.0F);
                         return true;
                       });
  }
#endif
  functions_.GetDeviceQueue(device_, graphics_queue_family_, 0, &graphics_queue_);
  if (sparse_) {
    functions_.GetDeviceQueue(device_, sparse_family_, 0, &sparse_queue_);
    sparse_ = sparse_queue_ != VK_NULL_HANDLE;
  }
  if (queue_handoffs_requested_) {
    functions_.GetDeviceQueue(device_, families_[1], indices_[1], &compute_queue_);
    if (!compute_queue_ || compute_queue_ == graphics_queue_)
      throw std::runtime_error("distinct native Vulkan queues were not created");
    if (capabilities_.native_copy_queue_enabled) {
      functions_.GetDeviceQueue(device_, families_[2], indices_[2], &copy_queue_);
      if (!copy_queue_ || copy_queue_ == graphics_queue_ || copy_queue_ == compute_queue_)
        throw std::runtime_error("distinct Vulkan Copy queue unavailable");
    }
  }

  const VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                          VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                          graphics_queue_family_};
  Check(functions_.CreateCommandPool(device_, &pool_info, nullptr, &immediate_command_pool_),
        "vkCreateCommandPool");
}

VkRenderPass VulkanDevice::NewColorPass(VkFormat format) const {
  VkAttachmentDescription attachment{};
  attachment.format = format;
  attachment.samples = VK_SAMPLE_COUNT_1_BIT;
  attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  const VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &reference;
  VkSubpassDependency dependency{};
  dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
  dependency.dstSubpass = 0;
  dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependency.dstAccessMask =
      VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  const VkRenderPassCreateInfo render_pass_info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                                nullptr,
                                                0,
                                                1,
                                                &attachment,
                                                1,
                                                &subpass,
                                                1,
                                                &dependency};
  VkRenderPass render_pass = VK_NULL_HANDLE;
  Check(functions_.CreateRenderPass(device_, &render_pass_info, nullptr, &render_pass),
        "vkCreateRenderPass");
  return render_pass;
}
void VulkanDevice::CreateRenderPasses() {
  rgba_render_pass_ = NewColorPass(VK_FORMAT_R8G8B8A8_UNORM);
  bgra_render_pass_ = NewColorPass(VK_FORMAT_B8G8R8A8_UNORM);
}

std::uint32_t VulkanDevice::FindMemoryType(std::uint32_t type_bits,
                                           VkMemoryPropertyFlags properties) const {
  VkPhysicalDeviceMemoryProperties memory_properties{};
  functions_.GetPhysicalDeviceMemoryProperties(physical_device_, &memory_properties);
  for (std::uint32_t index = 0; index < memory_properties.memoryTypeCount; ++index) {
    if ((type_bits & (1U << index)) != 0 &&
        (memory_properties.memoryTypes[index].propertyFlags & properties) == properties)
      return index;
  }
  throw std::runtime_error("Vulkan memory type was not found");
}

void VulkanDevice::CreateUniformResources() {
  const VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                       nullptr,
                                       0,
                                       64,
                                       VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                       VK_SHARING_MODE_EXCLUSIVE,
                                       0,
                                       nullptr};
  Check(functions_.CreateBuffer(device_, &buffer_info, nullptr, &uniform_buffer_),
        "vkCreateBuffer(uniform)");
  VkMemoryRequirements requirements{};
  functions_.GetBufferMemoryRequirements(device_, uniform_buffer_, &requirements);
  const VkMemoryAllocateInfo allocate_info{
      VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
      FindMemoryType(requirements.memoryTypeBits,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
  uniform_charge_ = pages_.Auxiliary(allocate_info.allocationSize,
                                     allocation_heaps_[allocate_info.memoryTypeIndex]);
  Check(functions_.AllocateMemory(device_, &allocate_info, nullptr, &uniform_memory_),
        "vkAllocateMemory(uniform)");
  Check(functions_.BindBufferMemory(device_, uniform_buffer_, uniform_memory_, 0),
        "vkBindBufferMemory(uniform)");
  void *mapped = nullptr;
  Check(functions_.MapMemory(device_, uniform_memory_, 0, 64, 0, &mapped), "vkMapMemory(uniform)");
  const float identity[16] = {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F,
                              0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};
  std::memcpy(mapped, identity, sizeof(identity));
  functions_.UnmapMemory(device_, uniform_memory_);

  const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                             VK_SHADER_STAGE_VERTEX_BIT, nullptr};
  const VkDescriptorSetLayoutCreateInfo layout_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &binding};
  Check(
      functions_.CreateDescriptorSetLayout(device_, &layout_info, nullptr, &descriptor_set_layout_),
      "vkCreateDescriptorSetLayout");
  const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
  const VkDescriptorPoolCreateInfo pool_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1, &pool_size};
  Check(functions_.CreateDescriptorPool(device_, &pool_info, nullptr, &descriptor_pool_),
        "vkCreateDescriptorPool");
  const VkDescriptorSetAllocateInfo set_info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                             nullptr, descriptor_pool_, 1, &descriptor_set_layout_};
  Check(functions_.AllocateDescriptorSets(device_, &set_info, &descriptor_set_),
        "vkAllocateDescriptorSets");
  const VkDescriptorBufferInfo descriptor_buffer{uniform_buffer_, 0, 64};
  const VkWriteDescriptorSet write{
      VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptor_set_,    0,      0, 1,
      VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,      nullptr, &descriptor_buffer, nullptr};
  functions_.UpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  VkSamplerCreateInfo sampler{};
  sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler.maxLod = VK_LOD_CLAMP_NONE;
  Check(functions_.CreateSampler(device_, &sampler, nullptr, &trilinear_), "create mip sampler");
  const VkDescriptorSetLayoutBinding slots[] = {
      {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
      {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &trilinear_}};
  const VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                               nullptr, 0, 2, slots};
  Check(functions_.CreateDescriptorSetLayout(device_, &layout, nullptr, &sampled_layout_),
        "sample layout");
  const VkDescriptorSetLayout layouts[] = {descriptor_set_layout_, sampled_layout_};
  const VkPipelineLayoutCreateInfo pipeline_layout_info{
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 2, layouts, 0, nullptr};
  Check(functions_.CreatePipelineLayout(device_, &pipeline_layout_info, nullptr, &pipeline_layout_),
        "vkCreatePipelineLayout");

  VkDescriptorSetLayoutBinding storage_bindings[4]{};
  for (std::uint32_t index = 0; index < 4; ++index) {
    storage_bindings[index].binding = index;
    storage_bindings[index].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    storage_bindings[index].descriptorCount = 1;
    storage_bindings[index].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  const VkDescriptorSetLayoutCreateInfo compute_layout_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 4, storage_bindings};
  Check(functions_.CreateDescriptorSetLayout(device_, &compute_layout_info, nullptr,
                                             &compute_descriptor_set_layout_),
        "vkCreateDescriptorSetLayout(compute)");
  const VkPipelineLayoutCreateInfo compute_pipeline_layout_info{
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      nullptr,
      0,
      1,
      &compute_descriptor_set_layout_,
      0,
      nullptr};
  Check(functions_.CreatePipelineLayout(device_, &compute_pipeline_layout_info, nullptr,
                                        &compute_pipeline_layout_),
        "vkCreatePipelineLayout(compute)");
}

void VulkanDevice::LoadShaderModule() {
  const auto load = [this](const char *environment, VkShaderModule &module) {
    const auto path = detail::EnvironmentValue(environment);
    if (path.empty())
      throw std::runtime_error(std::string(environment) + " is required for the Vulkan backend");
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
      throw std::runtime_error(std::string("cannot open Vulkan shader artifact: ") + path);
    const auto size = file.tellg();
    if (size <= 0 || (size % static_cast<std::streamoff>(sizeof(std::uint32_t))) != 0)
      throw std::runtime_error("Vulkan shader artifact has an invalid size");
    std::vector<std::uint32_t> words(static_cast<std::size_t>(size) / sizeof(std::uint32_t));
    file.seekg(0);
    file.read(reinterpret_cast<char *>(words.data()), size);
    if (!file || words.empty() || words.front() != 0x07230203U)
      throw std::runtime_error("Vulkan shader artifact has an invalid SPIR-V magic");
    const VkShaderModuleCreateInfo module_info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr,
                                               0, words.size() * sizeof(std::uint32_t),
                                               words.data()};
    Check(functions_.CreateShaderModule(device_, &module_info, nullptr, &module),
          "vkCreateShaderModule");
  };
  load("NEXORA_SLANG_SPIRV_PATH", shader_module_);
  load("NEXORA_SLANG_COMPUTE_SPIRV_PATH", compute_shader_module_);
}

void VulkanDevice::TransitionTextureImmediately(TextureRecord &texture, ResourceState state) {
  if (state == ResourceState::Undefined)
    return;
  const VkCommandBufferAllocateInfo allocate_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                  nullptr, immediate_command_pool_,
                                                  VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;
  Check(functions_.AllocateCommandBuffers(device_, &allocate_info, &command_buffer),
        "vkAllocateCommandBuffers(texture transition)");
  const VkCommandBufferBeginInfo begin_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                            VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  VkFence fence = VK_NULL_HANDLE;
  try {
    Check(functions_.BeginCommandBuffer(command_buffer, &begin_info),
          "vkBeginCommandBuffer(texture transition)");
    const auto destination = StageFor(state);
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = destination.access;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = ToLayout(state);
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture.image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;
    functions_.CmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                  destination.stages, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    Check(functions_.EndCommandBuffer(command_buffer), "vkEndCommandBuffer(texture transition)");
    const VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    Check(functions_.CreateFence(device_, &fence_info, nullptr, &fence),
          "vkCreateFence(texture transition)");
    const VkSubmitInfo submit_info{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                                   nullptr,
                                   0,
                                   nullptr,
                                   nullptr,
                                   1,
                                   &command_buffer,
                                   0,
                                   nullptr};
    Check(functions_.QueueSubmit(graphics_queue_, 1, &submit_info, fence),
          "vkQueueSubmit(texture transition)");
    Check(functions_.WaitForFences(device_, 1, &fence, VK_TRUE,
                                   std::numeric_limits<std::uint64_t>::max()),
          "vkWaitForFences(texture transition)");
    functions_.DestroyFence(device_, fence, nullptr);
  } catch (...) {
    if (fence != VK_NULL_HANDLE)
      functions_.DestroyFence(device_, fence, nullptr);
    functions_.FreeCommandBuffers(device_, immediate_command_pool_, 1, &command_buffer);
    throw;
  }
  functions_.FreeCommandBuffers(device_, immediate_command_pool_, 1, &command_buffer);
  texture.logical_state = state;
}

VkDeviceMemory VulkanDevice::AcquireMemory(const VkMemoryAllocateInfo &info, bool image) {
  if (!pages_.Enabled() && capabilities_.gpu_memory_reuse_enabled) {
    std::lock_guard lock{mutex_};
    for (auto &entry : free_memory_)
      if (entry.memory && entry.type == info.memoryTypeIndex && entry.size == info.allocationSize &&
          entry.image == image) {
        const auto memory = entry.memory;
        diagnostics_.cached_gpu_bytes -= entry.size;
        ++diagnostics_.gpu_memory_reuses;
        entry = {};
        return memory;
      }
  }
  VkDeviceMemory memory{};
  Check(functions_.AllocateMemory(device_, &info, nullptr, &memory), "vkAllocateMemory(resource)");
  return memory;
}

// The caller holds the device lock through native object destruction. No allocation
// can be rebound until its previous object has been destroyed and all GPU uses retired.
void VulkanDevice::RecycleLocked(VkDeviceMemory &memory, VkDeviceSize size, std::uint32_t type,
                                 bool image) {
  constexpr VkDeviceSize maximum = 64ULL << 20;
  if (pages_.Enabled() || !capabilities_.gpu_memory_reuse_enabled ||
      size > maximum - diagnostics_.cached_gpu_bytes)
    return;
  for (auto &entry : free_memory_)
    if (!entry.memory) {
      entry = {memory, size, type, image};
      memory = VK_NULL_HANDLE;
      diagnostics_.cached_gpu_bytes += size;
      return;
    }
}

VkImageCreateInfo ImageDescription(const TextureDescriptor &descriptor, bool placed) {
  const auto format = ToFormat(descriptor.format);
  VkImageCreateInfo image_info{};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  if (placed)
    image_info.flags = VK_IMAGE_CREATE_ALIAS_BIT;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.format = format;
  image_info.extent = {descriptor.width, descriptor.height, 1};
  image_info.mipLevels = 1;
  image_info.arrayLayers = 1;
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  return image_info;
}
VkImageView VulkanDevice::NewView(VkImage image, VkFormat format, unsigned count, unsigned base) {
  VkImageView view{};
  const VkImageViewCreateInfo view_info{
      VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
      nullptr,
      0,
      image,
      VK_IMAGE_VIEW_TYPE_2D,
      format,
      {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
       VK_COMPONENT_SWIZZLE_IDENTITY},
      {VK_IMAGE_ASPECT_COLOR_BIT, base, count, 0, 1}};
  Check(functions_.CreateImageView(device_, &view_info, nullptr, &view), "vkCreateImageView");
  return view;
}
TextureHandle VulkanDevice::AllocateTexture(const TextureDescriptor &descriptor, bool placed,
                                            TextureHandle owner, const SampledUpload *chain,
                                            bool uploading) {
  if (placed && !detail::HeapCompatible(descriptor, descriptor))
    throw std::invalid_argument("invalid Vulkan heap image");
  if (descriptor.width == 0 || descriptor.height == 0)
    throw std::invalid_argument("invalid texture extent");
  auto image_info = ImageDescription(descriptor, placed);
  // Concurrent sharing avoids ownership transfers on split Copy and Graphics families.
  if ((uploading || chain) && copy_queue_ && families_[2] != families_[0]) {
    image_info.sharingMode = VK_SHARING_MODE_CONCURRENT;
    image_info.queueFamilyIndexCount = family_count_;
    image_info.pQueueFamilyIndices = unique_families_.data();
  }
  if (chain) {
    image_info.mipLevels = chain->count;
    image_info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (chain->encoding != TextureEncoding::Raw)
      image_info.format = chain->encoding == TextureEncoding::BC1 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK
                                                                  : VK_FORMAT_BC3_UNORM_BLOCK;
  }
  TextureRecord record;
  record.descriptor = descriptor;
  try {
    if (chain && chain->SparseRequested() && sparse_) {
      auto info = image_info;
      info.extent = {chain->virtualWidth, chain->virtualHeight, 1};
      info.mipLevels += chain->base;
      info.flags = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;
      VkImageFormatProperties limits{};
      std::uint32_t formats{};
      functions_.GetPhysicalDeviceSparseImageFormatProperties(
          physical_device_, info.format, info.imageType, info.samples, info.usage, info.tiling,
          &formats, nullptr);
      if (formats &&
          functions_.GetPhysicalDeviceImageFormatProperties(physical_device_, info.format,
                                                            info.imageType, info.tiling, info.usage,
                                                            info.flags, &limits) == VK_SUCCESS &&
          info.extent.width <= limits.maxExtent.width &&
          info.extent.height <= limits.maxExtent.height && info.mipLevels <= limits.maxMipLevels &&
          functions_.CreateImage(device_, &info, nullptr, &record.image) == VK_SUCCESS) {
        std::uint32_t count{};
        functions_.GetImageSparseMemoryRequirements(device_, record.image, &count, nullptr);
        std::vector<VkSparseImageMemoryRequirements> ranges(count);
        if (count)
          functions_.GetImageSparseMemoryRequirements(device_, record.image, &count, ranges.data());
        VkMemoryRequirements memory{};
        functions_.GetImageMemoryRequirements(device_, record.image, &memory);
        auto map = std::make_shared<TextureRecord::Mapping>();
        VkDeviceSize offset{};
        bool color = false, valid = true;
        for (const auto &range : ranges) {
          const auto &format = range.formatProperties;
          const bool metadata = format.aspectMask == VK_IMAGE_ASPECT_METADATA_BIT;
          if (format.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT) {
            color = true;
            const auto tile = format.imageGranularity;
            map->tile = tile;
            for (unsigned mip = chain->base;
                 mip < info.mipLevels && mip < range.imageMipTailFirstLod; ++mip) {
              const auto level = chain->Coverage(mip - chain->base, tile.width, tile.height);
              map->levels.push_back({{VK_IMAGE_ASPECT_COLOR_BIT, mip, 0},
                                     {static_cast<int>(level.x), static_cast<int>(level.y), 0},
                                     {level.width, level.height, 1},
                                     VK_NULL_HANDLE,
                                     offset,
                                     0});
              offset += memory.alignment * ((level.width + tile.width - 1) / tile.width) *
                        ((level.height + tile.height - 1) / tile.height);
            }
          } else if (!metadata)
            valid = false;
          if (range.imageMipTailSize && (metadata || range.imageMipTailFirstLod < info.mipLevels)) {
            map->opaque.push_back(
                {range.imageMipTailOffset, range.imageMipTailSize, VK_NULL_HANDLE, offset,
                 metadata ? VkSparseMemoryBindFlags(VK_SPARSE_MEMORY_BIND_METADATA_BIT) : 0U});
            offset += ((range.imageMipTailSize + memory.alignment - 1) / memory.alignment) *
                      memory.alignment;
          }
        }
        if (valid && color && offset && offset < memory.size) {
          record.base = chain->base;
          if (chain->reserve && !map->levels.empty()) {
            const auto spare =
                static_cast<unsigned>((std::min)(VkDeviceSize(chain->reserve->capacity),
                                                 (memory.size - offset) / memory.alignment));
            map->capacity = spare;
            map->spareOffset = offset;
            map->pageBytes = memory.alignment;
            offset += spare * memory.alignment;
            *chain->reserve = {map->tile.width, map->tile.height, spare};
          }
          record.mapping = std::move(map);
          record.allocation_size = offset;
        } else {
          functions_.DestroyImage(device_, record.image, nullptr);
          record.image = {};
        }
      }
    }
    if (!record.mapping)
      Check(functions_.CreateImage(device_, &image_info, nullptr, &record.image), "vkCreateImage");
    VkMemoryRequirements requirements{};
    functions_.GetImageMemoryRequirements(device_, record.image, &requirements);
    if (record.mapping)
      requirements.size = record.allocation_size;
    const VkMemoryAllocateInfo allocate_info{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    record.allocation_size = allocate_info.allocationSize;
    record.memory_type = allocate_info.memoryTypeIndex;
    if (chain) {
      record.sampled_charge =
          pages_.Charge(requirements.size, allocation_heaps_[record.memory_type]);
      Check(functions_.AllocateMemory(device_, &allocate_info, nullptr, &record.memory),
            "sampled memory");
    } else if (placed && (owner.IsValid() || !pages_.Enabled())) {
      if (owner.IsValid()) {
        std::lock_guard lock{mutex_};
        auto &root = ValidateTextureLocked(owner);
        Require((root.heap || (root.slice && root.slice->alias)) &&
                    detail::HeapCompatible(descriptor, root.descriptor) &&
                    record.memory_type == root.memory_type &&
                    record.allocation_size == root.allocation_size,
                "incompatible Vulkan heap slot");
        record.slice = root.slice;
        record.heap = root.heap;
      } else {
        record.slice = pages_.Charge(requirements.size, allocation_heaps_[record.memory_type]);
        record.heap = std::make_shared<TextureRecord::Heap>();
        record.heap->owner = this;
        record.heap->allocation = AcquireMemory(allocate_info, true);
      }
      record.memory = record.slice ? record.slice->Storage<TextureRecord::Heap>().allocation
                                   : record.heap->allocation;
    } else if (pages_.Enabled()) {
      record.slice = pages_.Allocate(
          requirements.size, requirements.alignment,
          1ULL + VK_MAX_MEMORY_TYPES + record.memory_type,
          [&](auto bytes) {
            auto page = std::make_shared<TextureRecord::Heap>();
            page->owner = this;
            auto info = allocate_info;
            info.allocationSize = bytes;
            page->allocation = AcquireMemory(info, true);
            return page;
          },
          nullptr, allocation_heaps_[record.memory_type]);
      record.slice->alias = placed;
      record.memory = record.slice->Storage<TextureRecord::Heap>().allocation;
    } else
      record.memory = AcquireMemory(allocate_info, true);
    if (!record.mapping)
      Check(functions_.BindImageMemory(device_, record.image, record.memory,
                                       record.slice ? record.slice->offset : 0),
            "vkBindImageMemory");
    record.view = NewView(record.image, image_info.format, image_info.mipLevels, record.base);
    if (chain) {
      const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
                                            {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
      const VkDescriptorPoolCreateInfo pool{
          VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 2, sizes};
      Check(functions_.CreateDescriptorPool(device_, &pool, nullptr, &record.sampled_pool),
            "sample pool");
      const VkDescriptorSetAllocateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr,
                                            record.sampled_pool, 1, &sampled_layout_};
      Check(functions_.AllocateDescriptorSets(device_, &set, &record.sampled_set), "sample set");
      const VkDescriptorImageInfo image{VK_NULL_HANDLE, record.view,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      const VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                       nullptr,
                                       record.sampled_set,
                                       0,
                                       0,
                                       1,
                                       VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                       &image,
                                       nullptr,
                                       nullptr};
      functions_.UpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
    TransitionTextureImmediately(record, descriptor.initial_state);
  } catch (...) {
    DestroyTextureRecord(record);
    throw;
  }
  record.logical_state = descriptor.initial_state;
  std::lock_guard lock{mutex_};
  try {
    const auto handle = texture_pool_.Create();
    try {
      textures_.emplace(Key(handle), record);
    } catch (...) {
      (void)texture_pool_.Destroy(handle);
      throw;
    }
    return handle;
  } catch (...) {
    DestroyTextureRecord(record);
    throw;
  }
}

bool VulkanDevice::GrowSampledPages(TextureHandle handle, unsigned current, unsigned pages) {
  std::lock_guard lock{mutex_};
  auto &record = ValidateTextureLocked(handle);
  Require(record.mapping && record.mapping->capacity == current && pages > current && pages <= 256,
          "invalid sparse image expansion");
  auto &map = *record.mapping;
  const VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                  (pages - current) * map.pageBytes, record.memory_type};
  auto charge = pages_.Charge(info.allocationSize, allocation_heaps_[record.memory_type]);
  auto heap = std::make_shared<TextureRecord::Heap>();
  heap->owner = this;
  VkDeviceMemory allocation{};
  const auto result = functions_.AllocateMemory(device_, &info, nullptr, &allocation);
  if (result == VK_ERROR_OUT_OF_DEVICE_MEMORY)
    throw GpuBudgetExceeded{};
  Check(result, "sparse extension memory");
  heap->allocation = allocation;
  map.extensions.push_back({current, std::move(charge), std::move(heap)});
  map.capacity = pages;
  return true;
}

void VulkanDevice::DestroyTextureRecord(TextureRecord &texture) {
  if (texture.sampled_pool)
    functions_.DestroyDescriptorPool(device_, texture.sampled_pool, nullptr);
  texture.sampled_pool = {};
  if (texture.view != VK_NULL_HANDLE)
    functions_.DestroyImageView(device_, texture.view, nullptr);
  if (texture.image != VK_NULL_HANDLE)
    functions_.DestroyImage(device_, texture.image, nullptr);
  if (texture.heap)
    texture.heap.reset();
  else if (!texture.slice && texture.memory != VK_NULL_HANDLE)
    functions_.FreeMemory(device_, texture.memory, nullptr);
  texture.mapping.reset();
  texture.view = VK_NULL_HANDLE;
  texture.image = VK_NULL_HANDLE;
  texture.memory = VK_NULL_HANDLE;
  texture.slice.reset();
}

void VulkanDevice::DestroyTexture(TextureHandle texture) {
  std::lock_guard lock{mutex_};
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "destroying invalid Vulkan texture");
  auto &record = found->second;
  if (record.sampled_set || record.slice || record.heap || capabilities_.gpu_memory_reuse_enabled ||
      capabilities_.independent_queues_enabled)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Vulkan texture in flight");
  if (!record.sampled_set && !record.heap)
    RecycleLocked(record.memory, record.allocation_size, record.memory_type, true);
  DestroyTextureRecord(record);
  textures_.erase(found);
  Require(texture_pool_.Destroy(texture), "destroying stale Vulkan texture");
}

VkBuffer VulkanDevice::NewBuffer(VkDeviceSize bytes) {
  const VkBufferCreateInfo info{
      VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
      nullptr,
      0,
      bytes,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
          VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
          (pages_.Enabled() || capabilities_.native_copy_queue_enabled
               ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT
               : 0U),
      family_count_ > 1 ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE,
      family_count_ > 1 ? family_count_ : 0,
      family_count_ > 1 ? unique_families_.data() : nullptr};
  VkBuffer buffer{};
  Check(functions_.CreateBuffer(device_, &info, nullptr, &buffer), "vkCreateBuffer");
  return buffer;
}

BufferHandle VulkanDevice::CreateBuffer(const BufferDescriptor &descriptor) {
  if (descriptor.size == 0)
    throw std::invalid_argument("buffer size must be non-zero");
  BufferRecord record;
  record.descriptor = descriptor;
  try {
    record.buffer = NewBuffer(descriptor.size);
    VkMemoryRequirements requirements{};
    functions_.GetBufferMemoryRequirements(device_, record.buffer, &requirements);
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    record.allocation_size = allocation.allocationSize;
    record.memory_type = allocation.memoryTypeIndex;
    if (pages_.Enabled()) {
      record.slice = pages_.Allocate(
          requirements.size, requirements.alignment, 1ULL + record.memory_type,
          [&](auto bytes) {
            auto page = std::make_shared<VulkanBufferPage>();
            page->device = device_;
            page->release = functions_.FreeMemory;
            page->unmap = functions_.UnmapMemory;
            auto block = allocation;
            block.allocationSize = bytes;
            page->memory = AcquireMemory(block, false);
            Check(functions_.MapMemory(device_, page->memory, 0, VK_WHOLE_SIZE, 0, &page->mapped),
                  "vkMapMemory(page)");
            return page;
          },
          nullptr, allocation_heaps_[record.memory_type]);
      record.memory = record.slice->Storage<VulkanBufferPage>().memory;
    } else
      record.memory = AcquireMemory(allocation, false);
    Check(functions_.BindBufferMemory(device_, record.buffer, record.memory,
                                      record.slice ? record.slice->offset : 0),
          "vkBindBufferMemory");
  } catch (...) {
    DestroyBufferRecord(record);
    throw;
  }
  std::lock_guard lock{mutex_};
  try {
    const auto handle = buffer_pool_.Create();
    try {
      buffers_.emplace(Key(handle), record);
    } catch (...) {
      (void)buffer_pool_.Destroy(handle);
      throw;
    }
    return handle;
  } catch (...) {
    DestroyBufferRecord(record);
    throw;
  }
}

void VulkanDevice::InitializeBudgetQuery() {
  VkPhysicalDeviceIDProperties id{};
  id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
  VkPhysicalDeviceProperties2 properties{};
  properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  properties.pNext = &id;
  if (auto query = loader_.Instance<PFN_vkGetPhysicalDeviceProperties2>(
          instance_, "vkGetPhysicalDeviceProperties2"))
    query(physical_device_, &properties);
  pages_.Join(
      SharedGpuBudget(GpuAdapterKey::Vulkan(id.deviceUUID, id.deviceLUID, id.deviceLUIDValid)));
  static_assert(VK_MAX_MEMORY_HEAPS <= detail::BudgetSample::MaxHeaps);
  VkPhysicalDeviceMemoryProperties props{};
  functions_.GetPhysicalDeviceMemoryProperties(physical_device_, &props);
  for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
    allocation_heaps_[i] = props.memoryTypes[i].heapIndex;
  std::uint32_t count{};
  auto enumerate = functions_.EnumerateDeviceExtensionProperties;
  Check(enumerate(physical_device_, nullptr, &count, nullptr), "memory extensions");
  std::vector<VkExtensionProperties> extensions(count);
  Check(enumerate(physical_device_, nullptr, &count, extensions.data()), "memory extensions");
#ifdef VK_EXT_pageable_device_local_memory
  auto supports = [&](const char *name) {
    return std::ranges::any_of(
        extensions, [&](const auto &e) { return std::strcmp(e.extensionName, name) == 0; });
  };
  if (supports(VK_EXT_PAGEABLE_DEVICE_LOCAL_MEMORY_EXTENSION_NAME) &&
      supports(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME)) {
    VkPhysicalDeviceMemoryPriorityFeaturesEXT priority{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT, nullptr, VK_FALSE};
    VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT pageable{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT, &priority,
        VK_FALSE};
    VkPhysicalDeviceFeatures2 query{};
    query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    query.pNext = &pageable;
    functions_.GetPhysicalDeviceFeatures2(physical_device_, &query);
    pageable_ = priority.memoryPriority && pageable.pageableDeviceLocalMemory;
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
      local_types_[i] =
          (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
  }
#endif
  bool supported = std::any_of(extensions.begin(), extensions.end(), [](auto &e) {
    return std::strcmp(e.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0;
  });
  if (supported)
    budget_query_ = loader_.Instance<PFN_vkGetPhysicalDeviceMemoryProperties2>(
        instance_, "vkGetPhysicalDeviceMemoryProperties2");
}
detail::BudgetSample VulkanDevice::SampleBudget() {
  VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
  budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
  VkPhysicalDeviceMemoryProperties2 info{};
  info.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
  if (budget_query_) {
    info.pNext = &budget;
    budget_query_(physical_device_, &info);
  } else
    functions_.GetPhysicalDeviceMemoryProperties(physical_device_, &info.memoryProperties);
  auto &props = info.memoryProperties;
  std::uint32_t best = VK_MAX_MEMORY_HEAPS;
  for (std::uint32_t i = 0; i < props.memoryHeapCount; ++i)
    if ((props.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) &&
        (best == VK_MAX_MEMORY_HEAPS || props.memoryHeaps[i].size > props.memoryHeaps[best].size))
      best = i;
  if (best == VK_MAX_MEMORY_HEAPS)
    throw std::runtime_error("Vulkan local heap unavailable");
  detail::BudgetSample sample;
  sample.source = info.pNext ? GpuBudgetSource::VulkanBudget : GpuBudgetSource::AdapterCapacity;
  sample.primary_heap = best;
  sample.heap_count = props.memoryHeapCount;
  for (std::uint32_t i = 0; i < sample.heap_count; ++i) {
    sample.heaps[i].budget = info.pNext ? budget.heapBudget[i] : props.memoryHeaps[i].size;
    sample.heaps[i].usage = info.pNext ? budget.heapUsage[i] : 0;
  }
  sample.budget = sample.heaps[best].budget;
  sample.usage = sample.heaps[best].usage;
  return sample;
}

void VulkanDevice::FreeRelocation() {
  auto &w = relocation_;
  if (w.commands)
    functions_.FreeCommandBuffers(device_, immediate_command_pool_, 1, &w.commands);
  if (w.fence)
    functions_.DestroyFence(device_, w.fence, nullptr);
  if (w.buffer)
    functions_.DestroyBuffer(device_, w.buffer, nullptr);
  if (w.view)
    functions_.DestroyImageView(device_, w.view, nullptr);
  if (w.image)
    functions_.DestroyImage(device_, w.image, nullptr);
  w = {};
}

GpuMemoryStep VulkanDevice::Advance(bool wait) {
  std::lock_guard lock{mutex_};
  const auto completed = PollCompletedLocked();
  Require(!completion_failure_, "Vulkan relocation unavailable");
  auto &w = relocation_;
  struct AliasImage {
    VkDevice device{};
    PFN_vkDestroyImage destroy{};
    PFN_vkDestroyImageView destroy_view{};
    VkImage image{};
    VkImageView view{};
    ~AliasImage() {
      if (view)
        destroy_view(device, view, nullptr);
      if (image)
        destroy(device, image, nullptr);
    }
  };
  return Step(
      buffers_, textures_, completed,
      [&](TextureRecord *t, BufferRecord *b) {
        try {
          const VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                  nullptr, immediate_command_pool_,
                                                  VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
          Check(functions_.AllocateCommandBuffers(device_, &alloc, &w.commands),
                "relocation commands");
          const VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                               VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
                                               nullptr};
          Check(functions_.BeginCommandBuffer(w.commands, &begin), "begin relocation");
          if (t) {
            auto desc = ImageDescription(t->descriptor, destination_->alias);
            Check(functions_.CreateImage(device_, &desc, nullptr, &w.image), "relocation image");
            w.memory = destination_->Storage<TextureRecord::Heap>().allocation;
            Check(functions_.BindImageMemory(device_, w.image, w.memory, destination_->offset),
                  "bind relocation image");
            w.view = NewView(w.image, desc.format);
            for (auto &member : aliases_) {
              auto sibling = std::make_shared<AliasImage>();
              sibling->device = device_;
              sibling->destroy = functions_.DestroyImage;
              sibling->destroy_view = functions_.DestroyImageView;
              Check(functions_.CreateImage(device_, &desc, nullptr, &sibling->image),
                    "create alias sibling");
              Check(functions_.BindImageMemory(device_, sibling->image, w.memory,
                                               destination_->offset),
                    "bind alias sibling");
              sibling->view = NewView(sibling->image, desc.format);
              member.native = sibling;
            }
            if (preserve_texture_ && t->logical_state != ResourceState::Undefined) {
              auto transition = [&](VkImage image, ResourceState from, ResourceState to) {
                auto src = StageFor(from), dst = StageFor(to);
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.srcAccessMask = src.access;
                barrier.dstAccessMask = dst.access;
                barrier.oldLayout = ToLayout(from);
                barrier.newLayout = ToLayout(to);
                barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = image;
                barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                functions_.CmdPipelineBarrier(w.commands, src.stages, dst.stages, 0, 0, nullptr, 0,
                                              nullptr, 1, &barrier);
              };
              transition(t->image, t->logical_state, ResourceState::CopySource);
              transition(w.image, ResourceState::Undefined, ResourceState::CopyDestination);
              VkImageCopy region{};
              region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
              region.extent = desc.extent;
              functions_.CmdCopyImage(w.commands, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      w.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
              transition(w.image, ResourceState::CopyDestination, t->logical_state);
            }
          } else {
            w.buffer = NewBuffer(b->descriptor.size);
            w.memory = destination_->Storage<VulkanBufferPage>().memory;
            Check(functions_.BindBufferMemory(device_, w.buffer, w.memory, destination_->offset),
                  "bind relocation buffer");
            auto barrier = [&](VkAccessFlags source, VkAccessFlags target) {
              VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, source, target};
              functions_.CmdPipelineBarrier(
                  w.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                  VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &memory, 0,
                  nullptr, 0, nullptr);
            };
            barrier(VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
            VkBufferCopy region{0, 0, b->descriptor.size};
            functions_.CmdCopyBuffer(w.commands, b->buffer, w.buffer, 1, &region);
            barrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT);
          }
          Check(functions_.EndCommandBuffer(w.commands), "end relocation");
          const VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
          Check(functions_.CreateFence(device_, &fence, nullptr, &w.fence), "relocation fence");
          VkSubmitInfo submit{};
          submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
          submit.commandBufferCount = 1;
          submit.pCommandBuffers = &w.commands;
          // The fence protects lifetime. Timeline waits propagate visibility from
          // the last producer through the move to the next consumer on any lane.
          VkTimelineSemaphoreSubmitInfo dependency{};
          VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
          const auto signal = move_signal_ + 1;
          if (b && move_timeline_) {
            Require(signal != 0, "relocation timeline exhausted");
            dependency.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
            submit.pNext = &dependency;
            if (b->last_use) {
              dependency.waitSemaphoreValueCount = submit.waitSemaphoreCount = 1;
              dependency.pWaitSemaphoreValues = &b->last_use;
              submit.pWaitSemaphores = &timelines_[b->last_queue];
              submit.pWaitDstStageMask = &stage;
            }
            dependency.signalSemaphoreValueCount = submit.signalSemaphoreCount = 1;
            dependency.pSignalSemaphoreValues = &signal;
            submit.pSignalSemaphores = &move_timeline_;
          }
          Check(functions_.QueueSubmit(graphics_queue_, 1, &submit, w.fence), "submit relocation");
          if (b && move_timeline_)
            move_signal_ = signal;
        } catch (...) {
          FreeRelocation();
          throw;
        }
      },
      [&](TextureRecord *t, BufferRecord *b) {
        auto result = wait ? functions_.WaitForFences(device_, 1, &w.fence, VK_TRUE, UINT64_MAX)
                           : functions_.GetFenceStatus(device_, w.fence);
        if (result == VK_NOT_READY)
          return false;
        Check(result, "Vulkan relocation fence");
        if (t) {
          for (auto &member : aliases_) {
            auto &other = *static_cast<TextureRecord *>(member.record);
            auto &sibling = *static_cast<AliasImage *>(member.native.get());
            std::swap(other.image, sibling.image);
            std::swap(other.view, sibling.view);
            other.memory = w.memory;
          }
          std::swap(t->image, w.image);
          std::swap(t->view, w.view);
          t->memory = w.memory;
        } else {
          std::swap(b->buffer, w.buffer);
          b->memory = w.memory;
          b->last_queue = 0;
          b->move_wait = move_signal_;
        }
        FreeRelocation();
        return true;
      });
}

void VulkanDevice::WriteBuffer(BufferHandle buffer, std::uint64_t offset,
                               std::span<const std::byte> data) {
  std::lock_guard lock{mutex_};
  auto &record = ValidateBufferLocked(buffer);
  if (pages_.Enabled() || capabilities_.independent_queues_enabled ||
      capabilities_.gpu_memory_reuse_enabled)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Vulkan buffer in flight");
  Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
          "Vulkan buffer write is out of bounds");
  if (data.empty())
    return;
  if (record.slice) {
    std::memcpy(record.Data() + offset, data.data(), data.size());
    ++record.revision;
    return;
  }
  void *mapped = nullptr;
  Check(functions_.MapMemory(device_, record.memory, offset, data.size(), 0, &mapped),
        "vkMapMemory(buffer write)");
  std::memcpy(mapped, data.data(), data.size());
  functions_.UnmapMemory(device_, record.memory);
  ++record.revision;
}

void VulkanDevice::ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                                        std::span<std::byte> data) {
  std::lock_guard lock{mutex_};
  auto &record = ValidateBufferLocked(buffer);
  if (pages_.Enabled() || capabilities_.independent_queues_enabled ||
      capabilities_.gpu_memory_reuse_enabled)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Vulkan buffer in flight");
  Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
          "Vulkan buffer read is out of bounds");
  if (data.empty())
    return;
  if (record.slice) {
    std::memcpy(data.data(), record.Data() + offset, data.size());
    ++diagnostics_.readbacks;
    return;
  }
  void *mapped = nullptr;
  Check(functions_.MapMemory(device_, record.memory, offset, data.size(), 0, &mapped),
        "vkMapMemory(buffer read)");
  std::memcpy(data.data(), mapped, data.size());
  functions_.UnmapMemory(device_, record.memory);
  ++diagnostics_.readbacks;
}

void VulkanDevice::TransferTexture(TextureHandle texture, std::span<std::byte> data,
                                   std::span<const std::byte> pixels, std::uint32_t pitch, bool hdr,
                                   bool deferred, const SampledUpload *chain) {
  const bool upload = !pixels.empty();
  if (!deferred)
    WaitIdle();
  VkImage image{VK_NULL_HANDLE};
  ResourceState state{};
  TextureRecord *target{};
  TextureDescriptor descriptor;
  {
    std::lock_guard lock{mutex_};
    const auto found = textures_.find(Key(texture));
    if (found != textures_.end())
      CheckAccess(&found->second);
    Require(texture_pool_.Contains(texture) && found != textures_.end(),
            "reading invalid Vulkan texture");
    Require(bool(found->second.sampled_set) == bool(chain), "immutable sampled texture");
    if (upload && !chain)
      Require(!found->second.heap && !(found->second.slice && found->second.slice->alias) &&
                  !found->second.last_use &&
                  found->second.logical_state ==
                      (deferred ? ResourceState::Undefined : ResourceState::ShaderRead) &&
                  found->second.descriptor.width <= UINT32_MAX / (hdr ? 8 : 4) &&
                  pitch == found->second.descriptor.width * (hdr ? 8 : 4),
              "expected tightly packed color for a fresh shader-read texture");
    if (chain && chain->patch)
      Require(found->second.mapping && found->second.last_use <= PollCompletedLocked() &&
                  !completion_failure_,
              "sparse patch requires a retired image");
    target = &found->second;
    image = found->second.image;
    state = found->second.logical_state;
    descriptor = found->second.descriptor;
  }
  const bool half = descriptor.format == TextureFormat::Rgba16Float;
  Require((!upload || hdr == half) && (half || descriptor.format == TextureFormat::Rgba8Unorm ||
                                       descriptor.format == TextureFormat::Bgra8Unorm),
          "expected color texture");
  Require(deferred || state != ResourceState::Undefined, "undefined color texture");
  auto byte_count =
      static_cast<VkDeviceSize>(descriptor.width) * descriptor.height * (half ? 8 : 4);
  std::array<VkBufferImageCopy, 32> regions{};
  static_assert(SampledUpload::MaxPatches <= 32);
  const auto copies = chain ? chain->CopyCount() : 1;
  if (chain) {
    byte_count = 0;
    for (unsigned i = 0; i < copies; ++i) {
      const auto mip = chain->Mip(i);
      const auto &level = chain->levels[mip];
      regions[i] = {byte_count, 0,
                    0,          {VK_IMAGE_ASPECT_COLOR_BIT, target->base + mip, 0, 1},
                    {0, 0, 0},  {level.width, level.height, 1}};
      if (chain->patch) {
        const auto box = chain->patches[i].region;
        regions[i].imageOffset = {static_cast<int>(box.x), static_cast<int>(box.y), 0};
        regions[i].imageExtent = {box.width, box.height, 1};
        auto layout = chain->Patch(i);
        byte_count += VkDeviceSize(layout.pitch) * layout.rows;
        continue;
      } else if (!i && target->mapping && !target->mapping->levels.empty()) {
        const auto &bind = target->mapping->levels.front();
        regions[i].imageOffset = bind.offset;
        regions[i].imageExtent = bind.extent;
      }
      const auto block = chain->encoding == TextureEncoding::Raw ? 1u : 4u;
      const auto unit = level.pitch / ((level.width + block - 1) / block);
      const auto size = regions[i].imageExtent;
      byte_count += VkDeviceSize((size.width + block - 1) / block) * unit *
                    ((size.height + block - 1) / block);
    }
  } else
    Require((upload ? pixels.size() : data.size()) == byte_count, "invalid texture transfer size");

  VkBuffer staging{VK_NULL_HANDLE};
  detail::GpuPages::Lease readback_charge;
  VkDeviceMemory staging_memory{VK_NULL_HANDLE};
  VkCommandBuffer command_buffer{VK_NULL_HANDLE};
  VkFence fence{VK_NULL_HANDLE};
  // The entire batch has one queue and one publication ticket. One ineligible
  // rectangle routes the batch through graphics, including on whole-mip hardware.
  bool copy = deferred && copy_queue_;
  if (copy && chain && target->mapping) {
    for (unsigned i = 0; i < copies; ++i) {
      const auto &level = chain->levels[chain->Mip(i)];
      const auto &region = regions[i];
      if (!transfer_grid_.Allows(
              level.width, level.height, static_cast<unsigned>(region.imageOffset.x),
              static_cast<unsigned>(region.imageOffset.y), region.imageExtent.width,
              region.imageExtent.height, chain->encoding != TextureEncoding::Raw)) {
        copy = false;
        break;
      }
    }
  }
  VkCommandPool pool = copy ? VK_NULL_HANDLE : immediate_command_pool_;
  VkSemaphore handoff{}, bound{};
  const auto release = [&] {
    if (fence != VK_NULL_HANDLE)
      functions_.DestroyFence(device_, fence, nullptr);
    if (command_buffer != VK_NULL_HANDLE)
      functions_.FreeCommandBuffers(device_, pool, 1, &command_buffer);
    if (copy && pool)
      functions_.DestroyCommandPool(device_, pool, nullptr);
    if (bound)
      functions_.DestroySemaphore(device_, bound, nullptr);
    if (handoff)
      functions_.DestroySemaphore(device_, handoff, nullptr);
    if (staging != VK_NULL_HANDLE)
      functions_.DestroyBuffer(device_, staging, nullptr);
    if (staging_memory != VK_NULL_HANDLE)
      functions_.FreeMemory(device_, staging_memory, nullptr);
  };
  try {
    const VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                         nullptr,
                                         0,
                                         byte_count,
                                         upload ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT
                                                : VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                         VK_SHARING_MODE_EXCLUSIVE,
                                         0,
                                         nullptr};
    Check(functions_.CreateBuffer(device_, &buffer_info, nullptr, &staging),
          "vkCreateBuffer(readback)");
    VkMemoryRequirements requirements{};
    functions_.GetBufferMemoryRequirements(device_, staging, &requirements);
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    readback_charge =
        pages_.Auxiliary(allocation.allocationSize, allocation_heaps_[allocation.memoryTypeIndex]);
    Check(functions_.AllocateMemory(device_, &allocation, nullptr, &staging_memory),
          "vkAllocateMemory(readback)");
    Check(functions_.BindBufferMemory(device_, staging, staging_memory, 0),
          "vkBindBufferMemory(readback)");

    if (copy) {
      const VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                         VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, families_[2]};
      Check(functions_.CreateCommandPool(device_, &info, nullptr, &pool), "upload copy pool");
      const VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
      Check(functions_.CreateSemaphore(device_, &sem, nullptr, &handoff), "upload semaphore");
    }
    const VkCommandBufferAllocateInfo allocate_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                    nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                    1};
    Check(functions_.AllocateCommandBuffers(device_, &allocate_info, &command_buffer),
          "vkAllocateCommandBuffers(readback)");
    const VkCommandBufferBeginInfo begin_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                              VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    Check(functions_.BeginCommandBuffer(command_buffer, &begin_info),
          "vkBeginCommandBuffer(readback)");

    if (upload) {
      void *mapped{};
      Check(functions_.MapMemory(device_, staging_memory, 0, byte_count, 0, &mapped), "map upload");
      if (chain) {
        for (unsigned i = 0; i < copies; ++i) {
          const auto &region = regions[i];
          if (chain->patch) {
            const auto layout = chain->Patch(i);
            detail::StagePatch(static_cast<std::byte *>(mapped) + region.bufferOffset, layout.pitch,
                               layout, descriptor.format);
            continue;
          }
          const auto &level = chain->levels[i];
          const auto block = chain->encoding == TextureEncoding::Raw ? 1u : 4u;
          const auto unit = level.pitch / ((level.width + block - 1) / block);
          const auto regionPitch = ((region.imageExtent.width + block - 1) / block) * unit;
          auto *dst = static_cast<std::byte *>(mapped) + region.bufferOffset;
          for (unsigned y = 0; y < (region.imageExtent.height + block - 1) / block; ++y) {
            const auto start = (region.imageOffset.y / block + y) * level.pitch +
                               region.imageOffset.x / block * unit;
            detail::StageColor(dst + y * regionPitch, regionPitch,
                               level.bytes.subspan(start, regionPitch), regionPitch,
                               descriptor.format);
          }
        }
      } else
        detail::StageColor(static_cast<std::byte *>(mapped), pitch, pixels, pitch,
                           descriptor.format);
      functions_.UnmapMemory(device_, staging_memory);
    }
    const auto layout =
        upload ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    const auto access = upload ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT;
    // Fresh images and retired sparse patches have no outstanding readers.
    // Transfer-only queues cannot use a fragment-shader source stage.
    const auto original = StageFor(copy ? ResourceState::Undefined : state);
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, target->base,
                                chain && !chain->patch ? chain->count : 1, 0, 1};
    barrier.srcAccessMask = original.access;
    barrier.dstAccessMask = access;
    barrier.oldLayout = ToLayout(state);
    barrier.newLayout = layout;
    functions_.CmdPipelineBarrier(command_buffer, original.stages, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                  0, 0, nullptr, 0, nullptr, 1, &barrier);
    const VkBufferImageCopy region{0,         0,
                                   0,         {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                   {0, 0, 0}, {descriptor.width, descriptor.height, 1}};
    if (upload)
      functions_.CmdCopyBufferToImage(command_buffer, staging, image, layout, copies,
                                      chain ? regions.data() : &region);
    else
      functions_.CmdCopyImageToBuffer(command_buffer, image, layout, staging, 1, &region);
    // Restore the layout the render graph last recorded, so the readback leaves no trace.
    barrier.srcAccessMask = access;
    const auto final_state = deferred ? ResourceState::ShaderRead : state;
    const auto destination = StageFor(final_state);
    barrier.dstAccessMask = copy ? 0 : destination.access;
    barrier.oldLayout = layout;
    barrier.newLayout = ToLayout(final_state);
    functions_.CmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                  copy ? VkPipelineStageFlags(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT)
                                       : destination.stages,
                                  0, 0, nullptr, 0, nullptr, 1, &barrier);
    Check(functions_.EndCommandBuffer(command_buffer), "vkEndCommandBuffer(readback)");
    const VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    Check(functions_.CreateFence(device_, &fence_info, nullptr, &fence), "vkCreateFence(readback)");
    VkSubmitInfo submit_info{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                             nullptr,
                             0,
                             nullptr,
                             nullptr,
                             1,
                             &command_buffer,
                             copy ? 1U : 0U,
                             copy ? &handoff : nullptr};
    const VkPipelineStageFlags bindStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if (target->mapping) {
      auto &map = *target->mapping;
      for (auto &b : map.levels)
        b.memory = target->memory;
      for (auto &b : map.opaque)
        b.memory = target->memory;
      // Bind all removals and new addresses atomically with respect to
      // the upload semaphore. Each tile targets the same exposed mip.
      std::array<VkSparseImageMemoryBind, 2 * SampledUpload::MaxPatches> patch{};
      unsigned changed = 0;
      for (const auto &item : chain->patches) {
        const auto old = item.release;
        if (!old.Full())
          patch[changed++] = {{VK_IMAGE_ASPECT_COLOR_BIT, target->base, 0},
                              {static_cast<int>(old.x), static_cast<int>(old.y), 0},
                              {old.width, old.height, 1},
                              VK_NULL_HANDLE,
                              0,
                              0};
      }
      for (unsigned i = 0; i < chain->patches.size(); ++i) {
        const auto index = chain->patches[i].page;
        Require(index && index <= map.capacity, "invalid sparse image page");
        const unsigned page = index - 1;
        auto memory = target->memory;
        auto offset = map.spareOffset + page * map.pageBytes;
        for (const auto &block : map.extensions) {
          if (page < block.first)
            break;
          memory = block.memory->allocation;
          offset = (page - block.first) * map.pageBytes;
        }
        patch[changed++] = {{VK_IMAGE_ASPECT_COLOR_BIT, target->base, 0},
                            regions[i].imageOffset,
                            regions[i].imageExtent,
                            memory,
                            offset,
                            0};
      }
      const VkSparseImageMemoryBindInfo tiles{
          image, changed ? changed : static_cast<unsigned>(map.levels.size()),
          changed ? patch.data() : map.levels.data()};
      const VkSparseImageOpaqueMemoryBindInfo tail{image, static_cast<unsigned>(map.opaque.size()),
                                                   map.opaque.data()};
      const VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
      Check(functions_.CreateSemaphore(device_, &sem, nullptr, &bound), "sparse semaphore");
      VkBindSparseInfo bind{};
      bind.sType = VK_STRUCTURE_TYPE_BIND_SPARSE_INFO;
      bind.imageBindCount = map.levels.empty() ? 0 : 1;
      bind.pImageBinds = &tiles;
      bind.imageOpaqueBindCount = chain->patch || map.opaque.empty() ? 0 : 1;
      bind.pImageOpaqueBinds = &tail;
      bind.signalSemaphoreCount = 1;
      bind.pSignalSemaphores = &bound;
      Check(functions_.QueueBindSparse(sparse_queue_, 1, &bind, VK_NULL_HANDLE),
            "bind sampled mip pages");
      submit_info.waitSemaphoreCount = 1;
      submit_info.pWaitSemaphores = &bound;
      submit_info.pWaitDstStageMask = &bindStage;
    }
    auto submitted = functions_.QueueSubmit(copy ? copy_queue_ : graphics_queue_, 1, &submit_info,
                                            copy ? VK_NULL_HANDLE : fence);
    if (submitted != VK_SUCCESS && bound) {
      (void)functions_.DeviceWaitIdle(device_);
      if (chain && chain->patch) {
        // The accepted bind may already have displaced a live page. The old
        // residency map cannot be used again without rebuilding this device.
        std::lock_guard lock{mutex_};
        quarantined_ = true;
        throw DeviceLostError("sparse texture patch failed after binding");
      }
    }
    Check(submitted, "submit texture transfer");
    if (copy) {
      const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
      const VkSubmitInfo acquire{
          VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 1, &handoff, &stage, 0, nullptr, 0, nullptr};
      if (functions_.QueueSubmit(graphics_queue_, 1, &acquire, fence) != VK_SUCCESS) {
        // No publication fence exists. Drain the accepted copy before exception cleanup.
        (void)functions_.DeviceWaitIdle(device_);
        throw DeviceLostError("failed to join texture upload");
      }
    }
    {
      std::lock_guard lock{mutex_};
      ++target->revision;
      if (deferred) {
        target->logical_state = final_state;
        target->descriptor.initial_state = final_state;
        transfers_[upload_slot_] = {std::move(readback_charge),
                                    staging,
                                    staging_memory,
                                    command_buffer,
                                    fence,
                                    handoff,
                                    bound,
                                    pool};
        if (copy)
          ++diagnostics_.native_copy_queue_submissions;
        upload_records_[upload_slot_] = target;
        if (chain && chain->SparseRequested()) {
          if (target->mapping) {
            ++diagnostics_.sparse_mip_uploads;
            if (copy)
              ++diagnostics_.sparse_copy_queue_uploads;
          } else
            ++diagnostics_.dense_mip_fallbacks;
        }
        return;
      }
    }
    Check(functions_.WaitForFences(device_, 1, &fence, VK_TRUE,
                                   std::numeric_limits<std::uint64_t>::max()),
          "vkWaitForFences(readback)");
    if (upload) {
      release();
      return;
    }
    void *mapped = nullptr;
    Check(functions_.MapMemory(device_, staging_memory, 0, byte_count, 0, &mapped),
          "vkMapMemory(readback)");
    std::memcpy(data.data(), mapped, data.size());
    functions_.UnmapMemory(device_, staging_memory);
  } catch (...) {
    release();
    throw;
  }
  release();
  std::lock_guard lock{mutex_};
  ++diagnostics_.readbacks;
}

void VulkanDevice::DestroyBufferRecord(BufferRecord &buffer) {
  if (buffer.buffer != VK_NULL_HANDLE)
    functions_.DestroyBuffer(device_, buffer.buffer, nullptr);
  if (!buffer.slice && buffer.memory != VK_NULL_HANDLE)
    functions_.FreeMemory(device_, buffer.memory, nullptr);
  buffer.buffer = VK_NULL_HANDLE;
  buffer.memory = VK_NULL_HANDLE;
  buffer.slice.reset();
}

void VulkanDevice::DestroyBuffer(BufferHandle buffer) {
  std::lock_guard lock{mutex_};
  const auto found = buffers_.find(Key(buffer));
  if (found != buffers_.end())
    CheckAccess(&found->second);
  Require(buffer_pool_.Contains(buffer) && found != buffers_.end(),
          "destroying invalid Vulkan buffer");
  auto &record = found->second;
  if (pages_.Enabled() || capabilities_.independent_queues_enabled ||
      capabilities_.gpu_memory_reuse_enabled)
    Require(record.last_use <= PollCompletedLocked() && !completion_failure_,
            "Vulkan buffer in flight");
  RecycleLocked(record.memory, record.allocation_size, record.memory_type, false);
  DestroyBufferRecord(record);
  buffers_.erase(found);
  Require(buffer_pool_.Destroy(buffer), "destroying stale Vulkan buffer");
}

namespace {
struct ShaderModuleOwner final {
  VkDevice device;
  PFN_vkDestroyShaderModule destroy;
  VkShaderModule module{VK_NULL_HANDLE};
  ~ShaderModuleOwner() {
    if (module != VK_NULL_HANDLE)
      destroy(device, module, nullptr);
  }
};
std::vector<std::uint32_t> ReadGeometrySpirv(const char *environment, bool patch,
                                             bool compute = false) {
  const auto path = detail::EnvironmentValue(environment);
  if (path.empty())
    throw std::runtime_error(std::string("required geometry SPIR-V artifact is unset: ") +
                             environment);
  auto file_path = std::filesystem::path(path);
  const bool mip = std::string_view(environment) == "NEXORA_SLANG_SPIRV_PATH";
  if (mip)
    file_path.replace_filename("MipSample.spv");
  std::ifstream file(file_path, std::ios::binary | std::ios::ate);
  const auto size = file ? file.tellg() : std::streampos{-1};
  if (size <= 0 || size > 16 * 1024 * 1024 || size % 4 != 0)
    throw std::runtime_error("geometry SPIR-V artifact is missing or has invalid size");
  std::vector<std::uint32_t> words(static_cast<std::size_t>(size) / 4);
  file.seekg(0);
  file.read(reinterpret_cast<char *>(words.data()), static_cast<std::streamsize>(size));
  if (!file)
    throw std::runtime_error("geometry SPIR-V artifact read failed");
  const auto bytes = std::as_bytes(std::span{words});
  const bool valid =
      mip       ? HasSpirvEntryPoint(bytes, ShaderStage::Fragment, "mipMain")
      : compute ? HasSpirvEntryPoint(bytes, ShaderStage::Compute, "computeMain")
      : patch
          ? HasSpirvEntryPoint(bytes, ShaderStage::TessellationControl, "tessControlMain") &&
                HasSpirvEntryPoint(bytes, ShaderStage::TessellationEvaluation, "tessEvaluationMain")
          : HasSpirvEntryPoint(bytes, ShaderStage::Vertex, "preTessellatedVertexMain");
  if (!valid)
    throw std::invalid_argument("geometry SPIR-V artifact lacks the required entry stages");
  return words;
}
} // namespace

PipelineHandle VulkanDevice::CreatePipeline(const PipelineDescriptor &descriptor) {
  RequirePipelineCapabilities(Capabilities(), descriptor);
  if (descriptor.layout_hash == 0 || descriptor.shader_hash == 0)
    throw std::invalid_argument("pipeline hashes must be non-zero");
  auto reserve = pages_.ReservePipeline();
  if (descriptor.type == PipelineType::Compute) {
    ShaderModuleOwner selected{device_, functions_.DestroyShaderModule};
    auto module = compute_shader_module_;
    if (descriptor.compute_shader != ComputeShaderVariant::GPUDriven) {
      const auto *environment =
          detail::ComputeReferenceEnvironment(descriptor.compute_shader, Backend::Vulkan);
      const auto words = ReadGeometrySpirv(environment, false, true);
      const VkShaderModuleCreateInfo module_info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                                 nullptr, 0, words.size() * sizeof(std::uint32_t),
                                                 words.data()};
      Check(functions_.CreateShaderModule(device_, &module_info, nullptr, &selected.module),
            "vkCreateShaderModule(compute reference)");
      module = selected.module;
    }
    const VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                                nullptr,
                                                0,
                                                VK_SHADER_STAGE_COMPUTE_BIT,
                                                module,
                                                "computeMain",
                                                nullptr};
    const VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                           nullptr,
                                           0,
                                           stage,
                                           compute_pipeline_layout_,
                                           VK_NULL_HANDLE,
                                           -1};
    PipelineRecord record;
    record.reserve = std::move(reserve);
    record.descriptor = descriptor;
    Check(functions_.CreateComputePipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                            &record.pipeline),
          "vkCreateComputePipelines");
    return StorePipeline(std::move(record));
  }
  const auto render_pass = RenderPassFor(descriptor.color_format);
  const bool patch = descriptor.topology == PrimitiveTopology::PatchList;
  const bool fallback = descriptor.graphics_shader == GraphicsShaderVariant::PreTessellatedPatch;
  ShaderModuleOwner geometry_module{device_, functions_.DestroyShaderModule};
  if (patch || fallback) {
    const auto words = ReadGeometrySpirv(patch ? "NEXORA_SLANG_TESSELLATION_SPIRV_PATH"
                                               : "NEXORA_SLANG_PRETESSELLATED_SPIRV_PATH",
                                         patch);
    const VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                        words.size() * sizeof(std::uint32_t), words.data()};
    Check(functions_.CreateShaderModule(device_, &info, nullptr, &geometry_module.module),
          "vkCreateShaderModule(geometry)");
  }
  VkPipelineShaderStageCreateInfo stages[4]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = fallback ? geometry_module.module : shader_module_;
  stages[0].pName = fallback ? "preTessellatedVertexMain" : "vertexMain";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = shader_module_;
  stages[1].pName = "fragmentMain";
  ShaderModuleOwner sampled{device_, functions_.DestroyShaderModule};
  if (descriptor.sample_mips) {
    const auto words = ReadGeometrySpirv("NEXORA_SLANG_SPIRV_PATH", false);
    const VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                        words.size() * 4, words.data()};
    Check(functions_.CreateShaderModule(device_, &info, nullptr, &sampled.module), "mip shader");
    stages[1].module = sampled.module;
    stages[1].pName = "mipMain";
  }
  if (patch) {
    stages[2].sType = stages[3].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[2].stage = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
    stages[3].stage = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    stages[2].module = stages[3].module = geometry_module.module;
    stages[2].pName = "tessControlMain";
    stages[3].pName = "tessEvaluationMain";
  }
  const VkPipelineTessellationStateCreateInfo tessellation_state{
      VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, nullptr, 0, 3};
  const VkPipelineVertexInputStateCreateInfo vertex_input{
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
      nullptr,
      0,
      0,
      nullptr,
      0,
      nullptr};
  const VkPipelineInputAssemblyStateCreateInfo input_assembly{
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0,
      patch ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
  VkPipelineViewportStateCreateInfo viewport_state{
      VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
  VkPipelineRasterizationStateCreateInfo rasterizer{};
  rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  rasterizer.depthClampEnable = VK_FALSE;
  rasterizer.rasterizerDiscardEnable = VK_FALSE;
  rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
  rasterizer.cullMode = VK_CULL_MODE_NONE;
  rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rasterizer.lineWidth = 1.0F;
  const VkPipelineMultisampleStateCreateInfo multisample{
      VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      nullptr,
      0,
      VK_SAMPLE_COUNT_1_BIT,
      VK_FALSE,
      1.0F,
      nullptr,
      VK_FALSE,
      VK_FALSE};
  VkPipelineColorBlendAttachmentState blend_attachment{};
  blend_attachment.blendEnable = VK_FALSE;
  blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  const VkPipelineColorBlendStateCreateInfo blend{
      VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      nullptr,
      0,
      VK_FALSE,
      VK_LOGIC_OP_COPY,
      1,
      &blend_attachment,
      {0.0F, 0.0F, 0.0F, 0.0F}};
  const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  const VkPipelineDynamicStateCreateInfo dynamic_state{
      VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynamic_states};
  const VkGraphicsPipelineCreateInfo pipeline_info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                                   nullptr,
                                                   0,
                                                   patch ? 4U : 2U,
                                                   stages,
                                                   &vertex_input,
                                                   &input_assembly,
                                                   patch ? &tessellation_state : nullptr,
                                                   &viewport_state,
                                                   &rasterizer,
                                                   &multisample,
                                                   nullptr,
                                                   &blend,
                                                   &dynamic_state,
                                                   pipeline_layout_,
                                                   render_pass,
                                                   0,
                                                   VK_NULL_HANDLE,
                                                   -1};
  PipelineRecord record;
  record.reserve = std::move(reserve);
  record.descriptor = descriptor;
  record.render_pass = render_pass;
  Check(functions_.CreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline_info, nullptr,
                                           &record.pipeline),
        "vkCreateGraphicsPipelines");
  return StorePipeline(std::move(record));
}

PipelineHandle VulkanDevice::StorePipeline(PipelineRecord record) {
  std::lock_guard lock{mutex_};
  try {
    const auto handle = pipeline_pool_.Create();
    try {
      pipelines_.emplace(Key(handle), std::move(record));
    } catch (...) {
      (void)pipeline_pool_.Destroy(handle);
      throw;
    }
    return handle;
  } catch (...) {
    DestroyPipelineRecord(record);
    throw;
  }
}

void VulkanDevice::DestroyPipelineRecord(PipelineRecord &pipeline) {
  if (pipeline.pipeline != VK_NULL_HANDLE)
    functions_.DestroyPipeline(device_, pipeline.pipeline, nullptr);
  pipeline.pipeline = VK_NULL_HANDLE;
}

void VulkanDevice::DestroyPipeline(PipelineHandle pipeline) {
  std::lock_guard lock{mutex_};
  const auto found = pipelines_.find(Key(pipeline));
  Require(pipeline_pool_.Contains(pipeline) && found != pipelines_.end(),
          "destroying invalid Vulkan pipeline");
  DestroyPipelineRecord(found->second);
  pipelines_.erase(found);
  Require(pipeline_pool_.Destroy(pipeline), "destroying stale Vulkan pipeline");
}

std::unique_ptr<CommandList> VulkanDevice::CreateCommandList(QueueType queue) {
  if (!IsValidQueue(queue) ||
      (queue == QueueType::Copy && !capabilities_.native_copy_queue_enabled))
    throw std::invalid_argument("Vulkan queue unavailable");
  auto list = std::make_unique<VulkanCommandList>(*this, queue);
  list->memory_pin_ = recording_pin_;
  return list;
}

VkRenderPass VulkanDevice::RenderPassFor(TextureFormat format) const {
  switch (format) {
  case TextureFormat::Rgba8Unorm:
    return rgba_render_pass_;
  case TextureFormat::Bgra8Unorm:
    return bgra_render_pass_;
  case TextureFormat::Rgba16Float:
    std::call_once(hdr_once_, [this] { hdr_pass_ = NewColorPass(VK_FORMAT_R16G16B16A16_SFLOAT); });
    return hdr_pass_;
  case TextureFormat::Depth32Float:
    break;
  }
  throw std::invalid_argument("Vulkan render pass requires a color format");
}

VkFramebuffer VulkanDevice::CreateFramebuffer(VkImageView view, VkRenderPass render_pass,
                                              std::uint32_t width, std::uint32_t height) {
  const VkImageView attachment = view;
  const VkFramebufferCreateInfo framebuffer_info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                                 nullptr,
                                                 0,
                                                 render_pass,
                                                 1,
                                                 &attachment,
                                                 width,
                                                 height,
                                                 1};
  VkFramebuffer framebuffer = VK_NULL_HANDLE;
  Check(functions_.CreateFramebuffer(device_, &framebuffer_info, nullptr, &framebuffer),
        "vkCreateFramebuffer");
  return framebuffer;
}

void VulkanDevice::DestroyFramebuffer(VkFramebuffer framebuffer) {
  if (framebuffer != VK_NULL_HANDLE)
    functions_.DestroyFramebuffer(device_, framebuffer, nullptr);
}

void VulkanDevice::Require(bool condition, const char *message) {
  if (condition)
    return;
  ++diagnostics_.validation_errors;
  throw std::logic_error(message);
}

VulkanDevice::TextureRecord &VulkanDevice::ValidateTextureLocked(TextureHandle texture) {
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "command list references invalid Vulkan texture");
  return found->second;
}

VulkanDevice::PipelineRecord &VulkanDevice::ValidatePipeline(PipelineHandle pipeline) {
  std::lock_guard lock{mutex_};
  const auto found = pipelines_.find(Key(pipeline));
  Require(pipeline_pool_.Contains(pipeline) && found != pipelines_.end(),
          "binding invalid Vulkan pipeline");
  return found->second;
}

VulkanDevice::BufferRecord &VulkanDevice::ValidateBuffer(BufferHandle buffer) {
  std::lock_guard lock{mutex_};
  return ValidateBufferLocked(buffer);
}

VulkanDevice::BufferRecord &VulkanDevice::ValidateBufferLocked(BufferHandle buffer) {
  const auto found = buffers_.find(Key(buffer));
  if (found != buffers_.end())
    CheckAccess(&found->second);
  Require(buffer_pool_.Contains(buffer) && found != buffers_.end(),
          "binding invalid Vulkan buffer");
  return found->second;
}

std::uint64_t VulkanDevice::SubmitInternal(CommandList &commands, bool wait) {
  auto *validated = dynamic_cast<VulkanCommandList *>(&commands);
  VkFence fence = VK_NULL_HANDLE;
  std::uint64_t value{};
  std::chrono::steady_clock::time_point submitted_at{};
  {
    std::lock_guard lock{mutex_};
    Require(validated != nullptr, "command list belongs to another device");
    Require(validated->BelongsTo(*this), "command list belongs to another device");
    Require(validated->IsClosed(), "cannot submit an open command list");
    Require(!validated->IsSubmitted(), "command list was already submitted");
    for (const auto &entry : validated->texture_snapshots_) {
      const auto &snapshot = entry.second;
      const auto &texture = ValidateTextureLocked(snapshot.handle);
      Require(texture.revision == snapshot.revision, "stale Vulkan texture recording snapshot");
    }
    for (const auto &entry : validated->reference_buffers_) {
      Require(ValidateBufferLocked(entry.second.handle).revision == entry.second.revision,
              "stale Vulkan modern-reference buffer snapshot");
    }
    Require(!owned_commands_.Poisoned() && !completion_failure_,
            "submission queue requires drain or device recovery");
    Require(submitted_submission_ != (std::numeric_limits<std::uint64_t>::max)(),
            "submission value exhausted");
    const auto completion = std::find_if(completions_.begin(), completions_.end(),
                                         [](const auto &entry) { return !entry.value; });
    Require(completion != completions_.end(), "native completion capacity exhausted");
    for (const auto &entry : validated->accesses_)
      (void)ValidateBufferLocked(entry.second);
    validated->Close();
    const bool timeline = capabilities_.native_submission_timeline_enabled;
    if (!timeline) {
      const VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
      Check(functions_.CreateFence(device_, &fence_info, nullptr, &fence), "vkCreateFence(submit)");
    }
    const auto signal_value = submitted_submission_ + 1;
    const auto target_queue =
        capabilities_.native_queue_handoffs_enabled ? validated->queue_type_ : QueueType::Graphics;
    const bool independent = capabilities_.independent_queues_enabled;
    const auto lane = independent ? static_cast<std::size_t>(target_queue) : 0U;
    // The last use already waited on earlier users. Take the maximum per producer,
    // even on this queue, so write visibility survives a dependency chain.
    std::uint64_t move_wait{};
    std::array<std::uint64_t, 3> required{};
    for (const auto &[key, handle] : validated->accesses_) {
      const auto &buffer = buffers_.at(key);
      move_wait = std::max(move_wait, buffer.move_wait);
      if (independent)
        required[buffer.last_queue] = std::max(required[buffer.last_queue], buffer.last_use);
    }
    if (!independent && capabilities_.native_queue_handoffs_enabled &&
        target_queue != last_native_queue_)
      required[0] = submitted_submission_;
    std::array<VkSemaphore, 4> waits{};
    std::array<std::uint64_t, 4> values{};
    std::array<VkPipelineStageFlags, 4> stages{};
    std::uint32_t count{};
    for (std::size_t i = 0; i < required.size(); ++i)
      if (required[i]) {
        waits[count] = timelines_[i];
        values[count] = required[i];
        stages[count++] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
      }
    if (move_wait) {
      waits[count] = move_timeline_;
      values[count] = move_wait;
      stages[count++] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    }
    const VkTimelineSemaphoreSubmitInfo timeline_info{
        VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
        nullptr,
        count,
        values.data(),
        1,
        &signal_value};
    const VkSubmitInfo submit_info{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                                   timeline ? &timeline_info : nullptr,
                                   count,
                                   waits.data(),
                                   stages.data(),
                                   1,
                                   &validated->command_buffer_,
                                   timeline ? 1U : 0U,
                                   timeline ? &timelines_[lane] : nullptr};
    try {
      if (capabilities_.gpu_timing_enabled)
        submitted_at = std::chrono::steady_clock::now();
      const auto queue = target_queue == QueueType::Copy      ? copy_queue_
                         : target_queue == QueueType::Compute ? compute_queue_
                                                              : graphics_queue_;
      Check(functions_.QueueSubmit(queue, 1, &submit_info, fence), "vkQueueSubmit");
      last_native_queue_ = target_queue;
      if (capabilities_.native_queue_handoffs_enabled) {
        diagnostics_.native_queue_gpu_waits += count;
        if (target_queue == QueueType::Copy)
          ++diagnostics_.native_copy_queue_submissions;
        else if (target_queue == QueueType::Compute)
          ++diagnostics_.native_compute_queue_submissions;
        else
          ++diagnostics_.native_graphics_queue_submissions;
      }
    } catch (...) {
      if (fence != VK_NULL_HANDLE)
        functions_.DestroyFence(device_, fence, nullptr);
      throw;
    }
    // Commit only after QueueSubmit accepts the list. Abandoning recording changes nothing.
    for (const auto &entry : validated->texture_snapshots_) {
      auto &texture = textures_.at(entry.first);
      texture.logical_state = entry.second.state;
      texture.last_use = signal_value;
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
    diagnostics_.indirect_draw_calls += validated->IndirectDraws();
    diagnostics_.compute_dispatches += validated->Dispatches();
    value = ++submitted_submission_;
    if (timeline)
      ++diagnostics_.native_timeline_signals;
    *completion = {value, fence, lane};
    for (const auto &[key, handle] : validated->accesses_) {
      auto &buffer = buffers_.at(key);
      buffer.last_queue = lane;
      buffer.move_wait = 0;
      buffer.last_use = value;
      if (validated->copy_destinations_.contains(key))
        ++buffer.revision;
    }
    validated->submitted_at_ = submitted_at;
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

std::uint64_t VulkanDevice::Submit(CommandList &commands) { return SubmitInternal(commands, true); }

std::uint64_t VulkanDevice::SubmitOwned(std::unique_ptr<CommandList> commands) {
  auto *validated = dynamic_cast<VulkanCommandList *>(commands.get());
  {
    std::lock_guard lock{mutex_};
    Require(capabilities_.owned_deferred_submission_enabled,
            "owned deferred submission was not enabled");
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

void VulkanDevice::FinishSubmission(VulkanCommandList &commands, std::uint64_t value) {
  std::optional<double> measured;
  std::uint64_t begin_tick{};
  if (value && capabilities_.gpu_timing_enabled && commands.timestamps_ != VK_NULL_HANDLE) {
    std::array<std::uint64_t, 4> values{};
    const auto result = functions_.GetQueryPoolResults(
        device_, commands.timestamps_, 0, 2, sizeof(values), values.data(),
        2 * sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
    begin_tick = values[0];
    if (result == VK_SUCCESS && values[1] && values[3])
      measured = detail::TimestampMilliseconds(
          values[0], values[2], timestamp_bits_[static_cast<std::size_t>(commands.queue_type_)],
          timestamp_period_ns_, detail::CompletionWallMilliseconds(commands.submitted_at_));
  }
  for (const auto framebuffer : commands.framebuffers_)
    DestroyFramebuffer(framebuffer);
  commands.framebuffers_.clear();
  std::lock_guard lock{mutex_};
  commands.completed_token_ = value;
  if (measured && capabilities_.independent_queues_enabled && calibrated_timestamps_ &&
      commands.queue_type_ != QueueType::Copy) {
    const bool compute = commands.queue_type_ == QueueType::Compute;
    const std::optional<std::uint64_t> tick = begin_tick;
    const auto times =
        queue_clock_.Align(timestamp_bits_[0], timestamp_bits_[1], timestamp_period_ns_,
                           commands.submitted_at_, std::chrono::steady_clock::now(),
                           compute ? std::nullopt : tick, compute ? tick : std::nullopt);
    if (times.reset) {
      overlap_ = {};
      diagnostics_.queue_overlap = {};
    }
    if (auto start = compute ? times.compute : times.graphics)
      overlap_.Add(diagnostics_.queue_overlap, compute, *start, *start + *measured);
  }
  if (value && capabilities_.gpu_timing_enabled)
    detail::PublishGpuTiming(diagnostics_.gpu_timing, GpuTimingSource::VulkanTimestamps, value,
                             measured);
}

std::uint64_t VulkanDevice::PollCompletedLocked() const noexcept {
  if (capabilities_.independent_queues_enabled) {
    // Values are global IDs, but each semaphore proves only its own lane.
    std::array<std::uint64_t, 3> counters{};
    for (std::size_t i = 0; i < timelines_.size(); ++i)
      if (timelines_[i]) {
        ++timeline_queries_;
        if (functions_.GetSemaphoreCounterValue(device_, timelines_[i], &counters[i]) !=
                VK_SUCCESS ||
            counters[i] > submitted_submission_) {
          completion_failure_ = completed_submission_ + 1;
          return completed_submission_;
        }
      }
    completed_submission_ = detail::CompletedPrefix(completions_, counters, completed_submission_,
                                                    submitted_submission_);
    return completed_submission_;
  }
  if (capabilities_.native_submission_timeline_enabled) {
    std::uint64_t counter{};
    ++timeline_queries_;
    const auto status = functions_.GetSemaphoreCounterValue(device_, timelines_[0], &counter);
    if (status != VK_SUCCESS || counter < completed_submission_ ||
        counter > submitted_submission_) {
      completion_failure_ = completed_submission_ < submitted_submission_
                                ? completed_submission_ + 1
                                : (std::max)(std::uint64_t{1}, submitted_submission_);
      return completed_submission_;
    }
    completed_submission_ = counter;
    return completed_submission_;
  }
  for (;;) {
    if (completed_submission_ == submitted_submission_)
      break;
    const auto next = completed_submission_ + 1;
    const auto at = std::find_if(completions_.begin(), completions_.end(),
                                 [next](const auto &entry) { return entry.value == next; });
    if (at == completions_.end())
      break;
    const auto status = functions_.GetFenceStatus(device_, at->fence);
    if (status == VK_SUCCESS)
      completed_submission_ = next;
    else {
      if (status != VK_NOT_READY)
        completion_failure_ = next;
      break;
    }
  }
  return completed_submission_;
}

void VulkanDevice::ReleaseCompletedFencesLocked(std::uint64_t completed) {
  for (auto &entry : completions_)
    if (entry.value && entry.value <= completed) {
      if (entry.fence != VK_NULL_HANDLE)
        functions_.DestroyFence(device_, entry.fence, nullptr);
      entry = {};
    }
}

std::uint64_t VulkanDevice::CompletedSubmissionValue() const noexcept {
  std::lock_guard lock{mutex_};
  return PollCompletedLocked();
}

std::size_t VulkanDevice::CollectCompletedSubmissions() {
  std::uint64_t completed{};
  {
    std::lock_guard lock{mutex_};
    completed = PollCompletedLocked();
    if (completion_failure_)
      throw std::runtime_error("Vulkan submission completion failed");
    ReleaseCompletedFencesLocked(completed);
  }
  const auto retired =
      owned_commands_.Collect(completed, [this](CommandList &commands, std::uint64_t value) {
        FinishSubmission(static_cast<VulkanCommandList &>(commands), value);
      });
  std::lock_guard lock{mutex_};
  diagnostics_.owned_deferred_retirements += retired;
  diagnostics_.owned_deferred_pending = owned_commands_.Size();
  return retired;
}

void VulkanDevice::WaitForSubmission(std::uint64_t value) {
  if (capabilities_.native_submission_timeline_enabled) {
    std::array<VkSemaphore, 3> semaphores{};
    std::array<std::uint64_t, 3> values{};
    std::uint32_t count{};
    {
      std::lock_guard lock{mutex_};
      Require(value <= submitted_submission_, "waiting for an unknown Vulkan submission");
      PollCompletedLocked();
      if (completion_failure_)
        throw std::runtime_error("Vulkan submission timeline completion failed");
      if (value)
        ++diagnostics_.native_timeline_wait_requests;
      std::array<std::uint64_t, 3> required{};
      if (capabilities_.independent_queues_enabled) {
        required = detail::PrefixWaits(completions_, completed_submission_, value);
      } else
        required[0] = value;
      for (std::size_t i = 0; i < required.size(); ++i)
        if (required[i]) {
          semaphores[count] = timelines_[i];
          values[count++] = required[i];
        }
    }
    if (count) {
      const VkSemaphoreWaitInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
                                     nullptr,
                                     0,
                                     count,
                                     semaphores.data(),
                                     values.data()};
      Check(functions_.WaitSemaphores(device_, &info, (std::numeric_limits<std::uint64_t>::max)()),
            "vkWaitSemaphores(submission)");
      std::lock_guard lock{mutex_};
      completed_submission_ = (std::max)(completed_submission_, value);
    }
    CollectCompletedSubmissions();
    return;
  }
  std::array<VkFence, Device::MaximumOwnedSubmissions + 1> pending{};
  std::uint32_t count = 0;
  {
    std::lock_guard lock{mutex_};
    Require(value <= submitted_submission_, "waiting for an unknown Vulkan submission");
    PollCompletedLocked();
    if (completion_failure_ && value >= completion_failure_)
      throw std::runtime_error("Vulkan submission completion failed");
    for (const auto &entry : completions_)
      if (entry.value > completed_submission_ && entry.value <= value)
        pending[count++] = entry.fence;
  }
  if (count) {
    Check(functions_.WaitForFences(device_, count, pending.data(), VK_TRUE,
                                   (std::numeric_limits<std::uint64_t>::max)()),
          "vkWaitForFences(submission)");
    std::lock_guard lock{mutex_};
    completed_submission_ = (std::max)(completed_submission_, value);
  }
  CollectCompletedSubmissions();
}

void VulkanDevice::Present(TextureHandle texture) {
  std::lock_guard lock{mutex_};
  const auto found = textures_.find(Key(texture));
  if (found != textures_.end())
    CheckAccess(&found->second);
  Require(texture_pool_.Contains(texture) && found != textures_.end(),
          "presenting invalid Vulkan texture");
  Require(found->second.logical_state == ResourceState::Present,
          "present texture is not in Present state");
  ++diagnostics_.presents;
}

void VulkanDevice::WaitIdle() {
  if (device_ == VK_NULL_HANDLE)
    return;
  Check(functions_.DeviceWaitIdle(device_), "vkDeviceWaitIdle");
  {
    std::lock_guard lock{mutex_};
    completed_submission_ = submitted_submission_;
    ReleaseCompletedFencesLocked(completed_submission_);
  }
  DrainMove();
  const auto retired = owned_commands_.Drain([this](CommandList &commands, std::uint64_t value) {
    FinishSubmission(static_cast<VulkanCommandList &>(commands), value);
  });
  std::lock_guard lock{mutex_};
  diagnostics_.owned_deferred_retirements += retired;
  diagnostics_.owned_deferred_pending = 0;
}

DeviceDiagnostics VulkanDevice::Diagnostics() const noexcept {
  std::lock_guard lock{mutex_};
  auto result = diagnostics_;
  result.native_timeline_queries = timeline_queries_;
  return result;
}

VulkanDevice::~VulkanDevice() {
  if (device_ == VK_NULL_HANDLE)
    return;
  try {
    WaitIdle();
  } catch (...) {
  }
  ReleaseNativeObjects();
}
void VulkanDevice::ReleaseNativeObjects() noexcept {
  for (upload_slot_ = 0; upload_slot_ < MaxUploads; ++upload_slot_)
    FreeUpload();
  FreeRelocation();
  aliases_.clear();
  destination_.reset();
  // Device-loss teardown retains uncertain command objects until native device destruction.
  // Healthy teardown drained them above; never reset uncertain command allocations for reuse.
  for (auto &entry : completions_)
    if (entry.fence != VK_NULL_HANDLE) {
      functions_.DestroyFence(device_, entry.fence, nullptr);
      entry = {};
    }
  for (std::size_t index = 0; index < idle_command_allocation_count_; ++index) {
    const auto &allocation = idle_command_allocations_[index];
    functions_.DestroyCommandPool(device_, allocation.pool, nullptr);
    for (std::size_t pool = 0; pool < allocation.descriptor_count; ++pool)
      functions_.DestroyDescriptorPool(device_, allocation.descriptors[pool], nullptr);
  }
  idle_command_allocation_count_ = 0;
  for (auto &[key, pipeline] : pipelines_)
    (void)key, DestroyPipelineRecord(pipeline);
  for (auto &[key, texture] : textures_)
    (void)key, DestroyTextureRecord(texture);
  for (auto &[key, buffer] : buffers_)
    (void)key, DestroyBufferRecord(buffer);
  pages_.Trim();
  for (auto &entry : free_memory_)
    if (entry.memory)
      functions_.FreeMemory(device_, entry.memory, nullptr);
  if (shader_module_ != VK_NULL_HANDLE)
    functions_.DestroyShaderModule(device_, shader_module_, nullptr);
  if (compute_shader_module_ != VK_NULL_HANDLE)
    functions_.DestroyShaderModule(device_, compute_shader_module_, nullptr);
  if (pipeline_layout_ != VK_NULL_HANDLE)
    functions_.DestroyPipelineLayout(device_, pipeline_layout_, nullptr);
  if (compute_pipeline_layout_ != VK_NULL_HANDLE)
    functions_.DestroyPipelineLayout(device_, compute_pipeline_layout_, nullptr);
  if (compute_descriptor_set_layout_ != VK_NULL_HANDLE)
    functions_.DestroyDescriptorSetLayout(device_, compute_descriptor_set_layout_, nullptr);
  if (descriptor_pool_ != VK_NULL_HANDLE)
    functions_.DestroyDescriptorPool(device_, descriptor_pool_, nullptr);
  if (descriptor_set_layout_ != VK_NULL_HANDLE)
    functions_.DestroyDescriptorSetLayout(device_, descriptor_set_layout_, nullptr);
  if (sampled_layout_)
    functions_.DestroyDescriptorSetLayout(device_, sampled_layout_, nullptr);
  if (trilinear_)
    functions_.DestroySampler(device_, trilinear_, nullptr);
  if (uniform_buffer_ != VK_NULL_HANDLE)
    functions_.DestroyBuffer(device_, uniform_buffer_, nullptr);
  if (uniform_memory_ != VK_NULL_HANDLE)
    functions_.FreeMemory(device_, uniform_memory_, nullptr);
  if (hdr_pass_)
    functions_.DestroyRenderPass(device_, hdr_pass_, nullptr);
  if (rgba_render_pass_ != VK_NULL_HANDLE)
    functions_.DestroyRenderPass(device_, rgba_render_pass_, nullptr);
  if (bgra_render_pass_ != VK_NULL_HANDLE)
    functions_.DestroyRenderPass(device_, bgra_render_pass_, nullptr);
  if (immediate_command_pool_ != VK_NULL_HANDLE)
    functions_.DestroyCommandPool(device_, immediate_command_pool_, nullptr);
  if (move_timeline_)
    functions_.DestroySemaphore(device_, move_timeline_, nullptr);
  for (auto semaphore : timelines_)
    if (semaphore)
      functions_.DestroySemaphore(device_, semaphore, nullptr);
  functions_.DestroyDevice(device_, nullptr);
  device_ = VK_NULL_HANDLE;
  if (instance_ != VK_NULL_HANDLE)
    functions_.DestroyInstance(instance_, nullptr);
  instance_ = VK_NULL_HANDLE;
}

VulkanDevice::CommandAllocation VulkanDevice::AcquireCommandAllocation(std::uint32_t family) {
  {
    std::lock_guard lock{mutex_};
    if (family == graphics_queue_family_ && capabilities_.recording_resource_reuse_enabled &&
        idle_command_allocation_count_) {
      auto allocation = idle_command_allocations_[--idle_command_allocation_count_];
      idle_command_allocations_[idle_command_allocation_count_] = {};
      diagnostics_.cached_command_pools = idle_command_allocation_count_;
      ++diagnostics_.command_pool_reuses;
      diagnostics_.cached_descriptor_pools -= allocation.descriptor_count;
      diagnostics_.descriptor_pool_reuses += allocation.descriptor_count;
      return allocation;
    }
  }
  CommandAllocation allocation;
  const VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                     VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
  Check(functions_.CreateCommandPool(device_, &info, nullptr, &allocation.pool),
        "vkCreateCommandPool(command list)");
  const VkCommandBufferAllocateInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                             nullptr, allocation.pool,
                                             VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  try {
    Check(functions_.AllocateCommandBuffers(device_, &commands, &allocation.commands),
          "vkAllocateCommandBuffers(command list)");
  } catch (...) {
    functions_.DestroyCommandPool(device_, allocation.pool, nullptr);
    throw;
  }
  std::lock_guard lock{mutex_};
  ++diagnostics_.command_pool_creations;
  return allocation;
}

void VulkanDevice::ReleaseCommandAllocation(CommandAllocation allocation, bool reusable,
                                            std::span<VkDescriptorPool> descriptors) noexcept {
  if (allocation.pool == VK_NULL_HANDLE)
    return;
  if (reusable && capabilities_.recording_resource_reuse_enabled &&
      functions_.ResetCommandPool(device_, allocation.pool, 0) == VK_SUCCESS) {
    // Reset drops every recorded reference before descriptors, query pools and framebuffers die.
    // The pool is exclusively list-owned until this point, even when its fence completed earlier.
    for (auto &pool : descriptors) {
      if (allocation.descriptor_count == allocation.descriptors.size())
        break;
      if (functions_.ResetDescriptorPool(device_, pool, 0) == VK_SUCCESS) {
        allocation.descriptors[allocation.descriptor_count++] = pool;
        pool = VK_NULL_HANDLE; // Ownership moves to the fixed cache candidate.
      }
    }
    std::lock_guard lock{mutex_};
    if (idle_command_allocation_count_ < idle_command_allocations_.size()) {
      idle_command_allocations_[idle_command_allocation_count_++] = allocation;
      diagnostics_.cached_command_pools = idle_command_allocation_count_;
      diagnostics_.cached_descriptor_pools += allocation.descriptor_count;
      return;
    }
  }
  if (allocation.commands != VK_NULL_HANDLE)
    functions_.FreeCommandBuffers(device_, allocation.pool, 1, &allocation.commands);
  functions_.DestroyCommandPool(device_, allocation.pool, nullptr);
  for (std::size_t index = 0; index < allocation.descriptor_count; ++index)
    functions_.DestroyDescriptorPool(device_, allocation.descriptors[index], nullptr);
}

VulkanCommandList::VulkanCommandList(VulkanDevice &device, QueueType queue)
    : device_(device), queue_type_(queue) {
  const auto allocation =
      device_.AcquireCommandAllocation(device_.families_[static_cast<std::size_t>(queue)]);
  command_pool_ = allocation.pool;
  command_buffer_ = allocation.commands;
  try {
    compute_descriptor_pools_.assign(allocation.descriptors.begin(),
                                     allocation.descriptors.begin() + allocation.descriptor_count);
    if (!compute_descriptor_pools_.empty())
      compute_sets_in_last_pool_ = 0;
    const VkCommandBufferBeginInfo begin_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                              VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    Check(device_.functions_.BeginCommandBuffer(command_buffer_, &begin_info),
          "vkBeginCommandBuffer(command list)");
    if (device_.capabilities_.gpu_timing_enabled &&
        device_.timestamp_bits_[static_cast<std::size_t>(queue)]) {
      const VkQueryPoolCreateInfo query_info{
          VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 2, 0};
      VkQueryPool queries = VK_NULL_HANDLE;
      if (device_.functions_.CreateQueryPool(device_.device_, &query_info, nullptr, &queries) ==
          VK_SUCCESS) {
        timestamps_ = queries;
        device_.functions_.CmdResetQueryPool(command_buffer_, timestamps_, 0, 2);
        device_.functions_.CmdWriteTimestamp(command_buffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                             timestamps_, 0);
      }
    }
  } catch (...) {
    if (command_buffer_ != VK_NULL_HANDLE)
      device_.functions_.FreeCommandBuffers(device_.device_, command_pool_, 1, &command_buffer_);
    device_.functions_.DestroyCommandPool(device_.device_, command_pool_, nullptr);
    command_buffer_ = VK_NULL_HANDLE;
    command_pool_ = VK_NULL_HANDLE;
    // Construction has no C++ list destructor. The acquired package still identifies every
    // transferred native descriptor pool, including if vector allocation/begin recording failed.
    for (std::size_t index = 0; index < allocation.descriptor_count; ++index)
      device_.functions_.DestroyDescriptorPool(device_.device_, allocation.descriptors[index],
                                               nullptr);
    throw;
  }
}

VulkanCommandList::~VulkanCommandList() {
  if (device_.device_ == VK_NULL_HANDLE)
    return; // Native device-loss destruction already owns its unrecoverable child cleanup.
  // A successful Submit sets completed_token_ only after its fence returns. Accepted but failed
  // submissions stay ineligible even if the caller later drains them. Never reset in-flight work.
  const bool reusable =
      device_.families_[static_cast<std::size_t>(queue_type_)] == device_.graphics_queue_family_ &&
      device_.capabilities_.recording_resource_reuse_enabled &&
      (!submitted_ ||
       (completed_token_ != 0 && device_.CompletedSubmissionValue() >= completed_token_));
  device_.ReleaseCommandAllocation({command_pool_, command_buffer_}, reusable,
                                   compute_descriptor_pools_);
  command_pool_ = VK_NULL_HANDLE;
  command_buffer_ = VK_NULL_HANDLE;
  if (timestamps_ != VK_NULL_HANDLE)
    device_.functions_.DestroyQueryPool(device_.device_, timestamps_, nullptr);
  for (const auto framebuffer : framebuffers_)
    device_.DestroyFramebuffer(framebuffer);
  for (const auto pool : compute_descriptor_pools_)
    if (pool != VK_NULL_HANDLE)
      device_.functions_.DestroyDescriptorPool(device_.device_, pool, nullptr);
  if (indirect_buffer_ != VK_NULL_HANDLE)
    device_.functions_.DestroyBuffer(device_.device_, indirect_buffer_, nullptr);
  if (indirect_memory_ != VK_NULL_HANDLE)
    device_.functions_.FreeMemory(device_.device_, indirect_memory_, nullptr);
}

VulkanCommandList::TextureSnapshot &VulkanCommandList::SnapshotTexture(TextureHandle handle) {
  std::lock_guard lock{device_.mutex_};
  const auto &texture = device_.ValidateTextureLocked(handle);
  auto &snapshot =
      texture_snapshots_
          .try_emplace(
              Key(handle),
              TextureSnapshot{handle, texture.revision, texture.logical_state,
                              texture.descriptor.format, texture.descriptor.width,
                              texture.descriptor.height, texture.image, texture.view,
                              bool(texture.heap) || (texture.slice && texture.slice->alias),
                              texture_snapshots_.size()})
          .first->second;
  device_.Require(snapshot.revision == texture.revision,
                  "Vulkan texture changed during command recording");
  return snapshot;
}

void VulkanCommandList::Transition(const Barrier &barrier) {
  {
    std::lock_guard lock{device_.mutex_};
    if (device_.ValidateTextureLocked(barrier.texture).sampled_set)
      throw std::logic_error("immutable sampled texture");
  }
  if (device_.capabilities_.native_queue_handoffs_enabled && queue_type_ != QueueType::Graphics)
    throw std::logic_error("native compute lists admit buffer compute only");
  if (submitted_ || closed_)
    throw std::logic_error("cannot record a submitted command list");
  if (rendering_)
    throw std::logic_error("Vulkan barriers cannot occur inside rendering");
  if (!IsValidQueue(barrier.source_queue) || !IsValidQueue(barrier.destination_queue) ||
      barrier.after == ResourceState::Undefined)
    throw std::invalid_argument("invalid Vulkan texture barrier");
  const auto source = StageFor(barrier.before);
  const auto destination = StageFor(barrier.after);
  const auto old_layout = ToLayout(barrier.before);
  const auto new_layout = ToLayout(barrier.after);
  auto &texture = SnapshotTexture(barrier.texture);
  if (texture.state != barrier.before) {
    std::lock_guard lock{device_.mutex_};
    device_.Require(false, "Vulkan barrier before-state mismatch");
  }
  if (barrier.before == barrier.after)
    return;
  if (texture.placed && barrier.before == ResourceState::Undefined) {
    // Finish all accesses to the previous image before the new layout transition.
    const VkMemoryBarrier alias{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                                VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                                VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    device_.functions_.CmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                          VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &alias, 0,
                                          nullptr, 0, nullptr);
    ++barriers_;
  }
  texture.state = barrier.after;
  VkImageMemoryBarrier native{};
  native.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  native.srcAccessMask = source.access;
  native.dstAccessMask = destination.access;
  native.oldLayout = old_layout;
  native.newLayout = new_layout;
  native.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  native.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  native.image = texture.image;
  native.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  native.subresourceRange.levelCount = 1;
  native.subresourceRange.layerCount = 1;
  device_.functions_.CmdPipelineBarrier(
      command_buffer_,
      texture.placed ? VkPipelineStageFlags{VK_PIPELINE_STAGE_ALL_COMMANDS_BIT} : source.stages,
      destination.stages, 0, 0, nullptr, 0, nullptr, 1, &native);
  ++barriers_;
}

void VulkanCommandList::Track(BufferHandle handle) {
  if (device_.pages_.Enabled() || device_.capabilities_.independent_queues_enabled ||
      device_.capabilities_.gpu_memory_reuse_enabled)
    accesses_.try_emplace(Key(handle), handle);
}

void VulkanCommandList::CopyBuffer(BufferHandle source, std::uint64_t source_offset,
                                   BufferHandle destination, std::uint64_t destination_offset,
                                   std::uint64_t size) {
  if (queue_type_ != QueueType::Copy || submitted_ || closed_ || !size ||
      Key(source) == Key(destination))
    throw std::logic_error("copy needs an open Copy list and distinct buffers");
  const auto &src = device_.ValidateBuffer(source);
  const auto &dst = device_.ValidateBuffer(destination);
  if (source_offset > src.descriptor.size || size > src.descriptor.size - source_offset ||
      destination_offset > dst.descriptor.size || size > dst.descriptor.size - destination_offset)
    throw std::out_of_range("copy range outside buffer");
  Track(source);
  Track(destination);
  copy_destinations_.insert(Key(destination));
  const VkBufferCopy region{source_offset, destination_offset, size};
  // Also cover dependencies between copies recorded into the same command buffer.
  const VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                               VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                               VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
  device_.functions_.CmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &memory, 0, nullptr,
                                        0, nullptr);
  device_.functions_.CmdCopyBuffer(command_buffer_, src.buffer, dst.buffer, 1, &region);
  ++barriers_;
}

void VulkanCommandList::TransitionBuffer(const BufferBarrier &barrier) {
  if (submitted_ || closed_ || rendering_)
    throw std::logic_error("buffer barriers require an open command list outside rendering");
  if (!IsValidBufferBarrier(barrier))
    throw std::invalid_argument("invalid buffer barrier");
  auto &buffer = device_.ValidateBuffer(barrier.buffer);
  Track(barrier.buffer);
  const auto scope = [](BufferAccess access) -> StageAccess {
    switch (access) {
    case BufferAccess::Undefined:
      return {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
              VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    case BufferAccess::ShaderRead:
      return {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                  VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
              VK_ACCESS_SHADER_READ_BIT};
    case BufferAccess::StorageReadWrite:
      return {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                  VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
              VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
    case BufferAccess::IndirectRead:
      return {VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT};
    }
    throw std::invalid_argument("invalid buffer access");
  };
  // All queues share one family. Copy lists use transfer access for both reads and writes.
  const auto access_scope = [&](BufferAccess access, QueueType queue) {
    if (device_.capabilities_.native_copy_queue_enabled && queue == QueueType::Copy)
      return StageAccess{VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
    if (device_.capabilities_.cross_family_queues_enabled)
      return StageAccess{VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    return scope(access);
  };
  const auto source = access_scope(barrier.before, barrier.source_queue);
  const auto destination = access_scope(barrier.after, barrier.destination_queue);
  VkBufferMemoryBarrier native{};
  native.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
  native.srcAccessMask = source.access;
  native.dstAccessMask = destination.access;
  native.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  native.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  native.buffer = buffer.buffer;
  native.size = VK_WHOLE_SIZE;
  device_.functions_.CmdPipelineBarrier(command_buffer_, source.stages, destination.stages, 0, 0,
                                        nullptr, 1, &native, 0, nullptr);
  ++barriers_;
}

void VulkanCommandList::BeginRendering(const RenderingInfo &info) {
  if (device_.capabilities_.native_queue_handoffs_enabled && queue_type_ != QueueType::Graphics)
    throw std::logic_error("native compute command lists cannot render");
  if (submitted_ || closed_ || rendering_ || info.width == 0 || info.height == 0)
    throw std::logic_error("invalid Vulkan BeginRendering");
  auto &target = SnapshotTexture(info.color_target);
  if (target.state != ResourceState::RenderTarget) {
    std::lock_guard lock{device_.mutex_};
    device_.Require(false, "Vulkan render target is not in RenderTarget state");
  }
  if (info.width > target.width || info.height > target.height)
    throw std::logic_error("Vulkan render area exceeds the target extent");
  const auto render_pass = device_.RenderPassFor(target.format);
  const auto framebuffer =
      device_.CreateFramebuffer(target.view, render_pass, info.width, info.height);
  try {
    framebuffers_.push_back(framebuffer);
  } catch (...) {
    device_.DestroyFramebuffer(framebuffer);
    throw;
  }
  VkClearValue clear{};
  clear.color.float32[3] = 1.0F;
  VkRenderPassBeginInfo begin{};
  begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  begin.renderPass = render_pass;
  begin.framebuffer = framebuffer;
  begin.renderArea.extent = {info.width, info.height};
  begin.clearValueCount = 1;
  begin.pClearValues = &clear;
  device_.functions_.CmdBeginRenderPass(command_buffer_, &begin, VK_SUBPASS_CONTENTS_INLINE);
  render_target_ = info.color_target;
  width_ = info.width;
  height_ = info.height;
  rendering_ = true;
  pipeline_bound_ = false;
}

void VulkanCommandList::BindTexture(std::uint32_t binding, TextureHandle handle) {
  if (binding || !rendering_ || !pipeline_bound_ || !needs_mips_ || submitted_ || closed_)
    throw std::logic_error("expected mip texture at fragment slot zero");
  if (SnapshotTexture(handle).state != ResourceState::ShaderRead)
    throw std::logic_error("invalid sampled state");
  std::lock_guard lock{device_.mutex_};
  const auto &record = device_.ValidateTextureLocked(handle);
  if (!record.sampled_set)
    throw std::invalid_argument("expected a sampled mip chain");
  device_.functions_.CmdBindDescriptorSets(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                           device_.pipeline_layout_, 1, 1, &record.sampled_set, 0,
                                           nullptr);
  bound_mips_ = true;
}
void VulkanCommandList::BindPipeline(PipelineHandle pipeline) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("pipelines forbidden on Copy");
  if (submitted_ || closed_)
    throw std::logic_error("cannot bind a Vulkan pipeline after submission");
  auto &record = device_.ValidatePipeline(pipeline);
  if (record.descriptor.type == PipelineType::Compute) {
    if (rendering_)
      throw std::logic_error("Vulkan compute pipeline cannot be bound during rendering");
    device_.functions_.CmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_COMPUTE,
                                       record.pipeline);
    pipeline_bound_ = true;
    pipeline_type_ = PipelineType::Compute;
    compute_shader_ = record.descriptor.compute_shader;
    return;
  }
  if (!rendering_)
    throw std::logic_error("Vulkan graphics pipeline binding requires rendering");
  const auto &target = SnapshotTexture(render_target_);
  if (record.render_pass != device_.RenderPassFor(target.format)) {
    std::lock_guard lock{device_.mutex_};
    device_.Require(false, "Vulkan pipeline format does not match render target");
  }
  device_.functions_.CmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                     record.pipeline);
  const VkDescriptorSet descriptor_set = device_.descriptor_set_;
  device_.functions_.CmdBindDescriptorSets(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                           device_.pipeline_layout_, 0, 1, &descriptor_set, 0,
                                           nullptr);
  const VkViewport viewport{0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_),
                            0.0F, 1.0F};
  const VkRect2D scissor{{0, 0}, {width_, height_}};
  device_.functions_.CmdSetViewport(command_buffer_, 0, 1, &viewport);
  device_.functions_.CmdSetScissor(command_buffer_, 0, 1, &scissor);
  pipeline_bound_ = true;
  pipeline_type_ = PipelineType::Graphics;
  topology_ = record.descriptor.topology;
  needs_mips_ = record.descriptor.sample_mips;
  bound_mips_ = false;
  graphics_shader_ = record.descriptor.graphics_shader;
}

void VulkanCommandList::BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) {
  if (queue_type_ == QueueType::Copy || submitted_ || closed_ || rendering_ || binding >= 4)
    throw std::logic_error("invalid Vulkan storage-buffer binding");
  (void)device_.ValidateBuffer(buffer);
  storage_buffers_[binding] = buffer;
  storage_bound_[binding] = true;
}

VkDescriptorSet VulkanCommandList::SnapshotComputeBindings() {
  // A recorded dispatch owns its descriptor contents. Updating a previously bound set would
  // change earlier dispatches and invalidate command buffers without update-after-bind support.
  std::array<VkDescriptorBufferInfo, 4> buffers{};
  for (std::size_t index = 0; index < buffers.size(); ++index) {
    if (!storage_bound_[index])
      throw std::logic_error("Vulkan dispatch requires all four storage-buffer bindings");
    const auto &record = device_.ValidateBuffer(storage_buffers_[index]);
    Track(storage_buffers_[index]);
    buffers[index] = {record.buffer, 0, record.descriptor.size};
  }
  if (compute_sets_in_last_pool_ == ComputeSetsPerPool) {
    const auto next_pool = compute_descriptor_pools_.empty() ? 0 : compute_pool_index_ + 1;
    if (next_pool == compute_descriptor_pools_.size()) {
      const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 * ComputeSetsPerPool};
      const VkDescriptorPoolCreateInfo info{
          VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, ComputeSetsPerPool, 1, &size};
      VkDescriptorPool pool = VK_NULL_HANDLE;
      Check(device_.functions_.CreateDescriptorPool(device_.device_, &info, nullptr, &pool),
            "vkCreateDescriptorPool(command list compute)");
      {
        std::lock_guard lock{device_.mutex_};
        ++device_.diagnostics_.descriptor_pool_creations;
      }
      try {
        compute_descriptor_pools_.push_back(pool);
      } catch (...) {
        device_.functions_.DestroyDescriptorPool(device_.device_, pool, nullptr);
        throw;
      }
    }
    compute_pool_index_ = next_pool; // Commit only after any native/vector allocation succeeds.
    compute_sets_in_last_pool_ = 0;
  }
  const VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr,
                                         compute_descriptor_pools_[compute_pool_index_], 1,
                                         &device_.compute_descriptor_set_layout_};
  VkDescriptorSet set = VK_NULL_HANDLE;
  Check(device_.functions_.AllocateDescriptorSets(device_.device_, &info, &set),
        "vkAllocateDescriptorSets(dispatch)");
  ++compute_sets_in_last_pool_;
  std::array<VkWriteDescriptorSet, 4> writes{};
  for (std::uint32_t index = 0; index < writes.size(); ++index)
    writes[index] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                     nullptr,
                     set,
                     index,
                     0,
                     1,
                     VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                     nullptr,
                     &buffers[index],
                     nullptr};
  device_.functions_.UpdateDescriptorSets(
      device_.device_, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
  return set;
}

void VulkanCommandList::BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset,
                                           std::uint32_t stride) {
  if (submitted_ || closed_ || !rendering_ ||
      (stride != 0 && (stride < DrawIndirectArgumentSize || stride % alignof(std::uint32_t) != 0)))
    throw std::logic_error("indirect-buffer binding requires rendering");
  auto &record = device_.ValidateBuffer(buffer);
  if (offset > record.descriptor.size || DrawIndirectArgumentSize > record.descriptor.size - offset)
    throw std::logic_error("indirect-buffer binding is out of bounds");
  Track(buffer);
  bound_indirect_buffer_ = record.buffer;
  bound_indirect_offset_ = offset;
  bound_indirect_size_ = record.descriptor.size;
  bound_indirect_stride_ = stride == 0 ? DrawIndirectArgumentSize : stride;
}

void VulkanCommandList::Draw(std::uint32_t vertex_count, std::uint32_t instance_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  if (submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
      !IsBuiltinGeometryDrawValid(topology_, graphics_shader_, vertex_count) || instance_count == 0)
    throw std::logic_error("invalid Vulkan draw");
  device_.functions_.CmdDraw(command_buffer_, vertex_count, instance_count, 0, 0);
  ++draws_;
}

void VulkanCommandList::DrawIndirect(std::uint32_t command_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  if (!SupportsBuiltinIndirectDraw(topology_, graphics_shader_) || submitted_ || closed_ ||
      !rendering_ || !pipeline_bound_ || command_count == 0 ||
      (bound_indirect_buffer_ == VK_NULL_HANDLE && indirect_buffer_ != VK_NULL_HANDLE))
    throw std::logic_error("invalid Vulkan indirect draw");
  if (bound_indirect_buffer_ != VK_NULL_HANDLE) {
    if (!IndirectDrawRangeFits(bound_indirect_size_, bound_indirect_offset_, bound_indirect_stride_,
                               command_count))
      throw std::logic_error("Vulkan indirect draw reads past the bound indirect buffer");
    device_.functions_.CmdDrawIndirect(command_buffer_, bound_indirect_buffer_,
                                       bound_indirect_offset_, command_count,
                                       bound_indirect_stride_);
    ++indirect_draws_;
    return;
  }
  const VkDeviceSize size = static_cast<VkDeviceSize>(DrawIndirectArgumentSize) * command_count;
  const VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                       nullptr,
                                       0,
                                       size,
                                       VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                       VK_SHARING_MODE_EXCLUSIVE,
                                       0,
                                       nullptr};
  Check(device_.functions_.CreateBuffer(device_.device_, &buffer_info, nullptr, &indirect_buffer_),
        "vkCreateBuffer(indirect)");
  VkMemoryRequirements requirements{};
  device_.functions_.GetBufferMemoryRequirements(device_.device_, indirect_buffer_, &requirements);
  const VkMemoryAllocateInfo allocation{
      VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
      device_.FindMemoryType(requirements.memoryTypeBits,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
  indirect_charge_ = device_.pages_.Auxiliary(
      allocation.allocationSize, device_.allocation_heaps_[allocation.memoryTypeIndex]);
  Check(device_.functions_.AllocateMemory(device_.device_, &allocation, nullptr, &indirect_memory_),
        "vkAllocateMemory(indirect)");
  Check(device_.functions_.BindBufferMemory(device_.device_, indirect_buffer_, indirect_memory_, 0),
        "vkBindBufferMemory(indirect)");
  void *mapped = nullptr;
  Check(device_.functions_.MapMemory(device_.device_, indirect_memory_, 0, size, 0, &mapped),
        "vkMapMemory(indirect)");
  auto *commands = static_cast<DrawIndirectArguments *>(mapped);
  for (std::uint32_t index = 0; index < command_count; ++index)
    commands[index] = {3, 1, 0, index};
  device_.functions_.UnmapMemory(device_.device_, indirect_memory_);
  device_.functions_.CmdDrawIndirect(command_buffer_, indirect_buffer_, 0, command_count,
                                     DrawIndirectArgumentSize);
  ++indirect_draws_;
}

void VulkanCommandList::SnapshotReferenceBuffers() {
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

void VulkanCommandList::Dispatch(std::uint32_t groups_x, std::uint32_t groups_y,
                                 std::uint32_t groups_z) {
  if (submitted_ || closed_ || rendering_ || !pipeline_bound_ ||
      pipeline_type_ != PipelineType::Compute || groups_x == 0 || groups_y == 0 || groups_z == 0)
    throw std::logic_error("invalid Vulkan dispatch");
  if (IsModernComputeReference(compute_shader_) &&
      (groups_x != 1 || groups_y != 1 || groups_z != 1 ||
       storage_buffers_[0] == storage_buffers_[1] ||
       device_.ValidateBuffer(storage_buffers_[0]).descriptor.size < 128 ||
       device_.ValidateBuffer(storage_buffers_[1]).descriptor.size < 32))
    throw std::logic_error("modern reference requires one group and distinct 128/32-byte buffers");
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
  const auto descriptors = SnapshotComputeBindings();
  device_.functions_.CmdBindDescriptorSets(command_buffer_, VK_PIPELINE_BIND_POINT_COMPUTE,
                                           device_.compute_pipeline_layout_, 0, 1, &descriptors, 0,
                                           nullptr);
  device_.functions_.CmdDispatch(command_buffer_, groups_x, groups_y, groups_z);
  ++dispatches_;
}

void VulkanCommandList::EndRendering() {
  if (submitted_ || closed_ || !rendering_)
    throw std::logic_error("Vulkan EndRendering without BeginRendering");
  device_.functions_.CmdEndRenderPass(command_buffer_);
  rendering_ = false;
}

void VulkanCommandList::Close() {
  if (closed_)
    return;
  if (rendering_)
    throw std::logic_error("cannot close a Vulkan command list during rendering");
  if (timestamps_ != VK_NULL_HANDLE)
    device_.functions_.CmdWriteTimestamp(command_buffer_, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                         timestamps_, 1);
  Check(device_.functions_.EndCommandBuffer(command_buffer_), "vkEndCommandBuffer(command list)");
  closed_ = true;
}

} // namespace

std::unique_ptr<Device> CreateVulkanDevice(const DeviceCreationOptions &options) {
  auto device = std::make_unique<VulkanDevice>(options);
  device->InitializeNativeTimeline();
  return device;
}
} // namespace nexora::rhi
