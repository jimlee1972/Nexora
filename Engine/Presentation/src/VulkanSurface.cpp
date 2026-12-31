#if !defined(__linux__) && !defined(_WIN32)
#error "VulkanSurface.cpp requires a desktop Vulkan host"
#endif

#include "AtlasUpload.h"
#include "GpuTiming.h"
#include "Nexora/Presentation/Surface.h"
#include "Nexora/Presentation/TwoDBloom.h"
#include "Nexora/RHI/VulkanClock.h"
#include "Nexora/RHI/VulkanTransfer.h"
#include "PbrMaterialUpload.h"
#include "SceneGeometryResidency.h"
#include "SceneGeometryUploadKey.h"
#include "SceneInstanceUpload.h"
#include "SceneTextureMipmaps.h"
#include "SceneUiComposition.h"
#include "SceneViewAdmission.h"
#include "SparseAtlas.h"
#include "SurfaceMemory.h"
#include "TexturePages.h"
#include "TwoDEffectsProfiling.h"
#include "VulkanPerformance.h"
#include "VulkanSceneQueues.h"

#include "ScenePbrVulkanShaders.h"
#include "SceneToneVulkanShaders.h"
#include "SceneVulkanShaders.h"
#include "SpriteVulkanShaders.h"
#include "ToneParametersUpload.h"
#include "ToneVertexUpload.h"
#include "TwoDLinearVulkanShaders.h"
#include "UiVulkanShaders.h"
#include <vulkan/vulkan.h>
#if defined(NEXORA_SCENE_SKIN_SPIRV)
#include "SceneSkinSpirv.h"
#endif
#if defined(NEXORA_SPARSE_TILE_SPIRV)
#include "SparseMapSpirv.h"
#include "SparseTileSpirv.h"
#endif
#define NEXORA_HAS_NATIVE_UI_SHADERS 1
#if defined(__linux__)
#include <X11/Xlib.h>
#include <vulkan/vulkan_xlib.h>
#else
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <vulkan/vulkan_win32.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Nexora::Presentation {
namespace {
struct VulkanBufferAllocation final {
  detail::SurfaceMemory::Lease lease;
  VkDevice device{};
  VkBuffer buffer{};
  VkDeviceMemory memory{};
  VulkanBufferAllocation() = default;
  VulkanBufferAllocation(const VulkanBufferAllocation &) = delete;
  VulkanBufferAllocation &operator=(const VulkanBufferAllocation &) = delete;
  VulkanBufferAllocation(VulkanBufferAllocation &&other) noexcept { *this = std::move(other); }
  VulkanBufferAllocation &operator=(VulkanBufferAllocation &&other) noexcept {
    if (this != &other) {
      Reset();
      lease = std::move(other.lease);
      device = other.device;
      buffer = std::exchange(other.buffer, VK_NULL_HANDLE);
      memory = std::exchange(other.memory, VK_NULL_HANDLE);
    }
    return *this;
  }
  ~VulkanBufferAllocation() { Reset(); }
  explicit operator bool() const noexcept { return buffer && memory; }
  void Reset() noexcept {
    if (buffer)
      vkDestroyBuffer(device, buffer, nullptr);
    if (memory)
      vkFreeMemory(device, memory, nullptr);
    buffer = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
    lease.reset();
  }
};
bool Initialized(VkResult result, const char *operation) {
  if (result == VK_SUCCESS)
    return true;
  std::fprintf(stderr, "Vulkan presentation initialization failed: %s (VkResult=%d)\n", operation,
               static_cast<int>(result));
  return false;
}
class VulkanSurface final : public detail::BudgetedSurface {
  std::unordered_map<VkDeviceMemory, detail::SurfaceMemory::Lease> charges_;
  bool budgetExtension_{};
  std::array<bool, VK_MAX_MEMORY_TYPES> sampledTypes_{};
  VkResult AllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info,
                          const VkAllocationCallbacks *callbacks, VkDeviceMemory *memory,
                          std::source_location site = std::source_location::current()) {
    *memory = VK_NULL_HANDLE;
    if (info->memoryTypeIndex >= sampledTypes_.size())
      return VK_ERROR_FEATURE_NOT_PRESENT;
    detail::SurfaceMemory::Lease charge;
    if (!gpuMemory_.Reserve(info->allocationSize, charge, sampledTypes_[info->memoryTypeIndex],
                            site))
      return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    auto result = vkAllocateMemory(device, info, callbacks, memory);
    if (result == VK_SUCCESS && charge) {
      try {
        charges_.emplace(*memory, std::move(charge));
      } catch (...) {
        vkFreeMemory(device, *memory, callbacks);
        *memory = VK_NULL_HANDLE;
        return VK_ERROR_OUT_OF_HOST_MEMORY;
      }
    }
    return result;
  }
  void FreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks *callbacks) {
    vkFreeMemory(device, memory, callbacks);
    charges_.erase(memory);
  }
  void RefreshBudget() {
    if (!gpuMemory_.Automatic())
      return;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT sample{};
    sample.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    if (budgetExtension_) {
      properties.pNext = &sample;
      vkGetPhysicalDeviceMemoryProperties2(physical_, &properties);
    } else
      vkGetPhysicalDeviceMemoryProperties(physical_, &properties.memoryProperties);
    VkDeviceSize capacity{}, budget{}, usage{};
    for (std::uint32_t i = 0; i < properties.memoryProperties.memoryHeapCount; ++i) {
      const auto &heap = properties.memoryProperties.memoryHeaps[i];
      if ((heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && heap.size > capacity) {
        capacity = heap.size;
        for (std::uint32_t type = 0; type < properties.memoryProperties.memoryTypeCount; ++type)
          sampledTypes_[type] = properties.memoryProperties.memoryTypes[type].heapIndex == i;
        budget = sample.heapBudget[i];
        usage = sample.heapUsage[i];
      }
    }
    gpuMemory_.Refresh(budgetExtension_ ? budget : capacity, usage, budgetExtension_);
  }

#include "TwoDLinearVulkan.inl"
public:
  bool PrepareSceneSkinning() override {
    if (!OnThread() || !valid_ || srgbUiOutput_ || !skinCompute_ ||
        (!twoDComputeQueue_ && (frame_ >= frames_.size() || !frames_[frame_].compute)))
      return false;
    if (!skinAttempted_) {
      skinAttempted_ = true;
#if defined(NEXORA_SCENE_SKIN_SPIRV)
      if (!CreateSkin(nexoraSceneSkinSpirv))
        DestroySkin();
#endif
    }
    return skinPipeline_ != VK_NULL_HANDLE;
  }
  bool SupportsSceneGeometryResidency() const noexcept override { return !srgbUiOutput_; }
  bool SupportsBoundedSceneViews() const noexcept override { return !srgbUiOutput_; }
  VulkanSurface(const SurfaceDescriptor &descriptor, Window::IWindowSystem &windows)
      : thread_(std::this_thread::get_id()), width_(descriptor.width), height_(descriptor.height),
        requestedColorSpace_(descriptor.colorSpace), requestedPresentMode_(descriptor.presentMode),
        gpuTimingEnabled_(descriptor.enableGpuTiming),
        captureRequested_(descriptor.enableFrameCapture), srgbUiOutput_(descriptor.srgbUiOutput),
        requestedFrames_(descriptor.framesInFlight), pendingWidth_(descriptor.width),
        pendingHeight_(descriptor.height) {
    if ((srgbUiOutput_ && descriptor.colorSpace != ColorSpace::Srgb) ||
        !descriptor.window.IsValid() || descriptor.framesInFlight < 2 ||
        descriptor.framesInFlight > kMaxFrames)
      return;
#if defined(__linux__)
    display_ = XOpenDisplay(nullptr);
    nativeWindow_ = reinterpret_cast<::Window>(windows.NativeHandle(descriptor.window));
    if (!display_ || !nativeWindow_)
      return;
    const char *extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
#else
    nativeWindow_ = static_cast<HWND>(windows.NativeHandle(descriptor.window));
    if (!nativeWindow_)
      return;
    const char *extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
#endif
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "NexoraPresentation";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create.pApplicationInfo = &app;
    create.enabledExtensionCount = 2;
    create.ppEnabledExtensionNames = extensions;
    if (!Initialized(vkCreateInstance(&create, nullptr, &instance_), "vkCreateInstance"))
      return;
#if defined(__linux__)
    VkXlibSurfaceCreateInfoKHR surfaceCreate{};
    surfaceCreate.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
    surfaceCreate.dpy = display_;
    surfaceCreate.window = nativeWindow_;
    if (!Initialized(vkCreateXlibSurfaceKHR(instance_, &surfaceCreate, nullptr, &surface_),
                     "vkCreateXlibSurfaceKHR"))
      return;
#else
    VkWin32SurfaceCreateInfoKHR surfaceCreate{};
    surfaceCreate.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    surfaceCreate.hinstance = GetModuleHandleW(nullptr);
    surfaceCreate.hwnd = nativeWindow_;
    if (!Initialized(vkCreateWin32SurfaceKHR(instance_, &surfaceCreate, nullptr, &surface_),
                     "vkCreateWin32SurfaceKHR"))
      return;
#endif
    std::uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    detail::SceneQueues selected{};
    std::uint32_t sparseFamily = UINT32_MAX;
    for (auto device : devices) {
      std::uint32_t queueCount = 0;
      vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, nullptr);
      std::vector<VkQueueFamilyProperties> queues(queueCount);
      vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, queues.data());
      for (std::uint32_t index = 0; index < queueCount; ++index) {
        VkBool32 present = false;
        vkGetPhysicalDeviceSurfaceSupportKHR(device, index, surface_, &present);
        if ((queues[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
          physical_ = device;
          queueFamily_ = index;
          std::vector<detail::SurfaceQueueFamily> families;
          for (const auto &q : queues)
            families.push_back({q.queueCount, (q.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0,
                                (q.queueFlags & VK_QUEUE_COMPUTE_BIT) != 0,
                                (q.queueFlags & VK_QUEUE_TRANSFER_BIT) != 0});
#if defined(NEXORA_SCENE_SKIN_SPIRV)
          const bool wantSkin = !srgbUiOutput_;
#else
          const bool wantSkin = false;
#endif
          selected = detail::SelectSceneQueues(families, index, wantSkin);
          copyFamily_ = selected.copy.family;
          computeFamily_ = selected.compute.family;
          twoDComputeQueue_ = families[index].compute;
          const auto grid = queues[copyFamily_].minImageTransferGranularity;
          transferGrid_ = {grid.width, grid.height};
          if (descriptor.gpuMemory.sparseAtlases)
            sparseFamily = nexora::rhi::detail::SparseBindingFamily(
                queues, {queueFamily_, copyFamily_, computeFamily_}, VK_QUEUE_SPARSE_BINDING_BIT);
          timestampBits_ = queues[index].timestampValidBits;
          copyTimestampBits_ = queues[copyFamily_].timestampValidBits;
          computeTimestampBits_ = queues[computeFamily_].timestampValidBits;
          break;
        }
      }
      if (physical_)
        break;
    }
    if (!physical_) {
      std::fprintf(stderr,
                   "Vulkan presentation initialization failed: no graphics/present queue\n");
      return;
    }
    VkPhysicalDeviceProperties deviceProperties{};
    vkGetPhysicalDeviceProperties(physical_, &deviceProperties);
    diagnostics_.softwareRasterizer = deviceProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    canQueryDedicated_ = deviceProperties.apiVersion >= VK_API_VERSION_1_1;
    timestampPeriodNs_ = deviceProperties.limits.timestampPeriod;
    if (gpuTimingEnabled_ && timestampBits_ && timestampBits_ <= 64 &&
        std::isfinite(timestampPeriodNs_) && timestampPeriodNs_ > 0)
      diagnostics_.gpuTiming.source = GpuTimingSource::VulkanTimestamps;
    auto &identity = diagnostics_.device;
    std::memcpy(identity.name.data(), deviceProperties.deviceName,
                sizeof(deviceProperties.deviceName));
    identity.vendorId = deviceProperties.vendorID;
    identity.deviceId = deviceProperties.deviceID;
    identity.deviceIdsAvailable = true;
    identity.driverVersion = deviceProperties.driverVersion;
    identity.driverVersionFormat = DriverVersionFormat::VulkanRaw;
    constexpr float priorities[] = {1.0F, 1.0F, 1.0F};
    std::array<VkDeviceQueueCreateInfo, 4> infos{};
    std::uint32_t familyCount{};
    for (auto lane : {selected.graphics, selected.compute, selected.copy}) {
      std::uint32_t index = 0;
      while (index < familyCount && infos[index].queueFamilyIndex != lane.family)
        ++index;
      auto &entry = infos[index];
      if (index == familyCount) {
        ++familyCount;
        entry.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        entry.queueFamilyIndex = lane.family;
        entry.pQueuePriorities = priorities;
      }
      entry.queueCount = std::max(entry.queueCount, lane.index + 1);
    }
    if (!gpuMemory_.Configure(descriptor.gpuMemory))
      return;
    if (gpuMemory_.Automatic()) {
      VkPhysicalDeviceIDProperties id{};
      id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
      VkPhysicalDeviceProperties2 properties{};
      properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
      properties.pNext = &id;
      if (deviceProperties.apiVersion >= VK_API_VERSION_1_1)
        vkGetPhysicalDeviceProperties2(physical_, &properties);
      gpuMemory_.Join(nexora::rhi::SharedGpuBudget(
          nexora::rhi::GpuAdapterKey::Vulkan(id.deviceUUID, id.deviceLUID, id.deviceLUIDValid)));
    }
    const bool wantClock = gpuTimingEnabled_ && timestampBits_ &&
                           ((computeTimestampBits_ && selected.compute != selected.graphics) ||
                            (copyTimestampBits_ && selected.copy != selected.graphics));
    const char *clock = nullptr;
    VkPhysicalDevicePerformanceQueryFeaturesKHR perf{};
    VkPhysicalDeviceHostQueryResetFeaturesEXT host{};
    bool profile = false;
    if ((gpuMemory_.Automatic() || gpuTimingEnabled_) &&
        deviceProperties.apiVersion >= VK_API_VERSION_1_1) {
      std::uint32_t extensionCount{};
      if (vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount, nullptr) ==
          VK_SUCCESS) {
        std::vector<VkExtensionProperties> available(extensionCount);
        if (vkEnumerateDeviceExtensionProperties(physical_, nullptr, &extensionCount,
                                                 available.data()) == VK_SUCCESS) {
          const auto has = [&](const char *name) {
            return std::ranges::any_of(available, [&](const auto &ext) {
              return std::strcmp(ext.extensionName, name) == 0;
            });
          };
          if (gpuTimingEnabled_ && has(VK_KHR_PERFORMANCE_QUERY_EXTENSION_NAME) &&
              has(VK_EXT_HOST_QUERY_RESET_EXTENSION_NAME)) {
            VkPhysicalDeviceFeatures2 features{};
            features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features.pNext = &perf;
            perf.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PERFORMANCE_QUERY_FEATURES_KHR;
            perf.pNext = &host;
            host.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES_EXT;
            vkGetPhysicalDeviceFeatures2(physical_, &features);
            perf.performanceCounterMultipleQueryPools = VK_FALSE;
            profile = perf.performanceCounterQueryPools && host.hostQueryReset &&
                      performance_.Select(instance_, physical_, queueFamily_);
          }
          if (wantClock)
            clock = nexora::rhi::detail::VulkanClockExtension(available);
          if (gpuMemory_.Automatic())
            for (const auto &extension : available)
              if (std::strcmp(extension.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0)
                budgetExtension_ = true;
        }
      }
    }
    RefreshBudget();
    const auto beforeDevice = gpuMemory_.Usage();
    const char *deviceExtensions[5] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    std::uint32_t enabledCount = 1;
    if (budgetExtension_)
      deviceExtensions[enabledCount++] = VK_EXT_MEMORY_BUDGET_EXTENSION_NAME;
    if (clock)
      deviceExtensions[enabledCount++] = clock;
    VkDeviceCreateInfo deviceCreate{};
    deviceCreate.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    VkPhysicalDeviceFeatures supported{}, enabled{};
    vkGetPhysicalDeviceFeatures(physical_, &supported);
    enabled.pipelineStatisticsQuery = gpuTimingEnabled_ && supported.pipelineStatisticsQuery;
    pipelineStats_ = enabled.pipelineStatisticsQuery;
    enabled.textureCompressionBC = supported.textureCompressionBC;
    bcTextures_ = enabled.textureCompressionBC;
    if (sparseFamily != UINT32_MAX && supported.sparseBinding && supported.sparseResidencyImage2D) {
      enabled.sparseBinding = enabled.sparseResidencyImage2D = VK_TRUE;
#if defined(NEXORA_SPARSE_TILE_SPIRV)
      enabled.fragmentStoresAndAtomics = supported.fragmentStoresAndAtomics;
#endif
      if (sparseFamily != queueFamily_ && sparseFamily != copyFamily_ &&
          sparseFamily != computeFamily_) {
        auto &entry = infos[familyCount];
        entry.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        entry.queueFamilyIndex = sparseFamily;
        entry.queueCount = 1;
        entry.pQueuePriorities = priorities;
      }
    }
    deviceCreate.pEnabledFeatures = &enabled;
    deviceCreate.queueCreateInfoCount = familyCount + (infos[familyCount].queueCount ? 1U : 0U);
    deviceCreate.pQueueCreateInfos = infos.data();
    if (profile) {
      deviceExtensions[enabledCount++] = VK_KHR_PERFORMANCE_QUERY_EXTENSION_NAME;
      deviceExtensions[enabledCount++] = VK_EXT_HOST_QUERY_RESET_EXTENSION_NAME;
      deviceCreate.pNext = &perf;
    }
    deviceCreate.enabledExtensionCount = enabledCount;
    deviceCreate.ppEnabledExtensionNames = deviceExtensions;
    auto created = vkCreateDevice(physical_, &deviceCreate, nullptr, &device_);
    if (created != VK_SUCCESS && profile) {
      profile = false;
      deviceCreate.pNext = nullptr;
      deviceCreate.enabledExtensionCount -= 2;
      created = vkCreateDevice(physical_, &deviceCreate, nullptr, &device_);
    }
    if (created == VK_ERROR_EXTENSION_NOT_PRESENT && clock) {
      --deviceCreate.enabledExtensionCount;
      clock = nullptr;
      created = vkCreateDevice(physical_, &deviceCreate, nullptr, &device_);
    }
    if (created != VK_SUCCESS && enabled.sparseBinding) {
      enabled.sparseBinding = enabled.sparseResidencyImage2D = VK_FALSE;
      deviceCreate.queueCreateInfoCount = familyCount;
      created = vkCreateDevice(physical_, &deviceCreate, nullptr, &device_);
    }
    if (created != VK_SUCCESS &&
        (selected.copy != selected.graphics || selected.compute != selected.graphics)) {
      if (clock) {
        --deviceCreate.enabledExtensionCount;
        clock = nullptr;
      }
      selected.copy = selected.compute = selected.graphics;
      copyFamily_ = computeFamily_ = queueFamily_;
      deviceCreate.queueCreateInfoCount = 1;
      infos[0].queueCount = 1;
      created = vkCreateDevice(physical_, &deviceCreate, nullptr, &device_);
    }
    calibratedTimestamps_ = clock != nullptr;
    if (!Initialized(created, "vkCreateDevice"))
      return;
    if (profile)
      performance_.Acquire(device_);
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
    if (enabled.sparseBinding)
      vkGetDeviceQueue(device_, sparseFamily, 0, &sparseQueue_);
    sparseAtlases_.Configure(descriptor.gpuMemory.sparseAtlases, !!sparseQueue_);
    tileAtomics_ = enabled.fragmentStoresAndAtomics && sparseAtlases_.Supported();
    VkCommandPoolCreateInfo poolCreate{};
    poolCreate.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolCreate.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolCreate.queueFamilyIndex = queueFamily_;
    if (!Initialized(vkCreateCommandPool(device_, &poolCreate, nullptr, &commandPool_),
                     "vkCreateCommandPool"))
      return;
    auto auxiliary = [&](detail::SurfaceQueue lane, VkCommandPool &pool, VkQueue &queue) {
      if (lane == selected.graphics)
        return;
      poolCreate.queueFamilyIndex = lane.family;
      if (vkCreateCommandPool(device_, &poolCreate, nullptr, &pool) == VK_SUCCESS)
        vkGetDeviceQueue(device_, lane.family, lane.index, &queue);
      else
        pool = VK_NULL_HANDLE;
    };
    auxiliary(selected.copy, copyPool_, copyQueue_);
    auxiliary(selected.compute, computePool_, computeQueue_);
#if defined(NEXORA_SCENE_SKIN_SPIRV)
    skinCompute_ = twoDComputeQueue_ || computeQueue_;
#endif
    gpuMemory_.Calibrate(false, beforeDevice, [&] { RefreshBudget(); });
    valid_ = Recreate();
  }
  ~VulkanSurface() override { static_cast<void>(DrainAndDestroy()); }
  std::thread::id RenderThread() const noexcept override { return thread_; }
  SurfaceStatus NotifyWindowExtent(std::uint32_t width, std::uint32_t height) noexcept override {
    pendingWidth_.store(width);
    pendingHeight_.store(height);
    dirty_.store(true);
    return width && height ? SurfaceStatus::Ready : SurfaceStatus::ZeroExtent;
  }
  SurfaceStatus Acquire() override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (destroyed_)
      return SurfaceStatus::SurfaceLost;
    if (!valid_)
      return gpuMemory_.Usage().refusals ? SurfaceStatus::BudgetExceeded
                                         : SurfaceStatus::Unsupported;
    if (acquired_)
      return SurfaceStatus::InvalidDescriptor;
    RefreshBudget();
    if (const auto recovery = gpuMemory_.Recover([&] {
          for (const auto &slot : frames_) {
            const auto status = vkGetFenceStatus(device_, slot.fence);
            if (status == VK_NOT_READY)
              return SurfaceStatus::BudgetExceeded;
            if (status != VK_SUCCESS)
              return SurfaceStatus::DeviceLost;
          }
          meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
          for (auto &slot : twoDLinearFrames_)
            DestroyTwoDLinearFrame(slot);
          for (auto &slot : frames_) {
            DestroyFrameRetirements(slot);
            DestroyUpload(slot);
            DestroySceneFrame(slot);
          }
          return SurfaceStatus::Ready;
        });
        recovery != SurfaceStatus::Ready)
      return recovery;
    if (dirty_.exchange(false)) {
      width_ = pendingWidth_.load();
      height_ = pendingHeight_.load();
      if (!width_ || !height_)
        return SurfaceStatus::ZeroExtent;
      if (!gpuMemory_.Images(width_, height_, requestedFrames_)) {
        dirty_.store(true);
        return SurfaceStatus::BudgetExceeded;
      }
      vkDeviceWaitIdle(device_);
      DestroySwapchain(true);
      const auto refusals = gpuMemory_.Usage().refusals;
      if (!Recreate()) {
        dirty_.store(true);
        return gpuMemory_.Usage().refusals != refusals ? SurfaceStatus::BudgetExceeded
                                                       : SurfaceStatus::OutOfDate;
      }
      ++diagnostics_.resizeGenerations;
      ++diagnostics_.surfaceRecoveries;
    }
    if (!width_ || !height_)
      return SurfaceStatus::ZeroExtent;
    if (!gpuMemory_.AdmitFrame())
      return SurfaceStatus::BudgetExceeded;
    frame_ = (frame_ + 1) % frames_.size();
    auto &frame = frames_[frame_];
    if (vkWaitForFences(device_, 1, &frame.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    CollectGpuTiming(frame);
    frame.visibility = {};
    frame.readback.Reset();
    CollectTwoDEffects(twoDLinearFrames_[frame_]);
    twoDLinearRecorded_ = false;
    const auto meshTime = meshResidency_.BeginFrame(
        gpuMemory_.Enabled(),
        [&]() {
          return std::all_of(frames_.begin(), frames_.end(), [&](const auto &slot) {
            return vkGetFenceStatus(device_, slot.fence) == VK_SUCCESS;
          });
        },
        WriteMesh);
    DestroyFrameRetirements(frame);
    ++diagnostics_.fenceWaits;
    if (imageReady_ && vkResetFences(device_, 1, &imageReady_) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    const auto result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, frame.available,
                                              imageReady_, &imageIndex_);
    diagnostics_.lastPlatformResult = result;
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
      return SurfaceStatus::OutOfDate;
    if (result == VK_ERROR_SURFACE_LOST_KHR)
      return SurfaceStatus::SurfaceLost;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
      return SurfaceStatus::DeviceLost;
    if (imageReady_) {
      // FIFO can return an image whose availability signal is still pending. Admit CPU work
      // only once that image is available, rather than queueing bursts behind future WSI waits
      // after a resource drain. The GPU semaphore dependency below is still required.
      if (vkWaitForFences(device_, 1, &imageReady_, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      ++diagnostics_.fenceWaits;
    }
    // Only reset the fence once we are committed to resubmitting on it below --
    // resetting it earlier and then bailing out on an acquire failure would leave
    // it permanently unsignaled, so the next Acquire() cycling back to this frame
    // slot would block forever in the vkWaitForFences call above.
    if (vkResetFences(device_, 1, &frame.fence) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    frame.copying = false;
    frame.sparseCopy = false;
    frame.skinDispatched = false;
    frame.computing = false;
    if (vkResetCommandBuffer(frame.commands, 0) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (frame.performance)
      performance_.Reset(device_, frame.performance);
    if (vkBeginCommandBuffer(frame.commands, &begin) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    if (frame.performance)
      vkCmdBeginQuery(frame.commands, frame.performance, 0, 0);
    if (frame.visibilityPool)
      vkCmdResetQueryPool(frame.commands, frame.visibilityPool, 0, Visibility::Limit);
    if (frame.timestamps) {
      vkCmdResetQueryPool(frame.commands, frame.timestamps, 0, 4);
      // A transfer-only family cannot reset queries. Prepare the opposite pair on
      // graphics for the next use of this fenced slot, even on frames without copies.
      vkCmdResetQueryPool(frame.commands, frame.timestamps, frame.copyQuery == 4 ? 6 : 4, 2);
      vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame.timestamps, 0);
    }
    if (frame.graphicsStats) {
      vkCmdResetQueryPool(frame.commands, frame.graphicsStats, 0, 1);
      vkCmdBeginQuery(frame.commands, frame.graphicsStats, 0, 0);
    }
    CompactTextures(frame, meshTime);
    VkImageMemoryBarrier toRender{};
    toRender.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toRender.srcAccessMask = 0;
    toRender.dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    toRender.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toRender.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    toRender.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toRender.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toRender.image = images_[imageIndex_];
    toRender.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &toRender);
    transferTarget_ = false;
    sceneRendered_ = false;
    sceneViews_.Reset();
    sceneViewSlot_ = 0;
    sceneOffscreen_ = sceneComposited_ = false;
    acquired_ = true;
    ++diagnostics_.acquiredFrames;
    sceneUi_.Begin(diagnostics_.acquiredFrames);
    if (result == VK_SUBOPTIMAL_KHR)
      dirty_.store(true);
    return SurfaceStatus::Ready;
  }
  void BeginTransferTarget() {
    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = images_[imageIndex_];
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(frames_[frame_].commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);
    transferTarget_ = true;
  }
  SurfaceStatus RecordPixels(std::span<const std::byte> pixels, std::uint32_t width,
                             std::uint32_t height) override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || sceneRendered_ || transferTarget_ || frames_[frame_].uiFramebuffer ||
        width != width_ || height != height_ ||
        pixels.size() != static_cast<std::size_t>(width) * height * 4U)
      return SurfaceStatus::InvalidDescriptor;
    auto &frame = frames_[frame_];
    BeginTransferTarget();
    if (frame.upload)
      vkDestroyBuffer(device_, frame.upload, nullptr);
    if (frame.uploadMemory)
      FreeMemory(device_, frame.uploadMemory, nullptr);
    frame.upload = VK_NULL_HANDLE;
    frame.uploadMemory = VK_NULL_HANDLE;
    VkBufferCreateInfo bufferCreate{};
    bufferCreate.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferCreate.size = pixels.size();
    bufferCreate.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bufferCreate.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device_, &bufferCreate, nullptr, &frame.upload) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, frame.upload, &requirements);
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physical_, &properties);
    std::uint32_t memoryType = properties.memoryTypeCount;
    for (std::uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
      const auto flags = properties.memoryTypes[index].propertyFlags;
      if ((requirements.memoryTypeBits & (1U << index)) &&
          (flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
              (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
        memoryType = index;
        break;
      }
    }
    if (memoryType == properties.memoryTypeCount)
      return SurfaceStatus::Unsupported;
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex = memoryType;
    if (AllocateMemory(device_, &allocate, nullptr, &frame.uploadMemory) != VK_SUCCESS ||
        vkBindBufferMemory(device_, frame.upload, frame.uploadMemory, 0) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    std::vector<std::byte> converted;
    if (swapchainFormat_ == VK_FORMAT_B8G8R8A8_UNORM ||
        swapchainFormat_ == VK_FORMAT_B8G8R8A8_SRGB) {
      converted.assign(pixels.begin(), pixels.end());
      for (std::size_t offset = 0; offset < converted.size(); offset += 4)
        std::swap(converted[offset], converted[offset + 2]);
      pixels = converted;
    }
    void *mapped = nullptr;
    if (vkMapMemory(device_, frame.uploadMemory, 0, pixels.size(), 0, &mapped) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    std::memcpy(mapped, pixels.data(), pixels.size());
    vkUnmapMemory(device_, frame.uploadMemory);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(frame.commands, frame.upload, images_[imageIndex_],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    return SurfaceStatus::Ready;
  }
  SurfaceStatus RecordScene(const SceneDrawData &data) override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (srgbUiOutput_)
      return SurfaceStatus::Unsupported;
    if (!acquired_ || !scenePipeline_ || transferTarget_ || data.vertices.empty() ||
        data.indices.empty() || data.vertices.size() > 65535 || data.indices.size() > 1048576 ||
        data.indices.size() % 3 != 0)
      return SurfaceStatus::InvalidDescriptor;
    if (data.sampledByUi && (!data.offscreen || data.hdr))
      return SurfaceStatus::InvalidDescriptor;
    if ((data.hdr && (!sceneHdrPipeline_ || !tonePipeline_)) || (data.shadow && !shadowPipeline_))
      return SurfaceStatus::Unsupported;
    const auto viewport = ResolveSceneViewport(data.viewport, width_, height_);
    const bool afterUi = frames_[frame_].uiFramebuffer != VK_NULL_HANDLE;
    if (!viewport || !sceneViews_.CanSubmit(data, width_, height_, afterUi) ||
        (afterUi && (data.offscreen || (data.viewport.x == 0 && data.viewport.y == 0 &&
                                        data.viewport.width == 0 && data.viewport.height == 0))) ||
        (data.offscreen && (data.viewport.x != 0 || data.viewport.y != 0 ||
                            data.viewport.width != 0 || data.viewport.height != 0)))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto index : data.indices)
      if (index >= data.vertices.size())
        return SurfaceStatus::InvalidDescriptor;
    // PBR validation below checks positions, normals, UVs and tangents together.
    if (!data.pbr)
      for (const auto &vertex : data.vertices) {
        for (const auto value : vertex.position)
          if (!std::isfinite(value))
            return SurfaceStatus::InvalidDescriptor;
        for (const auto value : vertex.normal)
          if (!std::isfinite(value))
            return SurfaceStatus::InvalidDescriptor;
      }
    for (const auto value : data.model_view_projection)
      if (!std::isfinite(value))
        return SurfaceStatus::InvalidDescriptor;
    for (const auto value : data.light_direction)
      if (!std::isfinite(value))
        return SurfaceStatus::InvalidDescriptor;
    for (const auto value : data.light_color)
      if (!std::isfinite(value))
        return SurfaceStatus::InvalidDescriptor;
    for (const auto value : data.base_color)
      if (!std::isfinite(value))
        return SurfaceStatus::InvalidDescriptor;
    if (data.light_direction[0] == 0 && data.light_direction[1] == 0 &&
        data.light_direction[2] == 0)
      return SurfaceStatus::InvalidDescriptor;
    if (data.instances.size() > 4096 ||
        !ValidateSceneMeshBatches(data.batches, data.indices.size(),
                                  std::max<std::size_t>(data.instances.size(), 1)))
      return SurfaceStatus::InvalidDescriptor;
    const auto packedInstances = PackSceneInstances(data.instances);
    if (!packedInstances)
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateSceneMaterials(data.materials, data.batches) || !ValidatePbrData(data))
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateEnvironmentResidency(data, [&](std::uint64_t id) {
          const auto found = linearSceneTextures_.find(id);
          return found == linearSceneTextures_.end() ? 0U : found->second.mipLevels;
        }))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : data.linearTextureUploads)
      if (sceneTextures_.contains(upload.textureId))
        return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : data.textureUploads)
      if (linearSceneTextures_.contains(upload.textureId))
        return SurfaceStatus::InvalidDescriptor;
    if (data.textureUploads.size() > 16)
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : data.textureUploads)
      if (upload.textureId == 0 || upload.textureId >= UINT64_MAX - 1 || upload.width == 0 ||
          upload.height == 0 || upload.width > 1024 || upload.height > 1024 ||
          upload.rowPitch != upload.width * 4U ||
          upload.pixels.size() != static_cast<std::size_t>(upload.rowPitch) * upload.height)
        return SurfaceStatus::InvalidDescriptor;
    if (data.textureId >= UINT64_MAX - 1)
      return SurfaceStatus::InvalidDescriptor;
    const auto textureId = data.textureId ? data.textureId : UINT64_MAX;
    if (data.textureId && !sceneTextures_.contains(textureId) &&
        std::none_of(data.textureUploads.begin(), data.textureUploads.end(),
                     [textureId](const auto &upload) { return upload.textureId == textureId; }))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &material : data.materials)
      if (material.textureId && !sceneTextures_.contains(material.textureId) &&
          std::none_of(
              data.textureUploads.begin(), data.textureUploads.end(),
              [&material](const auto &upload) { return upload.textureId == material.textureId; }))
        return SurfaceStatus::InvalidDescriptor;
    if (data.pbr) {
      VkFormatProperties formatProperties{};
      vkGetPhysicalDeviceFormatProperties(physical_, VK_FORMAT_R16G16B16A16_SFLOAT,
                                          &formatProperties);
      constexpr VkFormatFeatureFlags required =
          VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
      if ((formatProperties.optimalTilingFeatures & required) != required)
        return SurfaceStatus::Unsupported;
      if (std::any_of(data.materials.begin(), data.materials.end(),
                      [](const auto &material) { return material.opacity < 1; }) &&
          !sceneHdrBlendPipeline_)
        return SurfaceStatus::Unsupported;
      if (!scenePbrPipeline_)
        return SurfaceStatus::Unsupported;
      for (const auto &material : data.materials)
        for (const auto id :
             {material.normalTextureId, material.ormTextureId, material.emissionTextureId})
          if (id && !sceneTextures_.contains(id) &&
              std::none_of(data.textureUploads.begin(), data.textureUploads.end(),
                           [id](const auto &upload) { return upload.textureId == id; }))
            return SurfaceStatus::InvalidDescriptor;
    }
    const bool needsWhite =
        data.pbr || textureId == UINT64_MAX ||
        std::any_of(data.materials.begin(), data.materials.end(),
                    [](const auto &material) { return material.textureId == 0; });
    // PBR validation already checks every UV component.
    if (!data.pbr)
      for (const auto &vertex : data.vertices)
        for (const auto value : vertex.uv)
          if (!std::isfinite(value))
            return SurfaceStatus::InvalidDescriptor;
    const SceneInstance identity{};
    const auto instances =
        data.instances.empty() ? std::span<const SceneInstance>(&identity, 1) : data.instances;
    const auto instanceBytes =
        std::as_bytes(std::span<const SceneInstanceUpload>(*packedInstances));
    sceneViewSlot_ = sceneViews_.Count();
    auto &frame = frames_[frame_];
    std::size_t additional = needsWhite && !sceneTextures_.contains(UINT64_MAX) ? 1 : 0;
    if (data.pbr && !sceneTextures_.contains(UINT64_MAX - 1))
      ++additional;
    for (std::size_t i = 0; i < data.textureUploads.size(); ++i) {
      const auto id = data.textureUploads[i].textureId;
      for (std::size_t j = 0; j < i; ++j)
        if (data.textureUploads[j].textureId == id)
          return SurfaceStatus::InvalidDescriptor;
      additional += sceneTextures_.contains(id) ? 0 : 1;
    }
    if (sceneTextures_.size() + additional > 64)
      return SurfaceStatus::Unsupported;
    std::size_t additionalLinear = data.pbr && !linearSceneTextures_.contains(UINT64_MAX) ? 1 : 0;
    for (const auto &upload : data.linearTextureUploads)
      additionalLinear += linearSceneTextures_.contains(upload.textureId) ? 0 : 1;
    if (linearSceneTextures_.size() + additionalLinear > 16)
      return SurfaceStatus::Unsupported;
    for (const auto &upload : data.linearTextureUploads)
      if (!linearSceneTextures_.contains(upload.textureId) &&
          !UploadUiTexture(
              frame,
              {upload.textureId, upload.width, upload.height, upload.width * 8, upload.pixels},
              true, upload.mipLevels, true))
        return SurfaceStatus::DeviceLost;
    const std::array<std::byte, 8> blackEnvironment{};
    if (data.pbr && !linearSceneTextures_.contains(UINT64_MAX) &&
        !UploadUiTexture(frame, {UINT64_MAX, 1, 1, 8, blackEnvironment}, true, 1, true))
      return SurfaceStatus::DeviceLost;
    for (const auto &upload : data.textureUploads)
      if (!sceneTextures_.contains(upload.textureId)) {
        const auto mips =
            BuildSceneTextureMipmaps(upload, ResolveSceneMipSemantic(data, upload.textureId));
        if (!UploadUiTexture(frame, mips.Upload(upload), true, mips.levels))
          return SurfaceStatus::DeviceLost;
      }
    const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                         std::byte{255}};
    if (needsWhite && !sceneTextures_.contains(UINT64_MAX) &&
        !UploadUiTexture(frame, {UINT64_MAX, 1, 1, 4, white}, true))
      return SurfaceStatus::DeviceLost;
    const std::array<std::byte, 4> flatNormal{std::byte{128}, std::byte{128}, std::byte{255},
                                              std::byte{255}};
    if (data.pbr && !sceneTextures_.contains(UINT64_MAX - 1) &&
        !UploadUiTexture(frame, {UINT64_MAX - 1, 1, 1, 4, flatNormal}, true))
      return SurfaceStatus::DeviceLost;
    // Acquire has waited this slot's fence. Reuse only complete compatible offscreen targets;
    // direct draws depend on the acquired swapchain image and retain the recreate path.
    const bool refraction = HasSceneRefraction(data);
    const bool reflection = data.planarReflection.has_value();
    const auto shadowResolution = data.shadow ? data.shadow->resolution : 0U;
    const bool reuseTargets = data.offscreen && Scene(frame).sceneTargetsReusable &&
                              Scene(frame).sceneTargetsHdr == data.hdr &&
                              Scene(frame).sceneTargetsWidth == width_ &&
                              Scene(frame).sceneTargetsHeight == height_ &&
                              Scene(frame).sceneTargetsShadowResolution == shadowResolution &&
                              Scene(frame).sceneTargetsReflection == reflection &&
                              Scene(frame).sceneTargetsRefraction == refraction;
    if (reuseTargets)
      DestroySceneBindings(frame);
    else
      DestroySceneTargets(frame);
    const auto vertexBytes = std::as_bytes(data.vertices);
    const auto indexBytes = std::as_bytes(data.indices);
    const bool residentGeometry = PrepareMeshResidency(frame, data);
    const auto instanceOffset =
        residentGeometry ? 0 : (vertexBytes.size() + indexBytes.size() + 3) & ~std::size_t{3};
    VkPhysicalDeviceProperties deviceProperties{};
    vkGetPhysicalDeviceProperties(physical_, &deviceProperties);
    const auto alignment =
        std::max<VkDeviceSize>(deviceProperties.limits.minUniformBufferOffsetAlignment, 16);
    const auto materialStride = (sizeof(PbrMaterialUpload) + alignment - 1) & ~(alignment - 1);
    const auto materialOffset =
        (instanceOffset + instanceBytes.size() + alignment - 1) & ~(alignment - 1);
    const auto materialCount = std::max<std::size_t>(data.materials.size(), 1);
    const auto toneOffset = data.pbr ? materialOffset + materialCount * materialStride
                                     : instanceOffset + instanceBytes.size();
    const auto baseBytes = toneOffset + (data.hdr ? sizeof(toneVertices) : 0);
    const bool skin = !data.skinPalette.empty();
    const auto weightOffset = (baseBytes + 15) & ~VkDeviceSize{15};
    const auto paletteOffset = weightOffset + data.skinWeights.size_bytes();
    const auto bytes = skin ? paletteOffset + data.skinPalette.size_bytes() : baseBytes;
    const auto geometryBytes = vertexBytes.size() + indexBytes.size();
    const bool reuseGeometry = !skin && !residentGeometry && Scene(frame).sceneUpload &&
                               Scene(frame).sceneCapacity >= bytes &&
                               Scene(frame).sceneGeometry.Matches(vertexBytes, indexBytes);
    // Stage a bounded owning key before any replacement. A GPU grow invalidates its old key;
    // the candidate survives that invalidation and is published only after the geometry write.
    detail::SceneGeometryUploadKey::Candidate geometryCandidate;
    if (!skin && !residentGeometry && !reuseGeometry) {
      geometryCandidate = detail::SceneGeometryUploadKey::Capture(vertexBytes, indexBytes);
      if (!geometryCandidate)
        return SurfaceStatus::DeviceLost;
    }
    Scene(frame).toneVertexOffset = toneOffset;
    const auto uploadStatus = EnsureSceneUpload(frame, bytes);
    if (uploadStatus != SurfaceStatus::Ready)
      return uploadStatus;
    void *mapped{};
    if (vkMapMemory(device_, Scene(frame).sceneMemory, 0, bytes, 0, &mapped) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    if (skin) {
      auto *dst = static_cast<std::byte *>(mapped);
      std::memcpy(dst, vertexBytes.data(), vertexBytes.size());
      std::memcpy(dst + vertexBytes.size(), indexBytes.data(), indexBytes.size());
      std::memcpy(dst + weightOffset, data.skinWeights.data(), data.skinWeights.size_bytes());
      std::memcpy(dst + paletteOffset, data.skinPalette.data(), data.skinPalette.size_bytes());
    } else if (!residentGeometry && !reuseGeometry)
      std::memcpy(mapped, geometryCandidate.payload.get(), geometryBytes);
    std::memcpy(static_cast<std::byte *>(mapped) + instanceOffset, instanceBytes.data(),
                instanceBytes.size());
    if (data.pbr) {
      for (std::size_t slot = 0; slot < materialCount; ++slot) {
        const auto material = ResolveSceneMaterial(data, slot);
        const auto parameters = PackPbrMaterial(data, material,
                                                swapchainFormat_ != VK_FORMAT_B8G8R8A8_SRGB &&
                                                    swapchainFormat_ != VK_FORMAT_R8G8B8A8_SRGB,
                                                true, width_, height_);
        std::memcpy(static_cast<std::byte *>(mapped) + materialOffset + slot * materialStride,
                    parameters.data(), sizeof(parameters));
      }
    }
    if (data.hdr)
      std::memcpy(static_cast<std::byte *>(mapped) + toneOffset, toneVertices.data(),
                  sizeof(toneVertices));
    vkUnmapMemory(device_, Scene(frame).sceneMemory);
    auto &geometryCache = diagnostics_.sceneGeometryUploadCache;
    if (skin || residentGeometry)
      Scene(frame).sceneGeometry.Clear(geometryCache);
    else if (reuseGeometry)
      detail::SceneGeometryUploadKey::RecordHit(geometryCache);
    else
      Scene(frame).sceneGeometry.Commit(std::move(geometryCandidate), geometryCache);
    if (data.shadow && !reuseTargets) {
      const auto status = CreateShadowTargets(frame, data.shadow->resolution);
      if (status != SurfaceStatus::Ready)
        return status;
    }
    if (reflection && !CreateRefractionTarget(frame, true))
      return SurfaceStatus::DeviceLost;
    if (refraction && !CreateRefractionTarget(frame))
      return SurfaceStatus::DeviceLost;
    if (data.pbr) {
      Scene(frame).pbrDescriptors.resize(materialCount);
      std::vector<VkDescriptorSetLayout> layouts(materialCount, pbrMaterialLayout_);
      const VkDescriptorSetAllocateInfo allocate{
          VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pbrMaterialPool_,
          static_cast<std::uint32_t>(materialCount), layouts.data()};
      if (vkAllocateDescriptorSets(device_, &allocate, Scene(frame).pbrDescriptors.data()) !=
          VK_SUCCESS) {
        Scene(frame).pbrDescriptors.clear();
        return SurfaceStatus::DeviceLost;
      }
      for (std::size_t slot = 0; slot < materialCount; ++slot) {
        const auto material = ResolveSceneMaterial(data, slot);
        const std::array ids{material.textureId ? material.textureId : UINT64_MAX,
                             material.normalTextureId ? material.normalTextureId : UINT64_MAX - 1,
                             material.ormTextureId ? material.ormTextureId : UINT64_MAX,
                             material.emissionTextureId ? material.emissionTextureId : UINT64_MAX};
        std::array<VkDescriptorImageInfo, 9> images{};
        std::array<VkWriteDescriptorSet, 10> writes{};
        for (std::uint32_t map = 0; map < 4; ++map) {
          const auto &texture = sceneTextures_.at(ids[map]);
          images[map] = {uiSampler_, (map == 0 || map == 3) ? texture.srgbView : texture.view,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
          writes[map] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                         nullptr,
                         Scene(frame).pbrDescriptors[slot],
                         map,
                         0,
                         1,
                         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                         &images[map],
                         nullptr,
                         nullptr};
        }
        const std::array environmentIds{
            data.environment ? data.environment->diffuseTextureId : UINT64_MAX,
            data.environment ? data.environment->specularTextureId : UINT64_MAX,
            data.environment ? data.environment->brdfTextureId : UINT64_MAX};
        for (std::uint32_t map = 0; map < 3; ++map) {
          images[4 + map] = {map == 2 ? uiSampler_ : environmentSampler_,
                             linearSceneTextures_.at(environmentIds[map]).view,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
          writes[5 + map] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                             nullptr,
                             Scene(frame).pbrDescriptors[slot],
                             5 + map,
                             0,
                             1,
                             VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                             &images[4 + map],
                             nullptr,
                             nullptr};
        }
        images[7] = {shadowSampler_,
                     data.shadow ? Scene(frame).shadowColorView
                                 : linearSceneTextures_.at(UINT64_MAX).view,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        writes[8] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                     nullptr,
                     Scene(frame).pbrDescriptors[slot],
                     8,
                     0,
                     1,
                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                     &images[7],
                     nullptr,
                     nullptr};
        images[8] = {uiSampler_,
                     reflection && material.reflectionRole == SceneReflectionRole::Receiver
                         ? Scene(frame).reflectionView
                         : (refraction ? Scene(frame).refractionView
                                       : linearSceneTextures_.at(UINT64_MAX).view),
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        writes[9] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                     nullptr,
                     Scene(frame).pbrDescriptors[slot],
                     9,
                     0,
                     1,
                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                     &images[8],
                     nullptr,
                     nullptr};
        const VkDescriptorBufferInfo info{Scene(frame).sceneUpload,
                                          materialOffset + slot * materialStride,
                                          sizeof(PbrMaterialUpload)};
        writes[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                     nullptr,
                     Scene(frame).pbrDescriptors[slot],
                     4,
                     0,
                     1,
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                     nullptr,
                     &info,
                     nullptr};
        vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()), writes.data(), 0,
                               nullptr);
      }
    }
    if (!reuseTargets) {
      VkImageCreateInfo image{};
      image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
      image.imageType = VK_IMAGE_TYPE_2D;
      image.format = VK_FORMAT_D32_SFLOAT;
      image.extent = {width_, height_, 1};
      image.mipLevels = image.arrayLayers = 1;
      image.samples = VK_SAMPLE_COUNT_1_BIT;
      image.tiling = VK_IMAGE_TILING_OPTIMAL;
      image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
      if (vkCreateImage(device_, &image, nullptr, &Scene(frame).sceneDepth) != VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      VkMemoryRequirements requirements{};
      vkGetImageMemoryRequirements(device_, Scene(frame).sceneDepth, &requirements);
      const auto depthMemory =
          FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
      if (depthMemory == UINT32_MAX)
        return SurfaceStatus::Unsupported;
      VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                    requirements.size, depthMemory};
      if (AllocateMemory(device_, &allocate, nullptr, &Scene(frame).sceneDepthMemory) !=
              VK_SUCCESS ||
          vkBindImageMemory(device_, Scene(frame).sceneDepth, Scene(frame).sceneDepthMemory, 0) !=
              VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      VkImageViewCreateInfo view{};
      view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      view.image = Scene(frame).sceneDepth;
      view.viewType = VK_IMAGE_VIEW_TYPE_2D;
      view.format = VK_FORMAT_D32_SFLOAT;
      view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
      if (vkCreateImageView(device_, &view, nullptr, &Scene(frame).sceneDepthView) != VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      if (data.offscreen) {
        image.format = data.hdr ? VK_FORMAT_R16G16B16A16_SFLOAT : swapchainFormat_;
        image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                      VK_IMAGE_USAGE_SAMPLED_BIT;
        if (vkCreateImage(device_, &image, nullptr, &Scene(frame).sceneColor) != VK_SUCCESS)
          return SurfaceStatus::DeviceLost;
        vkGetImageMemoryRequirements(device_, Scene(frame).sceneColor, &requirements);
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex =
            FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocate.memoryTypeIndex == UINT32_MAX)
          return SurfaceStatus::Unsupported;
        if (AllocateMemory(device_, &allocate, nullptr, &Scene(frame).sceneColorMemory) !=
                VK_SUCCESS ||
            vkBindImageMemory(device_, Scene(frame).sceneColor, Scene(frame).sceneColorMemory, 0) !=
                VK_SUCCESS)
          return SurfaceStatus::DeviceLost;
        view.image = Scene(frame).sceneColor;
        view.format = image.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device_, &view, nullptr, &Scene(frame).sceneColorView) != VK_SUCCESS)
          return SurfaceStatus::DeviceLost;
      }
      const VkImageView attachments[] = {data.offscreen ? Scene(frame).sceneColorView
                                                        : imageViews_[imageIndex_],
                                         Scene(frame).sceneDepthView};
      VkFramebufferCreateInfo framebuffer{};
      framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
      framebuffer.renderPass =
          data.hdr ? sceneHdrRenderPass_ : (afterUi ? sceneOverlayRenderPass_ : sceneRenderPass_);
      framebuffer.attachmentCount = 2;
      framebuffer.pAttachments = attachments;
      framebuffer.width = width_;
      framebuffer.height = height_;
      framebuffer.layers = 1;
      if (vkCreateFramebuffer(device_, &framebuffer, nullptr, &Scene(frame).sceneFramebuffer) !=
          VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      if (reflection) {
        const VkImageView reflectedAttachments[]{Scene(frame).reflectionView,
                                                 Scene(frame).sceneDepthView};
        framebuffer.pAttachments = reflectedAttachments;
        if (vkCreateFramebuffer(device_, &framebuffer, nullptr,
                                &Scene(frame).reflectionFramebuffer) != VK_SUCCESS)
          return SurfaceStatus::DeviceLost;
      }
    }
    // Discarding contents does not remove the previous device accesses. A reused color image
    // may have been sampled, copied or left as an attachment if CompositeScene was omitted.
    if (data.offscreen) {
      VkImageMemoryBarrier color{};
      color.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      color.srcAccessMask = reuseTargets ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                                               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                         : 0;
      color.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      color.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      color.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      color.srcQueueFamilyIndex = color.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      color.image = Scene(frame).sceneColor;
      color.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      const auto previousStages = reuseTargets ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                                     VK_PIPELINE_STAGE_TRANSFER_BIT |
                                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                               : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
      vkCmdPipelineBarrier(frame.commands, previousStages,
                           VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr,
                           1, &color);
    }
    Scene(frame).sceneTargetsReusable = data.offscreen;
    Scene(frame).sceneTargetsHdr = data.hdr;
    Scene(frame).sceneTargetsWidth = width_;
    Scene(frame).sceneTargetsHeight = height_;
    Scene(frame).sceneTargetsShadowResolution = shadowResolution;
    Scene(frame).sceneTargetsReflection = reflection;
    Scene(frame).sceneTargetsRefraction = refraction;
    std::array<VkClearValue, 2> clears{};
    clears[0].color = {{0.025F, 0.045F, 0.09F, data.hdr ? 65504.0F : 1.0F}};
    clears[1].depthStencil = {1.0F, 0};
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass =
        data.hdr ? sceneHdrRenderPass_ : (afterUi ? sceneOverlayRenderPass_ : sceneRenderPass_);
    begin.framebuffer =
        reflection ? Scene(frame).reflectionFramebuffer : Scene(frame).sceneFramebuffer;
    begin.renderArea.extent = {width_, height_};
    begin.clearValueCount = 2;
    begin.pClearValues = clears.data();
    if (skin && !RecordSkin(frame, bytes, vertexBytes.size(),
                            {static_cast<std::uint32_t>(data.vertices.size()),
                             static_cast<std::uint32_t>(weightOffset / 4),
                             static_cast<std::uint32_t>(paletteOffset / 4)}))
      return SurfaceStatus::DeviceLost;
    if (data.shadow)
      RecordShadow(frame, data, instances, instanceOffset, vertexBytes.size(), reuseTargets);
    vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                      data.hdr ? sceneHdrPipeline_
                               : (data.pbr ? scenePbrPipeline_ : scenePipeline_));
    const VkViewport nativeViewport{static_cast<float>(viewport->x),
                                    static_cast<float>(viewport->y),
                                    static_cast<float>(viewport->width),
                                    static_cast<float>(viewport->height),
                                    0,
                                    1};
    const VkRect2D scissor{
        {static_cast<std::int32_t>(viewport->x), static_cast<std::int32_t>(viewport->y)},
        {viewport->width, viewport->height}};
    vkCmdSetViewport(frame.commands, 0, 1, &nativeViewport);
    vkCmdSetScissor(frame.commands, 0, 1, &scissor);
    std::array<float, 28> constants{};
    std::copy(std::begin(data.model_view_projection), std::end(data.model_view_projection),
              constants.begin());
    std::copy(std::begin(data.light_direction), std::end(data.light_direction),
              constants.begin() + 16);
    std::copy(std::begin(data.light_color), std::end(data.light_color), constants.begin() + 20);
    std::copy(std::begin(data.base_color), std::end(data.base_color), constants.begin() + 24);
    const SceneMeshBatch whole{0, static_cast<std::uint32_t>(data.indices.size()), 0,
                               static_cast<std::uint32_t>(instances.size()), 0};
    const auto batches =
        data.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : data.batches;
    // Mirror color has its own depth-tested pass. Reuse depth only after the mirror is complete.
    for (unsigned scenePass = 0; scenePass < (reflection ? 2U : 1U); ++scenePass) {
      const bool mirrorPass = reflection && scenePass == 0;
      if (scenePass == 1) {
        FinishReflection(frame);
        begin.renderPass = sceneHdrRenderPass_;
        begin.framebuffer = Scene(frame).sceneFramebuffer;
        vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
      }
      for (unsigned phase = 0; phase < 2; ++phase) {
        if (phase == 1 && refraction) {
          vkCmdEndRenderPass(frame.commands);
          CaptureRefraction(frame,
                            mirrorPass ? Scene(frame).reflectionColor : Scene(frame).sceneColor);
          begin.renderPass = sceneHdrLoadRenderPass_;
          vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
        }
        std::optional<std::uint32_t> boundMaterial;
        for (const auto &batch : batches) {
          const auto material = ResolveSceneMaterial(data, batch.materialIndex);
          const bool transparent = material.opacity < 1;
          if (material.opacity == 0 || transparent != (phase == 1) ||
              (material.reflectionRole == SceneReflectionRole::ReflectedGeometry) != mirrorPass)
            continue;
          if (boundMaterial != batch.materialIndex) {
            vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              transparent
                                  ? sceneHdrBlendPipeline_
                                  : (data.hdr ? sceneHdrPipeline_
                                              : (data.pbr ? scenePbrPipeline_ : scenePipeline_)));
            const bool refractive =
                material.refractionIndex > 1 && material.refractionThickness > 0;
            const float backgroundCoverage = refractive ? 0 : 1 - material.opacity;
            const float coverage[]{backgroundCoverage * material.transparencyTint[0],
                                   backgroundCoverage * material.transparencyTint[1],
                                   backgroundCoverage * material.transparencyTint[2], 1};
            vkCmdSetBlendConstants(frame.commands, coverage);

            std::copy(material.baseColor.begin(), material.baseColor.end(), constants.begin() + 24);
            const auto pipelineLayout = data.pbr ? scenePbrPipelineLayout_ : scenePipelineLayout_;
            const auto stages = data.pbr ? VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
                                         : VK_SHADER_STAGE_VERTEX_BIT;
            vkCmdPushConstants(frame.commands, pipelineLayout, stages, 0, sizeof(constants),
                               constants.data());
            const auto id = material.textureId ? material.textureId : UINT64_MAX;
            const auto descriptor = data.pbr ? Scene(frame).pbrDescriptors[batch.materialIndex]
                                             : sceneTextures_.at(id).descriptor;
            vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout,
                                    0, 1, &descriptor, 0, nullptr);
            boundMaterial = batch.materialIndex;
          }
          const auto firstIndex = BindSceneMesh(frame, batch, &batch - batches.data(),
                                                vertexBytes.size(), instanceOffset);
          vkCmdDrawIndexed(frame.commands, batch.indexCount, batch.instanceCount, firstIndex, 0,
                           batch.firstInstance);
        }
      }
      vkCmdEndRenderPass(frame.commands);
    }
    if (data.sampledByUi) {
      const VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                   nullptr, uiDescriptorPool_, 1,
                                                   &uiDescriptorLayout_};
      if (vkAllocateDescriptorSets(device_, &allocation, &Scene(frame).toneDescriptor) !=
          VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
      const VkDescriptorImageInfo image{uiSampler_, Scene(frame).sceneColorView,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      const VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                       nullptr,
                                       Scene(frame).toneDescriptor,
                                       0,
                                       0,
                                       1,
                                       VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                       &image,
                                       nullptr,
                                       nullptr};
      vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
      if (!sceneUi_.Publish(sceneViewSlot_))
        return SurfaceStatus::Unsupported;
    }
    static_cast<void>(sceneViews_.Commit(data, width_, height_, afterUi));
    sceneRendered_ = true;
    sceneOffscreen_ = data.offscreen;
    sceneHdr_ = data.hdr;
    sceneExposure_ = data.exposure;
    sceneBloom_ = data.bloom.value_or(SceneBloom{0, 1, 12});
    sceneColorGrade_ = data.colorGrade.value_or(SceneColorGrade{});
    sceneDepthOfField_ = data.depthOfField.value_or(SceneDepthOfField{10, 0, 12});
    sceneAntiAliasing_ = data.postProcessAntiAliasing;
    sceneOcclusion_ = data.screenSpaceOcclusion.value_or(SceneScreenSpaceOcclusion{0});
    diagnostics_.sceneOffscreenDrawCalls += data.offscreen ? 1 : 0;
    ++diagnostics_.sceneDrawCalls;
    diagnostics_.sceneInstances += instances.size();
    return SurfaceStatus::Ready;
  }
  SurfaceStatus RecordComposite() override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || !sceneRendered_ || !sceneOffscreen_ || sceneComposited_ || transferTarget_ ||
        frames_[frame_].uiFramebuffer)
      return SurfaceStatus::InvalidDescriptor;
    auto &frame = frames_[frame_];
    if (sceneHdr_)
      return CompositeHdr(frame);
    VkImageMemoryBarrier barriers[2]{};
    for (auto &barrier : barriers) {
      barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    }
    barriers[0].image = Scene(frame).sceneColor;
    barriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barriers[1].image = images_[imageIndex_];
    barriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers);
    VkImageCopy copy{};
    copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {width_, height_, 1};
    vkCmdCopyImage(frame.commands, Scene(frame).sceneColor, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   images_[imageIndex_], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barriers[1].dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &barriers[1]);
    sceneComposited_ = true;
    ++diagnostics_.sceneComposites;
    return SurfaceStatus::Ready;
  }
  std::optional<SceneTextureReference> SceneTexture() const noexcept override {
    if (!OnThread() || !acquired_ || !sceneOffscreen_ || sceneHdr_ || sceneComposited_ ||
        frames_[frame_].uiFramebuffer)
      return {};
    return sceneUi_.Reference();
  }
  SurfaceStatus RecordUi(const UiDrawData &drawData) override {
#if !defined(NEXORA_HAS_NATIVE_UI_SHADERS)
    (void)drawData;
    return SurfaceStatus::Unsupported;
#else
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || transferTarget_ || frames_[frame_].uiFramebuffer ||
        drawData.vertices.empty() || drawData.indices.empty())
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateSpriteInstances(drawData))
      return SurfaceStatus::InvalidDescriptor;
    const auto scenePlan = sceneUi_.Validate(drawData, width_, height_);
    if (!scenePlan.valid || ((sceneOffscreen_ && !sceneComposited_) && !scenePlan.sampled) ||
        (scenePlan.sampled && (!sceneOffscreen_ || sceneHdr_ || sceneComposited_)))
      return SurfaceStatus::InvalidDescriptor;
    if (!twoDLinearRecorded_)
      DestroyTwoDLinearFrame(twoDLinearFrames_[frame_]);
    auto &frame = frames_[frame_];
    for (const auto &upload : drawData.textureUploads) {
      const auto previous = uiTextures_.find(upload.textureId);
      if (previous != uiTextures_.end() && previous->second.immutable &&
          (!upload.immutable || previous->second.width != upload.width ||
           previous->second.height != upload.height || previous->second.nearest != upload.nearest))
        return SurfaceStatus::InvalidDescriptor;
    }
    if (!PrepareSparseAtlases({drawData, {}}))
      return SurfaceStatus::DeviceLost;
    for (const auto &upload : drawData.textureUploads)
      if (!UploadUiTexture(frame, upload))
        return SurfaceStatus::DeviceLost;
    if (!SpriteMaskTexturesAvailable(drawData.commands))
      return SurfaceStatus::InvalidDescriptor;
    auto *maskPass = CreateSpriteMaskPass(frame, drawData.commands);
    if (!maskPass)
      return SurfaceStatus::DeviceLost;
    const auto vertexBytes = std::as_bytes(drawData.vertices);
    const auto instanceBytes = std::as_bytes(drawData.spriteInstances);
    const auto instanceOffset =
        (vertexBytes.size() + drawData.indices.size() + 3U) & ~std::size_t(3);
    const auto required = instanceOffset + instanceBytes.size();
    if (!EnsureUiUpload(frame, required))
      return SurfaceStatus::DeviceLost;
    void *mapped = nullptr;
    if (vkMapMemory(device_, frame.uiMemory, 0, required, 0, &mapped) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    std::memcpy(mapped, vertexBytes.data(), vertexBytes.size());
    std::memcpy(static_cast<std::byte *>(mapped) + vertexBytes.size(), drawData.indices.data(),
                drawData.indices.size());
    if (!instanceBytes.empty())
      std::memcpy(static_cast<std::byte *>(mapped) + instanceOffset, instanceBytes.data(),
                  instanceBytes.size());
    vkUnmapMemory(device_, frame.uiMemory);
    diagnostics_.spriteInstanceUploadBytes += instanceBytes.size();

    for (std::size_t view = 0; view < scenePlan.views.size(); ++view) {
      if (!scenePlan.views[view])
        continue;
      VkImageMemoryBarrier barrier{};
      barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.image = frame.scenes[view].sceneColor;
      barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                           &barrier);
    }

    VkImageView attachment = imageViews_[imageIndex_];
    VkFramebufferCreateInfo framebufferCreate{};
    framebufferCreate.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferCreate.renderPass = uiRenderPass_;
    framebufferCreate.attachmentCount = 1;
    framebufferCreate.pAttachments = &attachment;
    framebufferCreate.width = width_;
    framebufferCreate.height = height_;
    framebufferCreate.layers = 1;
    if (vkCreateFramebuffer(device_, &framebufferCreate, nullptr, &frame.uiFramebuffer) !=
        VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    const VkClearValue clear{{{0.04F, 0.08F, 0.16F, 1.0F}}};
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass = uiRenderPass_;
    begin.framebuffer = frame.uiFramebuffer;
    begin.renderArea.extent = {width_, height_};
    begin.clearValueCount = 1;
    begin.pClearValues = &clear;
    vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    if (!sceneRendered_ || scenePlan.sampled) {
      const VkClearAttachment clearAttachment{VK_IMAGE_ASPECT_COLOR_BIT, 0, clear};
      const VkClearRect rect{{{0, 0}, {width_, height_}}, 0, 1};
      vkCmdClearAttachments(frame.commands, 1, &clearAttachment, 1, &rect);
    }
    vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline_);
    const VkViewport viewport{0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_),
                              0.0F, 1.0F};
    vkCmdSetViewport(frame.commands, 0, 1, &viewport);
    const VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.uiUpload, &vertexOffset);
    vkCmdBindIndexBuffer(frame.commands, frame.uiUpload, vertexBytes.size(),
                         drawData.indices32Bit ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
    const float transform[4] = {2.0F / static_cast<float>(width_),
                                2.0F / static_cast<float>(height_), -1.0F, -1.0F};
    vkCmdPushConstants(frame.commands, uiPipelineLayout_,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(transform), transform);
    for (const auto &command : drawData.commands) {
      BindSpriteMask(frame.commands, uiPipelineLayout_, *maskPass, command.spriteMask.get());
      vkCmdPushConstants(frame.commands, uiPipelineLayout_,
                         VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                         sizeof(float) * 4, sizeof(command.sampleBounds),
                         command.sampleBounds.data());
      const auto texture = uiTextures_.find(command.textureId);
      const bool sceneTexture = command.sceneTexture != SceneTextureReference{};
      if (!sceneTexture && texture == uiTextures_.end()) {
        ++diagnostics_.nativeUiRejectedTextures;
        continue;
      }
      const auto descriptor = sceneTexture ? frame.scenes[command.sceneTexture.view].toneDescriptor
                                           : texture->second.descriptor;
      vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipelineLayout_, 0,
                              1, &descriptor, 0, nullptr);
      const VkRect2D scissor{{command.clipX, command.clipY},
                             {command.clipWidth, command.clipHeight}};
      vkCmdSetScissor(frame.commands, 0, 1, &scissor);
      const bool tracked = BeginVisibility(frame, drawData, command);
      if (command.instanceCount) {
        vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, spritePipeline_);
        const VkDeviceSize offset = instanceOffset;
        vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.uiUpload, &offset);
        vkCmdDraw(frame.commands, 6, command.instanceCount, 0, command.firstInstance);
        ++diagnostics_.spriteInstancedDrawCalls;
        diagnostics_.spriteGpuInstances += command.instanceCount;
      } else {
        vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline_);
        vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.uiUpload, &vertexOffset);
        vkCmdDrawIndexed(frame.commands, command.elementCount, 1, command.indexOffset,
                         command.vertexOffset, 0);
      }
      if (tracked)
        EndVisibility(frame);
      ProbeTile(frame, drawData, command, false, tracked);
      ++diagnostics_.nativeUiDrawCalls;
    }
    vkCmdEndRenderPass(frame.commands);
    if (scenePlan.sampled) {
      sceneUi_.Complete();
      sceneComposited_ = true;
      sceneViews_.SampledOffscreen(scenePlan.bounds);
      ++diagnostics_.sceneComposites;
    }
    transferTarget_ = false;
    return SurfaceStatus::Ready;
