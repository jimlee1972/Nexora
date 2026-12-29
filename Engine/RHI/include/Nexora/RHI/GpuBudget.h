#pragma once
#include "Nexora/RHI/Api.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>

namespace nexora::rhi {
// LUID identifies the same Windows adapter across DXGI and Vulkan. Else use
// the Vulkan device UUID or the single system-default Metal device.
struct GpuAdapterKey {
  std::array<unsigned char, 17> bytes{};
  static GpuAdapterKey Luid(const void *value) {
    GpuAdapterKey key;
    key.bytes[0] = 1;
    std::memcpy(key.bytes.data() + 1, value, 8);
    return key;
  }
  static GpuAdapterKey Vulkan(const void *uuid, const void *luid, bool valid) {
    if (valid)
      return Luid(luid);
    GpuAdapterKey key;
    key.bytes[0] = 2;
    std::memcpy(key.bytes.data() + 1, uuid, 16);
    return key;
  }
};

// Estimate opaque storage once from the adapter allowance. Keep small explicit caps usable.
struct GpuReserveEstimate {
  std::uint64_t driver, pipeline, surfacePipelines;
  static GpuReserveEstimate From(std::uint64_t allowance) {
    using Size = std::uint64_t;
    return {(std::min<Size>)(allowance / 512, 16ULL << 20),
            (std::min<Size>)(allowance / 32768, 512ULL << 10),
            (std::min<Size>)(allowance / 1024, 8ULL << 20)};
  }
};
class GpuBudgetDomain final {
  using Size = std::uint64_t;

public:
  struct Usage {
    Size limit{UINT64_MAX}, reserved{}, local{}, residual{}, refusals{}, feedback{};
    bool Pressure() const { return reserved > limit; }
    Size Available() const { return limit - (std::min)(limit, reserved); }
  };

private:
  mutable std::mutex mutex_;
  Usage usage_;
  Size recent_{}, previousResidual_{}, volatility_{}, samples_{};

public:
  Usage Snapshot() const {
    std::lock_guard lock(mutex_);
    return usage_;
  }
  // The latest sample replaces older observations. Never deduct another
  // member's local allocation twice, or credit host allocations as local.
  Usage Refresh(Size budget, Size usage, bool measured = true) {
    std::lock_guard lock(mutex_);
    usage_.residual = usage - (std::min)(usage, usage_.local);
    const auto safe = budget - budget / 5;
    // Absorb lagging driver samples without charging current residual usage twice.
    // A capacity fallback cannot train the estimate or clear a measured spike.
    if (measured) {
      // Learn sustained changes separately for each adapter. Exclude capacity-only snapshots.
      if (samples_) {
        const auto change = (std::max)(previousResidual_, usage_.residual) -
                            (std::min)(previousResidual_, usage_.residual);
        volatility_ -= volatility_ / 8 + (volatility_ % 8 != 0);
        volatility_ += change / 8;
      }
      previousResidual_ = usage_.residual;
      ++samples_;
      recent_ -= recent_ / 8 + (recent_ % 8 != 0);
      recent_ = (std::max)(recent_, usage_.residual);
    }
    const Size spare = safe - (std::min)(safe, usage_.residual);
    const Size margin = spare / 32 + (samples_ >= 4 ? (std::min)(volatility_, spare / 32) : 0);
    usage_.feedback =
        (std::min)({recent_ - (std::min)(recent_, usage_.residual), margin, Size{16} << 20});
    usage_.limit = spare - usage_.feedback;
    return usage_;
  }
  class Reservation final {
    std::shared_ptr<GpuBudgetDomain> owner_;
    Size bytes_{};
    bool local_{};

  public:
    Reservation() = default;
    Reservation(const Reservation &) = delete;
    Reservation &operator=(const Reservation &) = delete;
    ~Reservation() { Reset(); }
    bool Acquire(const std::shared_ptr<GpuBudgetDomain> &domain, Size bytes, bool local) {
      if (!domain)
        return true;
      if (owner_)
        return false;
      owner_ = domain;
      local_ = local;
      return Resize(bytes);
    }
    bool Resize(Size bytes) {
      if (!owner_)
        return true;
      std::lock_guard lock(owner_->mutex_);
      auto &state = owner_->usage_;
      if (bytes > bytes_ && bytes - bytes_ > state.Available()) {
        ++state.refusals;
        return false;
      }
      state.reserved = state.reserved - bytes_ + bytes;
      if (local_)
        state.local = state.local - bytes_ + bytes;
      bytes_ = bytes;
      return true;
    }
    void Reset() {
      Resize(0);
      owner_.reset();
    }
  };
};

// One registry in the RHI library, including when Presentation is a separate DLL.
NEXORA_RHI_API std::shared_ptr<GpuBudgetDomain> SharedGpuBudget(GpuAdapterKey key);
} // namespace nexora::rhi
