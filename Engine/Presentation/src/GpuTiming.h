#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/GpuTiming.h"
#include <cmath>

namespace Nexora::Presentation::detail {
using nexora::rhi::detail::CompletionWallMilliseconds;
using nexora::rhi::detail::TimestampMilliseconds;
// Feed every completed slot, even if another slot has already published a newer frame.
// Each lane must supply absolute starts on the same native clock. Never infer an
// interval from a CPU submit time or from an inline dispatch on the graphics queue.
class ComputeWindow final {
  nexora::rhi::detail::QueueWindow window_;
  nexora::rhi::QueueOverlap total_;

public:
  [[nodiscard]] std::optional<SurfaceComputeOverlap>
  Observe(std::optional<double> graphicsStart, std::optional<double> graphicsMs,
          std::optional<double> computeStart, std::optional<double> computeMs) noexcept {
    if (graphicsStart && graphicsMs) {
      const auto end = *graphicsStart + *graphicsMs;
      // Graphics consumes this frame's skin output. Never count the wait for
      // that dependency, even when timestamps include it or clocks drift.
      if (computeStart && computeMs)
        *graphicsStart = std::max(*graphicsStart, *computeStart + *computeMs);
      window_.Add(total_, false, *graphicsStart, end);
    }
    if (computeStart && computeMs)
      window_.Add(total_, true, *computeStart, *computeStart + *computeMs);
    if (!total_.concurrent_compute_percent)
      return {};
    return SurfaceComputeOverlap{total_.graphics_samples, total_.compute_samples,
                                 total_.graphics_ms,      total_.compute_ms,
                                 total_.overlap_ms,       *total_.concurrent_compute_percent};
  }
};
using nexora::rhi::detail::CalibratedStart;
inline void PublishGpuTiming(SurfaceGpuTiming &timing, GpuTimingSource source,
                             std::uint64_t sequence, std::optional<double> milliseconds) noexcept {
  if (!sequence || sequence <= timing.completedSubmission)
    return;
  if (source == GpuTimingSource::Unavailable ||
      (milliseconds && (!std::isfinite(*milliseconds) || *milliseconds < 0)))
    milliseconds.reset();
  timing = {source, sequence, milliseconds};
}
} // namespace Nexora::Presentation::detail