#endif
  }
  std::vector<std::byte> PresentRgba8() override {
    if (!OnThread() || !acquired_ || !captureAvailable_ || (sceneOffscreen_ && !sceneComposited_))
      return {};
    auto &frame = frames_[frame_];
    // A game package may contain an empty scene. Never read undefined swapchain contents.
    if (!sceneRendered_ && !transferTarget_ && !frame.uiFramebuffer) {
      BeginTransferTarget();
      const VkClearColorValue clear{{0.04f, 0.08f, 0.16f, 1.0f}};
      const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      vkCmdClearColorImage(frame.commands, images_[imageIndex_],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &range);
    }
    auto &target = frame.readback;
    target.device = device_;
    const auto bytes = std::size_t(width_) * height_ * 4;
    std::vector<std::byte> pixels(bytes);
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(device_, &info, nullptr, &target.buffer) != VK_SUCCESS)
      return {};
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, target.buffer, &requirements);
    const auto type =
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                        requirements.size, type};
    if (type == UINT32_MAX ||
        !gpuMemory_.Reserve(requirements.size, target.lease, sampledTypes_[type]) ||
        vkAllocateMemory(device_, &allocate, nullptr, &target.memory) != VK_SUCCESS ||
        vkBindBufferMemory(device_, target.buffer, target.memory, 0) != VK_SUCCESS ||
        Submit(target.buffer) != SurfaceStatus::Ready ||
        vkWaitForFences(device_, 1, &frame.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
      return {};
    ++diagnostics_.fenceWaits;
    CollectGpuTiming(frame);
    void *mapped{};
    if (vkMapMemory(device_, target.memory, 0, bytes, 0, &mapped) != VK_SUCCESS)
      return {};
    std::memcpy(pixels.data(), mapped, bytes);
    vkUnmapMemory(device_, target.memory);
    target.Reset();
    if (swapchainFormat_ == VK_FORMAT_B8G8R8A8_UNORM || swapchainFormat_ == VK_FORMAT_B8G8R8A8_SRGB)
      for (std::size_t i = 0; i < bytes; i += 4)
        std::swap(pixels[i], pixels[i + 2]);
    return pixels;
  }
  SurfaceStatus Present() override { return Submit(VK_NULL_HANDLE); }
  SurfaceStatus Submit(VkBuffer readback) {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_)
      return SurfaceStatus::OutOfDate;
    if (sceneOffscreen_ && !sceneComposited_)
      return SurfaceStatus::InvalidDescriptor;
    auto &frame = frames_[frame_];
    // A submit fence protects frame uploads, but does not retire a presentation wait.
    // Reacquiring this image and waiting on frame.available below permits its semaphore reuse.
    const auto finished = presentReady_[imageIndex_];
    VkImageMemoryBarrier toPresent{};
    toPresent.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toPresent.srcAccessMask =
        transferTarget_ ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    toPresent.oldLayout = transferTarget_ ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                                          : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    toPresent.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toPresent.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toPresent.image = images_[imageIndex_];
    toPresent.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (sceneComposited_)
      toPresent.srcAccessMask |= VK_ACCESS_TRANSFER_WRITE_BIT;
    VkPipelineStageFlags sourceStage =
        transferTarget_ ? VK_PIPELINE_STAGE_TRANSFER_BIT
                        : (VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                           (sceneComposited_ ? VK_PIPELINE_STAGE_TRANSFER_BIT : 0));
    if (readback) {
      auto toCopy = toPresent;
      toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      vkCmdPipelineBarrier(frame.commands, sourceStage, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                           nullptr, 0, nullptr, 1, &toCopy);
      VkBufferImageCopy region{};
      region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      region.imageExtent = {width_, height_, 1};
      vkCmdCopyImageToBuffer(frame.commands, toCopy.image, toCopy.newLayout, readback, 1, &region);
      VkMemoryBarrier host{};
      host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
      host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
      vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
      sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
      toPresent.oldLayout = toCopy.newLayout;
      toPresent.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    }
    vkCmdPipelineBarrier(frame.commands, sourceStage, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &toPresent);
    if (frame.timestamps)
      vkCmdWriteTimestamp(frame.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame.timestamps,
                          1);
    if (frame.visibility.mapRecorded || frame.visibility.mapCount) {
      VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT,
                           VK_ACCESS_HOST_READ_BIT};
      vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                           VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    }
    if (frame.graphicsStats)
      vkCmdEndQuery(frame.commands, frame.graphicsStats, 0);
    if (frame.performance)
      vkCmdEndQuery(frame.commands, frame.performance, 0);
    if (vkEndCommandBuffer(frame.commands) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    constexpr VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = 1;
    VkSemaphore waits[4] = {frame.available};
    const VkPipelineStageFlags stages[] = {waitStage, waitStage, waitStage, waitStage};
    if (!frame.sparseBindings.empty()) {
      if (!BindSparseAtlases(frame))
        return SurfaceStatus::DeviceLost;
      // Consume the binary signal once. When copy uses a mapping, its
      // completion also gates all graphics-side updates in this batch.
      if (!frame.sparseCopy)
        waits[submit.waitSemaphoreCount++] = frame.sparseReady;
    }
    if (gpuTimingEnabled_)
      frame.submittedAt = std::chrono::steady_clock::now();
    auto auxiliary = [&](VkCommandBuffer commands, VkQueue queue, VkSemaphore ready,
                         bool waitSparse = false) {
      VkSubmitInfo batch{};
      batch.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
      batch.commandBufferCount = 1;
      batch.pCommandBuffers = &commands;
      batch.signalSemaphoreCount = 1;
      batch.pSignalSemaphores = &ready;
      if (waitSparse) {
        batch.waitSemaphoreCount = 1;
        batch.pWaitSemaphores = &frame.sparseReady;
        batch.pWaitDstStageMask = &waitStage;
      }
      if (vkEndCommandBuffer(commands) != VK_SUCCESS ||
          vkQueueSubmit(queue, 1, &batch, VK_NULL_HANDLE) != VK_SUCCESS)
        return false;
      waits[submit.waitSemaphoreCount++] = ready;
      return true;
    };
    if (frame.computing) {
      if (frame.timestamps && computeTimestampBits_)
        vkCmdWriteTimestamp(frame.compute, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame.timestamps,
                            9);
      if (frame.computeStats)
        vkCmdEndQuery(frame.compute, frame.computeStats, 0);
      if (!auxiliary(frame.compute, computeQueue_, frame.computed))
        return SurfaceStatus::DeviceLost;
    }
    if (frame.copying) {
      if (frame.timestamps && frame.copyQuery && copyTimestampBits_)
        vkCmdWriteTimestamp(frame.copy, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame.timestamps,
                            frame.copyQuery + 1);
      if (!auxiliary(frame.copy, copyQueue_, frame.copied, frame.sparseCopy))
        return SurfaceStatus::DeviceLost;
    }
    VkPerformanceQuerySubmitInfoKHR pass{};
    pass.sType = VK_STRUCTURE_TYPE_PERFORMANCE_QUERY_SUBMIT_INFO_KHR;
    if (frame.performance)
      submit.pNext = &pass;
    submit.pWaitSemaphores = waits;
    submit.pWaitDstStageMask = stages;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &frame.commands;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &finished;

    if (vkQueueSubmit(queue_, 1, &submit, frame.fence) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    frame.visibility.submitted = true;
    lastSubmittedSlot_ = frame_;
    frame.timingSequence =
        !gpuTimingEnabled_ || timingSequence_ == UINT64_MAX ? 0 : ++timingSequence_;
    diagnostics_.lastSubmission = gpuTimingEnabled_ ? timingSequence_ : 0;
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &finished;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &imageIndex_;
    const auto result = vkQueuePresentKHR(queue_, &present);
    diagnostics_.lastPlatformResult = result;
    acquired_ = false;
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
      ++diagnostics_.recoverablePresentFrames;
      // Schedule swapchain replacement for the next Acquire() so the OutOfDate recovery action
      // (RecreateSurface) actually has something to act on.
      dirty_.store(true);
      return SurfaceStatus::OutOfDate;
    }
    if (result == VK_ERROR_SURFACE_LOST_KHR)
      return SurfaceStatus::SurfaceLost;
    if (result != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    ++diagnostics_.presentedFrames;
    return SurfaceStatus::Ready;
  }
  SurfaceDiagnostics Diagnostics() const noexcept override {
    auto result = diagnostics_;
    result.backend = SurfaceBackend::Vulkan;
    result.gpuMemory = gpuMemory_.Usage();
    result.gpuMemory.creationRefused = !valid_ && !destroyed_ && result.gpuMemory.refusals != 0;
    result.twoDTextureCount = uiTextures_.size();
    result.sparseAtlases = sparseAtlases_.Diagnostics();
    return result;
  }
  SurfaceStatus ReleaseSceneTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, false, true);
  }
  SurfaceStatus RetireSceneTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, true, true);
  }
  SurfaceStatus ReleaseSpriteTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, false, false);
  }
  SurfaceStatus RetireSpriteTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, true, false);
  }
  SurfaceStatus RemoveTextures(std::span<const std::uint64_t> ids, bool defer, bool scene) {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (destroyed_)
      return SurfaceStatus::SurfaceLost;
    if (acquired_)
      return SurfaceStatus::InvalidDescriptor;
    if (ids.empty())
      return SurfaceStatus::Ready;
    if (scene) {
      if (ids.size() > 64)
        return SurfaceStatus::InvalidDescriptor;
      for (auto id : ids)
        if (!id || id >= UINT64_MAX - 1)
          return SurfaceStatus::InvalidDescriptor;
    } else
      for (auto id : ids) {
        const auto it = uiTextures_.find(id);
        if (!id || (it != uiTextures_.end() && !it->second.immutable))
          return SurfaceStatus::InvalidDescriptor;
      }
    Frame *pending = nullptr;
    if (defer && lastSubmittedSlot_ < frames_.size()) {
      auto &slot = frames_[lastSubmittedSlot_];
      const auto status = vkGetFenceStatus(device_, slot.fence);
      if (status == VK_NOT_READY) {
        slot.retiredTextures.reserve(slot.retiredTextures.size() + (scene ? 2 : 1) * ids.size());
        pending = &slot;
      } else if (status != VK_SUCCESS)
        return SurfaceStatus::DeviceLost;
    } else if (!defer && vkDeviceWaitIdle(device_) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    const auto retire = [&](auto &textures, auto id) {
      const auto it = textures.find(id);
      if (it == textures.end())
        return;
      auto &t = it->second;
      if (pending)
        pending->retiredTextures.push_back(std::move(t));
      else
        DestroyTexture(t);
      textures.erase(it);
    };
    for (auto id : ids) {
      if (scene) {
        retire(sceneTextures_, id);
        retire(linearSceneTextures_, id);
      } else {
        retire(uiTextures_, id);
        sparseAtlases_.Remove(id);
      }
    }
    return SurfaceStatus::Ready;
  }
  SurfaceStatus DrainAndDestroy() override {
    if (destroyed_)
      return SurfaceStatus::Ready;
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (device_)
      vkDeviceWaitIdle(device_);
    meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
    acquired_ = false;
    valid_ = false;
    DestroySwapchain();
    if (computePool_)
      vkDestroyCommandPool(device_, computePool_, nullptr);
    if (copyPool_)
      vkDestroyCommandPool(device_, copyPool_, nullptr);
    if (commandPool_)
      vkDestroyCommandPool(device_, commandPool_, nullptr);
    DestroySkin();
    performance_.Release(device_);
    if (device_)
      vkDestroyDevice(device_, nullptr);
    if (surface_)
      vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (instance_)
      vkDestroyInstance(instance_, nullptr);
#if defined(__linux__)
    if (display_)
      XCloseDisplay(display_);
#endif
    sparseAtlases_.Clear();
    gpuMemory_.Close();
    destroyed_ = true;
    return SurfaceStatus::Ready;
  }

private:
  struct SceneFrame {
    VkBuffer sceneUpload{};
    VkDeviceMemory sceneMemory{};
    VkDeviceSize sceneCapacity{};
    detail::SceneGeometryUploadKey sceneGeometry;
    detail::MeshResidencyBindings meshBindings{};
    std::vector<VkDescriptorSet> pbrDescriptors;
    VkImage sceneDepth{};
    VkDeviceMemory sceneDepthMemory{};
    VkImageView sceneDepthView{};
    VkFramebuffer sceneFramebuffer{};
    bool sceneTargetsReusable{}, sceneTargetsHdr{}, sceneTargetsReflection{},
        sceneTargetsRefraction{};
    std::uint32_t sceneTargetsWidth{}, sceneTargetsHeight{}, sceneTargetsShadowResolution{};
    VkDeviceSize toneVertexOffset{};
    VkImage shadowColor{}, shadowDepth{};
    VkDeviceMemory shadowColorMemory{}, shadowDepthMemory{};
    VkImageView shadowColorView{}, shadowDepthView{};
    VkFramebuffer shadowFramebuffer{};
    VkDescriptorSet toneDescriptor{};
    VkFramebuffer toneFramebuffer{};
    VkImage reflectionColor{};
    VkDeviceMemory reflectionMemory{};
    VkImageView reflectionView{};
    VkFramebuffer reflectionFramebuffer{};
    VkImage refractionColor{};
    VkDeviceMemory refractionMemory{};
    VkImageView refractionView{};
    VkImage sceneColor{};
    VkDeviceMemory sceneColorMemory{};
    VkImageView sceneColorView{};
  };
  struct SpriteMaskPass {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    VkDescriptorPool pool{};
    std::map<const SpriteMaskStack *, VkDescriptorSet> descriptors;
  };
  struct TextureHeap {
    detail::SurfaceMemory::Lease charge;
    VkDevice device{};
    VkDeviceMemory memory{};
    ~TextureHeap() {
      if (memory)
        vkFreeMemory(device, memory, nullptr);
    }
  };
  using Pages = detail::TexturePages<TextureHeap>;
  Pages texturePages_;
  bool canQueryDedicated_{};
  struct SparseExtension {
    VkDeviceMemory memory{};
    std::uint64_t first{};
  };
  struct UiTexture final {
    VkImage image{};
    VkImageView view{};
    VkImageView srgbView{};
    VkDeviceMemory memory{};
    VkDescriptorSet descriptor{};
    std::uint32_t mipLevels{1};
    std::uint32_t width{}, height{};
    bool nearest{}, immutable{}, shared{};
    VkFormat format{};
    Pages::Slice slice{};
    std::vector<SparseExtension> extensions;
  };
  struct SparseBindings {
    VkImage image{};
    std::vector<VkSparseImageMemoryBind> tiles;
    std::vector<VkSparseMemoryBind> opaque;
  };
  using Visibility = detail::SparseAtlasCache::Visibility;
  struct Frame {
    VkQueryPool visibilityPool{};
    VkBuffer tileBits{};
    VkDeviceMemory tileMemory{};
    VkDescriptorPool tilePool{};
    VkDescriptorSet tileSet{};
    Visibility visibility{};
    std::vector<SparseBindings> sparseBindings;
    VkSemaphore sparseAfter{}, sparseReady{};
    // Retained on submit/present failure until the slot is safe to recycle or destroy.
    VulkanBufferAllocation readback;
    std::vector<SpriteMaskPass> spriteMasks;
    VkCommandBuffer commands{}, copy{}, compute{};
    VkSemaphore copied{}, computed{};
    bool copying{}, sparseCopy{}, skinDispatched{}, computing{};
    std::uint32_t copyQuery{};
    VkSemaphore available{};
    VkFence fence{};
    VkQueryPool timestamps{}, graphicsStats{}, computeStats{}, performance{};
    std::uint64_t timingSequence{};
    std::chrono::steady_clock::time_point submittedAt{};
    VkBuffer upload{};
    VkDeviceMemory uploadMemory{};
    VkBuffer uiUpload{};
    VkDeviceMemory uiMemory{};
    VkDeviceSize uiCapacity{};
    VkFramebuffer uiFramebuffer{};
    std::array<SceneFrame, detail::SceneViewAdmission::kMaximumViews> scenes;
    std::vector<VkBuffer> retiredBuffers;
    std::vector<VkDeviceMemory> retiredBufferMemory;
    std::vector<UiTexture> retiredTextures;
  };
  SceneFrame &Scene(Frame &frame) noexcept { return frame.scenes[sceneViewSlot_]; }
#include "SpriteMaskVulkan.inl"
  static constexpr std::size_t kMaxFrames = 3;
#include "SceneSkinVulkan.inl"
  bool OnThread() const noexcept { return thread_ == std::this_thread::get_id(); }
  std::uint32_t FindMemoryType(std::uint32_t bits, VkMemoryPropertyFlags required) const {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physical_, &properties);
    for (std::uint32_t index = 0; index < properties.memoryTypeCount; ++index)
      if ((bits & (1U << index)) &&
          (properties.memoryTypes[index].propertyFlags & required) == required)
        return index;
    return std::numeric_limits<std::uint32_t>::max();
  }
  bool BeginVisibility(Frame &frame, const UiDrawData &data, const UiDrawCommand &command,
                       const TwoDLightingStyle *style = nullptr) {
    if (!frame.visibilityPool ||
        !sparseAtlases_.Track(frame.visibility, diagnostics_.acquiredFrames, data, command, style))
      return false;
    vkCmdBeginQuery(frame.commands, frame.visibilityPool, frame.visibility.count - 1, 0);
    return true;
  }
  void EndVisibility(Frame &frame) {
    vkCmdEndQuery(frame.commands, frame.visibilityPool, frame.visibility.count - 1);
  }
  void CollectGpuTiming(Frame &frame) noexcept {
    auto &batch = frame.visibility;
    if (batch.submitted) {
      std::array<std::uint64_t, Visibility::Limit> values{};
      if (batch.count && vkGetQueryPoolResults(device_, frame.visibilityPool, 0, batch.count,
                                               sizeof(values), values.data(), sizeof(values[0]),
                                               VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        Visibility::TileMap map{};
        void *data{};
        const bool mapped = batch.mapRecorded && vkMapMemory(device_, frame.tileMemory, 0,
                                                             sizeof(map), 0, &data) == VK_SUCCESS;
        if (mapped) {
          std::memcpy(map.data(), data, sizeof(map));
          vkUnmapMemory(device_, frame.tileMemory);
        }
        sparseAtlases_.ApplyVisibility(batch, std::span(values).first(batch.count),
                                       mapped ? &map : nullptr);
      }
      void *maps{};
      const auto size = batch.mapCount * sizeof(Visibility::TileMap);
      if (size && vkMapMemory(device_, frame.tileMemory, 0, size, 0, &maps) == VK_SUCCESS) {
        sparseAtlases_.ApplyFrameMaps(batch, maps, size);
        vkUnmapMemory(device_, frame.tileMemory);
      } else
        sparseAtlases_.ApplyFrameMaps(batch, nullptr, 0);
      batch.submitted = false;
    }
    if (!frame.timingSequence)
      return;
    const auto read = [&](unsigned first, unsigned bits,
                          std::optional<std::uint64_t> *start = nullptr) -> std::optional<double> {
      if (!frame.timestamps || !bits)
        return {};
      std::array<std::uint64_t, 4> values{};
      const auto result =
          vkGetQueryPoolResults(device_, frame.timestamps, first, 2, sizeof(values), values.data(),
                                2 * sizeof(std::uint64_t),
                                VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
      if (result != VK_SUCCESS || !values[1] || !values[3])
        return {};
      const auto measured =
          detail::TimestampMilliseconds(values[0], values[2], bits, timestampPeriodNs_,
                                        detail::CompletionWallMilliseconds(frame.submittedAt));
      if (start && calibratedTimestamps_ && measured)
        *start = values[0];
      return measured;
    };
    auto &timing = diagnostics_.gpuTiming;
    std::optional<std::uint64_t> graphicsStart, computeStart, copyStart;
    const auto graphics = read(0, timestampBits_, &graphicsStart);
    const auto compute =
        frame.computing ? read(8, computeTimestampBits_, &computeStart) : std::nullopt;
    const auto copy = frame.copying && frame.copyQuery
                          ? read(frame.copyQuery, copyTimestampBits_, &copyStart)
                          : std::nullopt;
    if (detail::CompleteGpuFrame(timing, frame.timingSequence, timing.source, graphics,
                                 frame.skinDispatched, {frame.computing, compute},
                                 {frame.copying, copy})) {
      timing.tileProbeRecorded =
          frame.visibility.replays || frame.visibility.probeIndex < Visibility::Limit;
      timing.tileMapReplays = frame.visibility.replays;
      timing.tileMapSkips = frame.visibility.skipped;
      if (frame.performance)
        performance_.Read(device_, frame.performance, timing);
      // Results are ordered by the set bits in VkQueryPipelineStatisticFlagBits.
      std::array<std::uint64_t, 5> counters{};
      if (frame.graphicsStats &&
          vkGetQueryPoolResults(device_, frame.graphicsStats, 0, 1, sizeof(counters),
                                counters.data(), sizeof(counters),
                                VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        // Without graphics-queue compute support, the fifth slot stays zero.
        const auto &[vertex, clipIn, clipOut, fragment, computeCount] = counters;
        SurfacePipelineStatistics sample{vertex, fragment, computeCount};
        sample.clipperInvocations = clipIn;
        sample.clipperPrimitivesOut = clipOut;
        if (frame.computing) {
          std::uint64_t auxiliary{};
          if (frame.computeStats &&
              vkGetQueryPoolResults(device_, frame.computeStats, 0, 1, sizeof(auxiliary),
                                    &auxiliary, sizeof(auxiliary),
                                    VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
              auxiliary <= UINT64_MAX - computeCount)
            sample.computeInvocations = computeCount + auxiliary;
          else
            sample.computeInvocations.reset();
        }
        timing.pipelineStatistics = sample;
      }
      if (frame.skinDispatched)
        timing.skinMilliseconds =
            frame.computing ? read(10, computeTimestampBits_) : read(2, timestampBits_);
      if (frame.copying) {
        // Graphics waits at ALL_COMMANDS for this submission's copy semaphore.
        timing.copyOverlapMilliseconds = 0.0;
      }
    }
    if (calibratedTimestamps_) {
      // A narrower Copy counter can wrap independently of Compute.
      const auto now = std::chrono::steady_clock::now();
      const auto observe = [&](auto &clock, auto &window, unsigned bits, auto start, auto ms) {
        const auto [graphicsTime, auxiliaryTime, reset] = clock.Align(
            timestampBits_, bits, timestampPeriodNs_, frame.submittedAt, now, graphicsStart, start);
        if (reset)
          window = {};
        return window.Observe(graphicsTime, graphics, auxiliaryTime, ms);
      };
      if (computeQueue_)
        timing.computeOverlap =
            observe(queueClock_, computeWindow_, computeTimestampBits_, computeStart, compute);
      if (copyQueue_)
        timing.copyOverlap = observe(copyClock_, copyWindow_, copyTimestampBits_, copyStart, copy);
    }
    frame.copyQuery = frame.copyQuery == 4 ? 6 : 4;
  }
  void DestroySceneBindings(Frame &frame) {
    if (Scene(frame).toneDescriptor)
      vkFreeDescriptorSets(device_, uiDescriptorPool_, 1, &Scene(frame).toneDescriptor);
    if (Scene(frame).toneFramebuffer)
      vkDestroyFramebuffer(device_, Scene(frame).toneFramebuffer, nullptr);
    Scene(frame).toneDescriptor = VK_NULL_HANDLE;
    Scene(frame).toneFramebuffer = VK_NULL_HANDLE;
    if (!Scene(frame).pbrDescriptors.empty())
      vkFreeDescriptorSets(device_, pbrMaterialPool_,
                           static_cast<std::uint32_t>(Scene(frame).pbrDescriptors.size()),
                           Scene(frame).pbrDescriptors.data());
    Scene(frame).pbrDescriptors.clear();
  }
  void DestroySceneTargets(Frame &frame) {
    Scene(frame).sceneTargetsReusable = false;
    DestroySceneBindings(frame);
    if (Scene(frame).shadowFramebuffer)
      vkDestroyFramebuffer(device_, Scene(frame).shadowFramebuffer, nullptr);
    if (Scene(frame).shadowColorView)
      vkDestroyImageView(device_, Scene(frame).shadowColorView, nullptr);
    if (Scene(frame).shadowDepthView)
      vkDestroyImageView(device_, Scene(frame).shadowDepthView, nullptr);
    if (Scene(frame).shadowColor)
      vkDestroyImage(device_, Scene(frame).shadowColor, nullptr);
    if (Scene(frame).shadowDepth)
      vkDestroyImage(device_, Scene(frame).shadowDepth, nullptr);
    if (Scene(frame).shadowColorMemory)
      FreeMemory(device_, Scene(frame).shadowColorMemory, nullptr);
    if (Scene(frame).shadowDepthMemory)
      FreeMemory(device_, Scene(frame).shadowDepthMemory, nullptr);
    Scene(frame).shadowFramebuffer = VK_NULL_HANDLE;
    Scene(frame).shadowColorView = Scene(frame).shadowDepthView = VK_NULL_HANDLE;
    Scene(frame).shadowColor = Scene(frame).shadowDepth = VK_NULL_HANDLE;
    Scene(frame).shadowColorMemory = Scene(frame).shadowDepthMemory = VK_NULL_HANDLE;
    if (Scene(frame).sceneFramebuffer)
      vkDestroyFramebuffer(device_, Scene(frame).sceneFramebuffer, nullptr);
    if (Scene(frame).sceneColorView)
      vkDestroyImageView(device_, Scene(frame).sceneColorView, nullptr);
    if (Scene(frame).sceneColor)
      vkDestroyImage(device_, Scene(frame).sceneColor, nullptr);
    if (Scene(frame).sceneColorMemory)
      FreeMemory(device_, Scene(frame).sceneColorMemory, nullptr);
    Scene(frame).sceneColorView = VK_NULL_HANDLE;
    Scene(frame).sceneColor = VK_NULL_HANDLE;
    Scene(frame).sceneColorMemory = VK_NULL_HANDLE;
    if (Scene(frame).reflectionFramebuffer)
      vkDestroyFramebuffer(device_, Scene(frame).reflectionFramebuffer, nullptr);
    if (Scene(frame).reflectionView)
      vkDestroyImageView(device_, Scene(frame).reflectionView, nullptr);
    if (Scene(frame).reflectionColor)
      vkDestroyImage(device_, Scene(frame).reflectionColor, nullptr);
    if (Scene(frame).reflectionMemory)
      FreeMemory(device_, Scene(frame).reflectionMemory, nullptr);
    Scene(frame).reflectionFramebuffer = VK_NULL_HANDLE;
    Scene(frame).reflectionView = VK_NULL_HANDLE;
    Scene(frame).reflectionColor = VK_NULL_HANDLE;
    Scene(frame).reflectionMemory = VK_NULL_HANDLE;
    if (Scene(frame).refractionView)
      vkDestroyImageView(device_, Scene(frame).refractionView, nullptr);
    if (Scene(frame).refractionColor)
      vkDestroyImage(device_, Scene(frame).refractionColor, nullptr);
    if (Scene(frame).refractionMemory)
      FreeMemory(device_, Scene(frame).refractionMemory, nullptr);
    Scene(frame).refractionView = VK_NULL_HANDLE;
    Scene(frame).refractionColor = VK_NULL_HANDLE;
    Scene(frame).refractionMemory = VK_NULL_HANDLE;
    if (Scene(frame).sceneDepthView)
      vkDestroyImageView(device_, Scene(frame).sceneDepthView, nullptr);
    if (Scene(frame).sceneDepth)
      vkDestroyImage(device_, Scene(frame).sceneDepth, nullptr);
    if (Scene(frame).sceneDepthMemory)
      FreeMemory(device_, Scene(frame).sceneDepthMemory, nullptr);
    Scene(frame).sceneFramebuffer = VK_NULL_HANDLE;
    Scene(frame).sceneDepthView = VK_NULL_HANDLE;
    Scene(frame).sceneDepth = VK_NULL_HANDLE;
    Scene(frame).sceneDepthMemory = VK_NULL_HANDLE;
  }
  void DestroySceneUpload(Frame &frame) {
    if (Scene(frame).sceneUpload)
      vkDestroyBuffer(device_, Scene(frame).sceneUpload, nullptr);
    if (Scene(frame).sceneMemory)
      FreeMemory(device_, Scene(frame).sceneMemory, nullptr);
    Scene(frame).sceneUpload = VK_NULL_HANDLE;
    Scene(frame).sceneMemory = VK_NULL_HANDLE;
    Scene(frame).sceneCapacity = 0;
    Scene(frame).sceneGeometry.Clear(diagnostics_.sceneGeometryUploadCache);
  }
  void DestroySceneFrame(Frame &frame) {
    const auto selected = sceneViewSlot_;
    for (sceneViewSlot_ = 0; sceneViewSlot_ < frame.scenes.size(); ++sceneViewSlot_) {
      DestroySceneTargets(frame);
      DestroySceneUpload(frame);
    }
    sceneViewSlot_ = selected;
  }
  SurfaceStatus EnsureSceneUpload(Frame &frame, VkDeviceSize required) {
    if (Scene(frame).sceneCapacity >= required)
      return SurfaceStatus::Ready;
    // Include any skin weights and matrices in this fence-owned slot’s budget.
    VkDeviceSize capacity = 4096;
    while (capacity < required)
      capacity *= 2;
    VkBuffer buffer{};
    VkBufferCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    create.size = capacity;
    create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                   VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    if (skinCompute_)
      create.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const std::uint32_t families[]{queueFamily_, computeFamily_};
    if (computeQueue_ && queueFamily_ != computeFamily_) {
      // Only the per-view upload (including the output vertices) crosses families.
      create.sharingMode = VK_SHARING_MODE_CONCURRENT;
      create.queueFamilyIndexCount = 2;
      create.pQueueFamilyIndices = families;
    }
    if (vkCreateBuffer(device_, &create, nullptr, &buffer) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, buffer, &requirements);
    const auto type =
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (type == UINT32_MAX) {
      vkDestroyBuffer(device_, buffer, nullptr);
      return SurfaceStatus::Unsupported;
    }
    VkDeviceMemory memory{};
    const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                        requirements.size, type};
    if (AllocateMemory(device_, &allocate, nullptr, &memory) != VK_SUCCESS) {
      vkDestroyBuffer(device_, buffer, nullptr);
      return SurfaceStatus::DeviceLost;
    }
    if (vkBindBufferMemory(device_, buffer, memory, 0) != VK_SUCCESS) {
      vkDestroyBuffer(device_, buffer, nullptr);
      FreeMemory(device_, memory, nullptr);
      return SurfaceStatus::DeviceLost;
    }
    // Acquire waited this slot's fence. Keep its old allocation until replacement succeeds;
    // another in-flight slot's storage is never touched, and a failed grow can retry a small draw.
    DestroySceneUpload(frame);
    Scene(frame).sceneUpload = buffer;
    Scene(frame).sceneMemory = memory;
    Scene(frame).sceneCapacity = capacity;
    return SurfaceStatus::Ready;
  }
  void DescribeHeapPages(SurfaceMemoryProfile &profile) const override {
    meshResidency_.Describe(profile);
    texturePages_.Describe(profile);
  }
  static bool WriteMesh(VulkanBufferAllocation &a, std::size_t offset,
                        const detail::MeshGeometryKey &key) {
    void *mapped{};
    if (vkMapMemory(a.device, a.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
      return false;
    std::memcpy(static_cast<std::byte *>(mapped) + offset, key.Data(), key.Bytes());
    vkUnmapMemory(a.device, a.memory);
    return true;
  }
  std::optional<std::size_t> RetainMesh(const detail::MeshGeometryView &view) {
    return meshResidency_.Retain(
        view, diagnostics_.sceneGeometryResidency, gpuMemory_.Enabled(),
        [&](VulkanBufferAllocation &allocation, std::size_t capacity) -> std::size_t {
          allocation.device = device_;
          VkBufferCreateInfo create{};
          create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
          create.size = capacity;
          create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
          create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
          if (vkCreateBuffer(device_, &create, nullptr, &allocation.buffer) != VK_SUCCESS)
            return 0;
          VkMemoryRequirements requirements{};
          vkGetBufferMemoryRequirements(device_, allocation.buffer, &requirements);
          if (requirements.size > (8u << 20))
            return 0;
          const auto type =
              FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
          if (type == UINT32_MAX)
            return 0;
          const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                              requirements.size, type};
          if (!gpuMemory_.Reserve(allocate.allocationSize, allocation.lease, sampledTypes_[type]) ||
              vkAllocateMemory(device_, &allocate, nullptr, &allocation.memory) != VK_SUCCESS ||
              vkBindBufferMemory(device_, allocation.buffer, allocation.memory, 0) != VK_SUCCESS)
            return 0;
          return requirements.size;
        },
        WriteMesh, [&] { return vkDeviceWaitIdle(device_) == VK_SUCCESS; });
  }
  bool PrepareMeshResidency(Frame &frame, const SceneDrawData &data) {
    return detail::PrepareMeshResidencyBindings(
        data, Scene(frame).meshBindings, diagnostics_.sceneGeometryResidency,
        [this](const auto &view) { return RetainMesh(view); });
  }
  std::uint32_t BindSceneMesh(Frame &frame, const SceneMeshBatch &batch, std::size_t ordinal,
                              VkDeviceSize indexOffset, VkDeviceSize instanceOffset) {
    const auto slot =
        ordinal < Scene(frame).meshBindings.size() ? Scene(frame).meshBindings[ordinal] : UINT8_MAX;
    const auto *resident = slot == UINT8_MAX ? nullptr : &meshResidency_.At(slot);
    const VkBuffer geometry =
        resident ? resident->resource.page->resource.buffer : Scene(frame).sceneUpload;
    const VkBuffer buffers[]{geometry, Scene(frame).sceneUpload};
    const VkDeviceSize offsets[]{resident ? resident->resource.offset : 0, instanceOffset};
    vkCmdBindVertexBuffers(frame.commands, 0, 2, buffers, offsets);
    vkCmdBindIndexBuffer(frame.commands, geometry,
                         resident ? resident->resource.offset + resident->key.VertexBytes()
                                  : indexOffset,
                         VK_INDEX_TYPE_UINT16);
    return resident ? 0 : batch.firstIndex;
  }
  void DestroyFrameRetirements(Frame &frame) {
    for (auto &mask : frame.spriteMasks)
      DestroySpriteMaskPass(mask);
    frame.spriteMasks.clear();
    if (frame.uiFramebuffer)
      vkDestroyFramebuffer(device_, frame.uiFramebuffer, nullptr);
    frame.uiFramebuffer = VK_NULL_HANDLE;
    for (auto &texture : frame.retiredTextures)
      DestroyTexture(texture);
    frame.retiredTextures.clear();
    for (const auto buffer : frame.retiredBuffers)
      vkDestroyBuffer(device_, buffer, nullptr);
    for (const auto memory : frame.retiredBufferMemory)
      FreeMemory(device_, memory, nullptr);
    frame.retiredBuffers.clear();
    frame.retiredBufferMemory.clear();
    frame.sparseBindings.clear();
  }
  template <class Upload> bool EnsureUiUpload(Upload &frame, VkDeviceSize required) {
    if (frame.uiCapacity >= required)
      return true;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    VkDeviceSize capacity = 4096;
    while (capacity < required)
      capacity *= 2;
    VkBufferCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    create.size = capacity;
    create.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                   VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device_, &create, nullptr, &buffer) != VK_SUCCESS)
      return false;
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, buffer, &requirements);
    const auto type =
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                  requirements.size, type};
    if (type == std::numeric_limits<std::uint32_t>::max() ||
        AllocateMemory(device_, &allocate, nullptr, &memory) != VK_SUCCESS ||
        vkBindBufferMemory(device_, buffer, memory, 0) != VK_SUCCESS) {
      vkDestroyBuffer(device_, buffer, nullptr);
      if (memory)
        FreeMemory(device_, memory, nullptr);
      return false;
    }
    if (frame.uiUpload)
      vkDestroyBuffer(device_, frame.uiUpload, nullptr);
    if (frame.uiMemory)
      FreeMemory(device_, frame.uiMemory, nullptr);
    frame.uiUpload = buffer;
    frame.uiMemory = memory;
    frame.uiCapacity = capacity;
    ++diagnostics_.nativeUiBufferReallocations;
    return true;
  }
  template <class Write>
  bool StageTextureBuffer(VkDeviceSize bytes, VkBuffer &staging, VkDeviceMemory &memory,
                          Write write,
                          VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT) {
    VkBufferCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    create.size = bytes;
    create.usage = usage;
    VkBuffer buffer{};
    if (vkCreateBuffer(device_, &create, nullptr, &buffer) != VK_SUCCESS)
      return false;
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, buffer, &requirements);
    const auto type =
        FindMemoryType(requirements.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                    requirements.size, type};
    VkDeviceMemory backing{};
    if (type == UINT32_MAX ||
        AllocateMemory(device_, &allocation, nullptr, &backing) != VK_SUCCESS) {
      vkDestroyBuffer(device_, buffer, nullptr);
      return false;
    }
    void *mapped{};
    if (vkBindBufferMemory(device_, buffer, backing, 0) != VK_SUCCESS ||
        vkMapMemory(device_, backing, 0, bytes, 0, &mapped) != VK_SUCCESS) {
      vkDestroyBuffer(device_, buffer, nullptr);
      FreeMemory(device_, backing, nullptr);
      return false;
    }
    write(mapped);
    vkUnmapMemory(device_, backing);
    staging = buffer;
    memory = backing;
    return true;
  }
  bool BeginTextureCopy(Frame &frame) {
    if (frame.copy && !frame.copying) {
      VkCommandBufferBeginInfo start{};
      start.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
      frame.copying = vkResetCommandBuffer(frame.copy, 0) == VK_SUCCESS &&
                      vkBeginCommandBuffer(frame.copy, &start) == VK_SUCCESS;
      if (frame.copying && frame.timestamps && frame.copyQuery && copyTimestampBits_)
        vkCmdWriteTimestamp(frame.copy, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame.timestamps,
                            frame.copyQuery);
    }
    return frame.copying;
  }
