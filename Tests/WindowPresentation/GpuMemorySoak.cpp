// Opt-in native acceptance. Requires a desktop and a visible GPU.
#include "../../Apps/Common/TextureStreaming.h"
#include "Nexora/Presentation/RenderSurface.h"
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {
using namespace Nexora::Presentation;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Ready(SurfaceStatus status) {
  if (status != SurfaceStatus::Ready)
    throw std::runtime_error(std::string(ToString(status)));
}
// Requires a desktop that can grant a 1280x720 client area. Two RGBA images plus
// fixed reserves exceed the cap at full extent, even on a double-buffered backend.
void CreationPressure() {
  RenderSurfaceDescriptor descriptor;
  descriptor.title = "Nexora bounded GPU admission";
  descriptor.width = 1280;
  descriptor.height = 720;
  descriptor.gpuMemory.budgetBytes = 8ULL << 20;
  descriptor.budgetRecovery = SurfaceBudgetRecovery::Resize;
  auto result = CreateRenderSurface(descriptor);
  Require(bool(result), "could not admit a smaller startup surface");
  auto &surface = *result.surface;
  const auto initial = surface.Diagnostics();
  Require(initial.creationBudgetRetries >= 2 && initial.creationBudgetRetries <= 5 &&
              initial.creationBudgetResizes &&
              initial.gpuMemory.reservedBytes <= descriptor.gpuMemory.budgetBytes,
          "startup did not exercise bounded resize recovery");
  const auto domain = surface.UiResourceDomain();
  Ready(surface.BeginFrame());
  Ready(surface.EndFrame());
  Require(surface.Resize(descriptor.width, descriptor.height) == Nexora::Window::WindowError::None,
          "could not restore full extent");
  bool refused = false;
  for (unsigned attempt = 0; attempt < 120 && !refused; ++attempt) {
    const auto status = surface.BeginFrame();
    if (status == SurfaceStatus::BudgetExceeded) {
      refused = true;
      break;
    }
    if (status == SurfaceStatus::Ready)
      Ready(surface.EndFrame());
    else
      Require(status == SurfaceStatus::OutOfDate, "unexpected resize status");
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  Require(refused, "desktop did not grant a budget-exceeding extent");
  // Request replacement explicitly at the oversized extent, without losing a real driver.
  Require(surface.RecreateDevice(true) == SurfaceStatus::OutOfDate,
          "replacement acquired a stale viewport");
  const auto restored = surface.Diagnostics();
  Require(surface.UiResourceDomain() != domain &&
              restored.creationBudgetRetries >= initial.creationBudgetRetries + 2 &&
              restored.creationBudgetRetries <= initial.creationBudgetRetries + 5 &&
              restored.creationBudgetResizes > initial.creationBudgetResizes &&
              restored.gpuMemory.reservedBytes <= descriptor.gpuMemory.budgetBytes,
          "replacement failed bounded admission");
  Ready(surface.BeginFrame());
  Ready(surface.DrawSprites({}));
  Ready(surface.EndFrame());
  Ready(surface.DrainAndDestroy());
  std::cout << "creation_retries=" << restored.creationBudgetRetries
            << " creation_resizes=" << restored.creationBudgetResizes << '\n';
}
void Run(unsigned seconds) {
  using Clock = std::chrono::steady_clock;
  constexpr std::uint64_t cap = 12ULL << 20;
  const auto open = [] {
    RenderSurfaceDescriptor descriptor;
    descriptor.title = "Nexora GPU memory pressure";
    descriptor.width = 320;
    descriptor.height = 240;
    descriptor.gpuMemory = {cap, true};
    auto result = CreateRenderSurface(descriptor);
    Require(bool(result), "surface creation failed");
    return std::move(result.surface);
  };
  auto primary = open();
  std::vector<std::byte> pixels(16U << 20, std::byte{255});
  std::uint64_t cycles{}, recoveries{}, transientCount{}, transientBytes{};
  const auto deadline = Clock::now() + std::chrono::seconds(seconds);
  do {
    auto secondary = open();
    const auto measure = [](RenderSurface &surface) {
      const auto profile = surface.ProfileGpuMemory();
      return std::pair{profile.checkpoint, profile.allocatedBytes};
    };
    const auto first = measure(*primary);
    const auto second = measure(*secondary);
    for (unsigned frame = 0; frame < 60; ++frame) {
      for (auto *surface : {primary.get(), secondary.get()}) {
        const auto acquire = [&] {
          const auto limit = Clock::now() + std::chrono::seconds(10);
          for (;;) {
            const auto status = surface->BeginFrame();
            if (status != SurfaceStatus::BudgetExceeded || Clock::now() >= limit) {
              Ready(status);
              return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
          }
        };
        acquire();
        const bool pressure = frame == 30;
        const std::uint32_t side = pressure ? 2048 : 128;
        const std::array uploads{
            UiTextureUpload{frame + 1, side, side, side * 4,
                            std::span<const std::byte>(pixels).first(side * side * 4), true, true}};
        nexora::player::TextureStreaming cache;
        auto plan = cache.Prepare(uploads, pixels.size(), pixels.size());
        UiDrawData data{};
        data.textureUploads = plan.uploads;
        const auto result = surface->DrawSprites(data);
        if (pressure) {
          Require(result == SurfaceStatus::BudgetExceeded, "oversized upload was not refused");
          std::uint64_t evictions{};
          const auto restart =
              cache.Restart(*surface, plan, uploads, pixels.size(), pixels.size(), evictions);
          if (restart == SurfaceStatus::BudgetExceeded) {
            Require(cache.SetReduced(1,
                                     [&](const auto &ids) {
                                       return surface->RetireSpriteTextures(ids) ==
                                              SurfaceStatus::Ready;
                                     }),
                    "deferred retirement failed");
            acquire();
            plan = cache.Prepare(uploads, pixels.size(), pixels.size());
          } else
            Ready(restart);
          Require(plan.ready && plan.bytes == (4ULL << 20) && plan.uploads.size() == 1,
                  "retry failed to reduce the Atlas");
          data.textureUploads = plan.uploads;
          Ready(surface->DrawSprites(data));
          ++recoveries;
        } else
          Ready(result);
        Ready(surface->EndFrame());
        const std::array<std::uint64_t, 1> released{frame + 1};
        if (pressure)
          Ready(surface->ReleaseSpriteTextures(released));
        else {
          Ready(surface->RetireSpriteTextures(released));
          Ready(surface->RetireSpriteTextures(released));
          Require(!surface->Diagnostics().twoDTextureCount, "retired ID remained visible");
        }
        const auto profile = surface->ProfileGpuMemory();
        Require(profile.usage.reservedBytes <= cap &&
                    profile.outstandingBytes == profile.usage.resourceBytes,
                "native charge imbalance");
        Require(profile.usage.adapterReservedBytes <= profile.usage.adapterBudgetBytes,
                "global adapter overage");
        if (pressure)
          Require(profile.usage.recoveryPasses != 0, "missing pressure recovery");
      }
    }
    const auto record = [&](RenderSurface &surface, auto baseline) {
      const auto newer = surface.ProfileGpuMemory(baseline.first);
      const auto count = newer.checkpoint - baseline.first;
      const auto bytes = newer.allocatedBytes - baseline.second;
      Require(count >= newer.outstanding.size() && bytes >= newer.outstandingBytes,
              "live leases exceeded cycle admissions");
      transientCount += count - newer.outstanding.size();
      transientBytes += bytes - newer.outstandingBytes;
    };
    record(*primary, first);
    record(*secondary, second);
    // Exercise the replacement path on a healthy window independently of driver fault injection.
    const auto domain = secondary->UiResourceDomain();
    Ready(secondary->RecreateDevice(true));
    Require(domain != secondary->UiResourceDomain(), "stale device cache namespace");
    Ready(secondary->DrawSprites({}));
    Ready(secondary->EndFrame());
    Ready(secondary->DrainAndDestroy());
    secondary.reset();
    const auto local = primary->Diagnostics().gpuMemory;
    Require(local.reservedBytes == local.adapterReservedBytes, "closed window retained quota");
    ++cycles;
  } while (Clock::now() < deadline);
  Ready(primary->DrainAndDestroy());
  std::cout << "cycles=" << cycles << " recoveries=" << recoveries
            << " transient_count=" << transientCount << " transient_bytes=" << transientBytes
            << '\n';
}
} // namespace
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  unsigned seconds{};
  const std::string_view input(argv[1]);
  if (input == "--creation") {
    try {
      CreationPressure();
      return 0;
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      return 1;
    }
  }
  const auto parsed = std::from_chars(input.data(), input.data() + input.size(), seconds);
  if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size() || !seconds ||
      seconds > 86400)
    return 2;
  try {
    Run(seconds);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
