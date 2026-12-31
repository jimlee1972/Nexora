#include "../../Apps/Common/PlayerGpuBudget.h"
#include "../../Apps/Common/PlayerMeshLod.h"
#include "../../Apps/Common/TextureStreaming.h"
#include "../../Engine/RHI/src/GpuMemory.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "SceneTextureStream.h"
#include "SurfaceCreation.h"
#include "SurfaceMemory.h"
#include <stdexcept>

namespace {
void Require(bool condition) {
  if (!condition)
    throw std::runtime_error("surface GPU budget contract failed");
}
void CreationRecovery() {
  using namespace Nexora::Presentation;
  using namespace Nexora::Window;
  struct Windows {
    WindowMetrics metrics{960, 640, 1, false};
    unsigned changes{};
    WindowError Resize(WindowHandle, std::uint32_t width, std::uint32_t height) {
      ++changes;
      metrics.width = width;
      metrics.height = height;
      return WindowError::None;
    }
    WindowError Metrics(WindowHandle, WindowMetrics &out) const {
      out = metrics;
      return WindowError::None;
    }
  } windows;
  struct Backend {
    SurfaceDiagnostics info{};
    unsigned acquired{};
    SurfaceDiagnostics Diagnostics() const { return info; }
    SurfaceStatus Acquire() {
      ++acquired;
      return SurfaceStatus::Ready;
    }
  };
  SurfaceDescriptor descriptor{};
  const SurfaceFrameInfo initial{960, 640, 1};
  auto frame = initial;
  bool borderless = false;
  std::shared_ptr<Backend> owner;
  std::weak_ptr<Backend> last;
  unsigned attempts{}, delay{};
  auto open = [&](Nexora::Presentation::detail::SurfaceCreation &policy, unsigned refusals) {
    attempts = delay = 0;
    owner.reset();
    return policy.Create(
        descriptor, frame, borderless, windows,
        [&](const auto &d, auto &) {
          Require(last.expired() && !owner && d.width == windows.metrics.width &&
                  d.height == windows.metrics.height);
          auto backend = std::make_shared<Backend>();
          backend->info.gpuMemory.creationRefused = ++attempts <= refusals;
          last = backend;
          return backend;
        },
        [&](std::chrono::milliseconds wait) {
          Require(last.expired() && !owner);
          delay += static_cast<unsigned>(wait.count());
        },
        owner);
  };
  using Creation = Nexora::Presentation::detail::SurfaceCreation;
  Creation policy;
  Require(open(policy, 1) == SurfaceStatus::BudgetExceeded && attempts == 1 && !delay && !owner);
  policy.policy = SurfaceBudgetRecovery::Retry;
  Require(open(policy, 1) == SurfaceStatus::Ready && delay == 16 && attempts == 2 &&
          !windows.changes);
  policy.policy = SurfaceBudgetRecovery::Resize;
  Require(open(policy, 6) == SurfaceStatus::BudgetExceeded && !owner && attempts == 6 &&
          delay == 496 && !windows.changes);
  policy.resizable = true;
  borderless = windows.metrics.borderless = true;
  Require(open(policy, 4) == SurfaceStatus::Ready && !windows.changes);
  borderless = windows.metrics.borderless = false;
  Require(open(policy, 4) == SurfaceStatus::Ready && windows.changes == 2 && policy.resizes == 2 &&
          frame.width == 480 && frame.height == 320 && policy.retries == 14);
  Require(Creation::Resume(*owner, true, initial, frame) == SurfaceStatus::OutOfDate &&
          !owner->acquired);
  Require(Creation::Resume(*owner, false, initial, frame) == SurfaceStatus::Ready &&
          !owner->acquired);
  Require(Creation::Resume(*owner, true, frame, frame) == SurfaceStatus::Ready &&
          owner->acquired == 1);
  owner.reset();
  Require(policy.Create(
              descriptor, frame, borderless, windows,
              [](const auto &, auto &) { return std::shared_ptr<Backend>{}; },
              [](auto) { Require(false); }, owner) == SurfaceStatus::Unsupported &&
          !owner);
}
void RetirementRecovery() {
  using namespace Nexora::Presentation;
  struct Surface {
    SurfaceStatus release{SurfaceStatus::DeviceLost}, replacement{SurfaceStatus::Ready};
    unsigned releases{}, attempts{};
    SurfaceDiagnostics counters{};
    SurfaceDiagnostics Diagnostics() const { return counters; }
    SurfaceStatus ReleaseSpriteTextures(std::span<const std::uint64_t> ids) {
      Require(ids.size() == 1 && ids.front() == 17);
      ++releases;
      return release;
    }
    SurfaceStatus RecreateDevice(bool acquire) {
      Require(!acquire);
      ++attempts;
      return replacement;
    }
    SurfaceStatus BeginFrame() { return SurfaceStatus::DeviceLost; }
  } surface;
  nexora::player::TextureStreaming cache;
  nexora::player::PlayerGpuBudget budget;
  std::array<std::byte, 64> pixels{};
  const std::array visible{UiTextureUpload{17, 4, 4, 16, pixels, false, true}};
  cache.Recorded(cache.Prepare(visible, 64, 128));
  bool inside{};
  unsigned resets{};
  auto reset = [&] {
    Require(!inside);
    ++resets;
    cache = {};
    cache.SetReduced(true, [](const auto &) { return true; });
  };
  auto changeMip = [&](auto release) {
    inside = true;
    const auto ok = cache.SetReduced(!cache.Reduced(), release);
    inside = false;
    return ok;
  };
  surface.counters.presentedFrames = 5;
  surface.counters.spriteGpuInstances = 160;
  surface.counters.gpuMemory.recoveredBytes = 4096;
  surface.counters.gpuMemory.adapterReservedBytes = 8192;
  surface.counters.lastSubmission = 42;
  surface.release = SurfaceStatus::InvalidDescriptor;
  Require(!budget.RetireTextures(surface, reset, changeMip));
  Require(!surface.attempts && cache.ResidentBytes() == 64 && !resets);
  surface.release = SurfaceStatus::DeviceLost;
  Require(budget.RetireTextures(surface, reset, changeMip));
  Require(surface.releases == 2 && surface.attempts == 1 && resets == 1 && !cache.ResidentBytes());
  surface.counters = {};
  surface.counters.presentedFrames = 2;
  surface.counters.spriteGpuInstances = 64;
  surface.counters.gpuMemory.adapterReservedBytes = 512;
  const auto totals = budget.SessionDiagnostics(surface.Diagnostics());
  Require(totals.presentedFrames == 7 && totals.spriteGpuInstances == 224 &&
          totals.gpuMemory.recoveredBytes == 4096 && totals.gpuMemory.adapterReservedBytes == 512 &&
          !totals.lastSubmission);
  Require(budget.Observe({}) && cache.Reduced());
  auto reload = cache.Prepare(visible, 64, 128);
  Require(reload.bytes == 16);
  cache.Recorded(reload);
  surface.release = SurfaceStatus::Ready;
  Require(budget.RetireTextures(surface, reset, changeMip) && resets == 1 && !cache.Reduced());
  Require(budget.ProfileJson().find("\"gpu_retirement_rebuilds\":1,") != std::string::npos);
  surface.release = SurfaceStatus::DeviceLost;
  surface.replacement = SurfaceStatus::Unsupported;
  cache.Recorded(cache.Prepare(visible, 64, 128));
  Require(!budget.RetireTextures(surface, reset, changeMip));
  Require(budget.SessionDiagnostics(surface.Diagnostics()).presentedFrames == 7);
  Require(budget.Begin(surface, reset) == SurfaceStatus::DeviceLost && surface.attempts == 2 &&
          resets == 1);
}
void Rebuild() {
  CreationRecovery();
  RetirementRecovery();
  using namespace Nexora::Presentation;
  struct Fake {
    unsigned draws{}, rebuilds{};
    SurfaceStatus BeginFrame() { return SurfaceStatus::DeviceLost; }
    SurfaceStatus EndFrame() { return SurfaceStatus::DeviceLost; }
    SurfaceStatus RestartBudgetFrame() { throw std::logic_error("unexpected budget restart"); }
    SurfaceStatus RecreateDevice(bool acquire) {
      ++rebuilds;
      Require(acquire == (rebuilds == 1));
      return SurfaceStatus::Ready;
    }
  } surface;
  unsigned resets{};
  auto reset = [&] { ++resets; };
  nexora::player::PlayerGpuBudget budget;
  auto draw = [&](bool reduced) {
    ++surface.draws;
    Require(reduced == (surface.draws > 1));
    return reduced ? SurfaceStatus::Ready : SurfaceStatus::DeviceLost;
  };
  Require(budget.Record(
              surface, draw, [&] { return surface.RestartBudgetFrame(); }, reset) ==
          SurfaceStatus::Ready);
  Require(resets == 1 && surface.draws == 2);
  Require(budget.Present(surface, reset) == SurfaceStatus::OutOfDate);
  Require(budget.Begin(surface, reset) == SurfaceStatus::DeviceLost && surface.rebuilds == 2 &&
          resets == 2);
  nexora::player::PlayerGpuBudget acquire;
  Fake fresh;
  Require(acquire.Begin(fresh, reset) == SurfaceStatus::Ready && resets == 3);
}
void Stream() {
  using namespace Nexora::Presentation;
  detail::SceneTextureStream streaming;
  {
    std::array<std::byte, 1025 * 4> tooWide{};
    const std::array bad{UiTextureUpload{9, 1025, 1, 1025 * 4, tooWide}};
    SceneDrawData invalid{};
    invalid.textureUploads = bad;
    Require(streaming.Draw(invalid, [](const auto &) { return SurfaceStatus::Ready; }) ==
            SurfaceStatus::InvalidDescriptor);
  }
  std::array<std::byte, 64> pixels{};
  pixels[0] = std::byte{255};
  std::array<UiTextureUpload, 2> uploads{{{1, 4, 4, 16, pixels}, {2, 4, 4, 16, pixels}}};
  SceneMaterial material;
  material.textureId = 1;
  material.ormTextureId = 2;
  SceneDrawData draw{};
  draw.pbr = true;
  draw.materials = std::span(&material, 1);
  draw.textureUploads = uploads;
  SurfaceMemoryUsage usage{};
  auto release = [](const auto &ids) {
    Require(ids.size() == 2 && ids[0] == 1 && ids[1] == 2);
    return SurfaceStatus::Ready;
  };
  Require(streaming.Begin(usage, release) == SurfaceStatus::Ready);
  Require(streaming.Draw(draw, [](const auto &packet) {
    Require(packet.textureUploads.size() == 2 && packet.textureUploads[0].width == 4);
    return SurfaceStatus::BudgetExceeded;
  }) == SurfaceStatus::BudgetExceeded);
  Require(streaming.Begin(usage, release, true) == SurfaceStatus::Ready);
  Require(streaming.Draw(draw, [](const auto &packet) {
    auto color = packet.textureUploads[0], orm = packet.textureUploads[1];
    Require(color.width == 2 && color.height == 2 && color.pixels.size() == 16 &&
            std::to_integer<unsigned>(color.pixels[0]) > 100 &&
            std::to_integer<unsigned>(orm.pixels[0]) == 64);
    return SurfaceStatus::Ready;
  }) == SurfaceStatus::Ready);
  for (unsigned frame = 1; frame < 120; ++frame) {
    Require(streaming.Begin(usage, release) == SurfaceStatus::Ready && streaming.Reduced());
    Require(streaming.Draw(draw, [](const auto &packet) {
      Require(packet.textureUploads.empty());
      return SurfaceStatus::Ready;
    }) == SurfaceStatus::Ready);
  }
  Require(streaming.Begin(usage, release) == SurfaceStatus::Ready && !streaming.Reduced());
  Require(streaming.Draw(draw, [](const auto &packet) {
    Require(packet.textureUploads.size() == 2 && packet.textureUploads[1].width == 4);
    return SurfaceStatus::Ready;
  }) == SurfaceStatus::Ready);
  usage.overBudgetBytes = 1;
  Require(streaming.Begin(usage, release) == SurfaceStatus::Ready && streaming.Level() == 2);
  Require(streaming.Draw(draw, [](const auto &packet) {
    Require(packet.textureUploads.size() == 2 && packet.textureUploads[0].width == 1 &&
            packet.textureUploads[0].pixels.size() == 4);
    return SurfaceStatus::Ready;
  }) == SurfaceStatus::Ready);
}
void SharedBudget() {
  using namespace Nexora::Presentation;
  using detail::SurfaceMemory;
  using namespace nexora::rhi;
  const std::array<unsigned char, 16> id{10, 20, 30};
  auto metal = SharedGpuBudget(GpuAdapterKey::Metal(123));
  Require(metal == SharedGpuBudget(GpuAdapterKey::Metal(123)) &&
          metal != SharedGpuBudget(GpuAdapterKey::Metal(124)) &&
          metal != SharedGpuBudget(GpuAdapterKey::Metal(0)) &&
          SharedGpuBudget(GpuAdapterKey::Metal(0)) == SharedGpuBudget({}));
  auto domain = SharedGpuBudget(GpuAdapterKey::Luid(id.data()));
  Require(metal != domain);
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
  primary.Refresh(8192, 0, false);
  Require(primary.Usage().adapterUsageRetained && primary.Usage().adapterBudgetBytes == 960 &&
          primary.Usage().unassignedUsageBytes == 64 && !primary.Usage().usageAvailable &&
          primary.Usage().HeadroomBytes() == 0 && pages.Usage().adapter_usage_retained &&
          pages.Usage().unassigned_usage_bytes == 64 && !primary.AdmitFrame());
  Require(primary.Recover([] { return SurfaceStatus::BudgetExceeded; }) ==
          SurfaceStatus::BudgetExceeded);
  Require(primary.Usage().recoveryPasses == 0 && !primary.AdmitFrame());
  Require(primary.Recover([&] {
    staging.reset();
    return SurfaceStatus::Ready;
  }) == SurfaceStatus::Ready);
  Require(primary.Usage().recoveryPasses == 1);
  Require(primary.AdmitFrame() && primary.Usage().recoveredBytes == 256);
  Require(primary.Recover([] { return SurfaceStatus::DeviceLost; }) == SurfaceStatus::Ready);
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
void Detail() {
  using namespace Nexora::Presentation;
  std::array<SceneVertex, 1024> vertices{};
  std::vector<std::uint16_t> indices;
  for (unsigned i = 0; i < vertices.size(); ++i) {
    vertices[i].position[0] = float(i % 32);
    vertices[i].position[1] = float(i / 32);
    vertices[i].normal[2] = 1;
    if (i % 32 && i >= 32)
      for (auto index : {i - 33, i - 32, i, i - 33, i, i - 1})
        indices.push_back(static_cast<std::uint16_t>(index));
  }
  std::array<SceneInstance, 2> instances{};
  const auto count = static_cast<unsigned>(indices.size());
  std::array<SceneMeshBatch, 2> batches{{{0, count, 0, 1, 0}, {0, count, 1, 1, 1}}};
  SceneDrawData draw{};
  draw.vertices = vertices;
  draw.indices = indices;
  draw.instances = instances;
  draw.batches = batches;
  nexora::player::PlayerMeshLod lod;
  const auto low = lod.Select(draw, true);
  Require(low.vertices.size() < vertices.size() && low.indices.size() < indices.size());
  Require(*std::max_element(low.indices.begin(), low.indices.end()) < low.vertices.size());
  Require(low.batches[1].indexCount == low.indices.size() && low.batches[1].materialIndex == 1);
  Require(lod.Select(draw, false).vertices.data() == vertices.data());
  indices[0] = 65535;
  Require(lod.Select(draw, true).indices.data() == indices.data());
}
void DeferredPackets() {
  using Nexora::Presentation::SurfaceStatus;
  struct Surface {
    unsigned ended{}, restarted{};
    SurfaceStatus restart{SurfaceStatus::Ready}, finish{SurfaceStatus::Ready};
    SurfaceStatus RestartBudgetFrame() {
      ++restarted;
      return restart;
    }
    SurfaceStatus EndFrame() {
      ++ended;
      return finish;
    }
    SurfaceStatus RecreateDevice(bool acquire) {
      Require(!acquire);
      return SurfaceStatus::Ready;
    }
  } surface;
  nexora::player::PlayerGpuBudget budget;
  unsigned draws{};
  auto refuse = [&](bool) {
    ++draws;
    return SurfaceStatus::BudgetExceeded;
  };
  Require(budget.Record(surface, refuse) == SurfaceStatus::BudgetExceeded && budget.Deferred());
  Require(draws == 2 && surface.restarted == 1 && surface.ended == 1);
  Require(budget.ProfileJson().find("\"gpu_deferred_packets\":1,") != std::string::npos);
  for (auto stopped : {SurfaceStatus::BudgetExceeded, SurfaceStatus::ZeroExtent,
                       SurfaceStatus::Occluded, SurfaceStatus::OutOfDate}) {
    surface.restart = stopped;
    Require(budget.Record(surface, refuse) == stopped && budget.Deferred());
  }
  Require(draws == 6 && surface.ended == 1 && surface.restarted == 5);
  Require(budget.Record(surface,
                        [](bool reduced) {
                          Require(reduced);
                          return SurfaceStatus::Ready;
                        }) == SurfaceStatus::Ready &&
          !budget.Deferred());
  surface.restart = SurfaceStatus::Ready;
  surface.finish = SurfaceStatus::DeviceLost;
  unsigned resets{};
  Require(budget.Record(
              surface, refuse, [&] { return surface.RestartBudgetFrame(); }, [&] { ++resets; }) ==
              SurfaceStatus::OutOfDate &&
          budget.Deferred());
  Require(resets == 1 && surface.ended == 2);
  surface.finish = SurfaceStatus::WrongThread;
  Require(budget.Record(surface, refuse) == SurfaceStatus::WrongThread && !budget.Deferred());
}
void Retry() {
  DeferredPackets();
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
  attempts = 0;
  Require(budget.Record(
              surface,
              [&](bool) {
                ++attempts;
                return SurfaceStatus::BudgetExceeded;
              },
              [] { return SurfaceStatus::DeviceLost; }) == SurfaceStatus::DeviceLost);
  Require(attempts == 1 && surface.retries == 2);
  {
    nexora::player::PlayerGpuBudget empty;
    Nexora::Presentation::SurfaceMemoryUsage snapshot{};
    Require(!snapshot.HeadroomBytes() && !empty.Observe(snapshot));
    snapshot.budgetBytes = 1024;
    snapshot.reservedBytes = 12;
    Require(snapshot.HeadroomBytes() == 1012);
    snapshot.adapterBudgetActive = true;
    Require(snapshot.HeadroomBytes() == 0 && empty.Observe(snapshot) == 2);
    Nexora::Presentation::SurfaceDiagnostics marked{};
    marked.gpuMemory = snapshot;
    Require(empty.ProfileJson(marked).find("\"gpu_headroom_bytes\":0,") != std::string::npos &&
            empty.ProfileJson(marked, true).find("\"adapter_budget_active\":true,") !=
                std::string::npos);
    snapshot.adapterBudgetBytes = 100;
    snapshot.adapterReservedBytes = 9;
    Require(snapshot.HeadroomBytes() == 91);
    snapshot.reportedBudgetBytes = 200;
    snapshot.budgetBytes = 0;
    Require(snapshot.HeadroomBytes() == 0);
    nexora::player::PlayerGpuBudget critical;
    Nexora::Presentation::SurfaceMemoryUsage usage{};
    usage.budgetBytes = 1024;
    usage.reservedBytes = 1000;
    Require(critical.Observe(usage) == 2);
    for (unsigned i = 0; i < 240; ++i) {
      Require(critical.Level() == (i < 120 ? 2U : 1U));
      Require(critical.Record(surface, [](bool reduced) {
        Require(reduced);
        return SurfaceStatus::Ready;
      }) == SurfaceStatus::Ready);
    }
    Require(critical.Level() == 0);
  }
  for (bool local : {false, true}) {
    nexora::player::PlayerGpuBudget policy;
    Nexora::Presentation::SurfaceMemoryUsage usage{};
    usage.adapterBudgetBytes = 1000;
    usage.budgetBytes = 100;
    usage.adapterReservedBytes = local ? 100 : 900;
    usage.reservedBytes = local ? 90 : 10;
    Require(policy.Observe(usage));
    usage.adapterReservedBytes = 800;
    usage.reservedBytes = 10;
    for (unsigned i = 0; i < 125; ++i) {
      Require(policy.Observe(usage));
      Require(policy.Record(surface, [](bool reduced) {
        Require(reduced);
        return SurfaceStatus::Ready;
      }) == SurfaceStatus::Ready);
    }
    usage.adapterReservedBytes = 750;
    Require(policy.Record(surface, [](bool) { return SurfaceStatus::Ready; }) ==
            SurfaceStatus::Ready);
    Require(!policy.Observe(usage));
    ++usage.refusals;
    Require(policy.Observe(usage));
  }
}
} // namespace
int main() {
  {
    struct SampleSurface {
      Nexora::Presentation::SurfaceStatus RestartBudgetFrame() {
        return Nexora::Presentation::SurfaceStatus::DeviceLost;
      }
      Nexora::Presentation::SurfaceMemoryProfile ProfileGpuMemory() const {
        Nexora::Presentation::SurfaceMemoryProfile p{};
        p.usage.reservedBytes = 96;
        p.usage.resourceBytes = 64;
        p.outstanding.push_back({1, 64, "test", 5, true});
        return p;
      }
    } sample;
    nexora::player::PlayerGpuBudget tracker;
    for (unsigned i = 0; i < 121; ++i)
      Require(tracker.Record(sample, [](bool) {
        return Nexora::Presentation::SurfaceStatus::Ready;
      }) == Nexora::Presentation::SurfaceStatus::Ready);
    Require(tracker.History().Count() == 2 && tracker.History().Recent(1).added == 64 &&
            tracker.History().Recent().added == 0 &&
            tracker.ProfileJson().find("[96,64,0,0,0,0]") != std::string::npos);
  }
  Rebuild();
  Stream();
  SharedBudget();
  Retry();
  Detail();
  const auto small = nexora::rhi::GpuReserveEstimate::From(1ULL << 30);
  const auto large = nexora::rhi::GpuReserveEstimate::From(UINT64_MAX);
  Require(small.driver == (2ULL << 20) && small.pipeline == (32ULL << 10));
  Require(large.driver == (16ULL << 20) && large.pipeline == (512ULL << 10) &&
          large.surfacePipelines == (8ULL << 20));
  using namespace Nexora::Presentation;
  using detail::SurfaceMemory;
  SurfaceMemory disabled;
  SurfaceMemory::Lease shared;
  Require(disabled.Configure({}) && disabled.Reserve(UINT64_MAX, shared) && !shared);
  {
    constexpr std::uint64_t mib = 1ULL << 20;
    SurfaceMemory measured;
    Require(measured.Configure({1024 * mib, true}));
    measured.Refresh(1024 * mib, 4 * mib, true);
    Require(measured.Images(64, 64, 2));
    const auto before = measured.Usage();
    measured.Calibrate(false, before, [&] { measured.Refresh(1024 * mib, 9 * mib, true); });
    Require(measured.Usage().driverGrowthBytes == 5 * mib &&
            measured.Usage().driverReserveBytes == 5 * mib);
    const auto queues = measured.Usage();
    SurfaceMemory::Lease transient;
    Require(measured.Reserve(mib, transient));
    measured.Calibrate(true, queues, [&] { measured.Refresh(1024 * mib, 13 * mib, true); });
    Require(measured.Usage().pipelineGrowthBytes == 3 * mib &&
            measured.Usage().pipelineReserveBytes == 3 * mib);
  }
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
    const auto base = surface.Profile(0).checkpoint;
    Require(surface.Reserve(384, upload));
    const auto snapshot = surface.Profile(base);
    Require(snapshot.checkpoint == base + 1 && snapshot.allocatedBytes == 384 &&
            snapshot.outstandingBytes == 384 && snapshot.outstanding.size() == 1 &&
            snapshot.outstanding.front().source == "SurfaceMemoryTests.cpp" &&
            snapshot.outstanding.front().line != 0 &&
            surface.Profile(snapshot.checkpoint).outstanding.empty());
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
    Require(surface.Profile(base).outstandingBytes == 384);
    shared.reset();
    Require(surface.Profile(base).outstanding.empty());
    Require(surface.Usage().reservedBytes == 128);
    Require(surface.Reserve(64, upload, false));
    surface.Refresh(2048, 192, true);
    Require(surface.Usage().unassignedUsageBytes == 64);
    upload.reset();
    const auto churn = surface.Profile(snapshot.checkpoint);
    Require(churn.outstanding.empty() && churn.checkpoint == snapshot.checkpoint + 1 &&
            churn.allocatedBytes - snapshot.allocatedBytes == 64);
    Require(surface.Reserve(1, shared));
  }
  shared.reset();
  Require(RecoveryAction(SurfaceStatus::BudgetExceeded) == SurfaceAction::Suspend);
}
