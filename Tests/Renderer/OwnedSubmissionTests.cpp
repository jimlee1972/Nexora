#include "GpuMemory.h"
#include "Nexora/RHI/Device.h"
#include "Nexora/RHI/DeviceSession.h"
#include "Nexora/RHI/GpuMemoryHistory.h"
#include "Nexora/RHI/GpuResidency.h"
#include "OwnedCommandQueue.h"
#include <map>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

using namespace nexora::rhi;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
template <class F> void Reject(F &&f) {
  bool rejected = false;
  try {
    f();
  } catch (const std::exception &) {
    rejected = true;
  }
  Require(rejected, "invalid owned submission was accepted");
}
struct Trace final {
  std::size_t destroyed{};
};
struct Tracked final : CommandList {
  explicit Tracked(Trace &trace) : trace_(trace) {}
  ~Tracked() override { ++trace_.destroyed; }
  void Transition(const Barrier &) override {}
  void BeginRendering(const RenderingInfo &) override {}
  void BindPipeline(PipelineHandle) override {}
  void Draw(std::uint32_t, std::uint32_t) override {}
  void EndRendering() override {}
  Trace &trace_;
};
std::unique_ptr<CommandList> Make(Trace &trace) { return std::make_unique<Tracked>(trace); }
void Recovery(Backend backend, DeviceCreationOptions options) {
  ResourcePlan plan;
  plan.buffers.push_back({{16, "restore"}, std::vector<std::byte>(16, std::byte{42})});
  std::vector<std::byte> pixels(60);
  for (std::size_t i = 0; i < pixels.size(); ++i)
    pixels[i] = static_cast<std::byte>(i);
  plan.textures.push_back(
      {{5, 3, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "restore"}, pixels, {}});
  plan.pipelines.push_back({1, 2, TextureFormat::Rgba8Unorm, "restored"});
  if (backend != Backend::Null) {
    options.gpu_memory_budget_bytes = 32ULL << 20;
    options.gpu_buffer_page_bytes = 256 * 1024;
  }
  {
    ResidencyPlan stream;
    using Bytes = std::vector<std::byte>;
    Bytes red(8);
    red[1] = std::byte{0xf8};
    TextureDescriptor color{3, 2, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "stream"};
    Reject([&] { (void)stream.AddMips(color, TextureEncoding::BC1, {red}); });
    Reject([&] { (void)stream.AddMips(color, TextureEncoding::BC1, {red, Bytes(7)}); });
    Require(stream.assets.empty(), "partial mip plan");
    const auto mips = stream.AddMips(color, TextureEncoding::BC1, {red, red});
    Bytes alpha(16);
    alpha[0] = std::byte{77};
    alpha[9] = std::byte{0xf8};
    stream.assets.push_back({ResourcePlan::Texture{color, alpha, {}, TextureEncoding::BC3}});
    auto hdr = color;
    hdr.format = TextureFormat::Rgba16Float;
    Bytes half(48);
    for (std::size_t i = 1; i < half.size(); i += 2)
      half[i] = std::byte{0x3c};
    stream.assets.push_back({ResourcePlan::Texture{hdr, half, {}}});
    auto sampled = color;
    sampled.width = sampled.height = 1024;
    for (auto encoding : {TextureEncoding::BC1, TextureEncoding::BC3}) {
      std::vector<Bytes> levels;
      const bool alphaBlock = encoding == TextureEncoding::BC3;
      const auto blockSize = alphaBlock ? 16U : 8U;
      for (auto side = sampled.width; side; side /= 2) {
        const auto blocks = (side + 3) / 4;
        auto &level = levels.emplace_back(blocks * blocks * blockSize);
        for (std::size_t offset = 0; offset < level.size(); offset += blockSize) {
          if (alphaBlock)
            level[offset] = std::byte{255};
          const auto base = offset + (alphaBlock ? 8 : 0);
          // Red at level zero, green in every smaller mip.
          level[base] = side == sampled.width ? std::byte{} : std::byte{0xe0};
          level[base + 1] = side == sampled.width ? std::byte{0xf8} : std::byte{7};
        }
      }
      const std::vector<std::span<const std::byte>> spans(levels.begin(), levels.end());
      const SampledUpload region(sampled, encoding, spans, 0, 0, 0, {256, 512, 32, 16});
      Require(region.Coverage(0, 128, 128) == SampledRegion{128, 384, 256, 256} &&
                  region.Coverage(1, 128, 128) == SampledRegion{0, 0, 512, 512},
              "tile halo or coarse coverage");
      const SampledUpload edge(sampled, encoding, spans, 0, 0, 0, {1023, 1023, 1, 1});
      Require(edge.Coverage(0, 128, 128) == SampledRegion{896, 896, 128, 128},
              "tile edge clamping");
      stream.assets.push_back({ResidencyPlan::Filtered{sampled, encoding, std::move(levels)}});
    }
    DeviceSession<GpuResidency> streaming(backend, options,
                                          GpuResidency::Builder(std::move(stream)));
    streaming.Execute([&](Device &device, GpuResidency &cache) {
      Require(!cache.Stream(mips, 0).IsValid() && !cache.Resident(1), "published pending mip");
      std::array<std::uint64_t, Device::MaxUploads - 1> tickets{};
      for (auto &ticket : tickets) {
        ticket = device.BeginColorUpload(hdr, half);
        Require(ticket != 0, "premature backpressure");
      }
      Require(!device.BeginColorUpload(hdr, half), "overwrote a pending transfer");
      device.WaitIdle();
      for (auto it = tickets.rbegin(); it != tickets.rend(); ++it) {
        auto ready = device.PollColorUpload(*it);
        Require(ready.IsValid(), "out of order upload completion");
        Reject([&] { (void)device.PollColorUpload(*it); });
        device.DestroyTexture(ready);
      }
      std::array<std::span<const std::byte>, 1> incomplete{red};
      Reject([&] { (void)device.BeginSampledUpload(color, TextureEncoding::BC1, incomplete); });
      device.WaitIdle();
      auto coarse = cache.Stream(mips, 0);
      Require(coarse.IsValid() && !cache.Resident(0), "missing fallback");
      Require(!cache.EvictOne(), "evicted transfer or fallback");
      device.WaitIdle();
      auto fine = cache.Stream(mips, 0);
      Require(fine.IsValid() && fine != coarse, "failed mip promotion");
      cache.Seal(0);
      auto check = [&](TextureHandle texture, const Bytes &expected) {
        if (backend == Backend::Null)
          return;
        Bytes raw(expected.size());
        device.ReadTextureForTesting(texture, raw);
        Require(raw == expected, "incorrect streamed texture");
      };
      Bytes expected(24);
      for (std::size_t i = 0; i < 24; i += 4)
        expected[i] = expected[i + 3] = std::byte{255};
      check(fine, expected);
      Require(!cache.Prefetch(2), "unexpected immediate publication");
      device.WaitIdle();
      Require(cache.Prefetch(2), "BC3 upload pending after idle");
      for (std::size_t i = 3; i < 24; i += 4)
        expected[i] = std::byte{77};
      check(cache.Texture(2), expected);
      Require(!cache.Prefetch(3), "unexpected HDR publication");
      device.WaitIdle();
      check(cache.Texture(3), half);
      cache.Seal(0);
      Reject([&] { (void)device.PollColorUpload(1); });
      Require(!cache.Prefetch(4) && !cache.Prefetch(5), "sample publication before poll");
      device.WaitIdle();
      Require(cache.Prefetch(4) && cache.Prefetch(5), "missing sampled chain");
      auto target = device.CreateTexture(
          {16, 16, TextureFormat::Rgba8Unorm, ResourceState::Undefined, "minification"});
      PipelineDescriptor shader{1, 3, TextureFormat::Rgba8Unorm, "minification"};
      shader.sample_mips = true;
      auto pipeline = device.CreatePipeline(shader);
      for (unsigned id : {4U, 5U}) {
        auto image = cache.Texture(id);
        auto list = device.CreateCommandList(QueueType::Graphics);
        Reject([&] {
          list->Transition({image, ResourceState::ShaderRead, ResourceState::RenderTarget});
        });
        if (id == 4)
          list->Transition({target, ResourceState::Undefined, ResourceState::RenderTarget});
        list->BeginRendering({target, 16, 16});
        list->BindPipeline(pipeline);
        Reject([&] { list->Draw(3); });
        Reject([&] { list->BindTexture(1, image); });
        list->BindTexture(0, image);
        list->Draw(3);
        list->EndRendering();
        cache.Seal(device.Submit(*list));
        list.reset();
        if (backend != Backend::Null) {
          Bytes raw(16 * 16 * 4);
          device.ReadTextureForTesting(target, raw);
          const auto center = (8 * 16 + 8) * 4;
          Require(raw[center] == std::byte{} && raw[center + 1] == std::byte{255},
                  "sampler ignored mip tail");
        }
      }
      device.WaitIdle();
      auto original = cache.Texture(4);
      const auto beforeTail = device.Diagnostics();
      Require(!cache.Prefetch(4, 2), "replaced a recording generation");
      device.WaitIdle();
      Require(cache.Texture(4) == original && cache.ResidentBase(4) == 0,
              "recording lost its mip chain");
      cache.Seal(0);
      Require(cache.Prefetch(4, 2) && cache.ResidentBase(4) == 2, "tail admission failed");
      const auto afterTail = device.Diagnostics();
      if (backend != Backend::Null)
        Require(afterTail.sparse_mip_uploads + afterTail.dense_mip_fallbacks ==
                    beforeTail.sparse_mip_uploads + beforeTail.dense_mip_fallbacks + 1,
                "missing mip backing decision");
      auto smaller = cache.Texture(4);
      Require(smaller != original, "tail reused the old generation");
      auto draw = device.CreateCommandList(QueueType::Graphics);
      draw->BeginRendering({target, 16, 16});
      draw->BindPipeline(pipeline);
      draw->BindTexture(0, smaller);
      draw->Draw(3);
      draw->EndRendering();
      cache.Seal(device.Submit(*draw));
      draw.reset();
      device.WaitIdle();
      if (backend != Backend::Null) {
        Bytes pixels(16 * 16 * 4);
        device.ReadTextureForTesting(target, pixels);
        Require(pixels[(8 * 16 + 8) * 4 + 1] == std::byte{255},
                "reduced mip view sampled unmapped pages");
      }
      device.DestroyPipeline(pipeline);
      device.DestroyTexture(target);
      Require(!cache.Prefetch(4, 0), "promotion published before completion");
      device.WaitIdle();
      Require(cache.Prefetch(4, 0) && cache.ResidentBase(4) == 0, "failed to restore full chain");
      Reject([&] { (void)cache.Prefetch(4, 11); });
      Reject([&] { (void)cache.Prefetch(4, 0, {1020, 0, 5, 1}); });
      Reject([&] { (void)cache.Prefetch(4, 2, {0, 0, 0, 1}); });
      const SampledRegion patch{512, 512, 64, 64};
      const auto beforeRegion = device.Diagnostics();
      Require(!cache.Prefetch(4, 0, patch), "regional upload published before completion");
      device.WaitIdle();
      Require(cache.Prefetch(4, 0, patch) && cache.ResidentRegion(4) == patch,
              "region was not published");
      if (backend != Backend::Null) {
        const auto afterRegion = device.Diagnostics();
        Require(afterRegion.sparse_mip_uploads + afterRegion.dense_mip_fallbacks ==
                    beforeRegion.sparse_mip_uploads + beforeRegion.dense_mip_fallbacks + 1,
                "missing tile backing decision");
      }
      const auto regional = cache.Texture(4);
      Require(!cache.Prefetch(4, 0) && cache.Texture(4) == regional,
              "regional recording was replaced");
      cache.Seal(0);
      device.WaitIdle();
      Require(cache.Prefetch(4, 0) && cache.ResidentRegion(4)->Full(),
              "region reused for a full request");
      const std::array regions{SampledRegion{32, 32, 4, 4}, SampledRegion{990, 990, 4, 4},
                               SampledRegion{32, 32, 4, 4}};
      Reject([&] { (void)cache.PrefetchRegions(5, 0, {}); });
      Require(!cache.PrefetchRegions(5, 1, std::array{SampledRegion{8, 8, 1, 1}}),
              "published before transfer");
      device.WaitIdle();
      Require(!cache.PrefetchRegions(5, 0, regions), "published before initial mapping");
      device.WaitIdle();
      bool ready = false;
      for (int i = 0; i < 12 && !ready; ++i) {
        ready = cache.PrefetchRegions(5, 0, regions);
        device.WaitIdle();
      }
      Require(ready, "multi-region request did not converge");
      const auto stable = cache.Texture(5);
      Require(cache.PrefetchRegions(5, 0, regions) && cache.Texture(5) == stable,
              "duplicate tiles replaced the handle");
      cache.Seal(0);
      const auto beforeSweep = device.Diagnostics().sparse_mip_uploads;
      // Sweep farther than the eight spare slots. The last rectangle stays pinned
      // by the request even when it appears after the new tile.
      for (unsigned y = 16; y < 1024; y += 128)
        for (unsigned x = 16; x < 1024; x += 128) {
          const std::array window{SampledRegion{x, y, 1, 1}, regions[1]};
          bool covered = false;
          for (int attempt = 0; attempt < 5 && !covered; ++attempt) {
            covered = cache.StreamRegions(5, 0, window);
            device.WaitIdle();
          }
          Require(covered && cache.Texture(5) == stable,
                  "window replaced texture or dropped a retained tile");
          cache.Seal(0);
        }
      const auto sweep = device.Diagnostics();
      Require(sweep.sparse_copy_queue_uploads <= sweep.sparse_mip_uploads &&
                  sweep.sparse_copy_queue_uploads <= sweep.native_copy_queue_submissions,
              "independent sparse copy accounting");
      if (sweep.sparse_mip_uploads > beforeSweep + 8)
        Require(cache.RecycledTiles() > 0, "spare tiles never recycled");
      // More than eight simultaneous BC3 tiles on 256x256 hardware.
      const std::array wide{SampledRegion{1, 1, 760, 1020}};
      bool expanded = false;
      for (unsigned poll = 0; poll < 300 && !expanded; ++poll) {
        expanded = cache.StreamRegions(5, 0, wide);
        device.WaitIdle();
      }
      Require(expanded && cache.Texture(5).IsValid(), "expanded sparse window did not converge");
      if (backend == Backend::Direct3D12 || backend == Backend::Vulkan)
        Require(cache.Texture(5) == stable, "sparse growth replaced native texture");
      cache.Seal(0);
    });
    streaming.Rebuild();
    streaming.Execute([&](Device &device, GpuResidency &cache) {
      Require(!cache.Resident(3), "stale HDR after rebuild");
      auto restored = cache.Texture(3);
      if (backend != Backend::Null) {
        Bytes raw(48);
        device.ReadTextureForTesting(restored, raw);
        Require(raw == half, "lost HDR payload");
      }
      cache.Seal(0);
      (void)cache.Prefetch(2);
    });
  }
  {
    ResidencyPlan assets;
    assets.assets.push_back({plan.buffers.front(), 20});
    assets.assets.push_back({plan.textures.front(), 1});
    assets.assets.push_back({plan.buffers.front(), 0, true});
    auto bgra = plan.textures.front();
    bgra.descriptor.format = TextureFormat::Bgra8Unorm;
    assets.assets.push_back({std::move(bgra), 10});
    DeviceSession<GpuResidency> live(backend, options, GpuResidency::Builder(std::move(assets)));
    live.Execute([&](Device &device, GpuResidency &cache) {
      const auto buffer = cache.Buffer(0);
      const auto texture = cache.Texture(1);
      (void)cache.Buffer(2);
      Require(!cache.EvictOne(), "evicted a recording");
      cache.Seal(0);
      Require(cache.EvictOne() && !cache.Resident(1) && cache.Resident(0), "residency priority");
      const auto restored = cache.Texture(1);
      Require(restored != texture, "stale texture generation");
      if (backend != Backend::Null) {
        std::vector<std::byte> check(pixels.size());
        device.ReadTextureForTesting(restored, check);
        Require(check == pixels, "residency texture reload");
      }
      Require(cache.EvictOne() && !cache.Resident(0) && !cache.EvictOne(), "ignored pins");
      auto reloaded = cache.Buffer(0);
      std::array<std::byte, 16> check{};
      device.ReadBufferForTesting(reloaded, 0, check);
      Require(buffer != reloaded && check.front() == std::byte{42} && cache.Reloads() == 2,
              "buffer not restored");
      cache.Prioritize(2, 0, false);
      Require(cache.EvictOne() && cache.Evictions() == 3, "unpin failed");
      cache.Seal(0);
      Reject([&] { (void)cache.Texture(0); });
      const auto blue = cache.Texture(3);
      if (backend != Backend::Null) {
        std::vector<std::byte> raw(pixels.size());
        device.ReadTextureForTesting(blue, raw);
        auto expected = pixels;
        for (std::size_t i = 0; i < expected.size(); i += 4)
          std::swap(expected[i], expected[i + 2]);
        Require(raw == expected, "BGRA upload changed row layout or channel order");
      }
      cache.Seal(0);
    });
    live.Rebuild();
    live.Execute([](Device &, GpuResidency &cache) {
      Require(!cache.Resident(1) && cache.Texture(1).IsValid(), "lazy recovery failed");
      cache.Seal(0);
    });
  }
  unsigned regenerated{};
  plan.textures.push_back(
      {{8, 8, TextureFormat::Rgba8Unorm, ResourceState::Undefined, "generated"}, {}, {}});
  plan.regenerate = [&](CommandList &commands, const RestoredResources &resources) {
    auto image = resources.textures.at(1);
    commands.Transition({image, ResourceState::Undefined, ResourceState::RenderTarget});
    commands.BeginRendering({image, 8, 8});
    commands.EndRendering();
    ++regenerated;
  };
  DeviceSession<> session(backend, options, [plan](Device &device) {
    if (!device.Capabilities().texture_heap_aliasing)
      return plan(device);
    auto grouped = plan;
    const TextureDescriptor desc{64, 64, TextureFormat::Rgba8Unorm, ResourceState::Undefined,
                                 "restore heap"};
    grouped.textures.push_back({desc, {}, 2});
    grouped.textures.push_back({desc, {}, 2});
    return grouped(device);
  });
  plan = {};
  unsigned runs{};
  session.Execute([&](Device &device, const RestoredResources &resources) {
    std::array<std::byte, 16> data{};
    device.ReadBufferForTesting(resources.buffers.at(0), 0, data);
    for (auto value : data)
      Require(value == std::byte{42}, "lost buffer contents");
    Require(resources.pipelines.size() == 1 &&
                resources.textures.size() ==
                    (device.Capabilities().texture_heap_aliasing ? 4u : 2u),
            "incomplete recovery");
    if (backend != Backend::Null) {
      std::vector<std::byte> restored(pixels.size());
      device.ReadTextureForTesting(resources.textures.at(0), restored);
      Require(restored == pixels, "lost texture rows");
    }
    if (++runs == 1)
      throw DeviceLostError("injected loss");
  });
  Require(regenerated == 2 && runs == 2 && session.Epoch() == 2, "expected one replay");
  if (backend != Backend::Null)
    return;
  Reject([&] { session.Execute([&](auto &, auto &) { session.Rebuild(); }); });
  Reject([&] {
    session.Execute([&](auto &, auto &) {
      ++runs;
      throw GpuBudgetExceeded{};
    });
  });
  Require(runs == 3 && session.Online() && session.Epoch() == 2, "retried healthy device");
  runs = 0;
  Reject([&] {
    session.Execute([&](auto &, auto &) {
      ++runs;
      throw DeviceLostError("persistent loss");
    });
  });
  Require(runs == 2 && !session.Online() && session.Epoch() == 3, "unbounded recovery");
  session.Rebuild();
  Require(session.Online() && session.Epoch() == 4, "manual rebuild failed");
  DeviceSession<> candidate(backend, options, [&](Device &device) { return plan(device); });
  plan.buffers.push_back({{16, "partial"}, {}});
  plan.textures.push_back(
      {{5, 3, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "short"}, {std::byte{1}}, {}});
  Reject([&] { candidate.Rebuild(); });
  Reject([&] { candidate.Execute([&](auto &, auto &) { ++runs; }); });
  Require(!candidate.Online() && candidate.Epoch() == 1 && runs == 2, "published partial recovery");
  plan.textures.clear();
  candidate.Rebuild();
  Require(candidate.Epoch() == 2 && candidate.Online(), "failed to resume");
}
void Model() {
  Recovery(Backend::Null, {});
  {
    unsigned attempts{};
    ResidencyPlan plan;
    plan.assets.push_back({ResourcePlan::Buffer{{4, "cold"}, std::vector<std::byte>(4)}, 0});
    plan.assets.push_back({ResidencyPlan::Reload{[&](Device &device) {
                             if (++attempts == 1)
                               throw GpuBudgetExceeded{};
                             return device.CreateTexture({2, 2, TextureFormat::Rgba8Unorm,
                                                          ResourceState::Undefined, "regenerate"});
                           }},
                           1});
    DeviceSession<GpuResidency> live(Backend::Null, {}, GpuResidency::Builder(std::move(plan)));
    live.Execute([&](Device &, GpuResidency &cache) {
      (void)cache.Buffer(0);
      cache.Seal(0);
      Require(cache.Texture(1).IsValid() && attempts == 2 && !cache.Resident(0),
              "failed admission retry");
      cache.Seal(1);
      Require(!cache.EvictOne(), "evicted before completion");
    });
  }
  Trace trace;
  detail::OwnedCommandQueue queue;
  Reject([&] { (void)queue.Reserve({}); });
  Reject([&] { (void)queue.Commands(0); });
  for (std::uint64_t value = 1; value <= Device::MaximumOwnedSubmissions; ++value) {
    auto commands = Make(trace);
    const auto index = queue.Reserve(std::move(commands));
    Require(!commands && queue.Size() == value && trace.destroyed == 0,
            "exclusive ownership before native acceptance");
    queue.Publish(index, value);
  }
  Reject([&] { (void)queue.Reserve(Make(trace)); });
  Require(queue.Size() == 64 && trace.destroyed == 1, "full queue destroys only refused input");
  std::uint64_t last = 0;
  auto Finalize = [&](CommandList &, std::uint64_t value) {
    Require(value > last, "retirement ordering remains monotonic after slot reuse");
    last = value;
  };
  Require(queue.Collect(0, Finalize) == 0 && trace.destroyed == 1,
          "no early completion retirement");
  Require(queue.Collect(32, Finalize) == 32 && queue.Size() == 32 && last == 32,
          "exact completed prefix retired");
  for (std::uint64_t value = 65; value <= 96; ++value) {
    auto index = queue.Reserve(Make(trace));
    queue.Publish(index, value);
  }
  Require(queue.Collect(96, Finalize) == 64 && last == 96 && queue.Size() == 0 &&
              trace.destroyed == 97,
          "reused low slots cannot reorder finalization or leak command ownership");
  auto index = queue.Reserve(Make(trace));
  queue.Reject(index, false);
  Require(queue.Size() == 0 && !queue.Poisoned() && trace.destroyed == 98,
          "pre-accept failure destroys safely and restores capacity");
  index = queue.Reserve(Make(trace));
  Reject([&] { queue.Publish(index, 0); });
  queue.Reject(index, true);
  Require(queue.Size() == 1 && queue.Poisoned() && trace.destroyed == 98,
          "accepted unknown failure retains its command allocation");
  Require(queue.Collect((std::numeric_limits<std::uint64_t>::max)(), Finalize) == 0 &&
              queue.Size() == 1,
          "guessed high completion cannot free uncertain accepted command");
  Reject([&] { (void)queue.Reserve(Make(trace)); });
  Require(trace.destroyed == 99 && queue.Size() == 1, "poisoned queue refuses further ownership");
  unsigned uncertain = 0;
  Require(queue.Drain([&](CommandList &, std::uint64_t value) {
    Require(!value, "uncertain command cannot become a successful cache/timing sample");
    ++uncertain;
  }) == 0 && uncertain == 1 &&
              queue.Size() == 0 && !queue.Poisoned() && trace.destroyed == 100,
          "explicit successful-idle drain releases uncertain command without success token");
  index = queue.Reserve(Make(trace));
  Reject([&] { queue.Publish(index, 96); });
  queue.Publish(index, 97);
  Reject([&] {
    queue.Collect(97, [](CommandList &, std::uint64_t) {
      throw std::runtime_error("deliberate finalization failure");
    });
  });
  Require(queue.Size() == 1 && trace.destroyed == 100,
          "failed finalization preserves owned command until retry");
  Require(queue.Collect(97, Finalize) == 1 && trace.destroyed == 101,
          "finalization retry releases exactly once");
  auto validation = CreateValidationDevice();
  Require(!validation->Capabilities().owned_deferred_submission_enabled,
          "validation never advertises native asynchronous execution");
  Reject([&] { (void)validation->SubmitOwned(Make(trace)); });
  Require(trace.destroyed == 102 && validation->CollectCompletedSubmissions() == 0,
          "unsupported base consumes refusal and has no native retirement work");
  std::cout << "RHI_OWNED_MODEL cap64=1 ownership=1 prefix=1 slot_order=1 no_early_free=1 "
               "preaccept=1 uncertain_pin=1 drain=1 retry=1 unsupported=1\n";
}
void TimelineModel() {
  Model();
  DeviceCreationOptions options;
  Require(!options.enable_native_submission_timeline, "native timeline defaults off");
  auto validation = CreateValidationDevice();
  Require(!validation->Capabilities().native_submission_timeline_enabled &&
              validation->Capabilities().native_submission_timeline ==
                  NativeSubmissionTimeline::None &&
              validation->Diagnostics().native_timeline_signals == 0,
          "validation never pretends a native timeline");
  options.enable_native_submission_timeline = true;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Null, options); });
  options.enable_owned_deferred_submission = true;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Null, options); });
  Require(validation->Diagnostics().submitted_command_lists == 0, "no emulated native work");
  std::cout << "RHI_NATIVE_TIMELINE_MODEL default_off=1 validation_refuses=1 no_emulation=1 "
               "ownership_model=1\n";
}
struct Signal {
  std::uint64_t value;
  std::size_t queue;
};
// Copy finishes early. Neither its value nor later Graphics work retires pending Compute.
constexpr std::array signals{Signal{4, 0}, Signal{2, 1}, Signal{3, 2}, Signal{1, 0}};
static_assert(detail::CompletedPrefix(signals, {4, 0, 3}, 0, 4) == 1);
static_assert(detail::CompletedPrefix(signals, {4, 2, 0}, 1, 4) == 2);
static_assert(detail::CompletedPrefix(signals, {4, 2, 3}, 1, 4) == 4);
static_assert(detail::CompletedPrefix(signals, {4, 2, 3}, 0, 5) == 0);
static_assert(detail::PrefixWaits(signals, 1, 3) == detail::QueueValues{0, 2, 3});
static_assert(detail::PrefixWaits(signals, 0, 4) == detail::QueueValues{4, 2, 3});

