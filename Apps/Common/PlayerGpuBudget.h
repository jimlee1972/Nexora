#pragma once
#include "Nexora/Presentation/RenderSurface.h"

namespace nexora::player {
// Replay only the borrowed render packet, never input, world updates or scene publication.
class PlayerGpuBudget final {
  unsigned reducedFrames_{};

public:
  template <class Surface, class Draw>
  Nexora::Presentation::SurfaceStatus Record(Surface &surface, Draw draw) {
    using Nexora::Presentation::SurfaceStatus;
    auto status = draw(reducedFrames_ != 0);
    if (status == SurfaceStatus::BudgetExceeded) {
      reducedFrames_ = 120;
      status = surface.RestartBudgetFrame();
      if (status == SurfaceStatus::Ready)
        status = draw(true);
    }
    if (status == SurfaceStatus::Ready && reducedFrames_)
      --reducedFrames_;
    return status;
  }
};
} // namespace nexora::player
