#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace nexora::rhi {
enum class GpuTimingSource : std::uint8_t {
  Unavailable,
  VulkanTimestamps,
  Dx12Timestamps,
  MetalCommandBuffer
};
struct SubmissionGpuTiming final {
  GpuTimingSource source{GpuTimingSource::Unavailable};
  // Completion token of the latest observed user command list; not necessarily contiguous.
  std::uint64_t completed_submission{};
  // No value means unavailable, never a CPU-duration substitute or fabricated zero.
  std::optional<double> milliseconds;
  friend bool operator==(const SubmissionGpuTiming &, const SubmissionGpuTiming &) = default;
};
struct QueueOverlap {
  unsigned graphics_samples{}, compute_samples{};
  double graphics_ms{}, compute_ms{}, overlap_ms{};
  std::optional<double> concurrent_compute_percent;
  // Earliest GPU begin through latest GPU end. Gaps may contain work
  // outside the instrumented lanes and do not prove device idleness.
  double window_ms{}, uncovered_ms{};
  double graphics_coverage_percent{}, compute_coverage_percent{}, parallel_percent{};
};
namespace detail {
// Integrate the union on each lane. Completion callbacks can arrive out of order.
class QueueWindow {
  struct Interval {
    double begin{}, end{};
    bool compute{};
  };
  std::array<Interval, 32> samples_{};
  unsigned next_{};

public:
  void Add(QueueOverlap &out, bool compute, double begin, double end) noexcept {
    if (!std::isfinite(begin) || !std::isfinite(end) || end <= begin)
      return;
    samples_[next_++ % samples_.size()] = {begin, end, compute};
    struct Event {
      double time;
      int graphics, compute;
    };
    std::array<Event, 64> events{};
    unsigned n = 0;
    out = {};
    for (auto x : samples_) {
      // A valid relative interval can end exactly at the first observed timestamp.
      if (x.end <= x.begin)
        continue;
      if (x.compute)
        ++out.compute_samples;
      else
        ++out.graphics_samples;
      events[n++] = {x.begin, !x.compute, x.compute};
      events[n++] = {x.end, x.compute ? 0 : -1, x.compute ? -1 : 0};
    }
    std::sort(events.begin(), events.begin() + n, [](auto a, auto b) { return a.time < b.time; });
    int g = 0, c = 0;
    double last = events[0].time;
    out.window_ms = events[n - 1].time - last;
    if (!std::isfinite(out.window_ms) || out.window_ms <= 0) {
      samples_ = {};
      next_ = 0;
      out = {};
      return;
    }
    for (unsigned i = 0; i < n; ++i) {
      auto e = events[i];
      const double dt = e.time - last;
      if (g)
        out.graphics_ms += dt;
      if (c)
        out.compute_ms += dt;
      if (g && c)
        out.overlap_ms += dt;
      if (!g && !c)
        out.uncovered_ms += dt;
      g += e.graphics;
      c += e.compute;
      last = e.time;
    }
    const auto coverage = [&](double duration) {
      return 100 * (std::min)(1.0, duration / out.window_ms);
    };
    out.graphics_coverage_percent = coverage(out.graphics_ms);
    out.compute_coverage_percent = coverage(out.compute_ms);
    out.parallel_percent = coverage(out.overlap_ms);
    if (out.graphics_ms > 0 && out.compute_ms > 0)
      out.concurrent_compute_percent = 100 * (std::min)(1.0, out.overlap_ms / out.compute_ms);
  }
};

// D3D12 queue counters can have different frequencies and origins. Convert each
// separately to QPC milliseconds, subtracting before converting large tick counts.
inline std::optional<double> CalibratedStart(std::uint64_t tick, std::uint64_t gpu,
                                             std::uint64_t cpu, std::uint64_t gpuHz,
                                             std::uint64_t cpuHz) noexcept {
  if (!gpuHz || !cpuHz)
    return {};
  const double delta =
      tick >= gpu ? static_cast<double>(tick - gpu) : -static_cast<double>(gpu - tick);
  const double result = static_cast<double>(cpu) * 1000.0 / static_cast<double>(cpuHz) +
                        delta * 1000.0 / static_cast<double>(gpuHz);
  if (!std::isfinite(result) || result < 0)
    return {};
  return result;
}
// CPU completion bounds establish a single-wrap interval for reduced-width native counters.
// This never replaces native timestamps with CPU duration.
inline std::optional<double> TimestampMilliseconds(std::uint64_t begin, std::uint64_t end,
                                                   unsigned valid_bits, double period_ns,
                                                   double completed_wall_ms) noexcept {
  if (!valid_bits || valid_bits > 64 || !std::isfinite(period_ns) || period_ns <= 0 ||
      !std::isfinite(completed_wall_ms) || completed_wall_ms < 0)
    return std::nullopt;
  const auto mask = valid_bits == 64 ? std::numeric_limits<std::uint64_t>::max()
                                     : (std::uint64_t{1} << valid_bits) - 1;
  const double quantum_ms = period_ns / 1000000;
  const double half_wrap_ms = static_cast<double>(mask / 2) * quantum_ms;
  if (quantum_ms <= 0 || !std::isfinite(half_wrap_ms) || completed_wall_ms >= half_wrap_ms)
    return std::nullopt;
  const auto delta = (end - begin) & mask;
  if (delta > mask / 2)
    return std::nullopt;
  const double measured_ms = static_cast<double>(delta) * quantum_ms;
  if (!std::isfinite(measured_ms) || measured_ms > completed_wall_ms + quantum_ms)
    return std::nullopt;
  return measured_ms;
}
inline double CompletionWallMilliseconds(std::chrono::steady_clock::time_point submitted) noexcept {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitted)
      .count();
}
inline void PublishGpuTiming(SubmissionGpuTiming &timing, GpuTimingSource source,
                             std::uint64_t sequence, std::optional<double> milliseconds) noexcept {
  if (!sequence || sequence <= timing.completed_submission)
    return;
  if (source == GpuTimingSource::Unavailable ||
      (milliseconds && (!std::isfinite(*milliseconds) || *milliseconds < 0)))
    milliseconds.reset();
  timing = {source, sequence, milliseconds};
}
} // namespace detail
} // namespace nexora::rhi