#include "SparseAtlasVulkan.inl"
#include "TexturePagesVulkan.inl"
  bool UploadUiTexture(Frame &frame, UiTextureUpload upload, bool scene = false,
                       std::uint32_t mipLevels = 1, bool linear = false,
                       bool replaceSparse = false) {
    auto &textures = linear ? linearSceneTextures_ : scene ? sceneTextures_ : uiTextures_;
    std::vector<std::byte> decoded;
    if (upload.blockBytes) {
      if (scene || !upload.textureId || !(mipLevels = upload.ValidLevels()))
        return false;
      if (!bcTextures_)
        detail::ExpandAtlas(upload, decoded);
    } else if (upload.textureId == 0 || upload.width == 0 || upload.height == 0 ||
               upload.rowPitch != upload.width * (linear ? 8U : 4U) ||
               upload.pixels.size() !=
                   (linear ? SceneLinearTextureByteSize(upload.width, upload.height, mipLevels)
                           : SceneRgbaTextureByteSize(upload.width, upload.height, mipLevels)))
      return false;
    if (!scene && !replaceSparse) {
      const auto previous = textures.find(upload.textureId);
      if (previous != textures.end() && previous->second.immutable)
        return upload.immutable && previous->second.width == upload.width &&
               previous->second.height == upload.height &&
               previous->second.nearest == upload.nearest;
    }
    UiTexture next;
    next.width = upload.width;
    next.height = upload.height;
    next.nearest = upload.nearest;
    next.immutable = !scene && upload.immutable;
    next.mipLevels = mipLevels;
    VkBuffer staging{};
    VkDeviceMemory stagingMemory{};
    const auto fail = [&]() {
      if (staging)
        vkDestroyBuffer(device_, staging, nullptr);
      if (stagingMemory)
        FreeMemory(device_, stagingMemory, nullptr);
      DestroyTexture(next);
      return false;
    };
    next.format = upload.blockBytes ? (upload.blockBytes == 8 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK
                                                              : VK_FORMAT_BC3_UNORM_BLOCK)
                  : linear          ? VK_FORMAT_R16G16B16A16_SFLOAT
                                    : VK_FORMAT_R8G8B8A8_UNORM;
    std::vector<VkBufferImageCopy> copies(mipLevels);
    frame.retiredBuffers.reserve(frame.retiredBuffers.size() + 1);
    frame.retiredBufferMemory.reserve(frame.retiredBufferMemory.size() + 1);
    frame.retiredTextures.reserve(frame.retiredTextures.size() + 1);
    BeginTextureCopy(frame);
    next.shared = frame.copying && copyFamily_ != queueFamily_;
    if (!CreateSampledImage(next, detail::TextureKey::For(upload.textureId, scene, linear)))
      return fail();
    if (!StageTextureBuffer(upload.pixels.size(), staging, stagingMemory, [&](void *mapped) {
          std::memcpy(mapped, upload.pixels.data(), upload.pixels.size());
        }))
      return fail();
    UiTexture *published{};
    try {
      published = &textures.try_emplace(upload.textureId).first->second;
    } catch (const std::bad_alloc &) {
      return fail();
    }
    // All allocations succeeded before recording references to this candidate generation.
    auto transfer = frame.copying ? frame.copy : frame.commands;
    VkImageMemoryBarrier toCopy{};
    toCopy.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toCopy.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toCopy.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toCopy.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.image = next.image;
    toCopy.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
    vkCmdPipelineBarrier(transfer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toCopy);
    VkDeviceSize offset = 0;
    auto mipWidth = upload.width, mipHeight = upload.height;
    for (std::uint32_t level = 0; level < mipLevels; ++level) {
      copies[level].bufferOffset = offset;
      copies[level].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
      copies[level].imageExtent = {mipWidth, mipHeight, 1};
      offset += linear ? static_cast<VkDeviceSize>(mipWidth) * mipHeight * 8
                       : detail::AtlasLevelBytes(mipWidth, mipHeight, upload.blockBytes);
      mipWidth = std::max(1U, mipWidth / 2);
      mipHeight = std::max(1U, mipHeight / 2);
    }
    vkCmdCopyBufferToImage(transfer, staging, next.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           mipLevels, copies.data());
    VkImageMemoryBarrier toRead = toCopy;
    toRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toRead.dstAccessMask = frame.copying ? 0 : VK_ACCESS_SHADER_READ_BIT;
    toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(transfer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         frame.copying ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT
                                       : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toRead);
    frame.retiredBuffers.push_back(staging);
    frame.retiredBufferMemory.push_back(stagingMemory);
    if (published->image)
      frame.retiredTextures.push_back(std::move(*published));
    *published = std::move(next);
    if (scene)
      ++diagnostics_.sceneTextureUploads;
    else
      ++diagnostics_.nativeUiTextureUploads;
    return true;
  }
  void DestroyUpload(Frame &frame) {
    if (frame.upload)
      vkDestroyBuffer(device_, frame.upload, nullptr);
    if (frame.uploadMemory)
      FreeMemory(device_, frame.uploadMemory, nullptr);
    frame.upload = VK_NULL_HANDLE;
    frame.uploadMemory = VK_NULL_HANDLE;
    if (frame.uiUpload)
      vkDestroyBuffer(device_, frame.uiUpload, nullptr);
    if (frame.uiMemory)
      FreeMemory(device_, frame.uiMemory, nullptr);
    frame.uiUpload = VK_NULL_HANDLE;
    frame.uiMemory = VK_NULL_HANDLE;
    frame.uiCapacity = 0;
    DestroyFrameRetirements(frame);
  }
  void DestroyUiResources(bool preserve_textures = false) {
    DestroyTilePipelines(0);
    if (spritePipeline_)
      vkDestroyPipeline(device_, spritePipeline_, nullptr);
    spritePipeline_ = VK_NULL_HANDLE;
    if (uiPipeline_)
      vkDestroyPipeline(device_, uiPipeline_, nullptr);
    if (uiPipelineLayout_)
      vkDestroyPipelineLayout(device_, uiPipelineLayout_, nullptr);
    if (uiRenderPass_)
      vkDestroyRenderPass(device_, uiRenderPass_, nullptr);
    uiPipeline_ = VK_NULL_HANDLE;
    uiPipelineLayout_ = VK_NULL_HANDLE;
    uiRenderPass_ = VK_NULL_HANDLE;
    // Swapchain resize does not change the UI resource domain. Keep sampled images and
    // their compatible descriptor layout/pool/samplers until the owner is drained.
    if (preserve_textures)
      return;
    for (auto *textures : {&uiTextures_, &sceneTextures_, &linearSceneTextures_}) {
      for (auto &[id, texture] : *textures) {
        (void)id;
        DestroyTexture(texture);
      }
      textures->clear();
    }
    if (shadowSampler_)
      vkDestroySampler(device_, shadowSampler_, nullptr);
    shadowSampler_ = VK_NULL_HANDLE;
    if (environmentSampler_)
      vkDestroySampler(device_, environmentSampler_, nullptr);
    environmentSampler_ = VK_NULL_HANDLE;
    if (uiDescriptorPool_)
      vkDestroyDescriptorPool(device_, uiDescriptorPool_, nullptr);
    if (uiNearestSampler_)
      vkDestroySampler(device_, uiNearestSampler_, nullptr);
    uiNearestSampler_ = VK_NULL_HANDLE;
    if (uiSampler_)
      vkDestroySampler(device_, uiSampler_, nullptr);
    if (uiDescriptorLayout_)
      vkDestroyDescriptorSetLayout(device_, uiDescriptorLayout_, nullptr);
    if (spriteMaskLayout_)
      vkDestroyDescriptorSetLayout(device_, spriteMaskLayout_, nullptr);
    spriteMaskLayout_ = VK_NULL_HANDLE;
    uiDescriptorPool_ = VK_NULL_HANDLE;
    uiSampler_ = VK_NULL_HANDLE;
    uiDescriptorLayout_ = VK_NULL_HANDLE;
  }
