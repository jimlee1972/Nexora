#pragma once
#include "Nexora/Presentation/Surface.h"
#include <array>
#include <memory>
#include <utility>

namespace Nexora::Presentation::detail {
// Build-time vendor adapter. Each instance owns one device's query storage.
// Begin and End encode markers on the borrowed graphics list/command buffer.
// Read consumes a finished slot without waiting. Never return device telemetry,
// cache traffic, stage activity, or a reading from a different command buffer.
struct SubmissionCounterProvider {
  virtual ~SubmissionCounterProvider() = default;
  virtual bool Begin(std::size_t slot, std::uint64_t submission, void *commands) noexcept = 0;
  virtual bool End(std::size_t slot, void *commands) noexcept = 0;
  virtual SurfaceCounterDeltas Read(std::size_t slot) noexcept = 0;
  virtual void Discard(std::size_t slot) noexcept = 0;
};

#ifdef NEXORA_HAS_SUBMISSION_COUNTER_PROVIDER
std::unique_ptr<SubmissionCounterProvider>
OpenSubmissionCounterProvider(SurfaceBackend backend, void *device, void *queue,
                              std::size_t slots) noexcept;
#endif

template <std::size_t N> class NativeSubmissionCounters {
  struct Slot {
    std::uint64_t sequence{};
    bool ended{};
  };
  std::array<Slot, N> slots_{};
  std::unique_ptr<SubmissionCounterProvider> provider_;

  void Discard(std::size_t slot) noexcept {
    if (slots_[slot].sequence)
      provider_->Discard(slot);
    slots_[slot] = {};
  }

public:
  NativeSubmissionCounters() = default;
  explicit NativeSubmissionCounters(std::unique_ptr<SubmissionCounterProvider> provider) noexcept
      : provider_(std::move(provider)) {}
  NativeSubmissionCounters(const NativeSubmissionCounters &) = delete;
  NativeSubmissionCounters &operator=(const NativeSubmissionCounters &) = delete;
  ~NativeSubmissionCounters() { Close(); }
  void Open(SurfaceBackend backend, void *device, void *queue) noexcept {
    Close();
#ifdef NEXORA_HAS_SUBMISSION_COUNTER_PROVIDER
    provider_ = OpenSubmissionCounterProvider(backend, device, queue, N);
#else
    (void)backend;
    (void)device;
    (void)queue;
#endif
  }
  void Close() noexcept {
    for (std::size_t i = 0; i < N; ++i)
      Discard(i);
    provider_.reset();
  }
  void Begin(std::size_t slot, std::uint64_t sequence, void *commands) noexcept {
    if (!provider_)
      return;
    Discard(slot);
    if (sequence && provider_->Begin(slot, sequence, commands))
      slots_[slot].sequence = sequence;
  }
  void End(std::size_t slot, void *commands) noexcept {
    auto &state = slots_[slot];
    if (!state.sequence)
      return;
    if (!provider_->End(slot, commands))
      Discard(slot);
    else
      state.ended = true;
  }
  SurfaceCounterDeltas Read(std::size_t slot, std::uint64_t sequence) noexcept {
    if (!slots_[slot].ended || slots_[slot].sequence != sequence) {
      Discard(slot);
      return {};
    }
    slots_[slot] = {};
    auto result = provider_->Read(slot);
    return result.submission == sequence ? result : SurfaceCounterDeltas{};
  }
};

inline void ApplySubmissionCounters(SurfaceGpuTiming &timing, SurfaceCounterDeltas raw) noexcept {
  if (!raw.submission || timing.completedSubmission != raw.submission)
    return;
  if (raw.slots && (!raw.slots->available || raw.slots->resident > raw.slots->available))
    raw.slots.reset();
  if (raw.dram && !raw.dram->durationNs)
    raw.dram.reset();
  if (!raw.slots && !raw.dram)
    return;
  if (raw.slots)
    timing.shaderOccupancyPercent = 100.0 * (static_cast<double>(raw.slots->resident) /
                                             static_cast<double>(raw.slots->available));
  if (raw.dram)
    timing.memoryBandwidthGBps =
        (static_cast<double>(raw.dram->readBytes) + static_cast<double>(raw.dram->writeBytes)) /
        static_cast<double>(raw.dram->durationNs);
  timing.counterDeltas = raw;
}
} // namespace Nexora::Presentation::detail
