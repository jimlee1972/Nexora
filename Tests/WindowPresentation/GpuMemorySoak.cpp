// Opt-in native acceptance. Requires a desktop and a visible GPU.
#include "../../Apps/Common/TextureStreaming.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "TexturePageFixture.h"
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
// DrawSprites retains an immutable background texture. Measure the actual
// baseline on each new device before checking user-texture retirement.
std::uint64_t Warm(RenderSurface &surface) {
  Ready(surface.BeginFrame());
  Ready(surface.DrawSprites({}));
  Ready(surface.EndFrame());
  return surface.Diagnostics().twoDTextureCount;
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
  const auto primaryBaseline = Warm(*primary);
  std::vector<std::byte> pixels(16U << 20, std::byte{255});
  std::uint64_t cycles{}, recoveries{}, transientCount{}, transientBytes{};
  const auto deadline = Clock::now() + std::chrono::seconds(seconds);
  do {
    auto secondary = open();
    const auto secondaryBaseline = Warm(*secondary);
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
        }
        const auto baseline = surface == primary.get() ? primaryBaseline : secondaryBaseline;
        Require(surface->Diagnostics().twoDTextureCount == baseline, "retired ID remained visible");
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
// Exercise the Player-facing draw path with the same native pixel checks as
// the backend fixtures. Readbacks supply deterministic completion boundaries.
struct CapturedFrames {
  RenderSurface &owner;
  SurfaceFrameInfo extent;
  std::uint64_t &captures;
  SurfaceStatus Acquire() {
    const auto status = owner.BeginFrame();
    if (status == SurfaceStatus::Ready)
      Require(extent.width == owner.FrameInfo().width && extent.height == owner.FrameInfo().height,
              "window extent changed during readback");
    return status;
  }
  SurfaceStatus RenderUi(const UiDrawData &packet) { return owner.DrawSprites(packet); }
  SurfaceStatus Present() { return owner.EndFrame(); }
  std::vector<std::byte> PresentRgba8() {
    auto pixels = owner.PresentRgba8();
    Require(pixels.size() == std::size_t(extent.width) * extent.height * 4,
            "incomplete native capture");
    ++captures;
    return pixels;
  }
  SurfaceStatus ReleaseSpriteTextures(std::span<const std::uint64_t> ids) {
    return owner.ReleaseSpriteTextures(ids);
  }
  SurfaceDiagnostics Diagnostics() const { return owner.Diagnostics(); }
  SurfaceMemoryProfile ProfileGpuMemory() const { return owner.ProfileGpuMemory(); }
};

void Streaming(unsigned seconds, SurfaceBackend backend) {
  using Clock = std::chrono::steady_clock;
  constexpr std::uint64_t cap = 64ULL << 20;
  const auto open = [backend] {
    RenderSurfaceDescriptor config;
    config.title = "Nexora GPU streaming and relocation";
    config.width = 320;
    config.height = 240;
    config.resizable = false;
    config.backend = backend;
    config.gpuMemory.budgetBytes = cap;
    config.gpuMemory.automatic = true;
    config.gpuMemory.sparseAtlases = true;
    config.enableFrameCapture = config.enableGpuTiming = true;
    auto result = CreateRenderSurface(config);
    Require(bool(result), "streaming surface creation failed");
    return std::move(result.surface);
  };
  std::uint64_t cycles{}, captures{}, moved{}, created{}, updated{}, recycled{}, extensions{},
      replacements{}, fallbacks{}, copies{}, timed{}, highWater{};
  const auto exercise = [&](RenderSurface &owner, bool keepQueued) {
    const auto baseline = Warm(owner);
    const auto before = owner.Diagnostics().sparseAtlases;
    const auto initial = owner.ProfileGpuMemory();
    CapturedFrames frames{owner, owner.FrameInfo(), captures};
    const auto w = frames.extent.width, h = frames.extent.height;
    Require(w && h && test::TexturePagePixels(frames, w, h),
            "sampled texture relocation changed pixels");
    Require(owner.Diagnostics().twoDTextureCount == baseline, "pooled ID survived release");
    Require(test::SparseAtlasPixels(frames, w, h, false, keepQueued),
            "streamed tile pixels or mapping statistics changed");
    const auto observed = owner.Diagnostics();
    const auto &s = observed.sparseAtlases;
    Require(observed.twoDTextureCount == baseline + std::uint64_t(keepQueued),
            "streaming left unexpected texture IDs");
    if (!keepQueued)
      Require(!s.atlases && !s.mappedTiles && !s.capacityTiles && !s.sourceBytes && !s.backingBytes,
              "sparse source or mapping survived release");
    const auto profile = owner.ProfileGpuMemory();
    const auto &usage = profile.usage;
    Require(usage.reservedBytes <= cap && profile.outstandingBytes == usage.resourceBytes &&
                usage.adapterReservedBytes <= usage.adapterBudgetBytes,
            "streaming lease or global budget mismatch");
    Require(profile.textureMoves >= initial.textureMoves &&
                profile.textureMovedBytes >= initial.textureMovedBytes &&
                profile.textureMoveFailures == initial.textureMoveFailures,
            "texture placement failure");
    moved += profile.textureMoves - initial.textureMoves;
    created += s.creations - before.creations;
    updated += s.updates - before.updates;
    recycled += s.recycledTiles - before.recycledTiles;
    extensions += s.extensions - before.extensions;
    replacements += s.replacements - before.replacements;
    fallbacks += s.denseFallbacks - before.denseFallbacks;
    copies += s.copyQueueBatches - before.copyQueueBatches;
    timed += observed.gpuTiming.copyOverlap.has_value();
    highWater = std::max(highWater, usage.peakBytes);
  };
  auto primary = open();
  std::uint64_t checkpoint{}, firstIdle{}, finalIdle{}, peakIdle{}, sinceFirst{};
  const auto deadline = Clock::now() + std::chrono::seconds(seconds);
  do {
    auto secondary = open();
    exercise(*primary, false);
    exercise(*secondary, true);
    const auto previous = secondary->UiResourceDomain();
    Ready(secondary->RecreateDevice(false));
    const auto fresh = secondary->Diagnostics();
    Require(secondary->UiResourceDomain() && previous != secondary->UiResourceDomain() &&
                !fresh.twoDTextureCount && !fresh.sparseAtlases.atlases &&
                !fresh.sparseAtlases.creations && !fresh.sparseAtlases.sourceBytes &&
                !fresh.gpuTiming.copyOverlap && !fresh.gpuTiming.computeOverlap,
            "device replacement retained streaming state");
    // Reuse identical IDs on the new backend to catch stale cache hits.
    exercise(*secondary, false);
    Ready(secondary->DrainAndDestroy());
    secondary.reset();
    // Cycle every native frame slot after releasing the sampled images. At
    // this boundary the persistent primary has only its background Sprite.
    CapturedFrames idle{*primary, primary->FrameInfo(), captures};
    for (unsigned slot = 0; slot < 4; ++slot) {
      Ready(idle.Acquire());
      Ready(idle.RenderUi({}));
      (void)idle.PresentRgba8();
    }
    const auto snapshot = primary->ProfileGpuMemory(checkpoint);
    const auto &usage = snapshot.usage;
    Require(usage.reservedBytes == usage.adapterReservedBytes, "retired device retained leases");
    std::uint64_t placements{};
    for (const auto &page : snapshot.texturePages)
      placements += page.allocations;
    Require(placements <= primary->Diagnostics().twoDTextureCount,
            "texture placement survived slot retirement");
    finalIdle = usage.resourceBytes;
    peakIdle = std::max(peakIdle, finalIdle);
    if (!cycles) {
      firstIdle = finalIdle;
      checkpoint = snapshot.checkpoint;
    } else {
      Require(snapshot.outstandingBytes <= finalIdle, "filtered profile exceeds live resources");
      sinceFirst = snapshot.outstandingBytes;
    }
    ++cycles;
  } while (Clock::now() < deadline);
  Ready(primary->DrainAndDestroy());
  std::cout << "cycles=" << cycles << " readbacks=" << captures << " texture_moves=" << moved
            << " sparse_creations=" << created << " sparse_updates=" << updated
            << " recycled_tiles=" << recycled << " extensions=" << extensions
            << " replacements=" << replacements << " dense_fallbacks=" << fallbacks
            << " sparse_copy_batches=" << copies << " copy_windows=" << timed
            << " peak_surface_bytes=" << highWater << " first_idle_bytes=" << firstIdle
            << " peak_idle_bytes=" << peakIdle << " last_idle_bytes=" << finalIdle
            << " surviving_since_first_bytes=" << sinceFirst << '\n';
}
} // namespace
int main(int argc, char **argv) {
  const bool streaming = (argc == 3 || argc == 4) && std::string_view(argv[1]) == "--streaming";
  if (argc != 2 && !streaming)
    return 2;
  SurfaceBackend backend = SurfaceBackend::Automatic;
  if (argc == 4) {
    const std::string_view selected(argv[3]);
    if (selected == "dx12")
      backend = SurfaceBackend::Dx12;
    else if (selected == "vulkan")
      backend = SurfaceBackend::Vulkan;
    else if (selected == "metal")
      backend = SurfaceBackend::Metal;
    else
      return 2;
  }
  unsigned seconds{};
  const std::string_view input(argv[streaming ? 2 : 1]);
  if (!streaming && input == "--creation") {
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
    if (streaming)
      Streaming(seconds, backend);
    else
      Run(seconds);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