// Simulate a copy that stays pending until the test releases it. Exercise the
// production relocation and retirement paths even on machines without a GPU.
class MoveDevice final : public detail::ManagedDevice {
  struct Record {
    detail::GpuPages::Lease slice;
    std::uint64_t last_use{}, revision{};
    ResourceState logical_state{ResourceState::RenderTarget};
  };
  std::map<std::uint64_t, Record> buffers, textures;
  static constexpr std::uint64_t key = (7ULL << 32) | 3;
  detail::BudgetSample SampleBudget() override { return {GpuBudgetSource::DxgiBudget, 262144, 0}; }
  GpuMemoryStep Advance(bool wait) override {
    return Step(
        buffers, textures, completed,
        [&](auto *, auto *) {
          ++starts;
          if (fail_start)
            throw std::runtime_error("abort group");
        },
        [&](auto *, auto *) { return wait || complete; });
  }
  template <class Map, class Handle> void Release(Map &records, Handle h) {
    const auto id = (std::uint64_t(h.generation) << 32) | h.index;
    if (!records.contains(id))
      throw std::logic_error("invalid resource");
    CheckAccess(&records.at(id));
    if (fail_release) {
      fail_release = false;
      throw std::runtime_error("release failure");
    }
    records.erase(id);
    ++releases;
  }

public:
  unsigned starts{}, releases{};
  bool complete{}, fail_release{}, fail_start{};
  std::uint64_t completed{};
  void Group() {
    auto &root = textures.at(key);
    root.slice->alias = true;
    textures[key + 1].slice = root.slice;
    textures[key + 2].slice = root.slice;
    root.slice->Use(key + 1, 5, 2);
    root.slice->Use(key, 5, 1);
  }
  void VerifyGroup(unsigned offset = 0) {
    const auto &root = textures.at(key), &active = textures.at(key + 1);
    Require(root.slice == active.slice && active.slice->offset == offset &&
                active.logical_state == ResourceState::RenderTarget &&
                root.logical_state == ResourceState::Undefined && active.revision == 1 &&
                root.revision == 1,
            "group publication was not atomic");
  }
  enum class Layout { Single, Split, SeparateHeap, SeparateClass, Misaligned, Empty, Alternate };
  explicit MoveDevice(bool texture, bool automatic = false, Layout layout = Layout::Single) {
    DeviceCreationOptions options;
    options.gpu_buffer_page_bytes = 65536;
    options.gpu_memory_budget_bytes = layout == Layout::Single      ? 65536
                                      : layout == Layout::Alternate ? 196608
                                                                    : 131072;
    options.auto_gpu_memory_budget = automatic;
    options.enable_gpu_memory_reuse = true;
    ConfigureMemory(options);
    auto &records = texture ? textures : buffers;
    const auto allocate = [&](bool newer) {
      const auto kind = newer && layout == Layout::SeparateClass ? 3 : texture ? 2 : 1;
      return pages_.Allocate(
          32768,
          newer && (layout == Layout::Misaligned || layout == Layout::Alternate) ? 65536 : 256,
          kind, [](auto) { return std::make_shared<int>(0); }, nullptr,
          newer && layout == Layout::SeparateHeap ? 1 : 0);
    };
    if (layout != Layout::Single)
      records[key + 3].slice = allocate(false);
    auto hole = allocate(false);
    detail::GpuPages::Lease second;
    if (layout == Layout::Alternate) {
      second = allocate(false);
      records[key + 4].slice = allocate(false);
    }
    records[key].slice = allocate(true);
    if (layout == Layout::Empty)
      records.erase(key + 3);
  }
  Backend GetBackend() const noexcept override { return Backend::Null; }
  TextureHandle CreateTexture(const TextureDescriptor &) override { return {}; }
  void DestroyTexture(TextureHandle h) override { Release(textures, h); }
  void DestroyBuffer(BufferHandle h) override { Release(buffers, h); }
  PipelineHandle CreatePipeline(const PipelineDescriptor &) override { return {}; }
  void DestroyPipeline(PipelineHandle) override {}
  std::unique_ptr<CommandList> CreateCommandList(QueueType) override { return {}; }
  std::uint64_t Submit(CommandList &) override { return 0; }
  std::uint64_t CompletedSubmissionValue() const noexcept override { return 0; }
  void WaitForSubmission(std::uint64_t) override {}
  void Present(TextureHandle) override {}
  void WaitIdle() override { DrainMove(); }
  DeviceDiagnostics Diagnostics() const noexcept override { return {}; }
};
// Simulate an extendable sparse allocation with a budget of three additional pages.
void SparseGrowth() {
  // Keep bounded metadata without losing the full bounds used for a dense fallback.
  detail::SampledTiles overflow(4096, 4096, {16, 16, 256});
  overflow.Add({0, 0, 2048, 2048});
  overflow.Add({4095, 4095, 1, 1});
  Require(overflow.Count() == 257 && overflow.Bounds() == SampledRegion{0, 0, 4096, 4096},
          "sparse overflow truncated the replacement bounds");
  Reject([&] { (void)overflow.Missing({}, 256, 32, true); });
  detail::SampledTiles border(32, 8, {8, 8, 3});
  border.Add({16, 2, 1, 1});
  border.Add({18, 3, 1, 1});
  const std::array oldTiles{SampledRegion{0, 0, 8, 8}, SampledRegion{8, 0, 8, 8},
                            SampledRegion{24, 0, 8, 8}};
  const auto replacement = border.Missing(oldTiles, 3, 32, true);
  Require(border.Count() == 2 && replacement.size() == 1 && replacement[0].region.x == 16 &&
              replacement[0].release.x == 0,
          "filtering border evicted a neighboring tile");

  struct Probe final : Device {
    unsigned creates{}, capacity{}, attempts{}, patches{}, batches{}, declined{};
    unsigned limit = SampledUpload::MaxPatches, stagingLimit = SampledUpload::MaxPatches;
    unsigned reserveLimit{2}, refusals{};
    bool fixedHeap{};
    bool ready = true, bc = true;
    std::uint64_t completed{};
    Backend GetBackend() const noexcept override { return Backend::Null; }
    bool SupportsSampled(TextureEncoding encoding) const override {
      return bc || encoding == TextureEncoding::Raw;
    }
    unsigned SampledPatchLimit() const noexcept override { return limit; }
    bool ColorReady() override { return ready; }
    TextureHandle CreateSampled(const SampledUpload &chain) override {
      Require(chain.reserve && chain.reserve->capacity > 0, "initial sparse reserve");
      if (chain.reserve->capacity > reserveLimit) {
        ++refusals;
        throw GpuBudgetExceeded{};
      }
      capacity = chain.reserve->capacity;
      *chain.reserve = {8, 8, capacity};
      return {++creates, 1};
    }
    bool GrowSampledPages(TextureHandle, unsigned current, unsigned target) override {
      Require(current == capacity && target > current, "invalid extension range");
      ++attempts;
      if (fixedHeap)
        return false;
      if (target > 3)
        throw GpuBudgetExceeded{};
      capacity = target;
      return true;
    }
    void SubmitColor(TextureHandle, std::span<const std::byte>, std::uint32_t, bool,
                     const SampledUpload *chain) override {
      if (!chain->patch)
        return;
      Require(chain->count == 1 && chain->CopyCount() == chain->patches.size() &&
                  chain->CopyCount() <= limit && chain->patch == chain->patches.front().page &&
                  chain->region == chain->patches.front().region &&
                  chain->release == chain->patches.front().release,
              "mip range and sparse copy count were conflated");
      if (chain->CopyCount() > stagingLimit) {
        ++declined;
        throw GpuBudgetExceeded{};
      }
      ++batches;
      for (unsigned i = 0; i < chain->CopyCount(); ++i) {
        const auto item = chain->patches[i];
        auto layout = chain->Patch(i);
        Require(chain->Mip(i) == 0 && layout.offset == item.region.x * 4 && layout.stride == 256 &&
                    layout.rows == 8 && layout.pitch == 32,
                "wrong sparse staging source");
        if (!item.release.Full()) {
          if (item.region.x == 32 && batches == 3)
            Require(item.page == 3 && item.release.x == 24, "recycled the wrong extension page");
        } else
          Require(item.page == ++patches && patches <= capacity, "unexpected patch slot or replay");
      }
    }
    TextureHandle CreateTexture(const TextureDescriptor &) override { return {}; }
    void DestroyTexture(TextureHandle) override {}
    PipelineHandle CreatePipeline(const PipelineDescriptor &) override { return {}; }
    void DestroyPipeline(PipelineHandle) override {}
    std::unique_ptr<CommandList> CreateCommandList(QueueType) override { return {}; }
    std::uint64_t Submit(CommandList &) override { return 0; }
    std::uint64_t CompletedSubmissionValue() const noexcept override { return completed; }
    void WaitForSubmission(std::uint64_t) override {}
    void Present(TextureHandle) override {}
    void WaitIdle() override {}
    DeviceDiagnostics Diagnostics() const noexcept override { return {}; }
  } device;
  auto plan = std::make_shared<ResidencyPlan>();
  ResidencyPlan::Filtered image{
      {64, 8, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "growth"},
      TextureEncoding::Raw,
      {}};
  for (unsigned side = 64; side; side /= 2)
    image.levels.emplace_back(side * (std::max)(1u, side / 8) * 4);
  plan->assets.push_back({std::move(image), 0, true, 257});
  Reject([&] { GpuResidency invalid(device, plan); });
  plan->assets.front().initialSparsePages = 2;
  GpuResidency cache(device, plan);
  const std::array first{SampledRegion{2, 2, 1, 1}, SampledRegion{10, 2, 1, 1},
                         SampledRegion{18, 2, 1, 1}};
  const std::array next{SampledRegion{26, 2, 1, 1}};
  bool ready = false;
  for (unsigned i = 0; i < 6 && !ready; ++i)
    ready = cache.PrefetchRegions(0, 0, first);
  Require(ready && device.patches == 2 && device.batches == 1 && cache.PatchBatches() == 1 &&
              cache.UploadedTiles() == 2 && cache.AdditionalTiles(0).size() == 2,
          "initial sparse patches were serialized");
  Probe single;
  single.limit = 1;
  GpuResidency serial(single, plan);
  for (unsigned i = 0; i < 6 && !serial.PrefetchRegions(0, 0, first); ++i) {
  }
  Require(single.batches == 2 && single.patches == 2 && serial.UploadedTiles() == 2,
          "single-patch compatibility lost");
  Probe constrained;
  constrained.reserveLimit = 1;
  GpuResidency narrow(constrained, plan);
  for (unsigned i = 0; i < 6 && !narrow.PrefetchRegions(0, 0, first); ++i) {
  }
  Require(constrained.creates == 1 && constrained.refusals == 1 && constrained.attempts == 1 &&
              constrained.capacity == 2 && narrow.PrefetchRegions(0, 0, first),
          "optional initial reserve prevented sparse admission");
  Probe fixed;
  fixed.fixedHeap = true;
  fixed.reserveLimit = 3;
  GpuResidency replacementCache(fixed, plan);
  replacementCache.Prioritize(0, 0, false);
  const std::array wide{first[0], first[1], first[2], next[0]};
  for (unsigned i = 0; i < 8 && !replacementCache.StreamRegions(0, 0, wide); ++i) {
  }
  Require(fixed.refusals == 1 && fixed.creates == 2 && fixed.capacity == 3 && fixed.patches == 3 &&
              replacementCache.StreamRegions(0, 0, wide),
          "fixed heap replacement discarded required pages under pressure");
  const auto original = cache.Texture(0);
  Require(!cache.PrefetchRegions(0, 0, next) && !device.attempts, "expanded while recording");
  cache.Seal(7);
  Require(!cache.PrefetchRegions(0, 0, next) && !device.attempts, "expanded before last use");
  device.completed = 7;
  Require(!cache.PrefetchRegions(0, 0, next) && device.attempts == 2 && device.capacity == 3,
          "did not retry exact growth under pressure");
  Require(!cache.PrefetchRegions(0, 0, next) && cache.PrefetchRegions(0, 0, next) &&
              cache.PrefetchRegions(0, 0, first) && device.creates == 1 && device.patches == 3 &&
              cache.Texture(0) == original,
          "growth replaced texture or lost old pages");
  cache.Seal(0);
  Require(!cache.PrefetchRegions(0, 0, std::array{SampledRegion{34, 2, 1, 1}}) &&
              cache.PrefetchRegions(0, 0, first) && cache.Texture(0) == original,
          "refusal damaged resident pages");
  cache.Seal(0);
  cache.Prioritize(0, 0, false);
  const std::array moved{SampledRegion{34, 2, 1, 1}, first[1], first[2]};
  Require(!cache.StreamRegions(0, 0, moved) && cache.StreamRegions(0, 0, moved) &&
              cache.RecycledTiles() == 1 && cache.Texture(0) == original,
          "failed to recycle an extension page");
  cache.Seal(0);
  const std::array jump{SampledRegion{42, 2, 1, 1}, SampledRegion{50, 2, 1, 1},
                        SampledRegion{58, 2, 1, 1}, SampledRegion{50, 2, 1, 1}};
  auto old = cache.AdditionalTiles(0);
  const auto sent = device.batches;
  device.ready = false;
  Require(!cache.StreamRegions(0, 0, jump) && !cache.Resident(0) && !cache.ResidentBase(0) &&
              cache.AdditionalTiles(0).empty() && !cache.StreamRegions(0, 0, jump) &&
              device.batches == sent + 1 && cache.RecycledTiles() == 1,
          "uncompleted multi-tile patch was published or resubmitted");
  Reject([&] { (void)cache.Texture(0); });
  device.ready = true;
  Require(cache.StreamRegions(0, 0, jump) && cache.RecycledTiles() == 4 &&
              cache.Texture(0) == original && cache.PatchBatches() == sent + 1 &&
              cache.UploadedTiles() == 7 && old.at(2).x == 32,
          "atomic multi-tile publication failed");
  cache.Seal(0);
  device.stagingLimit = 0;
  Require(!cache.StreamRegions(0, 0, moved) && cache.StreamRegions(0, 0, jump) &&
              cache.Resident(0) && cache.Texture(0) == original && cache.RecycledTiles() == 4,
          "staging refusal damaged the previous window");
  cache.Seal(0);
  device.stagingLimit = 1;
  ready = false;
  for (unsigned i = 0; i < 6 && !ready; ++i)
    ready = cache.StreamRegions(0, 0, moved);
  Require(ready && device.declined > 3 && cache.RecycledTiles() == 7 &&
              cache.Texture(0) == original,
          "reduced upload batch did not converge");
  cache.Seal(0);
  const std::array edge{SampledRegion{15, 2, 2, 1}, SampledRegion{34, 2, 1, 1}};
  Require(cache.StreamRegions(0, 0, edge) && cache.RecycledTiles() == 7,
          "filter border displaced a live tile");

  ResidencyPlan::Filtered blocks{
      {18, 8, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "tiles"},
      TextureEncoding::BC1,
      {}};
  for (unsigned w = 18, h = 8;; w = (std::max)(1u, w / 2), h = (std::max)(1u, h / 2)) {
    blocks.levels.emplace_back(((w + 3) / 4) * ((h + 3) / 4) * 8);
    if (w == 1 && h == 1)
      break;
  }
  for (std::size_t i = 0; i < blocks.levels[0].size(); i += 8) {
    blocks.levels[0][i] = std::byte(i);
    blocks.levels[0][i + 1] = std::byte{0xf8};
  }
  const auto reference = detail::ExpandBlocks(blocks.descriptor, blocks.encoding, blocks.levels[0]);
  const std::array batch{SampledUpload::TilePatch{1, {8, 0, 8, 8}, {}},
                         SampledUpload::TilePatch{2, {16, 0, 2, 8}, {}}};
  for (bool native : {true, false}) {
    device.bc = native;
    blocks.Visit(
        device, 0, batch.front().region,
        [&](const SampledUpload &upload) {
          Require(upload.CopyCount() == 2 && upload.expanded.empty() == native,
                  "BC tile fallback incorrect");
          for (unsigned i = 0; i < 2; ++i) {
            auto layout = upload.Patch(i);
            auto box = batch[i].region;
            if (native) {
              Require(layout.stride == 40 && layout.pitch == (i ? 8U : 16U) && layout.rows == 2 &&
                          layout.offset == box.x / 4 * 8,
                      "BC patch row layout");
            } else {
              Require(layout.bytes.size() == box.width * box.height * 4 &&
                          layout.pitch == box.width * 4,
                      "fallback decoded the entire mip");
              std::array<std::byte, 64 * 8> staged{};
              detail::StagePatch(staged.data(), 64, layout, TextureFormat::Rgba8Unorm);
              for (unsigned row = 0; row < box.height; ++row)
                Require(std::equal(staged.data() + row * 64,
                                   staged.data() + row * 64 + layout.pitch,
                                   reference.data() + (row * 18 + box.x) * 4),
                        "tile edge decode mismatch");
            }
          }
          return 1;
        },
        batch, {8, 8, 2}, true);
  }
  auto conflict = batch;
  conflict[1].release = batch[0].region;
  Reject([&] {
    blocks.Visit(
        device, 0, batch.front().region, [](const auto &) { return 1; }, conflict, {8, 8, 2}, true);
  });
}
void ResidencyPolicy() {
  detail::GpuPages pages;
  DeviceCreationOptions options;
  options.auto_gpu_memory_budget = options.enable_gpu_memory_reuse = true;
  options.gpu_memory_budget_bytes = options.gpu_buffer_page_bytes = 65536;
  pages.Configure(options);
  struct Probe {
    unsigned cold{}, hot{};
    bool fail{};
  } probe;
  pages.Residency(GpuResidencyMode::D3D12Eviction, &probe,
                  [](void *context, std::uint64_t, void *, bool restore) noexcept {
                    auto &p = *static_cast<Probe *>(context);
                    if (restore)
                      ++p.hot;
                    else
                      ++p.cold;
                    return !p.fail;
                  });
  auto refresh = [&] { pages.Refresh({GpuBudgetSource::DxgiBudget, 131072, 0}); };
  auto allocate = [&] {
    return pages.Allocate(256, 256, 1, [](auto) { return std::make_shared<int>(0); });
  };
  refresh();
  auto live = allocate();
  refresh();
  Require(!probe.cold, "evicted occupied page");
  live.reset();
  refresh();
  refresh();
  Require(probe.cold == 1 && pages.Usage().deprioritized_bytes == 65536, "duplicate drop");
  live = allocate();
  Require(probe.hot == 1 && pages.Usage().residency_restores == 1, "unrestored page");
  live.reset();
  refresh();
  probe.fail = true;
  bool refused = false;
  try {
    live = allocate();
  } catch (const GpuBudgetExceeded &) {
    refused = true;
  }
  Require(refused && !pages.Usage().reserved_bytes && pages.Usage().residency_failures == 1,
          "failed restore retained backing");

  GpuBudgetDomain domain;
  auto peak = domain.Refresh(10000, 800);
  auto lower = domain.Refresh(10000, 0);
  Require(peak.limit == 7200 && !peak.feedback && lower.feedback == 250 && lower.limit == 7750,
          "feedback charged twice or uncapped");
  for (int i = 0; i < 64; ++i)
    lower = domain.Refresh(10000, 0);
  Require(!lower.feedback && lower.limit == 8000, "stale feedback");

  {
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::time_point{};
    auto shared = std::make_shared<GpuBudgetDomain>();
    const auto first = shared->Refresh(10000, 1200, true, start);
    Require(!first.retained && first.residual == 1200 && first.limit == 6800,
            "measured sample not recorded");
    GpuBudgetDomain::Reservation local;
    Require(local.Acquire(shared, 512, true), "local admission failed");
    const auto fallback = shared->Refresh(20000, 0, false, start + 1s);
    Require(fallback.retained && fallback.residual == first.residual &&
                fallback.limit == first.limit && !fallback.feedback && fallback.Available() == 6288,
            "capacity observation erased live residual or credited later allocation");
    const auto smaller = shared->Refresh(5000, 0, false, start + 2s);
    Require(smaller.retained && smaller.limit == 2800, "smaller fallback allowance ignored");
    const auto expired = shared->Refresh(20000, 0, false, start + 2001ms);
    Require(!expired.retained && !expired.residual && expired.limit == 15500,
            "fallback renewed a stale allowance or erased peak feedback");
    const auto fresh = shared->Refresh(20000, 512, true, start + 3s);
    Require(!fresh.retained && !fresh.residual && fresh.limit == 15500,
            "new observation did not use current local credit");
    const auto late = shared->Refresh(5000, 5000, true, start + 2500ms);
    Require(late.limit == fresh.limit && !late.residual,
            "late observation replaced a newer sample");
  }
  GpuBudgetDomain fluctuating;
  fluctuating.Refresh(10000, 2000);
  fluctuating.Refresh(10000, 0);
  fluctuating.Refresh(10000, 2000);
  const auto margin = fluctuating.Refresh(10000, 0);
  Require(margin.feedback > 250 && margin.feedback <= 500, "adapter volatility was ignored");
  Require(fluctuating.Refresh(10000, 0, false).feedback == margin.feedback,
          "unmeasured sample trained calibration");
  detail::GpuPages adaptive;
  options.gpu_memory_budget_bytes = 0;
  adaptive.Configure(options);
  adaptive.Join(std::make_shared<GpuBudgetDomain>());
  adaptive.Refresh({GpuBudgetSource::DxgiBudget, 1ULL << 30, 0});
  auto driver = adaptive.InitializeReserves(options);
  auto early = adaptive.ReservePipeline();
  const auto base = early->bytes;
  adaptive.Refresh({GpuBudgetSource::DxgiBudget, 1ULL << 30, 128ULL << 20});
  auto later = adaptive.ReservePipeline();
  Require(later->bytes > base && early->bytes == base && later->bytes <= 2 * base,
          "unstable pipeline calibration");

  MoveDevice cold(false, true);
  const std::array other{BufferHandle{3, 6}}, eligible{BufferHandle{3, 7}};
  Require(cold.MaintainIdleResources({}, other, {1000000, 0}) == GpuMemoryStep::Idle &&
              !cold.starts,
          "stale buffer moved");
  Require(cold.MaintainIdleResources({}, eligible, {1000000, 0}) == GpuMemoryStep::Pending,
          "idle buffer skipped");
  cold.complete = true;
  Require(cold.MaintainIdleResources({}, {}, {0, 20}) == GpuMemoryStep::Moved,
          "buffer copy not polled");
  cold.DestroyBuffer({3, 7});
  MoveDevice pool(true, true);
  const std::array stale{TextureHandle{3, 6}}, idle{TextureHandle{3, 7}};
  Require(pool.MaintainIdleTextures(stale, {1000000, 0}) == GpuMemoryStep::Idle && !pool.starts,
          "moved outside idle set");
  Require(pool.MaintainIdleTextures(idle, {1000000, 0}) == GpuMemoryStep::Pending,
          "idle texture skipped");
  pool.complete = true;
  Require(pool.MaintainIdleTextures({}, {0, 20}) == GpuMemoryStep::Moved, "idle copy not polled");
  pool.DestroyTexture({3, 7});

  // Both pages are charged. Start the copy explicitly to avoid a timing
  // dependency on the frame's soft scheduling budget.
  MoveDevice pressure(true, true, MoveDevice::Layout::Split);
  auto plan = std::make_shared<ResidencyPlan>();
  for (auto index : {3u, 6u})
    plan->assets.push_back(
        {ResidencyPlan::Reload{[index](Device &) { return TextureHandle{index, 7}; }}, 0, true});
  GpuResidency cache(pressure, plan);
  Require(cache.Texture(0) == idle[0] && cache.Texture(1) == TextureHandle{6, 7},
          "missing pressure candidates");
  cache.Seal(0);
  cache.Prioritize(0, 0, false);
  cache.Prioritize(1, 0, false);
  Require(pressure.MaintainIdleResources(idle, {}, {1000000, 20}) == GpuMemoryStep::Pending &&
              !cache.Resident(0) && cache.Resident(1),
          "expected pending relocation");
  pressure.complete = true;
  cache.Seal(0);
  Require(cache.Evictions() == 1 && !cache.Resident(1) && cache.Resident(0) &&
              pressure.starts == 1 && pressure.GpuMemoryUsage().reserved_bytes == 65536,
          "eviction starved completed relocation or started another move");
  Require(cache.EvictOne() && pressure.releases == 2, "relocated resource still busy");

  GpuMemoryHistory history;
  std::vector<detail::GpuPages::Lease> charges;
  for (unsigned i = 0; i < 4; ++i) {
    charges.push_back(pages.Charge(16));
    history.Record(pages.Profile(0));
  }
  Require(history.Recent().suspect_sites == 1 && history.Recent().suspect_bytes == 64 &&
              history.Recent().added == 16 && history.Recent(1).live == 48,
          "site growth undetected");
  for (unsigned i = 0; i < 3; ++i)
    history.Record(pages.Profile(0));
  Require(!history.Recent().suspect_sites && history.Recent().retained_allocations == 4 &&
              history.Recent().retained_bytes == 64 &&
              history.Sites().begin()->second.oldest_samples == 7,
          "persistent allocations hidden by a plateau");
  charges.clear();
  history.Record(pages.Profile(0));
  Require(!history.Recent().retained_bytes, "released IDs still retained");
  Require(history.Recent().released == 64 && !history.Recent().suspect_sites,
          "freed site still flagged");
}
void PageConsolidation() {
  using Layout = MoveDevice::Layout;
  for (const auto layout :
       {Layout::SeparateHeap, Layout::SeparateClass, Layout::Misaligned, Layout::Empty}) {
    MoveDevice incompatible(true, false, layout);
    Require(incompatible.MaintainGpuMemory({1000000, 20}) == GpuMemoryStep::Idle &&
                !incompatible.starts && !incompatible.GpuMemoryUsage().pending_move_bytes,
            "incompatible, misaligned or empty destination selected");
  }
  MoveDevice alternate(true, true, Layout::Alternate);
  alternate.complete = true;
  const std::array newest{TextureHandle{3, 7}};
  Require(alternate.MaintainIdleResources(newest, {}, {1000000, 20}) == GpuMemoryStep::Moved &&
              alternate.GpuMemoryUsage().page_count == 2 &&
              alternate.GpuMemoryUsage().reclaimed_bytes == 65536,
          "misaligned first gap hid an aligned destination");
  for (bool texture : {true, false}) {
    MoveDevice split(texture, true, Layout::Split);
    const auto before = split.ProfileGpuMemory();
    const auto usage = split.GpuMemoryUsage();
    Require(usage.page_count == 2 && !usage.fragmented_bytes && usage.live_bytes == 65536 &&
                usage.reserved_bytes == 131072 && !usage.over_budget_bytes,
            "split pages fixture is already fragmented or under pressure");
    Require(split.MaintainGpuMemory({0, 20}) == GpuMemoryStep::Idle &&
                split.MaintainGpuMemory({1000000, 51}) == GpuMemoryStep::Idle && !split.starts,
            "cross-page scheduling ignored time or occupancy");
    const std::array idleTextures{TextureHandle{3, 7}};
    const std::array idleBuffers{BufferHandle{3, 7}};
    const auto maintain = [&] {
      return texture ? split.MaintainIdleResources(idleTextures, {}, {1000000, 50})
                     : split.MaintainIdleResources({}, idleBuffers, {1000000, 50});
    };
    split.fail_start = true;
    Reject([&] { (void)maintain(); });
    Require(!split.GpuMemoryUsage().pending_move_bytes &&
                split.GpuMemoryUsage().live_bytes == usage.live_bytes,
            "failed cross-page relocation leaked placement");
    split.fail_start = false;
    Require(maintain() == GpuMemoryStep::Pending &&
                split.GpuMemoryUsage().reserved_bytes == usage.reserved_bytes &&
                split.GpuMemoryUsage().pending_move_bytes == 32768 &&
                !split.ProfileGpuMemory(before.checkpoint).outstanding_count,
            "cross-page move grew the heap or allocated a second logical resource");
    split.complete = true;
    Require(split.MaintainIdleResources({}, {}, {0, 20}) == GpuMemoryStep::Moved,
            "cross-page retirement did not progress");
    const auto after = split.GpuMemoryUsage();
    Require(after.page_count == 1 && after.reserved_bytes == usage.live_bytes &&
                after.reclaimed_bytes == 65536 && after.relocations == 1 &&
                !split.ProfileGpuMemory(before.checkpoint).outstanding_count &&
                maintain() == GpuMemoryStep::Idle,
            "consolidation failed to release the second page or converge");
  }
  MoveDevice group(true, false, Layout::Split);
  group.Group();
  Require(group.MaintainGpuMemory({1000000, 20}) == GpuMemoryStep::Busy,
          "cross-page planner ignored an alias reader");
  group.completed = 5;
  group.complete = true;
  Require(group.MaintainGpuMemory({1000000, 20}) == GpuMemoryStep::Moved &&
              group.GpuMemoryUsage().page_count == 1 &&
              group.GpuMemoryUsage().alias_group_moves == 1,
          "alias page was not consolidated as a group");
  group.VerifyGroup(32768);
}