#if defined(NEXORA_HAS_NATIVE_UI_SHADERS)
  bool CreateUiResources() {
    if (!CreateSpriteMaskLayout())
      return false;
    if (uiDescriptorLayout_ == VK_NULL_HANDLE) {
      VkDescriptorSetLayoutBinding binding{};
      binding.binding = 0;
      binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      binding.descriptorCount = 1;
      binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
      VkDescriptorSetLayoutCreateInfo descriptorLayout{};
      descriptorLayout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
      descriptorLayout.bindingCount = 1;
      descriptorLayout.pBindings = &binding;
      if (vkCreateDescriptorSetLayout(device_, &descriptorLayout, nullptr, &uiDescriptorLayout_) !=
          VK_SUCCESS)
        return false;
      VkSamplerCreateInfo sampler{};
      sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
      sampler.magFilter = VK_FILTER_LINEAR;
      sampler.minFilter = VK_FILTER_LINEAR;
      sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
      sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      sampler.maxLod = VK_LOD_CLAMP_NONE;
      if (vkCreateSampler(device_, &sampler, nullptr, &uiSampler_) != VK_SUCCESS)
        return false;
      sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
      sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
      if (vkCreateSampler(device_, &sampler, nullptr, &uiNearestSampler_) != VK_SUCCESS)
        return false;
      sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
      sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
      sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
      if (vkCreateSampler(device_, &sampler, nullptr, &environmentSampler_) != VK_SUCCESS)
        return false;
      sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
      sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
      sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
          VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
      sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
      if (vkCreateSampler(device_, &sampler, nullptr, &shadowSampler_) != VK_SUCCESS)
        return false;
      // 64 mutable UI slots plus the atlas and fence-retired replacements must coexist.
      const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512};
      VkDescriptorPoolCreateInfo pool{};
      pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
      pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
      pool.maxSets = 512;
      pool.poolSizeCount = 1;
      pool.pPoolSizes = &poolSize;
      if (vkCreateDescriptorPool(device_, &pool, nullptr, &uiDescriptorPool_) != VK_SUCCESS)
        return false;
    }
    VkPushConstantRange push{};
    push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    push.size = 16 + sizeof(Visibility::Constants);
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    const VkDescriptorSetLayout uiLayouts[]{uiDescriptorLayout_, uiDescriptorLayout_,
                                            uiDescriptorLayout_, spriteMaskLayout_};
    layout.setLayoutCount = 4;
    layout.pSetLayouts = uiLayouts;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &uiPipelineLayout_) != VK_SUCCESS)
      return false;
    VkAttachmentDescription attachment{};
    attachment.format = swapchainFormat_;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    VkRenderPassCreateInfo renderPass{};
    renderPass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPass.attachmentCount = 1;
    renderPass.pAttachments = &attachment;
    renderPass.subpassCount = 1;
    renderPass.pSubpasses = &subpass;
    if (vkCreateRenderPass(device_, &renderPass, nullptr, &uiRenderPass_) != VK_SUCCESS)
      return false;
    const auto makeShader = [&](const std::uint32_t *code, std::size_t bytes, VkShaderModule &out) {
      const VkShaderModuleCreateInfo create{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                            bytes, code};
      return vkCreateShaderModule(device_, &create, nullptr, &out) == VK_SUCCESS;
    };
    VkShaderModule vertex{}, fragment{};
    if (!makeShader(ui_vert, sizeof(ui_vert), vertex) ||
        !makeShader(ui_frag, sizeof(ui_frag), fragment))
      return false;
    VkPipelineShaderStageCreateInfo stages[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          nullptr,
          0,
          VK_SHADER_STAGE_FRAGMENT_BIT,
          fragment,
          "main",
          nullptr }};
    VkVertexInputBindingDescription vertexBinding{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, position)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, uv)},
        { 2,
          0,
          VK_FORMAT_R8G8B8A8_UNORM,
          offsetof(UiVertex, color) }};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;
    const VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;
    const VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                       VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 3;
    dynamic.pDynamicStates = dynamics;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.stageCount = 2;
    pipeline.pStages = stages;
    pipeline.pVertexInputState = &vertexInput;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &rasterizer;
    pipeline.pMultisampleState = &multisample;
    pipeline.pColorBlendState = &blending;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = uiPipelineLayout_;
    pipeline.renderPass = uiRenderPass_;
    const auto result =
        vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &uiPipeline_);
    if (result == VK_SUCCESS)
      CreateTilePipeline(pipeline, 0);
    vkDestroyShaderModule(device_, fragment, nullptr);
    vkDestroyShaderModule(device_, vertex, nullptr);
    if (!Initialized(result, "vkCreateGraphicsPipelines (UI)"))
      return false;
    vertex = fragment = VK_NULL_HANDLE;
    if (!makeShader(sprite_vert, sizeof(sprite_vert), vertex) ||
        !makeShader(ui_frag, sizeof(ui_frag), fragment)) {
      if (vertex)
        vkDestroyShaderModule(device_, vertex, nullptr);
      if (fragment)
        vkDestroyShaderModule(device_, fragment, nullptr);
      return false;
    }
    stages[0].module = vertex;
    stages[1].module = fragment;
    vertexBinding.stride = sizeof(SpriteGpuInstance);
    vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
    const VkVertexInputAttributeDescription instanceAttributes[] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteGpuInstance, origin)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteGpuInstance, axisX)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteGpuInstance, axisY)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SpriteGpuInstance, uv)},
        { 4,
          0,
          VK_FORMAT_R8G8B8A8_UNORM,
          offsetof(SpriteGpuInstance, color) }};
    vertexInput.vertexAttributeDescriptionCount = 5;
    vertexInput.pVertexAttributeDescriptions = instanceAttributes;
    const auto spriteResult =
        vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &spritePipeline_);
    if (spriteResult == VK_SUCCESS)
      CreateTilePipeline(pipeline, 1);
    vkDestroyShaderModule(device_, fragment, nullptr);
    vkDestroyShaderModule(device_, vertex, nullptr);
    return Initialized(spriteResult, "vkCreateGraphicsPipelines (Sprite instances)");
  }
