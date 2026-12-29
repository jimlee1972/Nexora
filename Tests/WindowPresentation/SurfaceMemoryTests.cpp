#include "Nexora/Presentation/RenderSurface.h"
#include "SurfaceMemory.h"
#include <stdexcept>

namespace {
void Require(bool condition) {
  if (!condition)
    throw std::runtime_error("surface GPU budget contract failed");
}
} // namespace
int main() {
  using namespace Nexora::Presentation;
  using detail::SurfaceMemory;
  SurfaceMemory disabled;
  SurfaceMemory::Lease shared;
  Require(disabled.Configure({}) && disabled.Reserve(UINT64_MAX, shared) && !shared);
  SurfaceMemory impossible;
  Require(!impossible.Configure({UINT64_MAX, false, UINT64_MAX, 1}));
  {
    SurfaceMemory surface;
    Require(surface.Configure({1024, true, 64, 64}));
    surface.Refresh(2048, 128, true);
    Require(surface.Images(8, 8, 2));
    Require(!surface.Images(UINT32_MAX, UINT32_MAX, 3));
    Require(!surface.Images(16, 16, 2));
    Require(surface.Usage().swapchainBytes == 512);
    SurfaceMemory::Lease upload;
    Require(surface.Reserve(384, upload));
    shared = upload;
    upload.reset();
    Require(surface.Usage().resourceBytes == 384 && surface.Usage().reservedBytes == 1024);
    Require(!surface.Reserve(1, upload) && surface.Usage().refusals == 3);
    surface.Refresh(1250, 1224, true);
    Require(surface.Usage().unassignedUsageBytes == 200 && surface.Usage().budgetBytes == 800);
    Require(!surface.AdmitFrame() && surface.Usage().overBudgetBytes == 224);
    Require(surface.Images(4, 4, 2) && surface.AdmitFrame());
    surface.Refresh(2048, 0, false);
    Require(!surface.Usage().usageAvailable && surface.Usage().budgetBytes == 1024);
    surface.ReleaseImages();
    Require(surface.Usage().reservedBytes == 512 && surface.Usage().peakBytes == 1024);
    shared.reset();
    Require(surface.Usage().reservedBytes == 128);
    Require(surface.Reserve(64, upload, false));
    surface.Refresh(2048, 192, true);
    Require(surface.Usage().unassignedUsageBytes == 64);
    upload.reset();
    Require(surface.Reserve(1, shared));
  }
  shared.reset();
  Require(RecoveryAction(SurfaceStatus::BudgetExceeded) == SurfaceAction::Suspend);
}
