#include "../../Apps/Common/PlayerGpuBudget.h"
#include "../../Engine/RHI/src/GpuMemory.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "SurfaceMemory.h"
#include <stdexcept>

namespace {
void Require(bool condition) {
  if (!condition)
    throw std::runtime_error("surface GPU budget contract failed");
}
void SharedBudget() {
  using namespace Nexora::Presentation;
  using detail::SurfaceMemory;
  using namespace nexora::rhi;
  const std::array<unsigned char, 16> id{10, 20, 30};
  auto domain = SharedGpuBudget(GpuAdapterKey::Luid(id.data()));
  Require(domain == SharedGpuBudget(GpuAdapterKey::Vulkan(id.data(), id.data(), true)));
  Require(domain != SharedGpuBudget(GpuAdapterKey::Vulkan(id.data(), id.data(), false)));
  nexora::rhi::detail::GpuPages pages;
  DeviceCreationOptions options;
  options.auto_gpu_memory_budget = true;
  options.enable_gpu_memory_reuse = true;
  pages.Configure(options);
  pages.Join(domain);
  pages.Refresh({GpuBudgetSource::DxgiBudget, 1280, 0});
  auto buffer = pages.Charge(256);
  SurfaceMemory primary, secondary;
  for (auto *surface : {&primary, &secondary}) {
    Require(surface->Configure({0, true, 0, 0}));
    surface->Join(domain);
    surface->Refresh(1280, domain->Snapshot().reserved, true);
    Require(surface->Images(8, 4, 2));
  }
  SurfaceMemory::Lease staging, rejected;
  Require(primary.Reserve(256, staging, false));
  Require(!secondary.Reserve(1, rejected));
  Require(domain->Snapshot().reserved == 1024 && pages.Usage().adapter_refusals == 1);
  secondary.Refresh(1280, 832, true);
  Require(secondary.Usage().unassignedUsageBytes == 64 && !primary.AdmitFrame());
  Require(primary.Recover([&] {
    staging.reset();
    return true;
  }));
  Require(primary.AdmitFrame() && primary.Usage().recoveredBytes == 256);
  Require(primary.Recover([] { return false; }));
  Require(secondary.Images(4, 4, 2, true));
  Require(domain->Snapshot().reserved == 768);
  secondary.RestoreImages(256);
  Require(secondary.Reserve(128, staging));
  secondary.Close();
  primary.Close();
  buffer.reset();
  Require(domain->Snapshot().reserved == 128);
  staging.reset();
  Require(domain->Snapshot().reserved == 0);
  // Both contenders may observe enough space before entering admission. Only one can own it.
  domain->Refresh(1280, 0);
  GpuBudgetDomain::Reservation first, second;
  bool a{}, b{};
  std::thread worker([&] { a = first.Acquire(domain, 768, true); });
  b = second.Acquire(domain, 768, true);
  worker.join();
  Require(a != b && domain->Snapshot().reserved == 768);
  first.Reset();
  second.Reset();
  Require(domain->Snapshot().reserved == 0);
  try {
    pages.Allocate(64, 1, 1, [](auto) -> std::shared_ptr<void> { throw std::bad_alloc{}; });
    Require(false);
  } catch (const std::bad_alloc &) {
    Require(domain->Snapshot().reserved == 0);
  }
  Require(RecoveryAction(SurfaceStatus::BudgetExceeded) == SurfaceAction::Suspend);
}
void Retry() {
  using Nexora::Presentation::SurfaceStatus;
  struct FakeSurface {
    int retries{};
    SurfaceStatus RestartBudgetFrame() {
      ++retries;
      return SurfaceStatus::Ready;
    }
  } surface;
  nexora::player::PlayerGpuBudget budget;
  int attempts{};
  Require(budget.Record(surface, [&](bool reduced) {
    ++attempts;
    return reduced ? SurfaceStatus::Ready : SurfaceStatus::BudgetExceeded;
  }) == SurfaceStatus::Ready);
  Require(attempts == 2 && surface.retries == 1);
  for (unsigned i = 0; i < 120; ++i)
    Require(budget.Record(surface, [&](bool reduced) {
      Require(reduced == (i < 119));
      return SurfaceStatus::Ready;
    }) == SurfaceStatus::Ready);
  Require(budget.Record(surface, [](bool) { return SurfaceStatus::DeviceLost; }) ==
          SurfaceStatus::DeviceLost);
  Require(surface.retries == 1);
  Require(budget.Record(surface, [](bool) { return SurfaceStatus::BudgetExceeded; }) ==
          SurfaceStatus::BudgetExceeded);
  Require(surface.retries == 2);
}
} // namespace
int main() {
  SharedBudget();
  Retry();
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