void RetirementModel() {
  PageConsolidation();
  SparseGrowth();
  ResidencyPolicy();
  MoveDevice scheduled(true);
  const auto initial = scheduled.ProfileGpuMemory();
  Require(initial.outstanding_count == 1 && initial.pages.size() == 1 &&
              initial.pages.front().largest_gap == 32768 &&
              initial.pages.front().allocations.front().source == "OwnedSubmissionTests.cpp",
          "missing GPU site or gap profile");
  Require(scheduled.MaintainGpuMemory({0, 0}) == GpuMemoryStep::Idle && !scheduled.starts,
          "new work started without a time budget");
  Require(scheduled.MaintainGpuMemory({1000000, 20}) == GpuMemoryStep::Idle && !scheduled.starts,
          "contiguous free space counted as fragmentation");
  Require(scheduled.MaintainGpuMemory({1000000, 0}) == GpuMemoryStep::Pending,
          "maintenance did not start a move");
  Require(!scheduled.ProfileGpuMemory(initial.checkpoint).outstanding_count,
          "pending copy reported as a leak");
  scheduled.complete = true;
  Require(scheduled.MaintainGpuMemory({0, 20}) == GpuMemoryStep::Moved &&
              !scheduled.ProfileGpuMemory(initial.checkpoint).outstanding_count,
          "budget exhausted before completion or allocation identity changed");
  scheduled.DestroyTexture({3, 7});
  Require(!scheduled.ProfileGpuMemory().outstanding_count, "profile retained a dead texture");
  MoveDevice aliases(true);
  aliases.Group();
  Require(aliases.PumpGpuMemory() == GpuMemoryStep::Busy, "moved an in-flight alias group");
  aliases.completed = 5;
  aliases.fail_start = true;
  Reject([&] { (void)aliases.PumpGpuMemory(); });
  Require(aliases.GpuMemoryUsage().allocation_count == 1 && !aliases.IsTextureMoving({3, 7}),
          "group rollback leaked its destination");
  aliases.fail_start = false;
  Require(aliases.PumpGpuMemory() == GpuMemoryStep::Pending &&
              aliases.GpuMemoryUsage().pending_alias_count == 3 &&
              aliases.GpuMemoryUsage().pending_texture == TextureHandle{4, 7} &&
              aliases.IsTextureMoving({3, 7}) && aliases.IsTextureMoving({5, 7}),
          "pending group lost member or active order");
  Reject([&] { aliases.DestroyTexture({3, 7}); });
  aliases.RetireTexture({5, 7});
  aliases.complete = true;
  Require(aliases.PumpGpuMemory() == GpuMemoryStep::Retired && aliases.releases == 1 &&
              aliases.GpuMemoryUsage().allocation_count == 1 &&
              aliases.GpuMemoryUsage().alias_group_moves == 1,
          "group was charged or moved more than once");
  aliases.VerifyGroup();
  aliases.DestroyTexture({3, 7});
  aliases.DestroyTexture({4, 7});
  Require(!aliases.GpuMemoryUsage().live_bytes, "last alias leaked a charge");
  MoveDevice all(true);
  all.Group();
  all.completed = 5;
  Require(all.PumpGpuMemory() == GpuMemoryStep::Pending, "group retirement admission");
  for (unsigned i = 3; i <= 5; ++i)
    all.RetireTexture({i, 7});
  all.WaitIdle();
  Require(all.releases == 3 && !all.GpuMemoryUsage().reserved_bytes, "idle group retirement");

  MoveDevice images(true);
  const TextureHandle image{3, 7};
  Require(images.PumpGpuMemory() == GpuMemoryStep::Pending, "expected delayed texture copy");
  Reject([&] { images.RetireTexture({3, 6}); });
  Reject([&] { images.RetireBuffer({3, 7}); });
  images.RetireTexture(image);
  Reject([&] { images.RetireTexture(image); });
  Require(images.PumpGpuMemory() == GpuMemoryStep::Pending && !images.releases &&
              images.GpuMemoryUsage().allocation_count == 2,
          "retirement freed an active range");
  images.complete = true;
  images.fail_release = true;
  Reject([&] { (void)images.PumpGpuMemory(); });
  Reject([&] { images.RetireTexture(image); });
  Require(images.PumpGpuMemory() == GpuMemoryStep::Retired && images.starts == 1 &&
              images.releases == 1 && !images.GpuMemoryUsage().reserved_bytes,
          "retirement retry lost ownership");
  Require(images.PumpGpuMemory() == GpuMemoryStep::Idle, "unexpected second move");
  MoveDevice buffers(false);
  Require(buffers.PumpGpuMemory() == GpuMemoryStep::Pending, "expected delayed buffer copy");
  buffers.RetireBuffer({3, 7});
  Reject([&] { buffers.RetireBuffer({3, 7}); });
  buffers.WaitIdle();
  Require(buffers.releases == 1 && !buffers.GpuMemoryUsage().reserved_bytes,
          "idle drain lost retired buffer");
}
void MemoryModel() {
  constexpr std::uint64_t page = 65536;
  DeviceCreationOptions o;
  o.gpu_memory_budget_bytes = 2 * page;
  o.gpu_buffer_page_bytes = page;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Null, o); });
  o.gpu_buffer_page_bytes = 1;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Vulkan, o); });
  o.gpu_buffer_page_bytes = page;
  o.enable_gpu_memory_reuse = true;
  detail::GpuPages pages;
  pages.Configure(o);
  unsigned calls{};
  auto create = [&](auto) {
    ++calls;
    return std::make_shared<int>(0);
  };
  struct Record {
    detail::GpuPages::Lease slice;
    std::uint64_t revision{}, last_use{};
  };
  std::map<int, Record> records;
  for (int i = 0; i < 4; ++i)
    records[i].slice = pages.Allocate(page / 2, 256, 1, create);
  Reject([&] { pages.Allocate(1, 256, 2, create); });
  Require(calls == 2 && pages.Usage().budget_refusals == 1,
          "budget checked after native allocation");
  records.erase(0);
  records.erase(2);
  pages.SetBudget(page);
  Reject([&] { pages.Charge(1); });
  Require(pages.Usage().over_budget_bytes == page, "lost overcommit accounting");
  detail::GpuPages::Lease target;
  std::uint64_t selected{};
  bool busy = false;
  records.at(3).last_use = 2;
  records.at(1).last_use = 2;
  Require(!pages.Plan(records, 1, target, busy, selected) && busy, "in-flight move");
  auto *source = pages.Plan(records, 2, target, busy, selected);
  Require(source == &records.at(3) && selected == 3 && target, "relocation plan");
  pages.Pending(target->bytes, (5ULL << 32) | selected, true);
  Require(pages.Usage().pending_texture == TextureHandle{3, 5} &&
              pages.Usage().reserved_bytes == 2 * page,
          "pending lease accounting");
  target.reset();
  pages.Pending(0);
  Require(records.at(3).revision == 0 && pages.Usage().allocation_count == 2 &&
              records.at(3).slice->offset == page / 2,
          "failed relocation committed");
  source = pages.Plan(records, 2, target, busy, selected);
  Require(source && target, "retry move");
  pages.Commit(*source, std::move(target));
  Require(!pages.Usage().pending_move_bytes && records.at(3).revision == 1 &&
              records.at(3).slice->offset == 0 && pages.Usage().reserved_bytes == page &&
              !pages.Usage().over_budget_bytes,
          "compaction failed to release newest page");
  records.clear();
  auto dedicated = pages.Charge(page);
  Require(!pages.Usage().empty_bytes && pages.Usage().live_bytes == page, "pressure trim");
  dedicated.reset();
  auto a = pages.Allocate(page / 4, 256, 1, create);
  auto b = pages.Allocate(page / 4, 256, 1, create);
  auto c = pages.Allocate(page / 4, 256, 1, create);
  b.reset();
  Require(pages.Usage().fragmented_bytes == page / 4, "fragmentation accounting");
  c.reset();
  Require(pages.Usage().largest_free_range == page * 3 / 4, "coalescing");
  auto aligned = pages.Allocate(1, page / 2, 1, create);
  Require(aligned->offset == page / 2, "alignment padding");
  aligned.reset();
  a.reset();
  Require(pages.Trim() == page && !pages.Usage().reserved_bytes, "explicit trim");
  Reject([&] {
    pages.Allocate(1, 256, 1, [](auto) -> std::shared_ptr<int> { throw std::bad_alloc{}; });
  });
  Require(!pages.Usage().page_count, "failed page creation leaked quota");
  auto staging = pages.Auxiliary(page);
  auto submitted = staging;
  staging.reset();
  Require(pages.Usage().auxiliary_bytes == page && pages.Usage().live_bytes == page &&
              pages.Usage().reserved_bytes == page,
          "shared staging charged once");
  Reject([&] { pages.Auxiliary(1); });
  submitted.reset();
  Require(!pages.Usage().auxiliary_bytes && !pages.Usage().reserved_bytes,
          "last submission releases staging");
  pages.SetBudget(0);
  Reject([&] { pages.Allocate(1, 1, 1, create); });
  detail::GpuPages internal;
  o.gpu_pipeline_reserve_bytes = page;
  internal.Configure(o);
  auto driver = internal.ReserveDriver(page);
  auto pipeline = internal.ReservePipeline();
  Require(internal.Usage().driver_reserve_bytes == page &&
              internal.Usage().pipeline_reserve_bytes == page &&
              internal.Usage().reserved_bytes == 2 * page,
          "opaque allocation estimates");
  Reject([&] { internal.ReservePipeline(); });
  pipeline.reset();
  Require(!internal.Usage().pipeline_reserve_bytes && internal.Usage().reserved_bytes == page,
          "pipeline destruction leaked quota");
  detail::GpuPages detected;
  o.auto_gpu_memory_budget = true;
  detected.Configure(o);
  detected.Refresh({GpuBudgetSource::DxgiBudget, 10 * page, 0});
  Require(detected.Usage().budget_bytes == 2 * page, "manual ceiling ignored");
  auto live = detected.Charge(page);
  detected.Refresh({GpuBudgetSource::VulkanBudget, 5 * page, 4 * page});
  Require(detected.Usage().budget_bytes == page &&
              detected.Usage().unassigned_usage_bytes == 3 * page,
          "managed allocation charged twice");
  detected.Refresh({GpuBudgetSource::MetalWorkingSet, page, 3 * page});
  Require(!detected.Usage().budget_bytes && detected.Usage().over_budget_bytes == page,
          "pressure underflow");
  detected.SetBudget(0);
  detected.Refresh({GpuBudgetSource::AdapterCapacity, UINT64_MAX, 0});
  Require(!detected.Usage().budget_bytes, "automatic refresh reopened zero ceiling");
  detail::GpuPages split;
  o.gpu_memory_budget_bytes = 0;
  split.Configure(o);
  detail::BudgetSample sample{GpuBudgetSource::VulkanBudget, 10 * page, 0};
  sample.heap_count = 2;
  sample.heaps[0] = {10 * page, 0};
  sample.heaps[1] = {5 * page, 0};
  split.Refresh(sample);
  auto host = split.Allocate(page / 2, 256, 1, create, nullptr, 1);
  auto local = split.Allocate(page / 2, 256, 1, create, nullptr, 0);
  Require(split.Usage().page_count == 2, "incompatible heaps shared a page");
  sample.usage = sample.heaps[0].usage = 4 * page;
  sample.heaps[1].usage = 5 * page;
  split.Refresh(sample);
  auto stats = split.Usage();
  Require(stats.budget_bytes == 5 * page && stats.heap_over_budget_bytes == page &&
              !stats.over_budget_bytes,
          "heap-local pressure hidden by global slack");
  Reject([&] { split.Allocate(1, 256, 1, create, nullptr, 1); });
  Reject([&] { split.Charge(1, 1); });
  auto another = split.Allocate(page / 2, 256, 1, create, nullptr, 0);
  host.reset();
  Require(!split.Usage().heap_over_budget_bytes && split.Usage().reserved_bytes == page,
          "over-limit heap retained an idle page");
  sample.heaps[1].usage = 0;
  split.Refresh(sample);
  auto returned = split.Charge(page, 1);
  Require(split.Usage().reserved_bytes == 2 * page, "heap did not recover after pressure");
}
void QueueModel() {
  MemoryModel();
  RetirementModel();
  TimelineModel();
  detail::RetiredResources<unsigned, unsigned> cache;
  DeviceDiagnostics usage;
  cache.PutBuffer(17, 512, 64ULL << 20, usage, 9);
  cache.PutBuffer(19, 256, 256, usage);
  Require(!cache.TakeBuffer(256, usage) && usage.cached_gpu_bytes == (64ULL << 20),
          "cache byte budget");
  std::uint32_t state{};
  Require(cache.TakeBuffer(512, usage, &state) == 17 && state == 9 && !usage.cached_gpu_bytes,
          "cache restored wrong buffer state");
  const TextureDescriptor desc{8, 8, TextureFormat::Rgba8Unorm, ResourceState::Undefined, "test"};
  for (unsigned i = 0; i < 33; ++i)
    cache.PutTexture(i + 1, desc, ResourceState::RenderTarget, 256, usage);
  Require(!cache.TakeTexture(desc, usage) && usage.cached_gpu_bytes == 32 * 256,
          "slot budget or incompatible state");
  auto matching = desc;
  matching.initial_state = ResourceState::RenderTarget;
  Require(cache.TakeTexture(matching, usage) == 1 && usage.cached_gpu_bytes == 31 * 256,
          "texture reuse accounting");
  DeviceCreationOptions options;
  Require(!options.enable_native_queue_handoffs && !options.enable_independent_queues &&
              !options.enable_native_copy_queue && !options.enable_gpu_memory_reuse,
          "queue options default off");
  options.enable_native_copy_queue = true;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Vulkan, options); });
  options.enable_native_copy_queue = false;
  options.enable_independent_queues = true;
  for (auto backend : {Backend::Vulkan, Backend::Metal, Backend::Direct3D12, Backend::Null})
    Reject([&] { (void)CreateDeviceWithOptions(backend, options); });
  options.enable_cross_family_queues = true;
  options.enable_owned_deferred_submission = true;
  options.enable_native_submission_timeline = true;
  options.enable_native_queue_handoffs = true;
  for (auto backend : {Backend::Direct3D12, Backend::Metal, Backend::Null})
    Reject([&] { (void)CreateDeviceWithOptions(backend, options); });
  options.enable_independent_queues = false;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Vulkan, options); });
  options = {};
  options.enable_native_queue_handoffs = true;
  for (const auto backend : {Backend::Null, Backend::Vulkan, Backend::Direct3D12, Backend::Metal})
    Reject([&] { (void)CreateDeviceWithOptions(backend, options); });
  options.enable_native_submission_timeline = true;
  Reject([&] { (void)CreateDeviceWithOptions(Backend::Null, options); });
  auto validation = CreateValidationDevice();
  Require(!validation->Capabilities().native_queue_handoffs_enabled &&
              validation->Capabilities().native_queue_handoff_support ==
                  CapabilitySupport::Unknown &&
              validation->Diagnostics().native_queue_gpu_waits == 0,
          "validation cannot emulate native queue handoffs");
  std::cout << "RHI_NATIVE_QUEUE_MODEL default_off=1 requires_timeline=1 validation_refuses=1 "
               "no_emulation=1 ownership_model=1\n";
}
void CheckMemoryReuse(Device &device) {
  const auto old = device.CreateBuffer({256, "expired"});
  device.DestroyBuffer(old);
  const auto cached = device.Diagnostics().cached_gpu_bytes;
  const auto replacement = device.CreateBuffer({256, "reused"});
  Require(old != replacement && cached >= 256 && device.Diagnostics().cached_gpu_bytes == 0 &&
              device.Diagnostics().gpu_memory_reuses == 1,
          "buffer allocation reuse lost identity or bytes");
  device.DestroyBuffer(replacement);
  const TextureDescriptor desc{16, 16, TextureFormat::Rgba8Unorm, ResourceState::Undefined,
                               "reuse image"};
  const auto image = device.CreateTexture(desc);
  device.DestroyTexture(image);
  const auto next = device.CreateTexture(desc);
  Require(next != image && device.Diagnostics().gpu_memory_reuses == 2 &&
              device.Diagnostics().cached_gpu_bytes == cached,
          "device-local memory reuse");
  device.DestroyTexture(next);
}

