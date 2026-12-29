// Opt-in native acceptance. Requires a desktop and a visible GPU.
#include "../../Apps/Common/TextureStreaming.h"
#include "Nexora/Presentation/RenderSurface.h"
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>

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
  std::uint64_t cycles{}, recoveries{};
  const auto deadline = Clock::now() + std::chrono::seconds(seconds);
  do {
    auto secondary = open();
    for (unsigned frame = 0; frame < 60; ++frame) {
      for (auto *surface : {primary.get(), secondary.get()}) {
        Ready(surface->BeginFrame());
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
          Ready(cache.Restart(*surface, plan, uploads, pixels.size(), pixels.size(), evictions));
          Require(plan.ready && plan.bytes == (4ULL << 20) && plan.uploads.size() == 1,
                  "retry failed to reduce the Atlas");
          data.textureUploads = plan.uploads;
          Ready(surface->DrawSprites(data));
          ++recoveries;
        } else
          Ready(result);
        Ready(surface->EndFrame());
        const std::array<std::uint64_t, 1> released{frame + 1};
        Ready(surface->ReleaseSpriteTextures(released));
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
  std::cout << "cycles=" << cycles << " recoveries=" << recoveries << '\n';
}
} // namespace
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  unsigned seconds{};
  const std::string_view input(argv[1]);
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
