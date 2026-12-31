#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/GpuTiming.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace Nexora::Presentation::detail {
using nexora::rhi::detail::CompletionWallMilliseconds;
using nexora::rhi::detail::TimestampMilliseconds;

// Submission numbers restart after device replacement. Give each timed
// surface its own trace prefix even when created in the same clock tick.
inline std::uint64_t CaptureId() noexcept {
  static std::atomic<std::uint64_t> last{};
  const auto now =
      static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::system_clock::now().time_since_epoch())
                                     .count());
  auto value = last.load(std::memory_order_relaxed);
  for (;;) {
    const auto next = (std::max)(now, value + 1);
    if (last.compare_exchange_weak(value, next, std::memory_order_relaxed))
      return next;
  }
}
inline auto CaptureLabel(SurfaceBackend backend, std::uint64_t id, std::uint64_t submission,
                         bool pix = false) noexcept {
  decltype(SurfaceGpuTiming::captureLabel) label{};
  if (id && submission && (backend == SurfaceBackend::Metal || backend == SurfaceBackend::Dx12))
    std::snprintf(label.data(), label.size(), "NX-%c-%016llx-%llu",
                  backend == SurfaceBackend::Metal ? 'M' : (pix ? 'P' : 'I'),
                  static_cast<unsigned long long>(id), static_cast<unsigned long long>(submission));
  return label;
}

// Feed every completed slot, even if another slot has already published a newer frame.
// Each lane must supply absolute starts on the same native clock. Never infer an
// interval from a CPU submit time or from an inline dispatch on the graphics queue.
template <class Summary> class SurfaceQueueWindow final {
  nexora::rhi::detail::QueueWindow window_;
  nexora::rhi::QueueOverlap total_;

public:
  [[nodiscard]] std::optional<Summary> Observe(std::optional<double> graphicsStart,
                                               std::optional<double> graphicsMs,
                                               std::optional<double> auxStart,
                                               std::optional<double> auxMs) noexcept {
    if (graphicsStart && graphicsMs) {
      const auto end = *graphicsStart + *graphicsMs;
      // Graphics consumes this frame's auxiliary output. Never count the wait for
      // that dependency, even when timestamps include it or clocks drift.
      if (auxStart && auxMs)
        *graphicsStart = std::max(*graphicsStart, *auxStart + *auxMs);
      window_.Add(total_, false, *graphicsStart, end);
    }
    if (auxStart && auxMs)
      window_.Add(total_, true, *auxStart, *auxStart + *auxMs);
    if (!total_.concurrent_compute_percent)
      return {};
    return Summary{total_.graphics_samples,
                   total_.compute_samples,
                   total_.graphics_ms,
                   total_.compute_ms,
                   total_.overlap_ms,
                   *total_.concurrent_compute_percent,
                   total_.window_ms,
                   total_.uncovered_ms,
                   total_.graphics_coverage_percent,
                   total_.compute_coverage_percent,
                   total_.parallel_percent};
  }
};
using ComputeWindow = SurfaceQueueWindow<SurfaceComputeOverlap>;
using CopyWindow = SurfaceQueueWindow<SurfaceCopyOverlap>;

