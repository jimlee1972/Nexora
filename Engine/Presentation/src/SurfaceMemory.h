#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/GpuBudget.h"
#include <algorithm>
#include <atomic>
#include <memory>

namespace Nexora::Presentation::detail {
// Only the render thread admits allocations. Native final releases may run on any thread.
class SurfaceMemory final {
  using Size = std::uint64_t;
  struct Counter {
    std::atomic<Size> total{}, local{};
  };
  using Domain = nexora::rhi::GpuBudgetDomain;
  std::shared_ptr<Domain> domain_;
  Domain::Reservation fixed_;
  Size observedRefusals_{}, observedShared_{};
  bool pressure_{};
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
    Size bytes{};
    bool local{};
    ~Charge() {
      if (counter) {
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
    resources_ = std::make_shared<Counter>(0);
    stats_.budgetBytes = Cap();
    if (!Fits(options.driverReserveBytes, options.pipelineReserveBytes))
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
      out.adapterBudgetBytes = shared.limit;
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
    stats_.reportedBudgetBytes = budget;
    stats_.reportedUsageBytes = available ? usage : 0;
    stats_.usageAvailable = available;
    if (domain_) {
      const auto shared = domain_->Refresh(budget, stats_.reportedUsageBytes);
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
  template <class Trim> bool Recover(Trim trim) {
    if (!Automatic())
      return true;
    const auto before = Usage();
    const bool over = !AdmitFrame();
    const bool needed = (over && !pressure_) || before.refusals != observedRefusals_ ||
                        before.adapterRefusals != observedShared_;
    pressure_ = over;
    if (!needed)
      return true;
    observedRefusals_ = before.refusals;
    observedShared_ = before.adapterRefusals;
    if (!trim())
      return false;
    ++stats_.recoveryPasses;
    const auto after = Usage().reservedBytes;
    stats_.recoveredBytes += before.reservedBytes - (std::min)(before.reservedBytes, after);
    return true;
  }
  bool Reserve(Size bytes, Lease &lease, bool local = true) {
    if (!Enabled())
      return true;
    if (!bytes)
      return Refuse();
    if (!Fits(Usage().reservedBytes, bytes))
      return false;
    auto next = std::make_shared<Charge>();
    if (!next->admission.Acquire(domain_, bytes, local))
      return Refuse();
    next->counter = resources_;
    next->bytes = bytes;
    next->local = local;
    resources_->total.fetch_add(bytes);
    if (local)
      resources_->local.fetch_add(bytes);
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
  SurfaceStatus RenderUi(const UiDrawData &data) final {
    return Record([&] { return RecordUi(data); });
  }
  SurfaceStatus DrawScene(const SceneDrawData &data) final {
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
