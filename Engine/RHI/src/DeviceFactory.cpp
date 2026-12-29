#include "Nexora/Core/Diagnostics.h"
#include "Nexora/RHI/Device.h"

#include "Nexora/RHI/GpuBudget.h"
#include <map>
#include <stdexcept>

namespace nexora::rhi {
std::shared_ptr<GpuBudgetDomain> SharedGpuBudget(GpuAdapterKey key) {
  static std::mutex mutex;
  static std::map<decltype(key.bytes), std::weak_ptr<GpuBudgetDomain>> registry;
  std::lock_guard lock(mutex);
  auto &slot = registry[key.bytes];
  if (auto current = slot.lock())
    return current;
  auto domain = std::make_shared<GpuBudgetDomain>();
  slot = domain;
  return domain;
}
#if defined(_WIN32) && defined(NEXORA_ENABLE_NATIVE_BACKENDS)
std::unique_ptr<Device> CreateDirect3D12Device(const DeviceCreationOptions &);
#else
std::unique_ptr<Device> CreateDirect3D12Device(const DeviceCreationOptions &) {
  throw std::runtime_error("Direct3D12 backend is only available on Windows");
}
#endif

#if defined(__APPLE__) && defined(NEXORA_ENABLE_NATIVE_BACKENDS)
std::unique_ptr<Device> CreateMetalDevice(const DeviceCreationOptions &);
#else
std::unique_ptr<Device> CreateMetalDevice(const DeviceCreationOptions &) {
  throw std::runtime_error("Metal backend is only available on Apple platforms");
}
#endif

#if (defined(_WIN32) || (defined(__unix__) && !defined(__APPLE__))) &&                             \
    defined(NEXORA_ENABLE_NATIVE_BACKENDS) && defined(NEXORA_ENABLE_VULKAN_BACKEND)
std::unique_ptr<Device> CreateVulkanDevice(const DeviceCreationOptions &);
#else
std::unique_ptr<Device> CreateVulkanDevice(const DeviceCreationOptions &) {
  throw std::runtime_error("Vulkan backend is not built for this platform");
}
#endif
std::unique_ptr<Device> CreateDevice(Backend backend) {
  return CreateDeviceWithOptions(backend, {});
}
std::unique_ptr<Device> CreateDeviceWithOptions(Backend backend,
                                                const DeviceCreationOptions &options) {
  switch (options.d3d12_adapter_policy) {
  case D3D12AdapterPolicy::Default:
    break;
  case D3D12AdapterPolicy::Software:
  case D3D12AdapterPolicy::PreferHardware:
  case D3D12AdapterPolicy::RequireHardware:
    if (backend != Backend::Direct3D12)
      throw std::invalid_argument("adapter policy is D3D12-only");
    break;
  default:
    throw std::invalid_argument("unknown D3D12 adapter policy");
  }
  if (options.enable_d3d12_preview_runtime && backend != Backend::Direct3D12)
    throw std::invalid_argument("preview runtime is D3D12-only");
  if (options.metal_linear_texture_pages &&
      (backend != Backend::Metal ||
       (!options.gpu_memory_budget_bytes && !options.auto_gpu_memory_budget)))
    throw std::invalid_argument("linear texture pages require a managed Metal device");
  if (options.gpu_driver_reserve_bytes && !options.gpu_memory_budget_bytes &&
      !options.auto_gpu_memory_budget)
    throw std::invalid_argument("GPU driver reserve requires a budget");
  if ((options.gpu_memory_budget_bytes || options.auto_gpu_memory_budget) &&
      (backend == Backend::Null || !options.gpu_buffer_page_bytes ||
       options.gpu_buffer_page_bytes % 65536 != 0))
    throw std::invalid_argument("GPU budgets require native devices and 64 KiB page multiples");
  if (options.enable_native_submission_timeline && backend == Backend::Null)
    throw std::invalid_argument("native submission timelines require a native backend");
  if (options.enable_native_queue_handoffs && !options.enable_native_submission_timeline)
    throw std::invalid_argument("native queue handoffs require an explicit native timeline");
  if (options.enable_cross_family_queues && backend != Backend::Vulkan)
    throw std::invalid_argument("cross-family queues require Vulkan");
  if (options.enable_gpu_memory_reuse && backend == Backend::Null)
    throw std::invalid_argument("allocation reuse requires a native backend");
  if (options.enable_cross_family_queues && !options.enable_independent_queues)
    throw std::invalid_argument("cross-family queues require independent submission");
  if (options.enable_independent_queues &&
      (!options.enable_native_queue_handoffs || !options.enable_owned_deferred_submission))
    throw std::invalid_argument("independent queues require owned native handoffs");
  if (options.enable_native_copy_queue && !options.enable_independent_queues)
    throw std::invalid_argument("Copy requires independent queues");
  const auto create = [&]() -> std::unique_ptr<Device> {
    switch (backend) {
    case Backend::Null:
      return CreateValidationDevice();
    case Backend::Direct3D12:
      return CreateDirect3D12Device(options);
    case Backend::Vulkan:
      return CreateVulkanDevice(options);
    case Backend::Metal:
      return CreateMetalDevice(options);
    }
    throw std::invalid_argument("unknown RHI backend");
  };
  auto device = create();
  const auto caps = device->Capabilities();
  if (options.enable_native_submission_timeline && !caps.native_submission_timeline_enabled)
    throw std::runtime_error("requested native submission timeline is unavailable");
  if (options.enable_native_queue_handoffs && !caps.native_queue_handoffs_enabled)
    throw std::runtime_error("requested native queue handoffs are unavailable");
  if ((options.enable_gpu_memory_reuse && !caps.gpu_memory_reuse_enabled) ||
      (options.enable_independent_queues && !caps.independent_queues_enabled) ||
      (options.enable_native_copy_queue && !caps.native_copy_queue_enabled) ||
      (options.enable_cross_family_queues && !caps.cross_family_queues_enabled))
    throw std::runtime_error("requested GPU queue topology unavailable");
  constexpr std::array names{"Null", "Direct3D12", "Vulkan", "Metal"};
  core::SetDiagnosticMetadata("renderer.backend", names[static_cast<unsigned>(backend)]);
  core::SetDiagnosticMetadata("gpu.vendor_id", caps.vendor_id);
  core::SetDiagnosticMetadata("gpu.device_id", caps.device_id);
  core::SetDiagnosticMetadata("gpu.driver_version", caps.driver_version);
  return device;
}

bool IsBackendAvailable(Backend backend) noexcept {
  try {
    auto device = CreateDevice(backend);
    return device != nullptr;
  } catch (...) {
    return false;
  }
}
} // namespace nexora::rhi