// Metal can place a shared-event wait inside a command buffer. Include only
// the suffix after the last measured dependency in either rolling window.
inline void AfterGpuWait(std::optional<double> &start, std::optional<double> &ms,
                         std::optional<double> ready) noexcept {
  if (!start || !ms || !ready || !std::isfinite(*ready)) {
    start.reset();
    ms.reset();
    return;
  }
  const auto end = *start + *ms;
  *start = (std::max)(*start, *ready);
  *ms = (std::max)(0.0, end - *start);
}
// Retain gaps between separate transfers. Summing the envelope would turn
// time between uploads into GPU activity. Units are milliseconds throughout.
class CopyBatchTiming final {
public:
  static constexpr std::size_t Limit = 64;
  struct Metrics {
    double total{}, sameFrame{}, last{};
  };

private:
  struct Interval {
    double start{}, end{};
    bool waits{};
  };
  std::array<Interval, Limit> samples_{};
  std::size_t count_{};

public:
  bool Add(double start, double end, bool waits) noexcept {
    if (count_ == Limit || !std::isfinite(start) || !std::isfinite(end) || start <= 0 ||
        end < start)
      return false;
    samples_[count_++] = {start, end, waits};
    return true;
  }
  Metrics Resolve(CopyWindow &window, std::optional<double> graphicsStart,
                  std::optional<double> graphicsMs, std::optional<double> previousRead) noexcept {
    std::sort(samples_.begin(), samples_.begin() + count_,
              [](auto a, auto b) { return a.start < b.start; });
    Metrics result;
    for (std::size_t i = 0; i < count_; ++i) {
      const auto &sample = samples_[i];
      const auto first = (std::max)(sample.start, result.last);
      if (sample.end > first) {
        result.total += sample.end - first;
        if (graphicsStart && graphicsMs)
          result.sameFrame += (std::max)(0.0, (std::min)(sample.end, *graphicsStart + *graphicsMs) -
                                                  (std::max)(first, *graphicsStart));
      }
      result.last = (std::max)(result.last, sample.end);
      // A sparse batch can itself wait for the previous frame's last read.
      // Its gross duration remains available for the same-frame counters.
      if (sample.waits && !previousRead)
        continue;
      const auto afterWait = sample.waits ? (std::max)(sample.start, *previousRead) : sample.start;
      if (sample.end > afterWait)
        (void)window.Observe({}, {}, afterWait, sample.end - afterWait);
    }
    // Endpoint subtraction at a long device uptime can round up by an ulp.
    if (graphicsMs)
      result.sameFrame = (std::min)({result.sameFrame, result.total, *graphicsMs});
    return result;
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
  const auto counts = timing.completedFrames;
  timing = {source, sequence, milliseconds};
  timing.completedFrames = counts;
}
// Fences may be consumed in slot order at drain. Decode each completion
// independently, while keeping the public latest sample monotonic.
template <std::size_t N> struct CompletedGpuSlots {
  std::array<SurfaceGpuTiming, N> samples{};

  SurfaceGpuTiming &Begin(std::size_t slot, const SurfaceGpuTiming &latest) noexcept {
    auto &sample = samples[slot];
    sample = {};
    sample.source = latest.source;
    sample.completedFrames = latest.completedFrames;
    return sample;
  }

  void Publish(const SurfaceGpuTiming &sample, SurfaceGpuTiming &latest) const noexcept {
    if (sample.completedSubmission > latest.completedSubmission)
      latest = sample;
    else {
      latest.completedFrames = sample.completedFrames;
      latest.computeOverlap = sample.computeOverlap;
      latest.copyOverlap = sample.copyOverlap;
    }
  }
};

struct AuxiliaryTiming {
  bool submitted{};
  std::optional<double> milliseconds;
};
// Consume one completed frame slot, including completions observed out of
// submission order. Only the newest observation replaces the sample.
inline bool CompleteGpuFrame(SurfaceGpuTiming &timing, std::uint64_t &slot, GpuTimingSource source,
                             std::optional<double> graphics, bool skin, AuxiliaryTiming compute,
                             AuxiliaryTiming copy) noexcept {
  if (!slot)
    return false;
  const auto sequence = slot;
  slot = 0;
  const auto valid = [](std::optional<double> ms) { return ms && std::isfinite(*ms) && *ms >= 0; };
  auto &counts = timing.completedFrames;
  ++counts.graphics;
  counts.graphicsTimed += source != GpuTimingSource::Unavailable && valid(graphics);
  counts.skin += skin;
  counts.compute += compute.submitted;
  counts.copy += copy.submitted;
  counts.computeTimed += compute.submitted && valid(compute.milliseconds);
  counts.copyTimed += copy.submitted && valid(copy.milliseconds);
  if (sequence <= timing.completedSubmission)
    return false;
  PublishGpuTiming(timing, source, sequence, graphics);
  timing.skinDispatched = skin;
  timing.computeSubmitted = compute.submitted;
  timing.copySubmitted = copy.submitted;
  if (compute.submitted && valid(compute.milliseconds))
    timing.computeMilliseconds = compute.milliseconds;
  if (copy.submitted && valid(copy.milliseconds))
    timing.copyMilliseconds = copy.milliseconds;
  return true;
}
} // namespace Nexora::Presentation::detail