void ReportQueueOverlap(const Device &device, bool required) {
  const auto stats = device.Diagnostics().queue_overlap;
  const auto caps = device.Capabilities();
  std::cout << "RHI_QUEUE_OVERLAP software=" << caps.software_device
            << " cross_family=" << caps.cross_family_queues_enabled
            << " timing_enabled=" << caps.gpu_timing_enabled
            << " measured=" << stats.concurrent_compute_percent.has_value();
  if (!stats.concurrent_compute_percent) {
    std::cout << '\n';
    Require(!required, "comparable graphics and compute GPU clocks required");
    return;
  }
  const auto percent = [&](double duration, double denominator, double reported) {
    return reported >= 0 && reported <= 100 &&
           std::abs(100 * (duration / denominator) - reported) < 1e-8;
  };
  Require(caps.gpu_timing_enabled && stats.graphics_samples && stats.compute_samples &&
              stats.graphics_samples + stats.compute_samples <= 32 && stats.graphics_ms > 0 &&
              stats.compute_ms > 0 && stats.overlap_ms >= 0 &&
              stats.overlap_ms <= (std::min)(stats.graphics_ms, stats.compute_ms) &&
              stats.window_ms > 0 && stats.uncovered_ms >= 0 &&
              std::abs(stats.graphics_ms + stats.compute_ms - stats.overlap_ms +
                       stats.uncovered_ms - stats.window_ms) <
                  1e-8 * (std::max)(1., stats.window_ms) &&
              percent(stats.overlap_ms, stats.compute_ms, *stats.concurrent_compute_percent) &&
              percent(stats.graphics_ms, stats.window_ms, stats.graphics_coverage_percent) &&
              percent(stats.compute_ms, stats.window_ms, stats.compute_coverage_percent) &&
              percent(stats.overlap_ms, stats.window_ms, stats.parallel_percent),
          "inconsistent completed queue coverage");
  std::cout << std::setprecision(17) << " graphics_samples=" << stats.graphics_samples
            << " compute_samples=" << stats.compute_samples << " window_ms=" << stats.window_ms
            << " uncovered_ms=" << stats.uncovered_ms << " graphics_ms=" << stats.graphics_ms
            << " compute_ms=" << stats.compute_ms << " overlap_ms=" << stats.overlap_ms
            << " concurrent_compute_percent=" << *stats.concurrent_compute_percent
            << " graphics_coverage_percent=" << stats.graphics_coverage_percent
            << " compute_coverage_percent=" << stats.compute_coverage_percent
            << " parallel_percent=" << stats.parallel_percent << '\n';
}

