#pragma once
#include "Nexora/Presentation/RenderSurface.h"
#include "Nexora/RHI/GpuMemoryHistory.h"

namespace nexora::player {
// Replay only the borrowed render packet, never input, world updates or scene publication.
class PlayerGpuBudget final {
  std::uint64_t deferredPackets_{};
  bool deferred_{};
  unsigned retirementRebuilds_{};
  unsigned reducedFrames_{}, rebuilds_{}, level_{};
  void Reduce(unsigned level) {
    level_ = (std::min)(2U, (std::max)(level, Level()));
    reducedFrames_ = 120;
  }
  using Status = Nexora::Presentation::SurfaceStatus;
  using Diagnostics = Nexora::Presentation::SurfaceDiagnostics;
  Diagnostics earlier_{};
  // Keep only cumulative report counters. Device identity, usage and fences are epoch-local.
  static void AddCounters(Diagnostics &total, const Diagnostics &source) noexcept {
    total.acquiredFrames += source.acquiredFrames;
    total.presentedFrames += source.presentedFrames;
    total.recoverablePresentFrames += source.recoverablePresentFrames;
    total.resizeGenerations += source.resizeGenerations;
    total.sceneDrawCalls += source.sceneDrawCalls;
    total.sceneTextureUploads += source.sceneTextureUploads;
    total.sceneGeometryResidency.uploads += source.sceneGeometryResidency.uploads;
    total.sceneGeometryResidency.hits += source.sceneGeometryResidency.hits;
    total.sceneGeometryResidency.evictions += source.sceneGeometryResidency.evictions;
    total.nativeUiDrawCalls += source.nativeUiDrawCalls;
    total.nativeUiTextureUploads += source.nativeUiTextureUploads;
    total.spriteInstancedDrawCalls += source.spriteInstancedDrawCalls;
    total.spriteGpuInstances += source.spriteGpuInstances;
    total.spriteInstanceUploadBytes += source.spriteInstanceUploadBytes;
    total.gpuMemory.recoveryPasses += source.gpuMemory.recoveryPasses;
    total.gpuMemory.recoveredBytes += source.gpuMemory.recoveredBytes;
  }
  template <class Surface, class Reset>
  Status Recover(Surface &surface, bool acquire, Reset reset) {
    if (rebuilds_ >= 2)
      return Status::DeviceLost;
    ++rebuilds_;
    Diagnostics previous{};
    if constexpr (requires { surface.Diagnostics().presentedFrames; })
      previous = surface.Diagnostics();
    const auto status = surface.RecreateDevice(acquire);
    if (status == Status::Ready || status == Status::BudgetExceeded ||
        status == Status::OutOfDate || status == Status::Occluded || status == Status::ZeroExtent) {
      AddCounters(earlier_, previous);
      history_ = {};
      packets_ = lastLocalRefusals_ = lastRefusals_ = feedback_ = 0;
      Reduce(1);
      reset();
    }
    return status;
  }
  rhi::GpuMemoryHistory history_;
  std::uint64_t packets_{}, missed_{}, feedback_{};
  std::uint64_t lastRefusals_{}, lastLocalRefusals_{};

public:
  Diagnostics SessionDiagnostics(Diagnostics current) const {
    AddCounters(current, earlier_);
    return current;
  }
  // Run only between images. Leave cache maintenance before invalidating the whole device.
  template <class Surface, class Reset, class Operation>
  bool RetireTextures(Surface &surface, Reset reset, Operation operation) {
    auto status = Status::Ready;
    const bool complete = operation([&](const auto &ids) {
      if (status == Status::Ready && !ids.empty()) {
        if constexpr (requires { surface.RetireSpriteTextures(ids); })
          status = surface.RetireSpriteTextures(ids);
        else
          status = surface.ReleaseSpriteTextures(ids);
      }
      return status == Status::Ready;
    });
    if (status != Status::DeviceLost)
      return complete && status == Status::Ready;
    // Destruction releases every old ID. Never replay a release against a replacement.
    if (Recover(surface, false, reset) != Status::Ready)
      return false;
    ++retirementRebuilds_;
    return true;
  }
  template <class Surface, class Reset> Status Begin(Surface &surface, Reset reset) {
    deferred_ = false;
    auto status = surface.BeginFrame();
    return status == Status::DeviceLost ? Recover(surface, true, reset) : status;
  }
  template <class Surface, class Reset> Status Present(Surface &surface, Reset reset) {
    auto status = surface.EndFrame();
    if (status != Status::DeviceLost)
      return status;
    status = Recover(surface, false, reset);
    return status == Status::Ready ? Status::OutOfDate : status;
  }
  // True only after an interrupted Record with no image left for the caller to present.
  bool Deferred() const noexcept { return deferred_; }
  unsigned Rebuilds() const noexcept { return rebuilds_; }
  const auto &History() const { return history_; }
  std::string ProfileJson(const Diagnostics &diagnostics = {}, bool nested = false) const {
    const auto recent = history_.Recent();
    const auto &memory = diagnostics.gpuMemory;
    const auto headroom = memory.HeadroomBytes();
    const std::string key = nested ? ",\"" : ",\"gpu_";
    auto out = key + "headroom_bytes\":" + (headroom ? std::to_string(*headroom) : "null") + key +
               "adapter_budget_active\":" + (memory.adapterBudgetActive ? "true" : "false") + key +
               "adapter_usage_retained\":" + (memory.adapterUsageRetained ? "true" : "false") +
               key + "unassigned_usage_bytes\":" + std::to_string(memory.unassignedUsageBytes) +
               ",\"gpu_device_rebuild_attempts\":" + std::to_string(rebuilds_) +
               ",\"gpu_quality_level\":" + std::to_string(Level()) +
               ",\"gpu_retained_allocations\":" + std::to_string(recent.retained_allocations) +
               ",\"gpu_retained_bytes\":" + std::to_string(recent.retained_bytes) +
               ",\"gpu_creation_retries\":" + std::to_string(diagnostics.creationBudgetRetries) +
               ",\"gpu_creation_resizes\":" + std::to_string(diagnostics.creationBudgetResizes) +
               ",\"gpu_retirement_rebuilds\":" + std::to_string(retirementRebuilds_) +
               ",\"gpu_deferred_packets\":" + std::to_string(deferredPackets_) +
               ",\"gpu_feedback_bytes\":" + std::to_string(feedback_) +
               ",\"gpu_profile_missed\":" + std::to_string(missed_) + ",\"gpu_memory_history\":[";
    for (auto n = (std::min<std::uint64_t>)(60, history_.Count()); n; --n) {
      auto point = history_.Recent(n - 1);
      if (out.back() != '[')
        out += ',';
      out += "[" + std::to_string(point.reserved) + "," + std::to_string(point.live) + "," +
             std::to_string(point.added) + "," + std::to_string(point.released) + "," +
             std::to_string(point.suspect_sites) + "," + std::to_string(point.suspect_bytes) + "]";
    }
    return out + "]";
  }
  unsigned Level() const noexcept { return reducedFrames_ ? level_ : 0U; }
  unsigned Observe(const Nexora::Presentation::SurfaceMemoryUsage &usage) {
    const auto hot = [](auto used, auto limit) { return limit && used >= limit - limit / 10; };
    const auto warm = [](auto used, auto limit) { return limit && used > limit - limit / 4; };
    const auto critical = [](auto used, auto limit) { return limit && used >= limit - limit / 32; };
    if (usage.overBudgetBytes || usage.HeadroomBytes() == 0 ||
        critical(usage.reservedBytes, usage.budgetBytes) ||
        critical(usage.adapterReservedBytes, usage.adapterBudgetBytes))
      Reduce(2);
    else if (usage.adapterRefusals != lastRefusals_ || usage.refusals != lastLocalRefusals_ ||
             hot(usage.adapterReservedBytes, usage.adapterBudgetBytes) ||
             hot(usage.reservedBytes, usage.budgetBytes))
      Reduce(1);
    else if (reducedFrames_ && (warm(usage.adapterReservedBytes, usage.adapterBudgetBytes) ||
                                warm(usage.reservedBytes, usage.budgetBytes)))
      reducedFrames_ = (std::max)(reducedFrames_, 2U);
    lastRefusals_ = usage.adapterRefusals;
    lastLocalRefusals_ = usage.refusals;
    feedback_ = usage.adapterFeedbackBytes;
    return Level();
  }
  template <class Surface, class Draw>
  Nexora::Presentation::SurfaceStatus Record(Surface &surface, Draw draw) {
    return Record(surface, draw, [&] { return surface.RestartBudgetFrame(); });
  }
  template <class Surface, class Draw, class Restart>
  Nexora::Presentation::SurfaceStatus Record(Surface &surface, Draw draw, Restart restart) {
    return Record(surface, draw, restart, [] {});
  }
  template <class Surface, class Draw, class Restart, class Reset>
  Status Record(Surface &surface, Draw draw, Restart restart, Reset reset) {
    using Nexora::Presentation::SurfaceStatus;
    if constexpr (requires { surface.Diagnostics().gpuMemory; })
      Observe(surface.Diagnostics().gpuMemory);
    deferred_ = false;
    bool acquired = true;
    auto status = draw(reducedFrames_ != 0);
    if (status == SurfaceStatus::BudgetExceeded) {
      Reduce(Level() + 1);
      status = restart();
      acquired = status == Status::Ready;
      if (acquired)
        status = draw(true);
    }
    if constexpr (requires { surface.RecreateDevice(true); }) {
      if (status == Status::DeviceLost) {
        status = Recover(surface, true, reset);
        acquired = status == Status::Ready;
        if (acquired)
          status = draw(true);
      }
    }
    // A refused draw still owns its image. A failed reacquire owns none.
    if constexpr (requires {
                    surface.EndFrame();
                    surface.RecreateDevice(false);
                  }) {
      if (acquired && status == Status::BudgetExceeded) {
        const auto finished = Present(surface, reset);
        acquired = false;
        if (finished != Status::Ready)
          status = finished;
      }
    }
    if (!acquired && (status == Status::BudgetExceeded || status == Status::OutOfDate ||
                      status == Status::ZeroExtent || status == Status::Occluded)) {
      deferred_ = true;
      ++deferredPackets_;
      Reduce(status == Status::BudgetExceeded ? 2 : 1);
    }
    if constexpr (requires { surface.ProfileGpuMemory(); }) {
      if (status == SurfaceStatus::Ready && packets_++ % 120 == 0) {
        try {
          history_.RecordSurface(surface.ProfileGpuMemory());
        } catch (const std::bad_alloc &) {
          ++missed_;
        }
      }
    }
    if (status == SurfaceStatus::Ready && reducedFrames_ && !--reducedFrames_ && level_ == 2)
      Reduce(1);
    return status;
  }
};
} // namespace nexora::player
