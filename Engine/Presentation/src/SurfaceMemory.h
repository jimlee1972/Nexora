#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/GpuBudget.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <source_location>

namespace Nexora::Presentation::detail {
// Only the render thread admits allocations. Native final releases may run on any thread.
class SurfaceMemory final {
  using Size = std::uint64_t;
  struct Counter {
    struct Entry {
      Size bytes;
      bool local;
      std::source_location site;
    };
    std::mutex mutex;
    Size sequence{}, allocatedBytes{};
    std::map<Size, Entry> live;
    std::atomic<Size> total{}, local{};
  };
  using Domain = nexora::rhi::GpuBudgetDomain;
  std::shared_ptr<Domain> domain_;
  Domain::Reservation fixed_;
  Size observedRefusals_{}, observedShared_{};
  bool pressure_{}, calibrated_{};
  SurfaceMemoryOptions options_;
  SurfaceMemoryUsage stats_;
  std::shared_ptr<Counter> resources_;
  Size Cap() const { return options_.budgetBytes ? options_.budgetBytes : UINT64_MAX; }
  bool Refuse() {
    ++stats_.refusals;
    return false;
  }
  bool Fits(Size base, Size extra) {
    if (base > stats_.budgetBytes || extra > stats_.budgetBytes - base)
      return Refuse();
    stats_.peakBytes = (std::max)(stats_.peakBytes, base + extra);
    return true;
  }

public:
  struct Charge final {
    Domain::Reservation admission;
    std::shared_ptr<Counter> counter;
    Size bytes{}, id{};
    bool local{};
    ~Charge() {
      if (counter) {
        std::lock_guard lock(counter->mutex);
        counter->live.erase(id);
        if (local)
          counter->local.fetch_sub(bytes);
        counter->total.fetch_sub(bytes);
      }
    }
    Charge() = default;
    Charge(const Charge &) = delete;
    Charge &operator=(const Charge &) = delete;
  };
  using Lease = std::shared_ptr<Charge>;
  bool Enabled() const { return !!resources_; }
  bool Automatic() const { return options_.automatic; }
  bool Configure(SurfaceMemoryOptions options) {
    options_ = options;
    if (!options.budgetBytes && !options.automatic)
      return true;
    resources_ = std::make_shared<Counter>();
    stats_.budgetBytes = Cap();
    if (options.pipelineReserveBytes > UINT64_MAX - options.driverReserveBytes)
      return Refuse();
    if ((!options.automatic || !options.calibrateReserves) &&
        !Fits(options.driverReserveBytes, options.pipelineReserveBytes))
      return false;
    stats_.driverReserveBytes = options.driverReserveBytes;
    stats_.pipelineReserveBytes = options.pipelineReserveBytes;
    return true;
  }
  void Join(std::shared_ptr<Domain> domain) {
    domain_ = std::move(domain);
    fixed_.Acquire(domain_, 0, true);
    observedShared_ = domain_->Snapshot().refusals;
  }
  SurfaceMemoryUsage Usage() const noexcept {
    auto out = stats_;
    if (domain_) {
      const auto shared = domain_->Snapshot();
      out.adapterBudgetActive = true;
      out.adapterUsageRetained = shared.retained;
      out.unassignedUsageBytes = shared.residual;
      out.adapterBudgetBytes = shared.limit;
      out.adapterFeedbackBytes = shared.feedback;
      out.adapterReservedBytes = shared.reserved;
      out.adapterRefusals = shared.refusals;
    }
    out.resourceBytes = resources_ ? resources_->total.load() : 0;
    out.reservedBytes =
        out.driverReserveBytes + out.pipelineReserveBytes + out.swapchainBytes + out.resourceBytes;
    out.overBudgetBytes = out.reservedBytes - (std::min)(out.reservedBytes, out.budgetBytes);
    return out;
  }
  // Sample contains this surface. Only the residual consumes additional headroom.
  void Refresh(Size budget, Size usage, bool available) {
    if (!Automatic())
      return;
    if (!calibrated_ && options_.calibrateReserves && budget) {
      const auto estimate =
          nexora::rhi::GpuReserveEstimate::From((std::min)(Cap(), budget - budget / 5));
      if (options_.driverReserveBytes == (1ULL << 20) &&
          estimate.driver <= UINT64_MAX - stats_.pipelineReserveBytes)
        stats_.driverReserveBytes = estimate.driver;
      if (options_.pipelineReserveBytes == (1ULL << 20) &&
          estimate.surfacePipelines <= UINT64_MAX - stats_.driverReserveBytes)
        stats_.pipelineReserveBytes = estimate.surfacePipelines;
      calibrated_ = true;
    }
    stats_.reportedBudgetBytes = budget;
    stats_.reportedUsageBytes = available ? usage : 0;
    stats_.usageAvailable = available;
    if (domain_) {
      const auto shared = domain_->Refresh(budget, stats_.reportedUsageBytes, available);
      stats_.unassignedUsageBytes = shared.residual;
      stats_.budgetBytes = (std::min)(Cap(), shared.limit);
      return;
    }
    const auto credit = stats_.driverReserveBytes + stats_.pipelineReserveBytes +
                        stats_.swapchainBytes + resources_->local.load();
    const auto residual = available ? usage - (std::min)(usage, credit) : 0;
    stats_.unassignedUsageBytes = residual;
    const auto safe = budget - budget / 5;
    stats_.budgetBytes = (std::min)(Cap(), safe - (std::min)(safe, residual));
  }
  // Only train on comparable measured samples bracketing native setup. Private
  // storage has no portable attribution, so keep the existing estimate as a floor.
  template <class RefreshBudget>
  void Calibrate(bool pipelines, const SurfaceMemoryUsage &before, RefreshBudget sample) {
    auto &growth = pipelines ? stats_.pipelineGrowthBytes : stats_.driverGrowthBytes;
    const auto requested = pipelines ? options_.pipelineReserveBytes : options_.driverReserveBytes;
    if (!Automatic() || !options_.calibrateReserves || requested != (1ULL << 20) || growth ||
        !before.usageAvailable || !before.reportedBudgetBytes)
      return;
    sample();
    const auto after = Usage();
    if (!after.usageAvailable || after.reportedBudgetBytes != before.reportedBudgetBytes ||
        after.reportedUsageBytes < before.reportedUsageBytes ||
        after.resourceBytes < before.resourceBytes)
      return;
    const auto change = after.reportedUsageBytes - before.reportedUsageBytes;
    growth = change - (std::min)(change, after.resourceBytes - before.resourceBytes);
    auto &reserve = pipelines ? stats_.pipelineReserveBytes : stats_.driverReserveBytes;
    const auto cap = (std::min<Size>)(pipelines ? 8ULL << 20 : 16ULL << 20,
                                      (std::min)(Cap(), before.reportedBudgetBytes) / 32);
    const auto target = (std::min)(*growth, cap);
    if (target <= reserve)
      return;
    const auto increase = target - reserve;
    if (increase > after.budgetBytes - (std::min)(after.budgetBytes, after.reservedBytes))
      return;
    if (after.swapchainBytes &&
        !fixed_.Resize(after.driverReserveBytes + after.pipelineReserveBytes +
                       after.swapchainBytes + increase))
      return;
    reserve = target;
    // Recredit private storage so the measured residual never charges it twice.
    Refresh(after.reportedBudgetBytes, after.reportedUsageBytes, true);
  }
  bool Images(Size width, Size height, Size count, bool stage = false) {
    if (!Enabled())
      return true;
    if (!width || !height || !count || UINT64_MAX / 4 / width / height < count)
      return Refuse();
    const auto bytes = 4 * width * height * count;
    if (!Fits(Usage().reservedBytes - stats_.swapchainBytes, bytes))
      return false;
    const auto target = stage ? (std::max)(bytes, stats_.swapchainBytes) : bytes;
    if (!fixed_.Resize(stats_.driverReserveBytes + stats_.pipelineReserveBytes + target))
      return Refuse();
    stats_.swapchainBytes = bytes;
    return true;
  }
  void Close() {
    fixed_.Reset();
    stats_.swapchainBytes = 0;
    stats_.driverReserveBytes = 0;
    stats_.pipelineReserveBytes = 0;
  }
  void RestoreImages(Size previous) {
    fixed_.Resize(stats_.driverReserveBytes + stats_.pipelineReserveBytes + previous);
    stats_.swapchainBytes = previous;
  }
  void ReleaseImages() { RestoreImages(0); }
  bool AdmitFrame() {
    if (!Enabled())
      return true;
    const auto current = Usage();
    return current.adapterReservedBytes <= current.adapterBudgetBytes && !current.overBudgetBytes;
  }
  // Reclaim only between frames, once per pressure episode or new refused request.
  template <class Trim> SurfaceStatus Recover(Trim trim) {
    if (!Automatic())
      return SurfaceStatus::Ready;
    const auto before = Usage();
    const bool over = !AdmitFrame();
    const bool needed = (over && !pressure_) || before.refusals != observedRefusals_ ||
                        before.adapterRefusals != observedShared_;
    if (!needed) {
      pressure_ = over;
      return SurfaceStatus::Ready;
    }
    // Leave refusal counters and the pressure edge unconsumed until all slots are safe.
    const auto result = trim();
    if (result != SurfaceStatus::Ready)
      return result;
    pressure_ = over;
    observedRefusals_ = before.refusals;
    observedShared_ = before.adapterRefusals;
    ++stats_.recoveryPasses;
    const auto after = Usage().reservedBytes;
    stats_.recoveredBytes += before.reservedBytes - (std::min)(before.reservedBytes, after);
    return SurfaceStatus::Ready;
  }
  SurfaceMemoryProfile Profile(Size since) const {
    SurfaceMemoryProfile result;
    if (!resources_)
      return result;
    std::lock_guard lock(resources_->mutex);
    result.usage = Usage();
    result.checkpoint = resources_->sequence;
    result.allocatedBytes = resources_->allocatedBytes;
    for (const auto &[id, allocation] : resources_->live) {
      if (id <= since)
        continue;
      std::string_view source = allocation.site.file_name();
      source.remove_prefix(source.find_last_of("/\\") + 1);
      result.outstanding.push_back(
          {id, allocation.bytes, std::string(source), allocation.site.line(), allocation.local});
      result.outstandingBytes += allocation.bytes;
    }
    return result;
  }
  bool Reserve(Size bytes, Lease &lease, bool local = true,
               std::source_location site = std::source_location::current()) {
    if (!Enabled())
      return true;
    if (!bytes)
      return Refuse();
    if (!Fits(Usage().reservedBytes, bytes))
      return false;
    auto next = std::make_shared<Charge>();
    if (!next->admission.Acquire(domain_, bytes, local))
      return Refuse();
    {
      std::lock_guard lock(resources_->mutex);
      next->id = resources_->sequence + 1;
      resources_->live.emplace(next->id, Counter::Entry{bytes, local, site});
      // Publish only after insertion succeeds. A failed allocation must not count as churn.
      resources_->sequence = next->id;
      resources_->allocatedBytes += bytes;
      next->counter = resources_;
      next->bytes = bytes;
      next->local = local;
      resources_->total.fetch_add(bytes);
      if (local)
        resources_->local.fetch_add(bytes);
    }
    lease = std::move(next);
    return true;
  }
};

// Preserve the backend cleanup path and translate allocation failures only for the
// operation that actually ran out of quota. Optional cache misses may still succeed.
class BudgetedSurface : public ISurface {
protected:
  SurfaceMemory gpuMemory_;
  virtual SurfaceStatus RecordUi(const UiDrawData &) = 0;
  virtual SurfaceStatus RecordScene(const SceneDrawData &) = 0;
  virtual SurfaceStatus RecordComposite() = 0;
  virtual SurfaceStatus RecordLinear(const TwoDLinearDrawData &) = 0;
  virtual SurfaceStatus RecordPixels(std::span<const std::byte>, std::uint32_t, std::uint32_t) {
    return SurfaceStatus::Unsupported;
  }
  template <class F> SurfaceStatus Record(F action) {
    if (RenderThread() != std::this_thread::get_id())
      return SurfaceStatus::WrongThread;
    const auto before = gpuMemory_.Usage().refusals;
    const auto status = action();
    if (status != SurfaceStatus::Ready && before != gpuMemory_.Usage().refusals)
      return SurfaceStatus::BudgetExceeded;
    return status;
  }

public:
  virtual void DescribeHeapPages(SurfaceMemoryProfile &) const {}
  SurfaceMemoryProfile ProfileGpuMemory(std::uint64_t since = 0) const final {
    auto profile = gpuMemory_.Profile(since);
    DescribeHeapPages(profile);
    return profile;
  }
  SurfaceStatus RenderUi(const UiDrawData &data) final {
    return Record([&] { return RecordUi(data); });
  }
  SurfaceStatus DrawScene(const SceneDrawData &data) final {
    if (!ValidSceneSkin(data))
      return SurfaceStatus::InvalidDescriptor;
    if (!data.skinPalette.empty() && !PrepareSceneSkinning())
      return SurfaceStatus::Unsupported;
    return Record([&] { return RecordScene(data); });
  }
  SurfaceStatus CompositeScene() final {
    return Record([&] { return RecordComposite(); });
  }
  SurfaceStatus DrawTwoDLinear(const TwoDLinearDrawData &data) final {
    return Record([&] { return RecordLinear(data); });
  }
  SurfaceStatus CompositeRgba8(std::span<const std::byte> pixels, std::uint32_t width,
                               std::uint32_t height) final {
    return Record([&] { return RecordPixels(pixels, width, height); });
  }
};
} // namespace Nexora::Presentation::detail
