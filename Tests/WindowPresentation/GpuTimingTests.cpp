#include "GpuTiming.h"
#include "NativeSubmissionCounters.h"
#include "Nexora/RHI/VulkanClock.h"
#include "Nexora/RHI/VulkanTransfer.h"
#include "VulkanSceneQueues.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
static_assert(
    [] {
      using namespace nexora::rhi::detail;
      struct Family {
        unsigned queueCount, queueFlags;
      };
      constexpr unsigned sparse = 8;
      std::array families{Family{1, 1}, Family{0, sparse}, Family{1, sparse}, Family{1, 2},
                          Family{1, 4}};
      constexpr std::array active{0u, 3u, 4u};
      if (SparseBindingFamily(families, active, sparse) != 2)
        return false;
      families[4].queueFlags |= sparse;
      if (SparseBindingFamily(families, active, sparse) != 4)
        return false;
      families[0].queueFlags |= sparse;
      if (SparseBindingFamily(families, active, sparse) != 0)
        return false;
      families[0].queueCount = families[2].queueCount = families[4].queueCount = 0;
      return SparseBindingFamily(families, active, sparse) == UINT32_MAX;
    }(),
    "sparse family selection failed");
static_assert(
    [] {
      using nexora::rhi::detail::VulkanTransferGrid;
      constexpr VulkanTransferGrid whole{}, grid{8, 4};
      return whole.Allows(66, 34, 0, 0, 66, 34, true) &&
             !whole.Allows(66, 34, 0, 0, 64, 32, true) &&
             grid.Allows(66, 34, 32, 16, 32, 16, true) && grid.Allows(66, 34, 64, 32, 2, 2, true) &&
             grid.Allows(66, 34, 8, 4, 8, 4, false) && !grid.Allows(66, 34, 8, 4, 8, 4, true) &&
             !grid.Allows(66, 34, 32, 16, 28, 16, true) &&
             !grid.Allows(66, 34, 64, 32, 4, 2, false) &&
             !grid.Allows(66, 34, 64, 32, 0, 0, false) &&
             !grid.Allows(66, 34, UINT32_MAX, 0, 2, 16, true);
    }(),
    "sparse copy granularity or compressed edge handling failed");