#endif
  SurfaceStatus CreateShadowTargets(Frame &frame, std::uint32_t resolution) {
    const auto create = [&](VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                            VkImage &image, VkDeviceMemory &memory, VkImageView &view) {
      VkImageCreateInfo descriptor{};
      descriptor.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
      descriptor.imageType = VK_IMAGE_TYPE_2D;
      descriptor.format = format;
      descriptor.extent = {resolution, resolution, 1};
      descriptor.mipLevels = descriptor.arrayLayers = 1;
      descriptor.samples = VK_SAMPLE_COUNT_1_BIT;
      descriptor.tiling = VK_IMAGE_TILING_OPTIMAL;
      descriptor.usage = usage;
      if (vkCreateImage(device_, &descriptor, nullptr, &image) != VK_SUCCESS)
        return false;
      VkMemoryRequirements requirements{};
      vkGetImageMemoryRequirements(device_, image, &requirements);
      const auto type =
          FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
      if (type == UINT32_MAX)
        return false;
      const VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                            requirements.size, type};
      if (AllocateMemory(device_, &allocation, nullptr, &memory) != VK_SUCCESS ||
          vkBindImageMemory(device_, image, memory, 0) != VK_SUCCESS)
        return false;
      const VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                           nullptr,
                                           0,
                                           image,
                                           VK_IMAGE_VIEW_TYPE_2D,
                                           format,
                                           {},
                                           {aspect, 0, 1, 0, 1}};
      return vkCreateImageView(device_, &viewInfo, nullptr, &view) == VK_SUCCESS;
    };
    if (!create(VK_FORMAT_R32_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT, Scene(frame).shadowColor, Scene(frame).shadowColorMemory,
                Scene(frame).shadowColorView) ||
        !create(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                VK_IMAGE_ASPECT_DEPTH_BIT, Scene(frame).shadowDepth, Scene(frame).shadowDepthMemory,
                Scene(frame).shadowDepthView))
      return SurfaceStatus::DeviceLost;
    const std::array attachments{Scene(frame).shadowColorView, Scene(frame).shadowDepthView};
    const VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                              nullptr,
                                              0,
                                              shadowRenderPass_,
                                              2,
                                              attachments.data(),
                                              resolution,
                                              resolution,
                                              1};
    if (vkCreateFramebuffer(device_, &framebuffer, nullptr, &Scene(frame).shadowFramebuffer) !=
        VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    return SurfaceStatus::Ready;
  }
  void RecordShadow(Frame &frame, const SceneDrawData &data,
                    std::span<const SceneInstance> instances, VkDeviceSize instanceOffset,
                    VkDeviceSize indexOffset, bool reuseTargets) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask =
        reuseTargets ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : 0;
    barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = Scene(frame).shadowColor;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const auto previousStages = reuseTargets ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                             : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    vkCmdPipelineBarrier(frame.commands, previousStages,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &barrier);
    std::array<VkClearValue, 2> clears{};
    clears[0].color = {{1, 1, 1, 1}};
    clears[1].depthStencil = {1, 0};
    const auto resolution = data.shadow->resolution;
    const VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                      nullptr,
                                      shadowRenderPass_,
                                      Scene(frame).shadowFramebuffer,
                                      {{0, 0}, {resolution, resolution}},
                                      2,
                                      clears.data()};
    vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
    const VkViewport viewport{0, 0, static_cast<float>(resolution), static_cast<float>(resolution),
                              0, 1};
    const VkRect2D scissor{{0, 0}, {resolution, resolution}};
    vkCmdSetViewport(frame.commands, 0, 1, &viewport);
    vkCmdSetScissor(frame.commands, 0, 1, &scissor);
    std::array<float, 28> constants{};
    std::copy(data.shadow->lightViewProjection.begin(), data.shadow->lightViewProjection.end(),
              constants.begin());
    vkCmdPushConstants(frame.commands, scenePbrPipelineLayout_,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(constants), constants.data());
    const SceneMeshBatch whole{0, static_cast<std::uint32_t>(data.indices.size()), 0,
                               static_cast<std::uint32_t>(instances.size()), 0};
    const auto batches =
        data.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : data.batches;
    std::optional<std::uint32_t> boundMaterial;
    for (const auto &batch : batches) {
      if (!ResolveSceneMaterial(data, batch.materialIndex).castsShadow)
        continue;
      diagnostics_.sceneShadowInstances += batch.instanceCount;
      if (boundMaterial != batch.materialIndex) {
        vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                scenePbrPipelineLayout_, 0, 1,
                                &Scene(frame).pbrDescriptors[batch.materialIndex], 0, nullptr);
        boundMaterial = batch.materialIndex;
      }
      const auto firstIndex =
          BindSceneMesh(frame, batch, &batch - batches.data(), indexOffset, instanceOffset);
      vkCmdDrawIndexed(frame.commands, batch.indexCount, batch.instanceCount, firstIndex, 0,
                       batch.firstInstance);
    }
    vkCmdEndRenderPass(frame.commands);
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
    ++diagnostics_.sceneShadowPasses;
  }
  bool CreateRefractionTarget(Frame &frame, bool reflection = false) {
    auto &target = reflection ? Scene(frame).reflectionColor : Scene(frame).refractionColor;
    auto &memory = reflection ? Scene(frame).reflectionMemory : Scene(frame).refractionMemory;
    auto &targetView = reflection ? Scene(frame).reflectionView : Scene(frame).refractionView;
    const bool reused = target != VK_NULL_HANDLE;
    // CaptureRefraction returns the snapshot to this layout and synchronizes its next copy.
    // Keep it intact until that copy instead of issuing another discard transition.
    if (reused && !reflection)
      return true;
    if (!target) {
      VkImageCreateInfo image{};
      image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
      image.imageType = VK_IMAGE_TYPE_2D;
      image.format = VK_FORMAT_R16G16B16A16_SFLOAT;
      image.extent = {width_, height_, 1};
      image.mipLevels = image.arrayLayers = 1;
      image.samples = VK_SAMPLE_COUNT_1_BIT;
      image.tiling = VK_IMAGE_TILING_OPTIMAL;
      image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | (reflection ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                                                             : VK_IMAGE_USAGE_TRANSFER_DST_BIT);
      if (vkCreateImage(device_, &image, nullptr, &target) != VK_SUCCESS)
        return false;
      VkMemoryRequirements requirements{};
      vkGetImageMemoryRequirements(device_, target, &requirements);
      const auto type =
          FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
      if (type == UINT32_MAX)
        return false;
      const VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                            requirements.size, type};
      if (AllocateMemory(device_, &allocation, nullptr, &memory) != VK_SUCCESS ||
          vkBindImageMemory(device_, target, memory, 0) != VK_SUCCESS)
        return false;
      VkImageViewCreateInfo view{};
      view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      view.image = target;
      view.viewType = VK_IMAGE_VIEW_TYPE_2D;
      view.format = image.format;
      view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      if (vkCreateImageView(device_, &view, nullptr, &targetView) != VK_SUCCESS)
        return false;
    }
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = reused ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                                         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                   : 0;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = reflection ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                   : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.dstAccessMask =
        reflection ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = target;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const auto previousStages = reused ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                             VK_PIPELINE_STAGE_TRANSFER_BIT |
                                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                       : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    vkCmdPipelineBarrier(frame.commands, previousStages,
                         reflection ? VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                    : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
    return true;
  }
  void CaptureRefraction(Frame &frame, VkImage source) {
    std::array<VkImageMemoryBarrier, 2> barriers{};
    for (auto &barrier : barriers) {
      barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    }
    barriers[0].image = source;
    barriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barriers[1].image = Scene(frame).refractionColor;
    barriers[1].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barriers[1].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(
        frame.commands,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers.data());
    VkImageCopy copy{};
    copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {width_, height_, 1};
    vkCmdCopyImage(frame.commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   Scene(frame).refractionColor, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    for (auto &barrier : barriers) {
      std::swap(barrier.oldLayout, barrier.newLayout);
      std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
    }
    barriers[0].dstAccessMask |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
    barriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 2, barriers.data());
    VkImageMemoryBarrier depth{};
    depth.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    depth.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    depth.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    depth.oldLayout = depth.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.srcQueueFamilyIndex = depth.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    depth.image = Scene(frame).sceneDepth;
    depth.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(
        frame.commands,
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, 0,
        0, nullptr, 0, nullptr, 1, &depth);
  }
  void FinishReflection(Frame &frame) {
    std::array<VkImageMemoryBarrier, 2> barriers{};
    for (auto &barrier : barriers) {
      barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    }
    auto &color = barriers[0];
    color.image = Scene(frame).reflectionColor;
    color.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    color.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    color.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    color.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    auto &depth = barriers[1];
    depth.image = Scene(frame).sceneDepth;
    depth.oldLayout = depth.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.srcAccessMask =
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    depth.dstAccessMask = depth.srcAccessMask;
    depth.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(
        frame.commands,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        0, 0, nullptr, 0, nullptr, 2, barriers.data());
  }
  SurfaceStatus CompositeHdr(Frame &frame) {
    const VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                 nullptr, uiDescriptorPool_, 1,
                                                 &uiDescriptorLayout_};
    if (vkAllocateDescriptorSets(device_, &allocation, &Scene(frame).toneDescriptor) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    const VkDescriptorImageInfo image{uiSampler_, Scene(frame).sceneColorView,
                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                     nullptr,
                                     Scene(frame).toneDescriptor,
                                     0,
                                     0,
                                     1,
                                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                     &image,
                                     nullptr,
                                     nullptr};
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    const VkFramebufferCreateInfo target{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                         nullptr,
                                         0,
                                         uiRenderPass_,
                                         1,
                                         &imageViews_[imageIndex_],
                                         width_,
                                         height_,
                                         1};
    if (vkCreateFramebuffer(device_, &target, nullptr, &Scene(frame).toneFramebuffer) != VK_SUCCESS)
      return SurfaceStatus::DeviceLost;
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = Scene(frame).sceneColor;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass = uiRenderPass_;
    begin.framebuffer = Scene(frame).toneFramebuffer;
    begin.renderArea.extent = {width_, height_};
    vkCmdBeginRenderPass(frame.commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, tonePipeline_);
    const VkViewport viewport{0, 0, static_cast<float>(width_), static_cast<float>(height_), 0, 1};
    const VkRect2D scissor{{0, 0}, {width_, height_}};
    vkCmdSetViewport(frame.commands, 0, 1, &viewport);
    vkCmdSetScissor(frame.commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, tonePipelineLayout_, 0,
                            1, &Scene(frame).toneDescriptor, 0, nullptr);
    const auto settings = PackToneParameters(
        sceneExposure_,
        swapchainFormat_ != VK_FORMAT_B8G8R8A8_SRGB && swapchainFormat_ != VK_FORMAT_R8G8B8A8_SRGB,
        sceneBloom_, sceneColorGrade_, width_, height_, sceneDepthOfField_, sceneAntiAliasing_,
        sceneOcclusion_);
    vkCmdPushConstants(frame.commands, tonePipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(settings), settings.data());
    vkCmdBindVertexBuffers(frame.commands, 0, 1, &Scene(frame).sceneUpload,
                           &Scene(frame).toneVertexOffset);
    vkCmdDraw(frame.commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(frame.commands);
    sceneComposited_ = true;
    ++diagnostics_.sceneComposites;
    return SurfaceStatus::Ready;
  }
  bool CreateSceneResources() {
    const VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT, 0, 112};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &uiDescriptorLayout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &scenePipelineLayout_) != VK_SUCCESS)
      return false;
    std::array<VkAttachmentDescription, 2> attachments{};
    attachments[0].format = swapchainFormat_;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = VK_FORMAT_D32_SFLOAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference depthAttachment{1,
                                                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depthAttachment;
    const VkSubpassDependency dependency{
        VK_SUBPASS_EXTERNAL,
        0,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        0};
    VkRenderPassCreateInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    pass.attachmentCount = 2;
    pass.pAttachments = attachments.data();
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    pass.dependencyCount = 1;
    pass.pDependencies = &dependency;
    if (vkCreateRenderPass(device_, &pass, nullptr, &sceneRenderPass_) != VK_SUCCESS)
      return false;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    // Clear/load passes share pipelines, so their dependencies must also match. Keep the
    // load pass's color-read synchronization in both compatible render passes.
    if (vkCreateRenderPass(device_, &pass, nullptr, &sceneOverlayRenderPass_) != VK_SUCCESS)
      return false;
    const auto makeShader = [&](const std::uint32_t *code, std::size_t bytes, VkShaderModule &out) {
      const VkShaderModuleCreateInfo create{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                            bytes, code};
      return vkCreateShaderModule(device_, &create, nullptr, &out) == VK_SUCCESS;
    };
    VkShaderModule vertex{}, fragment{};
    if (!makeShader(scene_vert, sizeof(scene_vert), vertex) ||
        !makeShader(scene_frag, sizeof(scene_frag), fragment))
      return false;
    const VkPipelineShaderStageCreateInfo stages[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}};
    const VkVertexInputBindingDescription vertexBindings[]{
        {0, sizeof(SceneVertex), VK_VERTEX_INPUT_RATE_VERTEX},
        {1, sizeof(SceneInstanceUpload), VK_VERTEX_INPUT_RATE_INSTANCE}};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SceneVertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SceneVertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SceneVertex, uv)},
        {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, model) + 0},
        {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, model) + 16},
        {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, model) + 32},
        {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, normal) + 0},
        {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, normal) + 16},
        {8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, normal) + 32},
        {9, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneInstanceUpload, color)}};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 2;
    vertexInput.pVertexBindingDescriptions = vertexBindings;
    vertexInput.vertexAttributeDescriptionCount = 10;
    vertexInput.pVertexAttributeDescriptions = attributes;
    const VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_FALSE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;
    const VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                       VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 3;
    dynamic.pDynamicStates = dynamics;
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.stageCount = 2;
    pipeline.pStages = stages;
    pipeline.pVertexInputState = &vertexInput;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &rasterizer;
    pipeline.pMultisampleState = &multisample;
    pipeline.pDepthStencilState = &depth;
    pipeline.pColorBlendState = &blending;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = scenePipelineLayout_;
    pipeline.renderPass = sceneRenderPass_;
    const auto result =
        vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &scenePipeline_);
    vkDestroyShaderModule(device_, fragment, nullptr);
    vkDestroyShaderModule(device_, vertex, nullptr);
    if (!Initialized(result, "vkCreateGraphicsPipelines (scene)"))
      return false;
    std::array<VkDescriptorSetLayoutBinding, 10> materialBindings{};
    for (std::uint32_t map = 0; map < 4; ++map)
      materialBindings[map] = {map, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    materialBindings[4] = {4, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    for (std::uint32_t map = 5; map < 10; ++map)
      materialBindings[map] = {map, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    const VkDescriptorSetLayoutCreateInfo materialLayout{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
        static_cast<std::uint32_t>(materialBindings.size()), materialBindings.data()};
    if (vkCreateDescriptorSetLayout(device_, &materialLayout, nullptr, &pbrMaterialLayout_) !=
        VK_SUCCESS)
      return false;
    const std::array poolSizes{
        VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                             64 * kMaxFrames * detail::SceneViewAdmission::kMaximumViews},
        VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                             9 * 64 * kMaxFrames * detail::SceneViewAdmission::kMaximumViews}};
    const VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                          nullptr,
                                          VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
                                          64 * kMaxFrames *
                                              detail::SceneViewAdmission::kMaximumViews,
                                          static_cast<std::uint32_t>(poolSizes.size()),
                                          poolSizes.data()};
    if (vkCreateDescriptorPool(device_, &pool, nullptr, &pbrMaterialPool_) != VK_SUCCESS)
      return false;
    const VkPushConstantRange pbrPush{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                      112};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &pbrMaterialLayout_;
    layout.pPushConstantRanges = &pbrPush;
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &scenePbrPipelineLayout_) != VK_SUCCESS)
      return false;
    if (!makeShader(scene_pbr_spirv_vert, sizeof(scene_pbr_spirv_vert), vertex) ||
        !makeShader(scene_pbr_spirv_frag, sizeof(scene_pbr_spirv_frag), fragment))
      return false;
    const VkPipelineShaderStageCreateInfo pbrStages[]{
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}};
    std::array<VkVertexInputAttributeDescription, 11> pbrAttributes{};
    std::copy(std::begin(attributes), std::end(attributes), pbrAttributes.begin());
    pbrAttributes[10] = {10, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SceneVertex, tangent)};
    vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(pbrAttributes.size());
    vertexInput.pVertexAttributeDescriptions = pbrAttributes.data();
    VkFormatProperties shadowFormat{};
    vkGetPhysicalDeviceFormatProperties(physical_, VK_FORMAT_R32_SFLOAT, &shadowFormat);
    const auto requiredShadow =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((shadowFormat.optimalTilingFeatures & requiredShadow) == requiredShadow) {
      attachments[0].format = VK_FORMAT_R32_SFLOAT;
      attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      pass.pDependencies = &dependency;
      if (vkCreateRenderPass(device_, &pass, nullptr, &shadowRenderPass_) != VK_SUCCESS)
        return false;
      VkShaderModule shadowFragment{};
      if (!makeShader(scene_pbr_spirv_shadow_frag, sizeof(scene_pbr_spirv_shadow_frag),
                      shadowFragment))
        return false;
      const VkPipelineShaderStageCreateInfo shadowStages[]{
          pbrStages[0],
          {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
           VK_SHADER_STAGE_FRAGMENT_BIT, shadowFragment, "main", nullptr}};
      pipeline.pStages = shadowStages;
      pipeline.layout = scenePbrPipelineLayout_;
      pipeline.renderPass = shadowRenderPass_;
      const auto shadowResult = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline,
                                                          nullptr, &shadowPipeline_);
      vkDestroyShaderModule(device_, shadowFragment, nullptr);
      if (shadowResult != VK_SUCCESS)
        return false;
    }
    pipeline.renderPass = sceneRenderPass_;
    pipeline.layout = scenePbrPipelineLayout_;
    pipeline.pStages = pbrStages;
    const auto pbrResult = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr,
                                                     &scenePbrPipeline_);
    if (!Initialized(pbrResult, "vkCreateGraphicsPipelines (shared PBR)"))
      return false;
    VkFormatProperties hdrFormat{};
    vkGetPhysicalDeviceFormatProperties(physical_, VK_FORMAT_R16G16B16A16_SFLOAT, &hdrFormat);
    const auto hdrFeatures = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                             VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                             VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((hdrFormat.optimalTilingFeatures & hdrFeatures) != hdrFeatures) {
      vkDestroyShaderModule(device_, fragment, nullptr);
      vkDestroyShaderModule(device_, vertex, nullptr);
      return true; // Legacy targets remain supported; DrawScene reports unsupported HDR.
    }
    attachments[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    auto hdrDependency = dependency;
    hdrDependency.dstAccessMask |=
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    pass.pDependencies = &hdrDependency;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (vkCreateRenderPass(device_, &pass, nullptr, &sceneHdrRenderPass_) != VK_SUCCESS)
      return false;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    if (vkCreateRenderPass(device_, &pass, nullptr, &sceneHdrLoadRenderPass_) != VK_SUCCESS)
      return false;
    pipeline.renderPass = sceneHdrRenderPass_;
    const auto hdrResult = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr,
                                                     &sceneHdrPipeline_);
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_CONSTANT_COLOR;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.alphaBlendOp = VK_BLEND_OP_MIN;
    depth.depthWriteEnable = VK_FALSE;
    VkResult blendResult = VK_SUCCESS;
    if (hdrFormat.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)
      blendResult = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr,
                                              &sceneHdrBlendPipeline_);
    blend.blendEnable = VK_FALSE;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    depth.depthWriteEnable = VK_TRUE;
    vkDestroyShaderModule(device_, fragment, nullptr);
    vkDestroyShaderModule(device_, vertex, nullptr);
    if (!Initialized(hdrResult, "vkCreateGraphicsPipelines (HDR)") ||
        !Initialized(blendResult, "vkCreateGraphicsPipelines (HDR blend)"))
      return false;
    const VkPushConstantRange tonePush{VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof(ToneParametersUpload)};
    layout.pSetLayouts = &uiDescriptorLayout_;
    layout.pPushConstantRanges = &tonePush;
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &tonePipelineLayout_) != VK_SUCCESS ||
        !makeShader(scene_tonemap_spirv_vert, sizeof(scene_tonemap_spirv_vert), vertex) ||
        !makeShader(scene_tonemap_spirv_frag, sizeof(scene_tonemap_spirv_frag), fragment))
      return false;
    const VkPipelineShaderStageCreateInfo toneStages[]{
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}};
    const VkVertexInputBindingDescription toneBinding{0, 4 * sizeof(float),
                                                      VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription toneAttributes[]{
        {0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float)}};
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &toneBinding;
    vertexInput.vertexAttributeDescriptionCount = 2;
    vertexInput.pVertexAttributeDescriptions = toneAttributes;
    depth.depthTestEnable = depth.depthWriteEnable = VK_FALSE;
    pipeline.pStages = toneStages;
    pipeline.layout = tonePipelineLayout_;
    pipeline.renderPass = uiRenderPass_;
    const auto toneResult =
        vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &tonePipeline_);
    vkDestroyShaderModule(device_, fragment, nullptr);
    vkDestroyShaderModule(device_, vertex, nullptr);
    return Initialized(toneResult, "vkCreateGraphicsPipelines (tone mapping)");
  }
  void DestroySwapchain(bool preserve_textures = false) {
    DestroyTwoDLinear();
    for (auto &frame : frames_) {
      // A failed drain during device loss does not establish completion.
      if ((frame.timingSequence || frame.visibility.submitted) &&
          vkGetFenceStatus(device_, frame.fence) == VK_SUCCESS)
        CollectGpuTiming(frame);
      DestroyTileStorage(frame);
      if (frame.visibilityPool)
        vkDestroyQueryPool(device_, frame.visibilityPool, nullptr);
      if (frame.performance)
        vkDestroyQueryPool(device_, frame.performance, nullptr);
      if (frame.graphicsStats)
        vkDestroyQueryPool(device_, frame.graphicsStats, nullptr);
      if (frame.computeStats)
        vkDestroyQueryPool(device_, frame.computeStats, nullptr);
      if (frame.timestamps)
        vkDestroyQueryPool(device_, frame.timestamps, nullptr);
      DestroySceneFrame(frame);
      DestroyUpload(frame);
      if (frame.compute)
        vkFreeCommandBuffers(device_, computePool_, 1, &frame.compute);
      if (frame.sparseAfter)
        vkDestroySemaphore(device_, frame.sparseAfter, nullptr);
      if (frame.sparseReady)
        vkDestroySemaphore(device_, frame.sparseReady, nullptr);
      if (frame.computed)
        vkDestroySemaphore(device_, frame.computed, nullptr);
      if (frame.copy)
        vkFreeCommandBuffers(device_, copyPool_, 1, &frame.copy);
      if (frame.copied)
        vkDestroySemaphore(device_, frame.copied, nullptr);
      if (frame.commands)
        vkFreeCommandBuffers(device_, commandPool_, 1, &frame.commands);
      if (frame.fence)
        vkDestroyFence(device_, frame.fence, nullptr);
      if (frame.available)
        vkDestroySemaphore(device_, frame.available, nullptr);
    }
    frames_.clear();
    lastSubmittedSlot_ = UINT32_MAX;
    if (imageReady_)
      vkDestroyFence(device_, imageReady_, nullptr);
    imageReady_ = VK_NULL_HANDLE;
    for (const auto semaphore : presentReady_)
      if (semaphore)
        vkDestroySemaphore(device_, semaphore, nullptr);
    presentReady_.clear();
    if (shadowPipeline_)
      vkDestroyPipeline(device_, shadowPipeline_, nullptr);
    if (shadowRenderPass_)
      vkDestroyRenderPass(device_, shadowRenderPass_, nullptr);
    shadowPipeline_ = VK_NULL_HANDLE;
    shadowRenderPass_ = VK_NULL_HANDLE;
    if (tonePipeline_)
      vkDestroyPipeline(device_, tonePipeline_, nullptr);
    if (tonePipelineLayout_)
      vkDestroyPipelineLayout(device_, tonePipelineLayout_, nullptr);
    if (sceneHdrPipeline_)
      vkDestroyPipeline(device_, sceneHdrPipeline_, nullptr);
    if (sceneHdrLoadRenderPass_)
      vkDestroyRenderPass(device_, sceneHdrLoadRenderPass_, nullptr);
    sceneHdrLoadRenderPass_ = VK_NULL_HANDLE;
    if (sceneHdrRenderPass_)
      vkDestroyRenderPass(device_, sceneHdrRenderPass_, nullptr);
    tonePipeline_ = sceneHdrPipeline_ = VK_NULL_HANDLE;
    tonePipelineLayout_ = VK_NULL_HANDLE;
    sceneHdrRenderPass_ = VK_NULL_HANDLE;
    if (sceneHdrBlendPipeline_)
      vkDestroyPipeline(device_, sceneHdrBlendPipeline_, nullptr);
    sceneHdrBlendPipeline_ = VK_NULL_HANDLE;
    if (scenePbrPipeline_)
      vkDestroyPipeline(device_, scenePbrPipeline_, nullptr);
    if (scenePbrPipelineLayout_)
      vkDestroyPipelineLayout(device_, scenePbrPipelineLayout_, nullptr);
    if (pbrMaterialPool_)
      vkDestroyDescriptorPool(device_, pbrMaterialPool_, nullptr);
    if (pbrMaterialLayout_)
      vkDestroyDescriptorSetLayout(device_, pbrMaterialLayout_, nullptr);
    scenePbrPipeline_ = VK_NULL_HANDLE;
    scenePbrPipelineLayout_ = VK_NULL_HANDLE;
    pbrMaterialPool_ = VK_NULL_HANDLE;
    pbrMaterialLayout_ = VK_NULL_HANDLE;
    if (scenePipeline_)
      vkDestroyPipeline(device_, scenePipeline_, nullptr);
    if (scenePipelineLayout_)
      vkDestroyPipelineLayout(device_, scenePipelineLayout_, nullptr);
    if (sceneRenderPass_)
      vkDestroyRenderPass(device_, sceneRenderPass_, nullptr);
    if (sceneOverlayRenderPass_)
      vkDestroyRenderPass(device_, sceneOverlayRenderPass_, nullptr);
    scenePipeline_ = VK_NULL_HANDLE;
    scenePipelineLayout_ = VK_NULL_HANDLE;
    sceneRenderPass_ = VK_NULL_HANDLE;
    sceneOverlayRenderPass_ = VK_NULL_HANDLE;
    DestroyUiResources(preserve_textures);
    if (tileSetLayout_)
      vkDestroyDescriptorSetLayout(device_, tileSetLayout_, nullptr);
    tileSetLayout_ = VK_NULL_HANDLE;
    for (const auto view : imageViews_)
      vkDestroyImageView(device_, view, nullptr);
    imageViews_.clear();
    images_.clear();
    if (swapchain_)
      vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    gpuMemory_.ReleaseImages();
  }
  bool Recreate() {
    VkSurfaceCapabilitiesKHR capabilities{};
    if (!Initialized(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &capabilities),
                     "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
      return false;
    std::uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &formatCount, formats.data());
    if (formats.empty()) {
      std::fprintf(stderr, "Vulkan presentation initialization failed: no surface formats\n");
      return false;
    }
    auto selected = formats.front();
    if (const auto rgba = std::find_if(formats.begin(), formats.end(),
                                       [](const auto &format) {
                                         return format.format == VK_FORMAT_R8G8B8A8_UNORM ||
                                                format.format == VK_FORMAT_R8G8B8A8_SRGB;
                                       });
        rgba != formats.end())
      selected = *rgba;
    if (srgbUiOutput_) {
      const auto srgb = std::find_if(formats.begin(), formats.end(), [](const auto &format) {
        return (format.format == VK_FORMAT_R8G8B8A8_SRGB ||
                format.format == VK_FORMAT_B8G8R8A8_SRGB) &&
               format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
      });
      if (srgb == formats.end()) {
        std::fprintf(stderr, "Vulkan 2D output requires an sRGB surface format\n");
        return false;
      }
      selected = *srgb;
    }
    if (requestedColorSpace_ == ColorSpace::Hdr10) {
      const auto hdr = std::find_if(formats.begin(), formats.end(), [](const auto &format) {
        return format.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT;
      });
      if (hdr != formats.end()) {
        selected = *hdr;
        diagnostics_.negotiatedColorSpace = ColorSpace::Hdr10;
      }
    }
    std::uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &modeCount, nullptr);
    std::vector<VkPresentModeKHR> modes(modeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &modeCount, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (requestedPresentMode_ == PresentMode::Immediate &&
        std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_IMMEDIATE_KHR) != modes.end()) {
      mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
      diagnostics_.negotiatedPresentMode = PresentMode::Immediate;
    }
    VkExtent2D extent{width_, height_};
    if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
      extent = capabilities.currentExtent;
    extent.width = std::clamp(extent.width, capabilities.minImageExtent.width,
                              capabilities.maxImageExtent.width);
    extent.height = std::clamp(extent.height, capabilities.minImageExtent.height,
                               capabilities.maxImageExtent.height);
    width_ = extent.width;
    height_ = extent.height;
    VkSwapchainCreateInfoKHR create{};
    create.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    create.surface = surface_;
    create.minImageCount =
        std::clamp(requestedFrames_, capabilities.minImageCount,
                   capabilities.maxImageCount ? capabilities.maxImageCount : UINT32_MAX);
    create.imageFormat = selected.format;
    create.imageColorSpace = selected.colorSpace;
    create.imageExtent = extent;
    create.imageArrayLayers = 1;
    create.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    captureAvailable_ =
        captureRequested_ && (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) &&
        (selected.format == VK_FORMAT_R8G8B8A8_UNORM ||
         selected.format == VK_FORMAT_R8G8B8A8_SRGB ||
         selected.format == VK_FORMAT_B8G8R8A8_UNORM || selected.format == VK_FORMAT_B8G8R8A8_SRGB);
    if (captureAvailable_)
      create.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    create.preTransform = capabilities.currentTransform;
    create.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    create.presentMode = mode;
    create.clipped = VK_TRUE;
    if (!gpuMemory_.Images(width_, height_, create.minImageCount))
      return false;
    if (!Initialized(vkCreateSwapchainKHR(device_, &create, nullptr, &swapchain_),
                     "vkCreateSwapchainKHR"))
      return false;
    swapchainFormat_ = selected.format;
    diagnostics_.uiTargetEncodesSrgb = selected.format == VK_FORMAT_R8G8B8A8_SRGB ||
                                       selected.format == VK_FORMAT_B8G8R8A8_SRGB ||
                                       selected.format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    std::uint32_t imageCount = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr);
    if (!gpuMemory_.Images(width_, height_, imageCount)) {
      vkDestroySwapchainKHR(device_, swapchain_, nullptr);
      swapchain_ = VK_NULL_HANDLE;
      gpuMemory_.ReleaseImages();
      return false;
    }
    images_.resize(imageCount);
    vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, images_.data());
    presentReady_.resize(imageCount);
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (auto &ready : presentReady_)
      if (!Initialized(vkCreateSemaphore(device_, &semaphore, nullptr, &ready),
                       "vkCreateSemaphore (present image)"))
        return false;
    imageViews_.resize(imageCount);
    for (std::size_t index = 0; index < images_.size(); ++index) {
      VkImageViewCreateInfo view{};
      view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      view.image = images_[index];
      view.viewType = VK_IMAGE_VIEW_TYPE_2D;
      view.format = swapchainFormat_;
      view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      if (!Initialized(vkCreateImageView(device_, &view, nullptr, &imageViews_[index]),
                       "vkCreateImageView"))
        return false;
    }
