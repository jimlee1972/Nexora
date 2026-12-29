#pragma once
#include "Nexora/Presentation/RenderSurface.h"

namespace nexora::player {
// Replay only the borrowed render packet, never input, world updates or scene publication.
class PlayerGpuBudget final {
  unsigned reducedFrames_{};
  std::uint64_t lastRefusals_{}, lastLocalRefusals_{};

public:
  bool Observe(const Nexora::Presentation::SurfaceMemoryUsage &usage) {
    const auto hot = [](auto used, auto limit) { return limit && used >= limit - limit / 10; };
    const auto warm = [](auto used, auto limit) { return limit && used > limit - limit / 4; };
    if (usage.adapterRefusals != lastRefusals_ || usage.refusals != lastLocalRefusals_ ||
        usage.overBudgetBytes || hot(usage.adapterReservedBytes, usage.adapterBudgetBytes) ||
        hot(usage.reservedBytes, usage.budgetBytes))
      reducedFrames_ = 120;
    else if (reducedFrames_ && (warm(usage.adapterReservedBytes, usage.adapterBudgetBytes) ||
                                warm(usage.reservedBytes, usage.budgetBytes)))
      reducedFrames_ = (std::max)(reducedFrames_, 2U);
    lastRefusals_ = usage.adapterRefusals;
    lastLocalRefusals_ = usage.refusals;
    return reducedFrames_ != 0;
  }
  template <class Surface, class Draw>
  Nexora::Presentation::SurfaceStatus Record(Surface &surface, Draw draw) {
    return Record(surface, draw, [&] { return surface.RestartBudgetFrame(); });
  }
  template <class Surface, class Draw, class Restart>
  Nexora::Presentation::SurfaceStatus Record(Surface &surface, Draw draw, Restart restart) {
    using Nexora::Presentation::SurfaceStatus;
    if constexpr (requires { surface.Diagnostics().gpuMemory; })
      Observe(surface.Diagnostics().gpuMemory);
    auto status = draw(reducedFrames_ != 0);
    if (status == SurfaceStatus::BudgetExceeded) {
      reducedFrames_ = 120;
      status = restart();
      if (status == SurfaceStatus::Ready)
        status = draw(true);
    }
    if (status == SurfaceStatus::Ready && reducedFrames_)
      --reducedFrames_;
    return status;
  }
};
} // namespace nexora::player