void TestVulkanClock() {
  using namespace std::chrono;
  using nexora::rhi::detail::VulkanClock;
  const steady_clock::time_point t{};
  VulkanClock clock;
  Nexora::Presentation::detail::ComputeWindow window;
  // One millisecond per tick. Different family widths and garbage high bits
  // must not split the two related samples across the 8-bit rollover.
  auto starts = clock.Align(64, 8, 1e6, t, t + 12ms, 511, 0xfafa);
  Require(!starts.reset && starts.graphics == 0 && starts.compute == -5, "initial clock alignment");
  auto sample = window.Observe(starts.graphics, 7, starts.compute, 5);
  Require(sample && sample->computeMilliseconds == 5 && sample->overlapMilliseconds == 0,
          "negative relative compute interval ending at zero was lost");
  starts = clock.Align(64, 8, 1e6, t + 2ms, t + 17ms, 518, 0x4f02);
  Require(!starts.reset && starts.graphics == 7 && starts.compute == 3, "mixed width rollover");
  sample = window.Observe(starts.graphics, 4, starts.compute, 4);
  Require(sample && sample->graphicsMilliseconds == 11 && sample->computeMilliseconds == 9 &&
              sample->overlapMilliseconds == 4,
          "wrapped overlap coverage");
  starts = clock.Align(64, 8, 1e6, t, t + 19ms, {}, 246);
  Require(!starts.reset && !starts.graphics && starts.compute == -9, "out-of-order completion");
  starts = clock.Align(64, 8, 1e6, t + 200ms, t + 211ms, 199, {});
  Require(starts.reset && starts.graphics == 0 && !starts.compute,
          "stale half-wrap window retained");
  starts = clock.Align(64, 8, 1e6, t + 212ms, t + 220ms, 201, 140);
  Require(starts.reset && !starts.graphics && !starts.compute, "impossible pair accepted");
  starts = clock.Align(64, 8, 1e6, t, t + 128ms, 0, 0);
  Require(starts.reset && !starts.graphics && !starts.compute, "ambiguous completion accepted");
  starts = clock.Align(0, 64, 1e6, t, t + 1ms, 1, 1);
  Require(starts.reset && !starts.graphics && !starts.compute, "missing queue counter accepted");
  starts = clock.Align(64, 64, 1, t, t + 1ms, UINT64_MAX - 31, {});
  starts = clock.Align(64, 64, 1, t, t + 2ms, 32, {});
  Require(!starts.reset && starts.graphics && std::abs(*starts.graphics - 0.000064) < 1e-12,
          "high counter lost low tick precision");
  starts = clock.Align(64, 64, 1, t + 3ms, t + 4ms, 32, {});
  Require(starts.reset && starts.graphics == 0, "discontinuous clock linked separate windows");
}
void Run() {
  TestVulkanClock();
  using namespace Nexora::Presentation;
  {
    struct Probe final : detail::SubmissionCounterProvider {
      std::array<std::uint64_t, 2> sequences{};
      unsigned discarded{}, reads{};
      bool Begin(std::size_t slot, std::uint64_t id, void *) noexcept override {
        sequences[slot] = id;
        return true;
      }
      bool End(std::size_t, void *) noexcept override { return true; }
      SurfaceCounterDeltas Read(std::size_t slot) noexcept override {
        ++reads;
        return {sequences[slot]};
      }
      void Discard(std::size_t) noexcept override { ++discarded; }
    };
    auto probe = std::make_unique<Probe>();
    auto *state = probe.get();
    detail::NativeSubmissionCounters<2> queries(std::move(probe));
    queries.Begin(0, 1, nullptr);
    queries.End(0, nullptr);
    queries.Begin(1, 2, nullptr);
    queries.End(1, nullptr);
    Require(queries.Read(1, 2).submission == 2 && queries.Read(0, 1).submission == 1,
            "Provider reads stay slot-local across out-of-order completion");
    Require(!queries.Read(1, 2).submission && state->reads == 2, "Consume each slot once");
    queries.Begin(0, 3, nullptr);
    queries.Begin(0, 4, nullptr);
    queries.End(0, nullptr);
    state->sequences[0] = 3;
    Require(!queries.Read(0, 4).submission && state->discarded == 1,
            "Drop abandoned and stale ranges");
    queries.Begin(0, 5, nullptr);
    queries.End(0, nullptr);
    Require(!queries.Read(0, 6).submission && state->discarded == 2 && state->reads == 3,
            "Discard slot mismatch without reading");
  }
  {
    SurfaceGpuTiming observed{};
    observed.completedSubmission = 7;
    SurfaceCounterDeltas raw{6, SurfaceCounterDeltas::SlotCycles{0, 100},
                             SurfaceCounterDeltas::Dram{80, 20, 10}};
    detail::ApplySubmissionCounters(observed, raw);
    Require(!observed.counterDeltas, "Reject stale submission counters");
    raw.submission = 7;
    detail::ApplySubmissionCounters(observed, raw);
    Require(observed.shaderOccupancyPercent == 0 && observed.memoryBandwidthGBps == 10,
            "Measured zero and decimal DRAM rate");
    observed = {};
    observed.completedSubmission = 7;
    raw.slots->resident = 101;
    raw.dram->durationNs = 0;
    detail::ApplySubmissionCounters(observed, raw);
    Require(!observed.counterDeltas, "Reject invalid occupancy and duration");
    raw.dram = {SurfaceCounterDeltas::Dram{UINT64_MAX, UINT64_MAX, 2}};
    detail::ApplySubmissionCounters(observed, raw);
    Require(!observed.shaderOccupancyPercent &&
                observed.memoryBandwidthGBps == static_cast<double>(UINT64_MAX),
            "Preserve independent DRAM counters without integer overflow");
  }
  {
    detail::CompletedGpuSlots<3> history;
    SurfaceGpuTiming latest{};
    auto collect = [&](std::size_t slot, std::uint64_t id) {
      auto &record = history.Begin(slot, latest);
      auto submitted = id;
      Require(detail::CompleteGpuFrame(record, submitted, GpuTimingSource::Dx12Timestamps, 1.0,
                                       false, {}, {}),
              "Accept late slots independently of the newest submission");
      detail::ApplySubmissionCounters(record, {id, SurfaceCounterDeltas::SlotCycles{id, 10}, {}});
      history.Publish(record, latest);
    };
    collect(0, 4);
    collect(1, 2);
    collect(2, 3);
    Require(latest.completedSubmission == 4 && latest.completedFrames.graphics == 3 &&
                latest.shaderOccupancyPercent == 40 &&
                history.samples[1].shaderOccupancyPercent == 20 &&
                history.samples[2].shaderOccupancyPercent == 30,
            "Drain preserves all slot counters and newest ID");
    collect(1, 5);
    Require(latest.completedSubmission == 5 && latest.completedFrames.graphicsTimed == 4 &&
                history.samples[1].counterDeltas &&
                history.samples[1].counterDeltas->submission == 5,
            "Reused slot replaces only its own completion");
  }
  using detail::SurfaceQueue;
  using detail::SurfaceQueueFamily;
  using detail::TimestampMilliseconds;
  std::array families{SurfaceQueueFamily{1, true, true, true},
                      SurfaceQueueFamily{1, false, true, true},
                      SurfaceQueueFamily{1, false, false, true}};
  auto queues = detail::SelectSceneQueues(families, 0, true);
  Require(queues.compute == SurfaceQueue{1, 0} && queues.copy == SurfaceQueue{2, 0},
          "dedicated compute and transfer families not selected");
  families[2].count = 0;
  queues = detail::SelectSceneQueues(families, 0, true);
  Require(queues.compute == queues.copy && queues.compute != queues.graphics,
          "second queue cannot serve compute and transfer");
  families[1].count = 0;
  families[0].count = 3;
  queues = detail::SelectSceneQueues(families, 0, true);
  Require(queues.compute == SurfaceQueue{0, 1} && queues.copy == SurfaceQueue{0, 2},
          "universal queue indices collided");
  families[0].count = 1;
  queues = detail::SelectSceneQueues(families, 0, true);
  Require(queues.compute == queues.graphics && queues.copy == queues.graphics,
          "single queue fallback");
  struct Extension {
    const char *extensionName;
  };
  using nexora::rhi::detail::VulkanClockExtension;
  std::array extensions{Extension{"VK_EXT_calibrated_timestamps"},
                        Extension{"VK_KHR_calibrated_timestamps"}};
  Require(std::string_view(VulkanClockExtension(extensions)) == extensions[1].extensionName &&
              std::string_view(VulkanClockExtension(std::span(extensions).first(1))) ==
                  extensions[0].extensionName &&
              !VulkanClockExtension(std::span(extensions).first(0)),
          "Vulkan clock extension admission");
  Require(TimestampMilliseconds(100, 1100, 64, 1000, 10) == 1, "native tick conversion incorrect");
  Require(TimestampMilliseconds(65000, 464, 16, 1000, 10) == 1,
          "single counter wrap conversion incorrect");
  Require(TimestampMilliseconds(UINT64_MAX - 999, 0, 64, 1000, 10) == 1,
          "64-bit counter wrap incorrect");
  Require(TimestampMilliseconds(100, 100, 64, 1, 0) == 0,
          "zero interval confused with unavailable");
  const auto nan = std::numeric_limits<double>::quiet_NaN();
  const auto infinity = std::numeric_limits<double>::infinity();
  for (const unsigned bits : {0U, 65U, 1000U})
    Require(!TimestampMilliseconds(1, 2, bits, 1, 10), "invalid counter width accepted");
  for (const double period : {0.0, -1.0, nan, infinity, std::numeric_limits<double>::max()})
    Require(!TimestampMilliseconds(1, 2, 64, period, 10), "invalid period accepted");
  for (const double wall : {-1.0, nan, infinity})
    Require(!TimestampMilliseconds(1, 2, 64, 1, wall), "invalid completion bound accepted");
  Require(!TimestampMilliseconds(1000, 500, 64, 1, 10), "backward native timestamps accepted");
  Require(!TimestampMilliseconds(65000, 464, 16, 1000, 100),
          "ambiguous multiple-wrap window accepted");
  Require(!TimestampMilliseconds(0, 10000, 64, 1000, 1),
          "native time beyond CPU completion bound accepted");
  Require(detail::CalibratedStart(900, 1000, 5000, 1000, 1000) == 4900 &&
              detail::CalibratedStart(1100, 1000, 5000, 2000, 1000) == 5050 &&
              !detail::CalibratedStart(1, 2, 3, 0, 4),
          "queue clocks not calibrated");
  detail::ComputeWindow window;
  Require(!window.Observe(10, 8, {}, 2), "uncalibrated compute became comparable");
  const auto joined = window.Observe(17, 6, 13, 6);
  Require(joined && joined->graphicsSamples == 2 && joined->computeSamples == 1 &&
              joined->graphicsMilliseconds == 12 && joined->computeMilliseconds == 6 &&
              joined->overlapMilliseconds == 5 && joined->windowMilliseconds == 13 &&
              joined->uncoveredMilliseconds == 0 &&
              std::abs(joined->parallelPercent - 500. / 13) < 1e-10 &&
              std::abs(joined->concurrentComputePercent - 500. / 6) < 1e-10,
          "cross-frame overlap or utilization denominator incorrect");
  const auto duplicate = window.Observe(19, 2, 15, 4);
  Require(duplicate && duplicate->computeMilliseconds == 6 && duplicate->overlapMilliseconds == 5,
          "overlap counted the same time twice");
  for (unsigned i = 0; i < 32; ++i)
    (void)window.Observe(30 + 2 * i, 1, {}, std::nullopt);
  Require(!window.Observe(97, 1, {}, {}), "stale compute survived a graphics-only window");
  auto serial = window.Observe(100, 3, 101, 1);
  Require(serial && serial->overlapMilliseconds == 0 && serial->concurrentComputePercent == 0 &&
              serial->graphicsMilliseconds == 31,
          "measured zero overlap confused with unavailable");
  detail::ComputeWindow gaps;
  Require(!gaps.Observe(100, 8, {}, {}), "unpaired graphics returned a window");
  const auto delayed = gaps.Observe(177, 3, 107, 2);
  Require(delayed && delayed->windowMilliseconds == 80 && delayed->uncoveredMilliseconds == 68 &&
              delayed->concurrentComputePercent == 50 && delayed->computeCoveragePercent == 2.5 &&
              delayed->parallelPercent == 1.25 &&
              std::abs(delayed->graphicsCoveragePercent - 13.75) < 1e-12,
          "sparse work reported as continuous parallel coverage");
  detail::CopyWindow transfer;
  Require(!transfer.Observe(10, 10, {}, {}), "fabricated copy sample");
  detail::CopyBatchTiming batches;
  Require(!batches.Add(2, 1, false) && !batches.Add(nan, 2, false) && batches.Add(21, 24, false) &&
              batches.Add(13, 18, true) && batches.Add(19, 22, false),
          "transfer validation failed");
  const auto metrics = batches.Resolve(transfer, 21, 8, 16);
  Require(metrics.total == 10 && metrics.sameFrame == 3 && metrics.last == 24,
          "copy intervals filled a gap or double counted overlap");
  std::optional<double> start = 21, duration = 8;
  detail::AfterGpuWait(start, duration, metrics.last);
  const auto copies = transfer.Observe(start, duration, {}, {});
  Require(copies && copies->copySamples == 3 && copies->graphicsSamples == 2 &&
              copies->graphicsMilliseconds == 15 && copies->copyMilliseconds == 7 &&
              copies->overlapMilliseconds == 3 && copies->windowMilliseconds == 19 &&
              copies->uncoveredMilliseconds == 0 &&
              std::abs(copies->copyCoveragePercent - 700. / 19) < 1e-10 &&
              std::abs(copies->concurrentCopyPercent - 300. / 7) < 1e-10,
          "rolling transfer time includes a same-frame or previous-reader wait");
  detail::AfterGpuWait(start, duration, {});
  Require(!start && !duration, "unmeasured dependency became a timed graphics interval");
  detail::CopyBatchTiming uncertain;
  detail::CopyWindow absent;
  Require(uncertain.Add(13, 18, true), "invalid transfer");
  const auto raw = uncertain.Resolve(absent, {}, {}, {});
  Require(raw.total == 5 && !absent.Observe(10, 10, {}, {}),
          "missing read completion gained an overlap sample");
  const auto ordered = absent.Observe(20, 8, 19, 3);
  Require(ordered && ordered->graphicsMilliseconds == 16 && ordered->copyMilliseconds == 3 &&
              ordered->overlapMilliseconds == 1,
          "same-frame consumption was counted as independent transfer");
  // The oldest slot can be collected during drain after a newer readback.
  // Count even unmeasured submissions, exactly once per completed slot.
  const auto capture = detail::CaptureId();
  Require(capture && capture != detail::CaptureId() &&
              detail::CaptureLabel(SurfaceBackend::Dx12, capture, 1) !=
                  detail::CaptureLabel(SurfaceBackend::Dx12, capture, 2) &&
              detail::CaptureLabel(SurfaceBackend::Metal, capture, 1) !=
                  detail::CaptureLabel(SurfaceBackend::Dx12, capture, 1) &&
              detail::CaptureLabel(SurfaceBackend::Dx12, capture, 1, true)[3] == 'P' &&
              detail::CaptureLabel(SurfaceBackend::Dx12, capture, 1)[3] == 'I' &&
              !detail::CaptureLabel(SurfaceBackend::Metal, 0, 1)[0] &&
              !detail::CaptureLabel(SurfaceBackend::Vulkan, capture, 1)[0] &&
              std::string_view(
                  detail::CaptureLabel(SurfaceBackend::Metal, UINT64_MAX, UINT64_MAX).data()) ==
                  "NX-M-ffffffffffffffff-18446744073709551615",
          "GPU capture labels lost backend, surface or submission identity");
  SurfaceGpuTiming counted;
  std::uint64_t newestSlot = 3, olderSlot = 1, middleSlot = 2;
  Require(detail::CompleteGpuFrame(counted, newestSlot, GpuTimingSource::VulkanTimestamps, 1.5,
                                   true, {true, 0.0}, {true, {}}) &&
              !detail::CompleteGpuFrame(counted, newestSlot, GpuTimingSource::VulkanTimestamps, 1.5,
                                        true, {true, 0.0}, {true, {}}) &&
              !detail::CompleteGpuFrame(counted, olderSlot, GpuTimingSource::Unavailable, {}, false,
                                        {}, {true, 0.2}) &&
              !detail::CompleteGpuFrame(counted, middleSlot, GpuTimingSource::VulkanTimestamps, nan,
                                        true, {true, {}}, {}),
          "completion order or slot consumption");
  const auto counts = counted.completedFrames;
  Require(!newestSlot && !olderSlot && !middleSlot && counted.completedSubmission == 3 &&
              counted.milliseconds == 1.5 && counted.computeMilliseconds == 0.0 &&
              counted.copySubmitted && !counted.copyMilliseconds && counts.graphics == 3 &&
              counts.graphicsTimed == 1 && counts.compute == 2 && counts.computeTimed == 1 &&
              counts.copy == 2 && counts.copyTimed == 1 && counts.skin == 2,
          "lost or double counted GPU frame completions");
  counted.pipelineStatistics.emplace();
  counted.renderCycles.emplace();
  counted.tileProbeRecorded = true;
  counted.shaderOccupancyPercent = 77;
  counted.memoryBandwidthGBps = 123;
  std::uint64_t inlineSlot = 4;
  Require(detail::CompleteGpuFrame(counted, inlineSlot, GpuTimingSource::VulkanTimestamps, 0, true,
                                   {}, {}) &&
              !counted.computeSubmitted && !counted.copySubmitted && !counted.pipelineStatistics &&
              !counted.renderCycles && !counted.tileProbeRecorded &&
              !counted.shaderOccupancyPercent && !counted.memoryBandwidthGBps &&
              counted.completedFrames.graphics == 4 && counted.completedFrames.graphicsTimed == 2 &&
              counted.completedFrames.skin == 3 && counted.completedFrames.compute == 2 &&
              counted.completedFrames.copy == 2,
          "inline skin replaced cumulative queue counters");
  SurfaceGpuTiming timing;
  detail::PublishGpuTiming(timing, GpuTimingSource::VulkanTimestamps, 2, 1.25);
  timing.copySubmitted = true;
  timing.copyMilliseconds = 0.5;
  timing.skinDispatched = true;
  timing.skinMilliseconds = 0.25;
  timing.computeSubmitted = true;
  timing.computeMilliseconds = 2;
  timing.computeOverlap = joined;
  timing.copyOverlap = copies;
  const auto copied = timing;
  detail::PublishGpuTiming(timing, GpuTimingSource::VulkanTimestamps, 1, 2.5);
  detail::PublishGpuTiming(timing, GpuTimingSource::VulkanTimestamps, 2, 2.5);
  Require(timing.completedSubmission == 2 && timing.milliseconds == 1.25,
          "older slot completion replaced latest result");
  detail::PublishGpuTiming(timing, GpuTimingSource::VulkanTimestamps, 3, std::nullopt);
  Require(!timing.copySubmitted && !timing.skinDispatched && !timing.copyMilliseconds &&
              !timing.skinMilliseconds && !timing.computeSubmitted && !timing.computeMilliseconds &&
              !timing.computeOverlap && copied.computeOverlap && !timing.copyOverlap &&
              copied.copyOverlap && copied.copyMilliseconds == 0.5,
          "stale interval across submissions");
  Require(timing.completedSubmission == 3 && !timing.milliseconds && copied.milliseconds == 1.25,
          "unavailable result fabricated latest or mutated copied observation");
  detail::PublishGpuTiming(timing, GpuTimingSource::Dx12Timestamps, 4, nan);
  Require(!timing.milliseconds, "nonfinite result published as measured");
  detail::PublishGpuTiming(timing, GpuTimingSource::Unavailable, 5, 2.5);
  Require(!timing.milliseconds && timing.source == GpuTimingSource::Unavailable,
          "unsupported source advertised data");
}
} // namespace
int main() {
  try {
    Run();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