#if defined(NEXORA_HAS_NATIVE_UI_SHADERS)
    RefreshBudget();
    const auto beforePipelines = gpuMemory_.Usage();
    if (!CreateUiResources() || !CreateSceneResources())
      return false;
    gpuMemory_.Calibrate(true, beforePipelines, [&] { RefreshBudget(); });
#endif
    frames_.resize(std::min<std::size_t>(requestedFrames_, images_.size()));
    std::vector<VkCommandBuffer> commands(frames_.size());
    VkCommandBufferAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = commandPool_;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = static_cast<std::uint32_t>(commands.size());
    if (!Initialized(vkAllocateCommandBuffers(device_, &allocate, commands.data()),
                     "vkAllocateCommandBuffers"))
      return false;
    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    if (mode == VK_PRESENT_MODE_FIFO_KHR &&
        !Initialized(vkCreateFence(device_, &fence, nullptr, &imageReady_),
                     "vkCreateFence (FIFO image readiness)"))
      return false;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (std::size_t index = 0; index < frames_.size(); ++index) {
      frames_[index].commands = commands[index];
      auto &slot = frames_[index];
      auto auxiliary = [&](VkCommandPool pool, VkSemaphore &ready, VkCommandBuffer &batch) {
        if (!pool)
          return;
        if (vkCreateSemaphore(device_, &semaphore, nullptr, &ready) != VK_SUCCESS) {
          ready = VK_NULL_HANDLE;
          return;
        }
        allocate.commandPool = pool;
        allocate.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device_, &allocate, &batch) != VK_SUCCESS) {
          batch = VK_NULL_HANDLE;
          vkDestroySemaphore(device_, ready, nullptr);
          ready = VK_NULL_HANDLE;
        }
      };
      if (sparseAtlases_.Supported()) {
        VkSemaphore after{}, ready{};
        if (vkCreateSemaphore(device_, &semaphore, nullptr, &after) != VK_SUCCESS)
          sparseAtlases_.Configure(true, false);
        else if (vkCreateSemaphore(device_, &semaphore, nullptr, &ready) != VK_SUCCESS) {
          vkDestroySemaphore(device_, after, nullptr);
          sparseAtlases_.Configure(true, false);
        } else {
          slot.sparseAfter = after;
          slot.sparseReady = ready;
        }
      }
      auxiliary(copyPool_, slot.copied, slot.copy);
      auxiliary(computePool_, slot.computed, slot.compute);
      if (sparseAtlases_.Supported()) {
        VkQueryPoolCreateInfo query{};
        query.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        query.queryType = VK_QUERY_TYPE_OCCLUSION;
        query.queryCount = Visibility::Limit;
        if (vkCreateQueryPool(device_, &query, nullptr, &slot.visibilityPool) != VK_SUCCESS)
          slot.visibilityPool = VK_NULL_HANDLE;
      }
      slot.performance = performance_.Create(device_);
      if (pipelineStats_) {
        VkQueryPoolCreateInfo query{};
        query.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        query.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
        query.queryCount = 1;
        query.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT |
                                   VK_QUERY_PIPELINE_STATISTIC_CLIPPING_INVOCATIONS_BIT |
                                   VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT |
                                   VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT;
        if (twoDComputeQueue_)
          query.pipelineStatistics |= VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;
        if (vkCreateQueryPool(device_, &query, nullptr, &slot.graphicsStats) != VK_SUCCESS)
          slot.graphicsStats = VK_NULL_HANDLE;
        query.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;
        if (slot.graphicsStats && slot.compute &&
            vkCreateQueryPool(device_, &query, nullptr, &slot.computeStats) != VK_SUCCESS)
          slot.computeStats = VK_NULL_HANDLE;
      }
      if (diagnostics_.gpuTiming.source == GpuTimingSource::VulkanTimestamps) {
        VkQueryPoolCreateInfo query{};
        query.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        query.queryType = VK_QUERY_TYPE_TIMESTAMP;
        // Graphics/inline skin [0,4), alternating copy [4,8), compute and
        // the first off-queue dispatch [8,12). Each queue resets its own range.
        query.queryCount = slot.compute ? 12 : 8;
        // Optional profiling allocation never makes otherwise valid rendering unavailable.
        if (vkCreateQueryPool(device_, &query, nullptr, &frames_[index].timestamps) != VK_SUCCESS)
          frames_[index].timestamps = VK_NULL_HANDLE;
      }
      if (vkCreateSemaphore(device_, &semaphore, nullptr, &frames_[index].available) !=
              VK_SUCCESS ||
          vkCreateFence(device_, &fence, nullptr, &frames_[index].fence) != VK_SUCCESS)
        return false;
    }
    return true;
  }
  std::thread::id thread_;
  std::uint32_t lastSubmittedSlot_{UINT32_MAX};
  std::uint32_t width_{}, height_{}, queueFamily_{}, imageIndex_{}, frame_{};
  ColorSpace requestedColorSpace_{};
  PresentMode requestedPresentMode_{};
  detail::VulkanPerformance performance_;
  bool gpuTimingEnabled_{}, pipelineStats_{};
  bool captureRequested_{}, captureAvailable_{};
  bool srgbUiOutput_{};
  std::uint32_t requestedFrames_{};
  bool valid_{}, destroyed_{}, acquired_{};
  std::atomic<std::uint32_t> pendingWidth_{}, pendingHeight_{};
  std::atomic_bool dirty_{};
