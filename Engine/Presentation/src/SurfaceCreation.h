#pragma once
#include "Nexora/Presentation/RenderSurface.h"
#include <chrono>
#include <utility>

namespace Nexora::Presentation::detail {
struct SurfaceCreation {
  SurfaceBudgetRecovery policy{};
  bool resizable{};
  std::uint64_t retries{}, resizes{};

  // Do not replay a borrowed packet with a stale viewport or DPI.
  template <class Backend>
  static SurfaceStatus Resume(Backend &surface, bool acquire, const SurfaceFrameInfo &previous,
                              const SurfaceFrameInfo &frame) {
    if (!acquire)
      return SurfaceStatus::Ready;
    if (previous.width != frame.width || previous.height != frame.height ||
        previous.dpiScale != frame.dpiScale)
      return SurfaceStatus::OutOfDate;
    return surface.Acquire();
  }

  template <class Windows, class Factory, class Wait, class Owner>
  SurfaceStatus Create(SurfaceDescriptor &descriptor, SurfaceFrameInfo &frame, bool &borderless,
                       Windows &windows, Factory factory, Wait wait, Owner &surface) {
    constexpr unsigned maxRetries = 5;
    const auto original = frame;
    for (unsigned attempt = 0;; ++attempt) {
      if (attempt) {
        ++retries;
        const bool shrink = policy == SurfaceBudgetRecovery::Resize && resizable && !borderless &&
                            (attempt == 2 || attempt == 4);
        if (shrink) {
          const auto scale = attempt == 2 ? 3U : 2U;
          const auto width = static_cast<std::uint32_t>(std::uint64_t(original.width) * scale / 4);
          const auto height =
              static_cast<std::uint32_t>(std::uint64_t(original.height) * scale / 4);
          if (width && height && width < frame.width && height < frame.height) {
            const auto result = windows.Resize(descriptor.window, width, height);
            if (result == Window::WindowError::InvalidHandle)
              return SurfaceStatus::SurfaceLost;
            if (result == Window::WindowError::WrongThread)
              return SurfaceStatus::WrongThread;
          }
        }
        wait(std::chrono::milliseconds(16U << (attempt - 1)));
        // Window managers can defer or constrain resize. Never guess the swapchain extent.
        Window::WindowMetrics metrics;
        const auto result = windows.Metrics(descriptor.window, metrics);
        if (result == Window::WindowError::InvalidHandle)
          return SurfaceStatus::SurfaceLost;
        if (result == Window::WindowError::WrongThread)
          return SurfaceStatus::WrongThread;
        if (result != Window::WindowError::None || !metrics.width || !metrics.height) {
          if (attempt == maxRetries)
            return SurfaceStatus::BudgetExceeded;
          continue;
        }
        if (metrics.width < frame.width && metrics.height < frame.height)
          ++resizes;
        frame = {metrics.width, metrics.height, metrics.dpiScale};
        borderless = metrics.borderless;
      }
      descriptor.width = frame.width;
      descriptor.height = frame.height;
      auto candidate = factory(descriptor, windows);
      if (!candidate)
        return SurfaceStatus::Unsupported;
      if (!candidate->Diagnostics().gpuMemory.creationRefused) {
        surface = std::move(candidate);
        return SurfaceStatus::Ready;
      }
      // Destroy the refused backend before waiting or reserving another swapchain.
      if (policy == SurfaceBudgetRecovery::Disabled || attempt == maxRetries)
        return SurfaceStatus::BudgetExceeded;
    }
  }
};
} // namespace Nexora::Presentation::detail