void IndependentQueues(Backend backend, bool copy, bool cross_family = false,
                       bool measureHardware = false) {
  DeviceCreationOptions options;
  options.enable_gpu_timing = true;
  options.enable_owned_deferred_submission = true;
  options.enable_native_submission_timeline = true;
  options.enable_native_queue_handoffs = true;
  options.enable_independent_queues = true;
  options.enable_native_copy_queue = copy;
  options.enable_gpu_memory_reuse = true;
  options.enable_cross_family_queues = cross_family;
  if (backend == Backend::Direct3D12)
    options.d3d12_adapter_policy =
        measureHardware ? D3D12AdapterPolicy::RequireHardware : D3D12AdapterPolicy::Software;
  auto device = CreateDeviceWithOptions(backend, options);
  if (measureHardware)
    Require(!device->Capabilities().software_device && device->Capabilities().gpu_timing_enabled,
            "queue measurement needs hardware timestamps on a non-software device");
  Require(device->Capabilities().cross_family_queues_enabled == cross_family,
          "cross-family request ignored");
  Require(device->Capabilities().independent_queues_enabled &&
              device->Capabilities().native_copy_queue_enabled == copy,
          "missing independent queue");
  CheckMemoryReuse(*device);
  const unsigned side = measureHardware ? 1024 : 8;
  const auto target = device->CreateTexture(
      {side, side, TextureFormat::Rgba8Unorm,
       measureHardware ? ResourceState::ShaderRead : ResourceState::RenderTarget, "target"});
  const auto draw = device->CreatePipeline({1, 1, TextureFormat::Rgba8Unorm, "draw"});
  const auto dispatch =
      device->CreatePipeline({1, 2, TextureFormat::Rgba8Unorm, "dispatch", PipelineType::Compute});
  std::array<BufferHandle, 4> buffers;
  // GPUDriven.slang uses a 44-word header and 12 words per candidate.
  // All candidates are disabled. The shader still clears each indirect record.
  static_assert(GPUDrivenIndirectCommandWords <= 12);
  const unsigned candidates = measureHardware ? 1024 : 1;
  std::vector<std::uint32_t> input((std::max)(64U, 44 + candidates * 12));
  input[0] = candidates;
  const auto bytes = std::as_bytes(std::span{input});
  for (auto &buffer : buffers)
    buffer = device->CreateBuffer({bytes.size(), "compute"});
  device->WriteBuffer(buffers[0], 0, bytes);
  const auto output = device->CreateBuffer({256, "copy destination"});
  std::uint64_t last{};
  for (unsigned pair = 0; pair < (measureHardware ? 8U : 1U); ++pair) {
    // Record both first, then submit in alternating order. The explicit
    // completion between pairs allows safe reuse of both sets of outputs.
    if (last)
      device->WaitForSubmission(last);
    auto graphics = device->CreateCommandList(QueueType::Graphics);
    if (measureHardware)
      graphics->Transition({target, ResourceState::ShaderRead, ResourceState::RenderTarget});
    graphics->BeginRendering({target, side, side});
    graphics->BindPipeline(draw);
    for (unsigned i = 0; i < (measureHardware ? 32U : 1U); ++i)
      graphics->Draw(3);
    graphics->EndRendering();
    if (measureHardware)
      graphics->Transition({target, ResourceState::RenderTarget, ResourceState::ShaderRead});
    auto compute = device->CreateCommandList(QueueType::Compute);
    compute->BindPipeline(dispatch);
    for (std::uint32_t i = 0; i < 4; ++i)
      compute->BindStorageBuffer(i, buffers[i]);
    compute->Dispatch(1);
    if (pair % 2)
      graphics.swap(compute);
    (void)device->SubmitOwned(std::move(graphics));
    last = device->SubmitOwned(std::move(compute));
    Require(device->Diagnostics().native_queue_gpu_waits == 0, "disjoint queues serialized");
  }
  if (copy) {
    auto transfer = device->CreateCommandList(QueueType::Copy);
    Reject([&] { transfer->BindPipeline(dispatch); });
    Reject([&] { transfer->CopyBuffer(output, 0, output, 0, 4); });
    Reject([&] { transfer->CopyBuffer(buffers[3], 0, output, 255, 4); });
    transfer->CopyBuffer(buffers[3], 0, output, 8, 4);
    last = device->SubmitOwned(std::move(transfer));
    Require(device->Diagnostics().native_copy_queue_submissions == 1 &&
                device->Diagnostics().native_queue_gpu_waits == 1,
            "missing Compute to Copy dependency");
    const TextureDescriptor tex{4, 4, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead,
                                "copy queue"};
    std::array<std::byte, 64> raw{};
    raw[19] = std::byte{23};
    std::array<std::byte, 16> middle{};
    std::array<std::byte, 4> tail{};
    std::array<std::span<const std::byte>, 3> levels{raw, middle, tail};
    auto color = device->BeginColorUpload(tex, raw);
    auto sampled = device->BeginSampledUpload(tex, TextureEncoding::Raw, levels);
    Require(color && sampled && device->Diagnostics().native_copy_queue_submissions == 3,
            "texture transfer bypassed copy lane");
    device->WaitIdle();
    auto filtered = device->PollColorUpload(sampled);
    auto plain = device->PollColorUpload(color);
    Require(filtered.IsValid() && plain.IsValid(), "copy handoff incomplete");
    std::array<std::byte, 64> resultBytes{};
    device->ReadTextureForTesting(plain, resultBytes);
    Require(resultBytes == raw, "copy upload corrupted");
    device->DestroyTexture(filtered);
    device->DestroyTexture(plain);
  } else
    Reject([&] { (void)device->CreateCommandList(QueueType::Copy); });
  device->WaitForSubmission(last);
  std::uint32_t result{};
  device->ReadBufferForTesting(copy ? output : buffers[3], copy ? 8 : 0,
                               std::as_writable_bytes(std::span{&result, 1}));
  Require(result == candidates && device->CompletedSubmissionValue() >= last &&
              device->Diagnostics().owned_deferred_pending == 0 &&
              device->Diagnostics().synchronous_submission_waits == 0,
          "queue result or completion prefix");
  if (measureHardware) {
    std::vector<std::byte> pixels(std::size_t(side) * side * 4);
    device->ReadTextureForTesting(target, pixels);
    bool colored = false;
    for (std::size_t i = 0; i < pixels.size(); i += 4)
      colored |=
          pixels[i] != std::byte{} || pixels[i + 1] != std::byte{} || pixels[i + 2] != std::byte{};
    Require(colored, "timed graphics output missing");
  }
  ReportQueueOverlap(*device, measureHardware);
  device->DestroyBuffer(output);
  for (auto buffer : buffers)
    device->DestroyBuffer(buffer);
  device->DestroyPipeline(dispatch);
  device->DestroyPipeline(draw);
  device->DestroyTexture(target);
}
void CheckManagedMemory(Backend backend, DeviceCreationOptions options) {
  constexpr std::uint64_t page = 256 * 1024;
  options.gpu_memory_budget_bytes = 4 * 1024 * 1024;
  options.gpu_buffer_page_bytes = page;
  options.enable_gpu_memory_reuse = true;
  auto device = CreateDeviceWithOptions(backend, options);
  const auto baseline = device->GpuMemoryUsage().auxiliary_bytes;
  Require(baseline && baseline == device->GpuMemoryUsage().live_bytes,
          "missing device constants charge");
  std::array<BufferHandle, 4> buffers{};
  for (auto &b : buffers)
    b = device->CreateBuffer({page / 2, "managed"});
  const std::uint32_t expected = 0xace01234;
  device->WriteBuffer(buffers[3], 64, std::as_bytes(std::span{&expected, 1}));
  auto verify = [&] {
    std::uint32_t value{};
    device->ReadBufferForTesting(buffers[3], 64, std::as_writable_bytes(std::span{&value, 1}));
    Require(value == expected, "managed buffer contents");
  };
  verify();
  device->DestroyBuffer(buffers[0]);
  device->DestroyBuffer(buffers[2]);
  const auto auxiliary = device->GpuMemoryUsage().auxiliary_bytes;
  if (backend == Backend::Direct3D12)
    Require(auxiliary > baseline, "missing upload budget");
  device->SetGpuMemoryBudget(page + auxiliary);
  auto list = device->CreateCommandList(QueueType::Graphics);
  Require(device->PumpGpuMemory() == GpuMemoryStep::Busy, "recording pin ignored");
  Reject([&] { (void)device->DefragmentGpuMemory(1); });
  list.reset();
  Require(device->DefragmentGpuMemory(1) == 1 &&
              device->GpuMemoryUsage().reserved_bytes == page + auxiliary,
          "native page relocation");
  device->SetGpuMemoryBudget(4 * 1024 * 1024);
  verify();
  device->DestroyBuffer(buffers[1]);
  device->DestroyBuffer(buffers[3]);
  Require(device->TrimGpuMemory() == page && device->GpuMemoryUsage().live_bytes == baseline,
          "native trim");
  device->SetGpuMemoryBudget(4 * 1024 * 1024);
  const TextureDescriptor desc{16, 16, TextureFormat::Rgba8Unorm, ResourceState::Undefined,
                               "budget"};
  auto texture = device->CreateTexture(desc);
  Require(device->GpuMemoryUsage().live_bytes > baseline, "unaccounted texture");
  device->SetGpuMemoryBudget(0);
  Reject([&] { (void)device->CreateTexture(desc); });
  device->DestroyTexture(texture);
  Require(device->GpuMemoryUsage().reserved_bytes == baseline, "texture charge leak");
  if (device->Capabilities().texture_heap_aliasing) {
    device->SetGpuMemoryBudget(4 * 1024 * 1024);
    auto root = device->CreateHeapTexture(desc, {});
    auto bytes = device->GpuMemoryUsage().live_bytes;
    device->SetGpuMemoryBudget(bytes);
    auto child = device->CreateHeapTexture(desc, root);
    device->DestroyTexture(root);
    Require(bytes && device->GpuMemoryUsage().live_bytes == bytes, "shared heap charge lifetime");
    device->DestroyTexture(child);
    Require(device->GpuMemoryUsage().live_bytes == baseline, "alias charge leak");
    device->SetGpuMemoryBudget(4 * 1024 * 1024);
    auto gap = device->CreateHeapTexture(desc, {});
    root = device->CreateHeapTexture(desc, {});
    child = device->CreateHeapTexture(desc, root);
    auto clear = [&](TextureHandle texture) {
      auto list = device->CreateCommandList(QueueType::Graphics);
      list->Transition({texture, ResourceState::Undefined, ResourceState::RenderTarget});
      list->BeginRendering({texture, 16, 16});
      list->EndRendering();
      (void)device->Submit(*list);
    };
    clear(child);
    std::array<std::byte, 1024> old_pixels{}, new_pixels{};
    device->ReadTextureForTesting(child, old_pixels);
    device->DestroyTexture(gap);
    Require(device->DefragmentGpuMemory(1) == 1 && device->GpuMemoryUsage().alias_group_moves == 1,
            "alias relocation count");
    device->ReadTextureForTesting(child, new_pixels);
    Require(new_pixels == old_pixels, "active alias contents lost");
    clear(root);
    device->ReadTextureForTesting(root, new_pixels);
    Require(new_pixels == old_pixels, "inactive alias could not be activated");
    device->DestroyTexture(root);
    device->DestroyTexture(child);
    device->TrimGpuMemory();
    Require(device->GpuMemoryUsage().reserved_bytes == baseline, "alias page leaked");
  }
  device->SetGpuMemoryBudget(4 * 1024 * 1024);
  auto hole = device->CreateTexture(desc);
  auto image = device->CreateTexture(desc);
  auto draw = device->CreateCommandList(QueueType::Graphics);
  draw->Transition({image, ResourceState::Undefined, ResourceState::RenderTarget});
  draw->BeginRendering({image, 16, 16});
  draw->EndRendering();
  (void)device->Submit(*draw);
  draw.reset();
  std::array<std::byte, 1024> before{}, after{};
  device->ReadTextureForTesting(image, before);
  device->DestroyTexture(hole);
  auto step = device->PumpGpuMemory();
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  if (step == GpuMemoryStep::Pending) {
    Require(device->GpuMemoryUsage().pending_texture == image, "unknown move source");
    Reject([&] { device->DestroyTexture(image); });
    auto other = device->CreateBuffer({256, "unrelated"});
    device->DestroyBuffer(other);
  }
  while (step == GpuMemoryStep::Pending && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::yield();
    step = device->PumpGpuMemory();
  }
  Require(step == GpuMemoryStep::Moved && !device->GpuMemoryUsage().pending_move_bytes,
          "texture relocation did not complete");
  device->ReadTextureForTesting(image, after);
  Require(before == after, "relocation changed texture pixels");
  device->DestroyTexture(image);
  device->TrimGpuMemory();
  if (backend == Backend::Direct3D12) {
    auto defined = desc;
    defined.initial_state = ResourceState::RenderTarget;
    const auto first = device->CreateTexture(defined);
    const auto moved = device->CreateTexture(defined);
    auto abandoned = device->CreateCommandList(QueueType::Graphics);
    abandoned->BeginRendering({moved, 16, 16});
    abandoned->EndRendering();
    abandoned.reset();
    device->DestroyTexture(first);
    Require(device->DefragmentGpuMemory(1) == 1, "defined-state texture stayed pinned");
    device->ReadTextureForTesting(moved, after);
    for (std::size_t i = 0; i < after.size(); i += 4)
      Require(after[i] == std::byte{} && after[i + 1] == std::byte{} &&
                  after[i + 2] == std::byte{} && after[i + 3] == std::byte{255},
              "placed target lost first-use initialization");
    device->DestroyTexture(moved);
    device->TrimGpuMemory();
  }
  device->TrimGpuMemory();
  const PipelineDescriptor descriptor{1, 2, TextureFormat::Rgba8Unorm, "budget"};
  device->SetGpuMemoryBudget(baseline);
  Reject([&] { (void)device->CreatePipeline(descriptor); });
  Require(!device->GpuMemoryUsage().pipeline_reserve_bytes, "rejected pipeline leaked quota");
  device->SetGpuMemoryBudget(options.gpu_memory_budget_bytes);
  const auto pipeline = device->CreatePipeline(descriptor);
  Require(device->GpuMemoryUsage().pipeline_reserve_bytes == options.gpu_pipeline_reserve_bytes,
          "missing pipeline reserve");
  device->DestroyPipeline(pipeline);
  Require(device->GpuMemoryUsage().reserved_bytes == baseline, "pipeline reserve leak");
  options.auto_gpu_memory_budget = true;
  options.gpu_driver_reserve_bytes = page;
  auto detected = CreateDeviceWithOptions(backend, options);
  detected->RefreshGpuMemoryBudget();
  const auto usage = detected->GpuMemoryUsage();
  Require(usage.driver_reserve_bytes == page && usage.budget_source != GpuBudgetSource::Manual &&
              usage.budget_bytes <= options.gpu_memory_budget_bytes,
          "automatic budget ignored cap");
}
int QueueNative(bool measureHardware = false) {
#if defined(_WIN32)
  constexpr auto backend = Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = Backend::Metal;
#else
  constexpr auto backend = Backend::Vulkan;
#endif
  DeviceCreationOptions options;
  options.enable_native_submission_timeline = true;
  options.enable_owned_deferred_submission = true;
  if (measureHardware) {
    bool crossFamily = false;
    if constexpr (backend == Backend::Vulkan) {
      const auto capabilities = CreateDeviceWithOptions(backend, options)->Capabilities();
      crossFamily = capabilities.cross_family_queue_support == CapabilitySupport::Supported;
    }
    IndependentQueues(backend, false, crossFamily, true);
    return 0;
  }
  if constexpr (backend == Backend::Direct3D12)
    options.d3d12_adapter_policy = D3D12AdapterPolicy::Software;
  if constexpr (backend == Backend::Metal) {
    auto metal = options;
    metal.enable_native_queue_handoffs = true;
    CheckManagedMemory(backend, metal);
    metal.metal_linear_texture_pages = true;
    CheckManagedMemory(backend, metal);
  } else
    CheckManagedMemory(backend, options);
  Recovery(backend, options);
  auto ordinary = CreateDeviceWithOptions(backend, options);
  const auto support = ordinary->Capabilities().native_queue_handoff_support;
  if constexpr (backend == Backend::Vulkan) {
    auto reuse = options;
    reuse.enable_gpu_memory_reuse = true;
    CheckMemoryReuse(*CreateDeviceWithOptions(backend, reuse));
    const auto caps = ordinary->Capabilities();
    if (caps.cross_family_copy_support == CapabilitySupport::Supported)
      IndependentQueues(backend, true, true);
    else if (caps.cross_family_queue_support == CapabilitySupport::Supported)
      IndependentQueues(backend, false, true);
  }
  if (support == CapabilitySupport::Supported)
    IndependentQueues(backend, ordinary->Capabilities().native_copy_queue_support ==
                                   CapabilitySupport::Supported);
  Require(support != CapabilitySupport::Unknown &&
              !ordinary->Capabilities().native_queue_handoffs_enabled,
          "native queue support is explicitly discovered while default routing remains off");
  options.enable_native_queue_handoffs = true;
  if (support != CapabilitySupport::Supported) {
    Require(backend == Backend::Vulkan, "D3D12 software reference must execute two native queues");
    Reject([&] { (void)CreateDeviceWithOptions(backend, options); });
    std::cout << "RHI_NATIVE_QUEUE supported=0 backend=" << static_cast<unsigned>(backend)
              << " strict_refusal=1 default_off=1 no_emulation=1\n";
    return 0;
  }
  auto device = CreateDeviceWithOptions(backend, options);
  Require(device->Capabilities().native_queue_handoffs_enabled &&
              device->Capabilities().native_submission_timeline_enabled &&
              !device->Capabilities().validation_only,
          "actual strict native queue handoffs");
  if constexpr (backend != Backend::Metal)
    Require(device->Capabilities().software_device, "actual cloud software native queues");
  std::uint64_t last{};
  for (unsigned batch = 0; batch < 4; ++batch) {
    const auto before = device->Diagnostics().native_timeline_wait_requests;
    for (unsigned i = 0; i < 24; ++i) {
      const auto queue = i % 2 ? QueueType::Compute : QueueType::Graphics;
      const auto next = device->SubmitOwned(device->CreateCommandList(queue));
      Require(next > last, "native queue stream submission values are monotonic");
      last = next;
    }
    Require(device->Diagnostics().native_timeline_wait_requests == before &&
                device->Diagnostics().synchronous_submission_waits == 0,
            "native GPU queue waits turned into CPU submission waits");
    device->WaitForSubmission(last);
    Require(device->CompletedSubmissionValue() >= last &&
                device->Diagnostics().owned_deferred_pending == 0,
            "native queue prefix failed to retire after final completion");
  }
  const auto observed = device->Diagnostics();
  Require(observed.owned_deferred_retirements == 96 &&
              observed.native_graphics_queue_submissions == 48 &&
              observed.native_compute_queue_submissions == 48 &&
              observed.native_queue_gpu_waits == 95,
          "actual alternating native queue/handshake counts");
  Reject([&] { (void)device->CreateCommandList(QueueType::Copy); });
  auto compute = device->CreateCommandList(QueueType::Compute);
  Reject([&] { compute->BeginRendering({{}, 1, 1}); });
  compute.reset();
  Reject([&] { device->WaitForSubmission((std::numeric_limits<std::uint64_t>::max)()); });
  (void)device->SubmitOwned(device->CreateCommandList(QueueType::Compute));
  device->WaitIdle(); // The final user work is on the compute queue.
  Require(device->Diagnostics().owned_deferred_retirements == 97 &&
              device->Diagnostics().owned_deferred_pending == 0,
          "compute-last native idle drain");
  const auto buffer = device->CreateBuffer({4, "private graphics readback after compute stream"});
  const std::uint32_t expected = 0xdecafbad;
  device->WriteBuffer(buffer, 0, std::as_bytes(std::span{&expected, 1}));
  std::uint32_t actual{};
  device->ReadBufferForTesting(buffer, 0, std::as_writable_bytes(std::span{&actual, 1}));
  Require(actual == expected && device->CompletedSubmissionValue() >= last,
          "private graphics readback broke the ordered global completion prefix");
  device->DestroyBuffer(buffer);
  auto legacy = device->CreateCommandList(QueueType::Compute);
  const auto complete = device->Submit(*legacy);
  Require(device->CompletedSubmissionValue() >= complete &&
              device->Diagnostics().synchronous_submission_waits == 1,
          "ordinary synchronous compute submission lost native queue completion");
  legacy.reset();
  (void)device->SubmitOwned(device->CreateCommandList(QueueType::Compute));
  device.reset(); // Drain a final compute owner before queue/timeline teardown.
  std::cout << "RHI_NATIVE_QUEUE supported=1 backend=" << static_cast<unsigned>(backend)
            << " lists=96 graphics=48 compute=48 gpu_waits=95 monotonic=1 retired=1 no_cpu_wait=1 "
               "compute_idle=1 private_graphics=1 legacy=1 teardown=1 default_off=1\n";
  return 0;
}

