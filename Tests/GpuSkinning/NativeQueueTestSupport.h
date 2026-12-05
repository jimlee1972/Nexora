#pragma once

#include "Nexora/RHI/Device.h"
#include <iostream>
#include <memory>
#include <stdexcept>

namespace nexora::gpu_skinning::test {
inline void QueueRequire(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}

// Unavailable Vulkan queues must refuse explicitly. Windows software acceptance must execute.
inline std::unique_ptr<rhi::Device> CreateQueueDevice(rhi::Backend backend,
                                                      rhi::DeviceCreationOptions options,
                                                      bool queues, unsigned suite) {
  if (!queues)
    return rhi::CreateDeviceWithOptions(backend, options);
  options.enable_native_submission_timeline = true;
  auto ordinary = rhi::CreateDeviceWithOptions(backend, options);
  const auto caps = ordinary->Capabilities();
  QueueRequire(!caps.native_queue_handoffs_enabled &&
                   caps.native_queue_handoff_support != rhi::CapabilitySupport::Unknown,
               "queue availability discovered without changing the default route");
  ordinary.reset();
  options.enable_native_queue_handoffs = true;
  if (caps.native_queue_handoff_support != rhi::CapabilitySupport::Supported) {
    QueueRequire(backend == rhi::Backend::Vulkan, "Windows native queues must execute");
    bool refused = false;
    try {
      (void)rhi::CreateDeviceWithOptions(backend, options);
    } catch (const std::exception &) {
      refused = true;
    }
    QueueRequire(refused, "unsupported native queues cannot silently use one queue");
    std::cout << "GPU_ANIMATION_QUEUES suite=" << suite
              << " supported=0 backend=" << unsigned(backend)
              << " strict_refusal=1 default_off=1 no_emulation=1\n";
    return {};
  }
  auto device = rhi::CreateDeviceWithOptions(backend, options);
  const auto enabled = device->Capabilities();
  QueueRequire(enabled.native_queue_handoffs_enabled &&
                   enabled.native_submission_timeline_enabled &&
                   enabled.owned_deferred_submission_enabled && !enabled.validation_only,
               "strict actual native queue and owned timeline admission");
  return device;
}

inline void CheckComputeDispatch(rhi::Device &device, const rhi::DeviceDiagnostics &before,
                                 bool queues) {
  if (!queues)
    return;
  const auto after = device.Diagnostics();
  QueueRequire(
      after.native_compute_queue_submissions == before.native_compute_queue_submissions + 1 &&
          after.native_graphics_queue_submissions == before.native_graphics_queue_submissions &&
          after.synchronous_submission_waits == before.synchronous_submission_waits &&
          after.readbacks == before.readbacks,
      "production animation submits exactly one actual Compute list without CPU wait/readback");
}

inline void ReportQueueExecution(rhi::Device &device, unsigned suite) {
  device.CollectCompletedSubmissions();
  const auto d = device.Diagnostics();
  QueueRequire(d.native_compute_queue_submissions > 0 && d.native_queue_gpu_waits > 0 &&
                   d.owned_deferred_pending == 0 && d.synchronous_submission_waits == 0,
               "actual animation Compute execution, ordered GPU handoff and owned retirement");
  std::cout << "GPU_ANIMATION_QUEUES suite=" << suite
            << " supported=1 backend=" << unsigned(device.Capabilities().backend)
            << " compute=" << d.native_compute_queue_submissions
            << " graphics=" << d.native_graphics_queue_submissions
            << " gpu_waits=" << d.native_queue_gpu_waits
            << " no_submit_wait=1 retired=1 oracle_guards=1\n";
}
} // namespace nexora::gpu_skinning::test