#if defined(__linux__)
  Display *display_{};
  ::Window nativeWindow_{};
#else
  HWND nativeWindow_{};
#endif
  VkInstance instance_{};
  VkPhysicalDevice physical_{};
  bool bcTextures_{};
  VkDevice device_{};
  VkQueue queue_{}, copyQueue_{}, computeQueue_{};
  VkCommandPool copyPool_{}, computePool_{};
  std::uint32_t copyFamily_{}, computeFamily_{};
  nexora::rhi::detail::VulkanTransferGrid transferGrid_{};
  bool calibratedTimestamps_{};
  unsigned timestampBits_{}, copyTimestampBits_{}, computeTimestampBits_{};
  detail::ComputeWindow computeWindow_;
  detail::CopyWindow copyWindow_;
  nexora::rhi::detail::VulkanClock queueClock_, copyClock_;
  double timestampPeriodNs_{};
  std::uint64_t timingSequence_{};
  VkSurfaceKHR surface_{};
  VkSwapchainKHR swapchain_{};
  VkFence imageReady_{};
  VkCommandPool commandPool_{};
  VkFormat swapchainFormat_{};
  std::vector<VkImage> images_;
  std::vector<VkSemaphore> presentReady_;
  std::vector<VkImageView> imageViews_;
  std::vector<Frame> frames_;
  std::unordered_map<std::uint64_t, UiTexture> uiTextures_;
  std::unordered_map<std::uint64_t, UiTexture> sceneTextures_;
  std::unordered_map<std::uint64_t, UiTexture> linearSceneTextures_;
  VkDescriptorSetLayout uiDescriptorLayout_{};
  VkDescriptorPool uiDescriptorPool_{};
  VkSampler uiSampler_{};
  VkSampler uiNearestSampler_{};
  VkSampler environmentSampler_{};
  VkPipelineLayout uiPipelineLayout_{};
  VkRenderPass uiRenderPass_{};
  VkPipeline uiPipeline_{};
  VkPipeline spritePipeline_{};
  VkPipelineLayout scenePipelineLayout_{};
  VkRenderPass sceneRenderPass_{};
  VkRenderPass sceneOverlayRenderPass_{};
  VkPipeline scenePipeline_{};
  VkPipeline sceneHdrBlendPipeline_{};
  VkPipeline scenePbrPipeline_{};
  VkPipelineLayout scenePbrPipelineLayout_{};
  VkDescriptorSetLayout pbrMaterialLayout_{};
  VkDescriptorPool pbrMaterialPool_{};
  detail::SceneViewAdmission sceneViews_;
  detail::SceneUiComposition sceneUi_;
  std::size_t sceneViewSlot_{};
  bool sceneRendered_{};
  bool sceneOffscreen_{}, sceneComposited_{}, sceneHdr_{};
  float sceneExposure_ = 1.0F;
  SceneBloom sceneBloom_{0, 1, 12};
  SceneColorGrade sceneColorGrade_{};
  SceneDepthOfField sceneDepthOfField_{10, 0, 12};
  SceneScreenSpaceOcclusion sceneOcclusion_{0};
  bool sceneAntiAliasing_ = false;
  VkSampler shadowSampler_{};
  VkRenderPass shadowRenderPass_{};
  VkPipeline shadowPipeline_{};
  VkRenderPass sceneHdrRenderPass_{}, sceneHdrLoadRenderPass_{};
  VkPipeline sceneHdrPipeline_{}, tonePipeline_{};
  VkPipelineLayout tonePipelineLayout_{};
  bool transferTarget_{};
  SurfaceDiagnostics diagnostics_{};
  detail::MeshPages<VulkanBufferAllocation> meshResidency_;
};
} // namespace

std::unique_ptr<ISurface> CreateVulkanSurface(const SurfaceDescriptor &descriptor,
                                              Window::IWindowSystem &windows) {
  auto surface = std::make_unique<VulkanSurface>(descriptor, windows);
  return surface;
}
} // namespace Nexora::Presentation