int Native(bool timeline = false) {
#if defined(_WIN32)
  constexpr auto backend = Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = Backend::Metal;
#else
  constexpr auto backend = Backend::Vulkan;
#endif
  DeviceCreationOptions options;
  if constexpr (backend == Backend::Direct3D12)
    options.d3d12_adapter_policy = D3D12AdapterPolicy::Software;
  auto disabled = CreateDeviceWithOptions(backend, options);
  if (!disabled)
    return 77;
  Require(!disabled->Capabilities().owned_deferred_submission_enabled,
          "default mode remains explicitly disabled");
  Reject([&] { (void)disabled->SubmitOwned(disabled->CreateCommandList(QueueType::Graphics)); });
  Require(disabled->Diagnostics().submitted_command_lists == 0,
          "disabled admission performs no native submit");
  if (timeline) {
    auto only_options = options;
    only_options.enable_native_submission_timeline = true;
    auto only = CreateDeviceWithOptions(backend, only_options);
    Require(only->Capabilities().native_submission_timeline_enabled &&
                !only->Capabilities().owned_deferred_submission_enabled,
            "native timeline admission is independent of owned transfer");
    Reject([&] { (void)only->SubmitOwned(only->CreateCommandList(QueueType::Graphics)); });
    auto ordinary = only->CreateCommandList(QueueType::Graphics);
    const auto complete = only->Submit(*ordinary);
    Require(complete && only->CompletedSubmissionValue() >= complete &&
                only->Diagnostics().native_timeline_signals == 1 &&
                only->Diagnostics().native_timeline_queries > 0 &&
                only->Diagnostics().synchronous_submission_waits == 1,
            "ordinary synchronous submission uses admitted native timeline without ownership");
  }
  options.enable_owned_deferred_submission = true;
  options.enable_native_submission_timeline = timeline;
  options.enable_recording_resource_reuse = true;
  auto device = CreateDeviceWithOptions(backend, options);
  Require(device && device->Capabilities().owned_deferred_submission_enabled &&
              !device->Capabilities().validation_only,
          "actual explicitly admitted native device");
  if constexpr (backend != Backend::Metal)
    Require(device->Capabilities().software_device,
            "cloud reference uses actual Vulkan/DX12 software adapter");
  const auto expected_timeline =
      backend == Backend::Vulkan       ? NativeSubmissionTimeline::VulkanSemaphore
      : backend == Backend::Direct3D12 ? NativeSubmissionTimeline::D3D12Fence
                                       : NativeSubmissionTimeline::MetalSharedEvent;
  Require(device->Capabilities().native_submission_timeline_enabled == timeline &&
              device->Capabilities().native_submission_timeline ==
                  (timeline ? expected_timeline : NativeSubmissionTimeline::None),
          "exact admitted native completion source, no fallback");
  Require(device->Capabilities()
                  .features[static_cast<std::size_t>(GraphicsFeature::ParallelCommandRecording)]
                  .enabled ==
              disabled->Capabilities()
                  .features[static_cast<std::size_t>(GraphicsFeature::ParallelCommandRecording)]
                  .enabled,
          "timeline does not admit full parallel feature");
  Reject([&] { (void)device->SubmitOwned({}); });
  auto foreign = disabled->CreateCommandList(QueueType::Graphics);
  Reject([&] { (void)device->SubmitOwned(std::move(foreign)); });
  std::uint64_t last = 0;
  for (unsigned batch = 0; batch < 4; ++batch) {
    const auto waits_before = device->Diagnostics().native_timeline_wait_requests;
    for (unsigned list = 0; list < 24; ++list) {
      auto commands = device->CreateCommandList(QueueType::Graphics);
      const auto value = device->SubmitOwned(std::move(commands));
      Require(!commands && value > last,
              "actual ownership transfer and monotonic native completion");
      last = value;
    }
    const auto submitted = device->Diagnostics();
    Require(submitted.owned_deferred_submissions == (batch + 1) * 24 &&
                submitted.synchronous_submission_waits == 0 &&
                submitted.owned_deferred_pending <= 64,
            "owned native path never requests synchronous Submit wait");
    Require(submitted.native_timeline_wait_requests == waits_before,
            "owned timeline submission/poll never requests a CPU completion wait");
    device->WaitForSubmission(last);
    device->CollectCompletedSubmissions();
    Require(device->CompletedSubmissionValue() >= last &&
                device->Diagnostics().owned_deferred_pending == 0 &&
                device->Diagnostics().owned_deferred_retirements == (batch + 1) * 24,
            "actual completed native command allocations retire exactly once");
  }
  Reject([&] { device->WaitForSubmission((std::numeric_limits<std::uint64_t>::max)()); });
  if (device->Capabilities().recording_resource_reuse_enabled) {
    auto reuse = device->CreateCommandList(QueueType::Graphics);
    Require(device->Diagnostics().command_pool_reuses > 0 &&
                device->Diagnostics().cached_command_pools <= 8,
            "completion-gated bounded native allocator cache");
  }
  auto legacy = device->CreateCommandList(QueueType::Graphics);
  const auto value = device->Submit(*legacy);
  Require(value > last && device->CompletedSubmissionValue() >= value &&
              device->Diagnostics().synchronous_submission_waits == 1,
          "legacy synchronous Submit retains completion behavior");
  legacy.reset();
  (void)device->SubmitOwned(device->CreateCommandList(QueueType::Graphics));
  const auto observed = device->Diagnostics();
  if (timeline)
    Require(observed.native_timeline_signals >= 98 && observed.native_timeline_queries > 0 &&
                observed.native_timeline_wait_requests >= 5 &&
                observed.native_submission_timeline == expected_timeline,
            "actual native signal/counter/explicit wait route");
  device
      .reset(); // Native teardown must drain its last owned command before destroying device state.
  if (timeline) {
    std::cout << "RHI_NATIVE_TIMELINE lists=96 cap64=1 native_only=1 monotonic=1 retired=1 "
                 "no_submit_wait=1 legacy=1 unknown_wait=1 cache_bound=1 teardown=1 "
                 "no_broad_gate=1 source="
              << static_cast<unsigned>(observed.native_submission_timeline)
              << " signals=" << observed.native_timeline_signals
              << " queries=" << observed.native_timeline_queries
              << " waits=" << observed.native_timeline_wait_requests << '\n';
    return 0;
  }
  std::cout << "RHI_OWNED_NATIVE lists=96 cap64=1 actual_fences=1 ordered=1 retired=1 "
               "no_submit_wait=1 legacy=1 unknown_wait=1 cache_bound=1 teardown=1\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--queue-model") {
      QueueModel();
      return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--independent-vulkan") {
      IndependentQueues(Backend::Vulkan, true);
      return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--cross-family-vulkan") {
      IndependentQueues(Backend::Vulkan, true, true);
      return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--queue-overlap")
      return QueueNative(true);
    if (argc == 2 && std::string_view(argv[1]) == "--queues")
      return QueueNative();
    if (argc == 2 && std::string_view(argv[1]) == "--native")
      return Native();
    if (argc == 2 && std::string_view(argv[1]) == "--timeline")
      return Native(true);
    if (argc == 2 && std::string_view(argv[1]) == "--timeline-model") {
      TimelineModel();
      return 0;
    }
    Model();
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
