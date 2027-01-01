#include "SceneGeometryResidency.h"
#include "SparseAtlas.h"
#include "TexturePages.h"
#include <iostream>
#include <stdexcept>

namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
using namespace Nexora::Presentation;
using namespace Nexora::Presentation::detail;
struct Destroy {
  static inline unsigned released{};
  void operator()(int *resource) const noexcept {
    ++released;
    delete resource;
  }
};
using Resource = std::unique_ptr<int, Destroy>;
using Cache = SceneGeometryResidency<Resource>;
struct FixedClock {
  using duration = std::chrono::steady_clock::duration;
  static duration now() { return {}; }
};
void CheckSparseLayers() {
  constexpr unsigned side = 1024;
  std::vector<std::byte> pixels(side * side * 4, std::byte{42});
  SparseAtlas atlas;
  atlas.source = {45, side, side, side * 4, pixels, false, true, 5, 1};
  const std::array<UiVertex, 3> vertices{{{{1, 1}, {-1, -1}, UINT32_MAX},
                                          {{10, 1}, {2, -1}, UINT32_MAX},
                                          {{1, 10}, {-1, 2}, UINT32_MAX}}};
  const std::array<std::uint16_t, 3> indices{0, 1, 2};
  UiDrawCommand command{0, 0, 16, 16, 46, 3, 0, 0};
  command.sampleBounds = {.18F, .18F, .21F, .21F};
  auto mask = std::make_shared<SpriteMaskStack>();
  mask->count = 2;
  mask->interaction = 1;
  for (unsigned i = 0; i < 2; ++i) {
    mask->textures[i] = 45;
    mask->layers[i].u[3] = mask->layers[i].v[3] = .5F / side;
  }
  mask->layers[0].rectangle = {.02F, .02F, .05F, .05F};
  mask->layers[1].rectangle = {.90F, .43F, .96F, .48F};
  command.spriteMask = mask;
  TwoDLightingStyle style{};
  style.emissionTexture = 45;
  style.emission[3] = 1;
  style.emissionUv = {-1, 1, 1, .5F};
  TwoDLighting lighting{};
  lighting.styles = std::span(&style, 1);
  TwoDLinearDrawData draw{
      {vertices, std::as_bytes(std::span(indices)), std::span(&command, 1), {}}, {}, {}, &lighting};
  Require(ValidateTwoDLinearDraws(draw, 16, 16) && atlas.Begin(draw, 128, 128),
          "separate mask and emission atlas rejected");
  const auto contains = [&](unsigned col, unsigned row) {
    return std::ranges::any_of(atlas.patches, [&](const auto &p) {
      return p.region.x == col * 128 && p.region.y == row * 128;
    });
  };
  Require(atlas.patches.size() == 3 && contains(0, 0) && contains(7, 3) && contains(6, 5),
          "mask bounds or clamped, flipped emission coverage incorrect");
  // The base is dense. A single sparse ID supplies flipped emission and two
  // disjoint masks. Each replay must limit its pages to the selected source.
  {
    SparseAtlasCache cache;
    cache.Configure(true, true);
    auto packet = draw;
    packet.world.textureUploads = std::span(&atlas.source, 1);
    std::map<std::uint64_t, unsigned> textures;
    Require(cache.Prepare(
                packet, 1, textures, [&](SparseAtlas &a) { return a.Begin(packet, 128, 128); },
                [](SparseAtlas &) { return false; }, [](const UiTextureUpload &) { return false; }),
            "auxiliary atlas upload failed");
    mask->layers[0].parameters[2] = 4;
    for (unsigned frame = 1; frame <= 3; ++frame) {
      SparseAtlasCache::Visibility batch{};
      Require(cache.Track(batch, frame, draw.world, command, &style) &&
                  batch.draws[0].pages.count() == 1,
              "feedback mixed atlas sources");
      auto probe = cache.Probe(batch, command, true);
      Require(probe && probe->extent[2] == 0, "auxiliary probe missing");
      if (frame == 1)
        Require(probe->mapping == style.emissionUv && probe->row[3] == 1 &&
                    probe->rectangle[0] == 768 && probe->rectangle[1] == 640 &&
                    probe->extent[3] == 0,
                "flipped emission replay mismatch");
      else
        Require(probe->row[3] == 2 && probe->rectangle[0] == (frame == 2 ? 0 : 896) &&
                    probe->bounds[0] == mask->layers[frame - 2].rectangle[0] + .5F / side &&
                    probe->extent[3] == (frame == 2 ? 1 : 0),
                "mask UV or filtering mismatch");
      batch.submitted = true;
      cache.ApplyVisibility(batch, std::array<std::uint64_t, 2>{1, 1});
    }
    mask->layers[0].parameters[2] = 0;
    Require(cache.Diagnostics().probesBySource == std::array<std::uint64_t, 3>{0, 1, 2},
            "wrong probe source totals");
    using Visibility = SparseAtlasCache::Visibility;
    Visibility profile{};
    unsigned issued{};
    for (unsigned i = 0; i < 20; ++i)
      cache.MapDraw(profile, 4, draw.world, command, &style, true,
                    [&](unsigned index, std::uint64_t id, const Visibility::Constants &constants) {
                      Require(id == 45 && index == (issued % 3 == 0 ? 0U : 1U) &&
                                  constants.FitsMap(),
                              "unstable frame map slot");
                      ++issued;
                      return true;
                    });
    Require(profile.mapCount == 2 && issued == 60 && profile.replays == 60 && !profile.skipped,
            "profile stopped at the visibility query cap or skipped an atlas role");
    std::array<Visibility::TileMap, 2> maps{};
    maps[0][1] = 1U << 14;
    maps[1][0] = 1U | (1U << 31);
    profile.submitted = true;
    cache.ApplyFrameMaps(profile, maps.data(), sizeof(maps));
    const auto totals = cache.Diagnostics();
    Require(totals.feedbackFrames == 1 && totals.completeFeedbackFrames == 1 &&
                totals.frameMaps == 2 && totals.mapTiles == 3 && totals.tileProbeHits == 6 &&
                totals.feedbackReplays == 60,
            "frame feedback lost a mask or double-counted repeated draws");
    cache.ApplyFrameMaps(profile, maps.data(), sizeof(maps) - 1);
    Require(cache.Diagnostics().completeFeedbackFrames == 1 &&
                cache.Diagnostics().feedbackFrames == 2 && cache.Diagnostics().frameMaps == 2,
            "short readback marked complete");
  }
  // The only reference to this Atlas during warmup comes from emission.
  auto hiddenCommand = command;
  hiddenCommand.spriteMask.reset();
  auto hidden = draw.world;
  hidden.commands = std::span(&hiddenCommand, 1);
  hidden.prefetchStyles = lighting.styles;
  TwoDLinearDrawData warmup{};
  warmup.world.atlasPrefetch = &hidden;
  SparseAtlas prefetch;
  prefetch.source = atlas.source;
  Require(prefetch.Begin(warmup, 128, 128) && prefetch.patches.size() == 1 &&
              prefetch.patches[0].region.x == 6 * 128 && prefetch.patches[0].region.y == 5 * 128,
          "hidden emission-only atlas went dense");
  style.emissionUv[0] = std::numeric_limits<float>::infinity();
  SparseAtlas rejected;
  rejected.source = atlas.source;
  Require(!rejected.Begin(warmup, 128, 128), "invalid hidden emission transform admitted");
  style.emissionUv[0] = -1;
  SparseAtlasDiagnostics stats{};
  atlas.Commit(stats, 1);
  command.textureId = 45;
  Require(atlas.Plan(draw) && atlas.patches.size() == 1 && contains(1, 1),
          "shared base, mask and emission tiles were not deduplicated");
  atlas.Commit(stats, 2);
  mask->layers[1].rectangle = {.52F, .37F, .55F, .38F};
  style.emissionUv = {0, 0, -.5F, 2};
  Require(atlas.Plan(draw) && atlas.patches.size() == 3 && contains(4, 2) && contains(4, 3) &&
              contains(0, 7),
          "moving mask or edge clamp missed a page");
  atlas.Commit(stats, 3);
  Require(stats.recycledTiles == 1 && atlas.Plan(draw) && atlas.patches.empty(),
          "layer update did not recycle or remain resident");
}

void CheckSparseAtlas() {
  constexpr unsigned side = 1024;
  std::vector<std::byte> pixels(side * side * 4, std::byte{37});
  const UiTextureUpload upload{45, side, side, side * 4, pixels, false, true, 5, 1};
  std::array<SpriteGpuInstance, 2> quads{};
  auto place = [&](unsigned column) {
    for (unsigned i = 0; i < 2; ++i) {
      auto &uv = quads[i].uv;
      uv[0] = float(64 + column * 128) / side;
      uv[1] = float(32 + i * 896) / side;
      uv[2] = uv[0] - 0.01F;
      uv[3] = uv[1] + 0.01F;
    }
  };
  place(0);
  UiDrawCommand cmd{};
  cmd.textureId = 45;
  cmd.instanceCount = 1;
  cmd.elementCount = 6;
  TwoDLinearDrawData draw{};
  draw.world.spriteInstances = {&quads[0], 1};
  draw.overlay.spriteInstances = {&quads[1], 1};
  draw.world.commands = draw.overlay.commands = std::span(&cmd, 1);
  draw.world.textureUploads = std::span(&upload, 1);
  {
    SparseAtlasCache constrained;
    constrained.Configure(true, true);
    std::map<std::uint64_t, unsigned> textures;
    unsigned creates{}, expansions{};
    auto prepare = [&](unsigned frame) {
      return constrained.Prepare(
          draw, frame, textures,
          [&](SparseAtlas &atlas) {
            ++creates;
            Require(atlas.Begin(draw, 128, 128), "invalid sparse admission");
            if (atlas.pages.capacity > 2)
              return false;
            atlas.pageBytes = 65536;
            atlas.backingBytes = atlas.pageBytes * atlas.pages.capacity;
            textures.emplace(45, 1);
            return true;
          },
          [&](SparseAtlas &atlas) {
            ++expansions;
            Require(atlas.live.size() == 2 && atlas.pages.capacity == 2 &&
                        atlas.patches.size() == 3,
                    "failed growth published partial pages");
            return atlas.plannedCapacity == 3;
          },
          [](const UiTextureUpload &) { return false; });
    };
    Require(prepare(1) && creates == 2 && constrained.Diagnostics().capacityTiles == 2 &&
                constrained.Diagnostics().reserveReductions == 1,
            "unused initial pages not dropped");
    place(2);
    quads[0].uv[2] = .46f;
    Require(prepare(2) && prepare(3), "exact growth failed");
    const auto stats = constrained.Diagnostics();
    Require(expansions == 2 && stats.reserveReductions == 2 && stats.creations == 1 &&
                stats.extensions == 1 && stats.updates == 1 && !stats.denseFallbacks &&
                stats.recycledTiles == 2 && stats.uploadedTiles == 5 && stats.mappedTiles == 3 &&
                stats.capacityTiles == 3 && stats.backingBytes == 3 * 65536,
            "minimum growth plan retained out-of-range or evicted tiles");
    place(0);
  }
  SparseAtlasCache cache;
  cache.Configure(true, true);
  std::map<std::uint64_t, unsigned> native;
  bool accept = true, allowDense = false;
  unsigned transfers{};
  const auto prepare = [&](unsigned frame) {
    return cache.Prepare(
        draw, frame, native,
        [&](SparseAtlas &atlas) {
          if (!atlas.Begin(draw, 128, 128))
            return false;
          Require(atlas.patches.size() == 2 && atlas.pages.capacity == 4,
                  "world and overlay covered a bounding rectangle");
          atlas.backingBytes = 4 * 65536;
          native.emplace(45, 1);
          return true;
        },
        [&](SparseAtlas &atlas) {
          Require(atlas.patches.size() == 2, "unexpected tile transfer");
          for (auto patch : atlas.patches)
            Require(patch.release.Full() || patch.page != 1, "evicted GPU-hot tile");
          auto n = atlas.Copies(512, 256, [](const auto &) {});
          std::vector<std::byte> staging(n);
          atlas.Write(staging.data(), 512, 256);
          Require(n == 2 * 65536 && staging.front() == std::byte{37} &&
                      staging.back() == std::byte{37},
                  "sparse source was borrowed from the caller");
          ++transfers;
          return accept;
        },
        [&](const UiTextureUpload &source) {
          Require(source.pixels[0] == std::byte{37}, "fallback lost retained source");
          return allowDense;
        });
  };
  Require(prepare(1) && cache.Active(), "sparse atlas creation failed");
  SparseAtlasCache::Visibility batch{};
  Require(cache.Track(batch, 1, draw.world, cmd) && cache.Track(batch, 1, draw.world, cmd) &&
              cache.Track(batch, 1, draw.overlay, cmd),
          "sparse draw footprint missing");
  const std::array<std::uint64_t, 3> results{1, 0, 0};
  cache.ApplyVisibility(batch, results);
  batch.submitted = true;
  cache.ApplyVisibility(batch, std::span(results).first(2));
  cache.ApplyVisibility(batch, results);
  Require(cache.Diagnostics().visibilitySamples == 3 && cache.Diagnostics().visibleDraws == 1,
          "invalid visibility batch or lost overlapping draw");
  auto tag = cache.NextFeedback(1);
  std::array<unsigned, 64> hits{};
  hits[0] = 3;
  cache.ApplyFeedback(tag, std::span(hits).first(63));
  auto stale = tag;
  ++stale.generation;
  cache.ApplyFeedback(stale, hits);
  cache.ApplyFeedback(tag, hits);
  cache.ApplyFeedback(tag, hits);
  Require(cache.Diagnostics().feedbackSamples == 1 && cache.Diagnostics().feedbackHotTiles == 1,
          "invalid or duplicate GPU feedback accepted");
  std::fill(pixels.begin(), pixels.end(), std::byte{});
  draw.world.textureUploads = {};
  Require(prepare(2) && transfers == 0, "unchanged windows caused a new transfer");
  place(1);
  Require(prepare(3) && transfers == 1, "fresh pages not used");
  place(2);
  accept = false;
  Require(!prepare(4) && cache.Diagnostics().updates == 1 && !cache.Diagnostics().recycledTiles,
          "refused patch changed published pages");
  accept = true;
  Require(prepare(5) && cache.Diagnostics().recycledTiles == 2 &&
              cache.Diagnostics().uploadedBytes == 6 * 65536,
          "page retry did not recycle");
  cache.ApplyVisibility(batch, results);
  Require(cache.Diagnostics().visibilitySamples == 5, "rebound page accepted old visibility");
  TwoDLightingStyle style{};
  style.emissionTexture = 45;
  TwoDLighting lighting{};
  lighting.styles = std::span(&style, 1);
  draw.lighting = &lighting;
  style.emission[3] = 1;
  Require(prepare(6) && cache.Active() && cache.Diagnostics().updates == 2,
          "identical emission coverage reloaded a resident window");
  SparseAtlasCache::Visibility replay{};
  Require(cache.Track(replay, 6, draw.world, cmd) && !cache.Probe(replay, cmd) &&
              cache.Track(replay, 6, draw.overlay, cmd),
          "tile probe draw rotation failed");
  auto constants = cache.Probe(replay, cmd);
  Require(constants && constants->rectangle == std::array<float, 4>{256, 896, 384, 1024} &&
              constants->extent == std::array<float, 4>{1024, 1024, 0, 0} &&
              constants->bounds == cmd.sampleBounds && !cache.Probe(replay, cmd) &&
              replay.probeIndex == 2 && replay.count == 3,
          "wrong probe tile or duplicate replay");
  replay.submitted = true;
  constexpr std::array<std::uint64_t, 3> sample{1, 1, 1};
  cache.ApplyVisibility(replay, sample);
  Require(cache.Diagnostics().tileProbes == 1 && cache.Diagnostics().tileProbeHits == 1 &&
              cache.Diagnostics().visibilitySamples == 7 &&
              cache.Diagnostics().probesByMip[0] == 1 && cache.Diagnostics().hitsByMip[0] == 1,
          "probe double-counted as ordinary draw");
  // A full-image mask still exceeds the allowed sparse coverage.
  auto full = std::make_shared<SpriteMaskStack>();
  full->textures[0] = 45;
  full->count = full->interaction = 1;
  full->layers[0].u[3] = full->layers[0].v[3] = .5F / side;
  cmd.spriteMask = full;
  allowDense = true;
  Require(prepare(7) && !cache.Active() && !cache.Diagnostics().sourceBytes &&
              cache.Diagnostics().denseFallbacks == 1,
          "large mask did not become dense");
  cache.ApplyVisibility(replay, sample);
  Require(cache.Diagnostics().tileProbes == 1, "retired tile accepted probe");
  cmd.spriteMask.reset();
  draw.lighting = nullptr;
  SparseAtlas warm;
  warm.source = upload;
  TwoDLinearDrawData hidden{};
  hidden.world.atlasPrefetch = &draw.world;
  Require(warm.Begin(hidden, 128, 128) && warm.patches.size() == 1,
          "hidden atlas prefetch was ignored");
  warm.pageBytes = 65536;
  warm.backingBytes = warm.pageBytes * warm.pages.capacity;
  SparseAtlasDiagnostics events{};
  warm.independentCopy = true;
  warm.Commit(events, 1);
  Require(events.copyQueueBatches == 1 && events.copyQueueBytes == 65536 &&
              events.uploadedBytes == events.copyQueueBytes && !warm.independentCopy,
          "independent sparse copy batch not accounted");
  quads[0].uv[0] = .03F;
  quads[0].uv[2] = .55F;
  Require(warm.Plan(draw) && warm.GrowthBytes() == 4 * 65536 && warm.pages.capacity == 4,
          "sparse growth was published before staging");
  auto expanded = warm.Replacement(draw);
  Require(expanded.patches.size() == 6 && expanded.live.empty() &&
              expanded.source.pixels.data() == warm.pixels.data(),
          "replacement missed existing tile");
  expanded.Commit(events, 2);
  Require(events.replacements == 1 && expanded.Plan(draw) && expanded.patches.empty(),
          "replacement window invalid");
  warm.Commit(events, 2);
  Require(events.copyQueueBatches == 1 && events.copyQueueBytes == 65536 &&
              events.uploadedBytes > events.copyQueueBytes,
          "graphics upload inherited an independent copy");
  Require(events.extensions == 1 && warm.pages.capacity == 8 && warm.backingBytes == 8 * 65536 &&
              warm.Plan(draw) && warm.patches.empty(),
          "sparse extension not used");
  quads[0].uv[2] = 1;
  quads[0].uv[3] = 1;
  Require(!warm.Plan(draw), "excessive coverage did not select dense fallback");
  draw.overlay = {};
  place(0);
  SparseAtlas moving;
  moving.source = upload;
  SparseAtlasDiagnostics motion{};
  Require(moving.Begin(draw, 128, 128), "moving window creation failed");
  moving.Commit(motion, 1);
  place(1);
  Require(moving.Plan(draw) && moving.patches.size() == 1, "premature speculation");
  moving.Commit(motion, 2);
  place(2);
  Require(moving.Plan(draw) && moving.patches.size() == 2 && moving.predicted == 1 &&
              moving.Plan(draw, true) && moving.patches.size() == 1 && !moving.predicted &&
              moving.Plan(draw),
          "prediction did not yield to exact retry");
  moving.Commit(motion, 3);
  place(3);
  Require(motion.predictedTiles == 1 && moving.Plan(draw, true) && moving.patches.empty(),
          "predicted tile not available");
  for (unsigned block : {8U, 16U}) {
    constexpr unsigned w = 1025, h = 1023;
    std::size_t size{};
    for (unsigned x = w, y = h;; x = std::max(1U, x / 2), y = std::max(1U, y / 2)) {
      size += AtlasLevelBytes(x, y, block);
      if (x == 1 && y == 1)
        break;
    }
    std::vector<std::byte> packed(size);
    for (std::size_t i = 0; i < size; ++i)
      packed[i] = std::byte(i % 251);
    SparseAtlas atlas;
    atlas.source = {45, w, h, ((w + 3) / 4) * block, packed, false, true, 2, 1, block};
    quads[0].uv[0] = quads[0].uv[2] = 1;
    quads[0].uv[1] = quads[0].uv[3] = 1;
    draw.overlay = {};
    Require(atlas.Begin(draw, 256, 256) && atlas.patches.size() == 2,
            "bilinear edge missed final partial tile");
    auto bytes = atlas.Copies(512, 256, [](const auto &) {});
    std::vector<std::byte> staging(bytes);
    atlas.Write(staging.data(), 512, 256);
    unsigned copies{};
    atlas.Copies(512, 256, [&](const auto &copy) {
      ++copies;
      Require(copy.offset % 512 == 0 && copy.pitch % 256 == 0 &&
                  copy.sourceOffset + (copy.rows - 1) * copy.sourcePitch + copy.rowBytes <= size &&
                  copy.offset + copy.pitch * copy.rows <= bytes,
              "compressed tile layout out of bounds");
      for (unsigned row = 0; row < copy.rows; ++row)
        Require(!std::memcmp(staging.data() + copy.offset + row * copy.pitch,
                             packed.data() + copy.sourceOffset + row * copy.sourcePitch,
                             copy.rowBytes),
                "compressed tile or mip bytes changed");
    });
    Require(copies == atlas.source.ValidLevels() + 1, "compressed mip tail missing");
    SparseAtlasDiagnostics stats{};
    atlas.Commit(stats, 1);
    Require(atlas.Plan(draw) && atlas.patches.empty() && !atlas.Copies(1, 1, [](const auto &) {}),
            "compressed tail copied twice");
    SparseAtlas layered;
    layered.source = atlas.source;
    Require(layered.Begin(draw, 128, 128, 3) && layered.tiledLevels == 3 &&
                layered.patches.size() == 4,
            "missing multi-level edge coverage");
    layered.Commit(stats, 2);
    {
      SparseAtlasCache mapped;
      mapped.Configure(true, true);
      auto packet = draw;
      packet.world.textureUploads = std::span(&atlas.source, 1);
      std::map<std::uint64_t, unsigned> textures;
      Require(mapped.Prepare(
                  packet, 1, textures, [&](SparseAtlas &a) { return a.Begin(packet, 128, 128, 3); },
                  [](SparseAtlas &) { return false; },
                  [](const UiTextureUpload &) { return false; }),
              "tile map admission failed");
      SparseAtlasCache::Visibility mapBatch{};
      Require(mapped.Track(mapBatch, 1, draw.world, cmd), "missing map candidates");
      auto mapConstants = mapped.Probe(mapBatch, cmd);
      Require(mapConstants && mapConstants->FitsMap() &&
                  mapConstants->grid == std::array<unsigned, 4>{w, h, 128, 128},
              "wrong tile map grid");
      mapConstants->grid = {4096, 4096, 32, 64};
      Require(!mapConstants->FitsMap(), "oversized grid admitted");
      mapBatch.mapRecorded = mapBatch.submitted = true;
      SparseAtlasCache::Visibility::TileMap bits{};
      // The odd edge spans two base tiles (70,71) and one per secondary mip.
      for (unsigned bit : {71U, 4096U + 15, 8192U + 3})
        bits[bit / 32] |= 1U << (bit % 32);
      mapped.ApplyVisibility(mapBatch, std::array<std::uint64_t, 2>{1, 1}, &bits);
      const auto result = mapped.Diagnostics();
      Require(result.tileMaps == 1 && result.mapTiles == 4 && result.tileProbes == 4 &&
                  result.tileProbeHits == 3 &&
                  result.hitsByMip == std::array<std::uint64_t, 3>{1, 1, 1},
              "tile map lost mip or edge bits");
    }
    auto maskOnly = std::make_shared<SpriteMaskStack>();
    maskOnly->textures[0] = 45;
    maskOnly->interaction = maskOnly->count = 1;
    maskOnly->layers[0].rectangle = {0, 0, .03F, .03F};
    maskOnly->layers[0].u[3] = maskOnly->layers[0].v[3] = .0005F;
    auto maskCommand = cmd;
    maskCommand.textureId = 46;
    maskCommand.spriteMask = maskOnly;
    auto masked = draw;
    masked.world.commands = std::span(&maskCommand, 1);
    SparseAtlas::Footprint footprint(layered);
    Require(layered.Collect(masked, footprint) && footprint.Count() == 1 &&
                footprint.levels[0]->Count() == 1,
            "explicit level-zero mask requested secondary mips");
    auto clone = layered.Replacement(draw);
    Require(clone.patches.size() == 4 && clone.Copies(1, 1,
                                                      [](const auto &copy) {
                                                        Require(copy.onDevice,
                                                                "retained level staged twice");
                                                      }) == 0,
            "replacement staged a resident tile");
    clone.Commit(stats, 3);
    Require(stats.deviceCopyBytes > 0, "device transfer not charged");
    place(0);
    Require(layered.Plan(draw) && layered.patches.size() == 3, "missing secondary pages");
    unsigned mask{};
    layered.Copies(1, 1, [&](const auto &copy) {
      Require(copy.level < 3, "fixed mip copied twice");
      std::size_t offset{};
      for (unsigned i = 0; i < copy.level; ++i)
        offset += AtlasLevelBytes(w >> i, h >> i, block);
      Require(copy.sourceOffset == offset, "wrong BC level offset");
      mask |= 1U << copy.level;
    });
    Require(mask == 7, "incomplete mip transfer");
  }
}
void CheckTexturePages() {
  using Pages = TexturePages<unsigned, FixedClock>;
  Pages pages;
  SurfaceMemoryUsage usage{};
  usage.budgetBytes = 4ULL << 20;
  unsigned created{};
  auto place = [&](std::uint64_t id, unsigned type = 0, unsigned bytes = 65536,
                   unsigned align = 65536) {
    return pages.Allocate({id, TextureKey::Sprite}, type, bytes, align, usage,
                          [&](unsigned &backing, auto capacity) {
                            Require(capacity >= bytes, "undersized texture page");
                            return backing = ++created;
                          });
  };
  auto profile = [&]() {
    SurfaceMemoryProfile out;
    pages.Describe(out);
    return out;
  };
  Require(!place(0) && !place(1, 0, 1, 3) && !place(1, 0, 0) && !place(1, 0, Pages::MaxImage + 1) &&
              !created,
          "invalid texture placement admitted");
  usage.adapterBudgetBytes = 256 * 1024;
  Require(!place(1) && !created, "optional heap consumed adapter headroom");
  usage.adapterBudgetBytes = 0;
  usage.adapterBudgetActive = true;
  Require(!place(1) && !created, "active zero adapter budget attempted a new page");
  usage.adapterBudgetActive = false;
  auto first = place(1), middle = place(2), last = place(3);
  Require(first && middle && last && first->page == last->page && last->offset == 131072 &&
              created == 1,
          "sampled texture placements overlap or lost sharing");
  middle.reset();
  usage.adapterBudgetActive = true;
  {
    auto reclaimed = place(4);
    Require(reclaimed && reclaimed->page == first->page && created == 1 && !place(5, 1) &&
                created == 1,
            "zero adapter headroom must permit existing gaps only");
  }
  usage.adapterBudgetActive = false;
  usage.budgetBytes = 0;
  {
    auto reclaimed = place(4);
    Require(reclaimed && reclaimed->page == first->page && !place(5, 1) && created == 1,
            "zero local headroom must permit existing gaps only");
  }
  usage.budgetBytes = 4ULL << 20;
  auto stats = profile();
  Require(stats.texturePages.size() == 1 && stats.texturePages.front().freeBytes == 131072 &&
              stats.texturePages.front().largestGap == 65536,
          "interior texture hole was counted as contiguous space");
  auto current = [&](const Pages::Slice &slot) { return slot == last; };
  auto reject = [](const auto &, const auto &) { return false; };
  pages.BeginFrame(std::chrono::microseconds(200), current, reject);
  pages.BeginFrame({}, current, reject);
  stats = profile();
  Require(stats.textureMoveFailures == 1 && stats.textureBudgetSkips == 1 && !stats.textureMoves &&
              stats.texturePages.front().allocations == 2 && last->offset == 131072,
          "refused move changed publication or leaked its reservation");
  auto old = last;
  pages.BeginFrame({}, current, [&](const auto &from, const auto &next) {
    Require(from == last && next->offset == 65536 && next->key.id == 3 && next->reused,
            "wrong placement selected for compaction");
    last = next;
    return true;
  });
  auto fourth = place(4);
  stats = profile();
  Require(fourth && fourth->offset == 196608 && stats.textureMoves == 1 &&
              stats.textureMovedBytes == 65536 && stats.texturePages.front().freeBytes == 0,
          "retiring texture overwritten before the fence");
  old.reset();
  auto fifth = place(5);
  Require(fifth && fifth->offset == 131072, "completed source never became reusable");
  auto sixth = place(6);
  auto different = place(7, 2);
  Require(sixth && different && created == 3 && different->page != sixth->page,
          "incompatible memory types shared a page");
  fifth.reset();
  pages.BeginFrame(
      {}, [&](const auto &slice) { return slice == sixth; },
      [&](const auto &, const auto &next) {
        sixth = next;
        return true;
      });
  Require(sixth->page == first->page && profile().texturePages.size() == 2 && created == 3,
          "cross-page texture evacuation allocated more memory");
  first.reset();
  last.reset();
  fourth.reset();
  sixth.reset();
  different.reset();
  Require(profile().texturePages.empty(), "empty texture page outlived its final placement");
  Require(!place(8, 0, 16U << 20), "large page ignored headroom");
  usage.budgetBytes = 128ULL << 20;
  auto large = place(8, 0, 16U << 20), pinned = place(9, 0, 16U << 20),
       moving = place(10, 0, 16U << 20);
  Require(large && pinned && moving && large->page == pinned->page && moving->page != large->page &&
              large->page->capacity == (32U << 20),
          "large placement");
  large.reset();
  auto small = place(11);
  Require(small && small->page != pinned->page, "small allocation pinned large heap");
  auto original = moving;
  auto migrate = [&] {
    pages.BeginFrame(
        {}, [&](const auto &s) { return s == moving; },
        [&](const auto &, const auto &next) {
          moving = next;
          return true;
        });
  };
  migrate();
  Require(moving->page == pinned->page && moving->offset == 0 && original->page != moving->page,
          "large move");
  original.reset();
  auto next = place(12, 0, 16U << 20);
  Require(next && next->page != moving->page, "second large allocation");
  moving = next;
  for (unsigned frame = 1; frame < 32; ++frame)
    migrate();
  Require(moving == next, "large copy pacing");
  migrate();
  Require(moving->page == pinned->page, "large relocation did not resume");
}
void CheckBindings() {
  std::array<SceneVertex, 3> vertices{};
  std::array<std::uint16_t, 6> indices{0, 1, 2, 2, 1, 0};
  std::array<SceneMeshBatch, 4> batches{{{0, 3, 0, 1}, {0, 3, 0, 1}, {3, 3, 0, 1}, {3, 3, 0, 1}}};
  SceneDrawData draw{vertices, indices};
  draw.batches = batches;
  draw.retainMeshGeometry = true;
  MeshResidencyBindings bindings{};
  SceneGeometryResidencyDiagnostics stats;
  unsigned calls = 0;
  const auto retain = [&](const auto &) -> std::optional<std::size_t> {
    return ++calls == 1 ? std::optional<std::size_t>(7) : std::nullopt;
  };
  Require(!PrepareMeshResidencyBindings(draw, bindings, stats, retain) && calls == 2 &&
              bindings[0] == 7 && bindings[1] == 7 && bindings[2] == UINT8_MAX &&
              bindings[3] == UINT8_MAX && stats.hits == 1 && stats.available,
          "duplicate ranges repeated admission or lost failed-admission legacy fallback");
  draw.retainMeshGeometry = false;
  calls = 0;
  Require(!PrepareMeshResidencyBindings(draw, bindings, stats, retain) && calls == 0 &&
              std::ranges::all_of(bindings, [](auto slot) { return slot == UINT8_MAX; }),
          "legacy draw retained stale mesh bindings or invoked native admission");
  std::array<SceneMeshBatch, 4096> large{};
  std::ranges::fill(large, SceneMeshBatch{0, 3, 0, 1});
  draw.batches = large;
  draw.retainMeshGeometry = true;
  Require(PrepareMeshResidencyBindings(draw, bindings, stats, retain) && calls == 1 &&
              std::ranges::all_of(bindings, [](auto slot) { return slot == 7; }),
          "4096 identical ranges fell back to legacy or repeated native admission");
  std::array<std::uint16_t, 65 * 3> distinctIndices{};
  for (std::size_t i = 0; i < distinctIndices.size(); ++i)
    distinctIndices[i] = static_cast<std::uint16_t>(i % 3);
  draw.indices = distinctIndices;
  for (std::size_t i = 0; i < 65; ++i)
    large[i] = {static_cast<std::uint32_t>(i * 3), 3, 0, 1};
  // Memoized successes and failures must remain usable after an additional range falls back.
  for (std::size_t i = 65; i < large.size(); ++i)
    large[i] = i % 2 ? large[0] : large[1];
  calls = 0;
  Require(!PrepareMeshResidencyBindings(draw, bindings, stats, retain) && calls == 64 &&
              bindings[0] == 7 && bindings[1] == UINT8_MAX && bindings[64] == UINT8_MAX &&
              bindings[4095] == 7 && bindings[4094] == UINT8_MAX,
          "distinct-range cap lost partial reuse, failed-range memo or bounded native work");
}
void CheckPages() {
  MeshPages<std::vector<std::byte>> cache;
  SceneGeometryResidencyDiagnostics stats;
  auto allocate = [](auto &page, std::size_t capacity) {
    page.resize(capacity);
    return capacity;
  };
  auto write = [](auto &page, std::size_t offset, const auto &key) {
    if (offset % 16 || offset + key.Bytes() > page.size())
      return false;
    std::memcpy(page.data() + offset, key.Data(), key.Bytes());
    return true;
  };
  std::vector<SceneVertex> vertices(350);
  std::array<std::uint16_t, 3> indices{0, 1, 2};
  auto admit = [&](unsigned n) {
    vertices.front().uv[0] = float(n);
    return cache.Retain({vertices, indices, 0, n}, stats, true, allocate, write,
                        [] { return true; });
  };
  // Retire the oldest 16 KiB slice. Admission cannot write into it before retirement.
  Require(admit(0) == 0, "initial mesh page");
  vertices.resize(3);
  for (unsigned i = 1; i < 64; ++i)
    Require(admit(i) == i, "shared page slot");
  Require(!admit(64), "leased geometry retired");
  cache.BeginFrame(true, [] { return true; }, write);
  Require(admit(64) == 0 && stats.nativeAllocationBytes == 65536 && stats.evictions == 1,
          "page double charged");
  cache.BeginFrame(true, [] { return false; }, write);
  SurfaceMemoryProfile before{};
  cache.Describe(before);
  Require(before.meshBusySkips == 1 && before.meshMoves == 0 && before.meshPages.size() == 1 &&
              before.meshPages[0].freeBytes > before.meshPages[0].largestGap,
          "busy mesh compaction");
  SurfaceMemoryProfile after{};
  // A preempted frame may legitimately exceed the 200 us compaction budget.
  for (unsigned frame = 0; frame < 8; ++frame) {
    cache.BeginFrame(true, [] { return true; }, write);
    after = {};
    cache.Describe(after);
    if (after.meshMoves || after.meshBudgetSkips == before.meshBudgetSkips)
      break;
  }
  const auto &moved = cache.At(1);
  Require(after.meshMoves == 1 && moved.resource.offset == 0 &&
              std::memcmp(moved.resource.page->resource.data(), moved.key.Data(),
                          moved.key.Bytes()) == 0 &&
              after.meshPages[0].freeBytes == before.meshPages[0].freeBytes,
          "mesh relocation corrupted content");
  cache.Clear(stats);
  Require(!stats.nativeAllocationBytes && !stats.retainedCpuBytes, "shared page leaked");
}
void Run() {
  std::array<SceneVertex, 6> vertices{};
  vertices[1].position[0] = vertices[4].position[0] = 1;
  vertices[2].position[1] = vertices[5].position[1] = 1;
  std::array<std::uint16_t, 6> indices{0, 1, 2, 3, 4, 5};
  SceneDrawData draw{vertices, indices};
  const auto first = MeshGeometryView::From(draw, {0, 3, 0, 1});
  const auto shifted = MeshGeometryView::From(draw, {3, 3, 0, 1});
  Require(first && shifted, "canonical fixture rejected");
  auto key = MeshGeometryKey::Capture(*first);
  Require(key && key.Matches(*shifted) && key.VertexBytes() == 3 * sizeof(SceneVertex),
          "combined-layout offset became mesh identity");
  vertices[3].uv[0] = 0.25F;
  auto changed = *MeshGeometryView::From(draw, {3, 3, 0, 1});
  changed.fingerprint = first->fingerprint;
  Require(!key.Matches(changed), "fingerprint collision authorized changed vertex content");
  vertices[3].uv[0] = 0;
  indices[4] = 5;
  changed = *MeshGeometryView::From(draw, {3, 3, 0, 1});
  changed.fingerprint = first->fingerprint;
  Require(!key.Matches(changed), "fingerprint collision authorized changed index content");
  indices[4] = 4;
  vertices[3].uv[0] = 0;
  vertices[0].normal[0] = 1;
  Require(key.Matches(*shifted), "owning key borrowed subsequently modified source data");
  indices[5] = 99;
  Require(!MeshGeometryView::From(draw, {3, 3, 0, 1}) &&
              !MeshGeometryView::From(draw, {6, 3, 0, 1}) && !MeshGeometryKey::Capture({}),
          "invalid range or unbounded/empty content accepted");
  indices[5] = 5;
  vertices[3].uv[0] = 0;

  Cache cache;
  SceneGeometryResidencyDiagnostics stats;
  const auto admit = [&](unsigned id, std::size_t bytes) {
    vertices[0].uv[0] = static_cast<float>(id);
    const auto view = *MeshGeometryView::From(draw, {0, 3, 0, 1});
    auto candidate = MeshGeometryKey::Capture(view);
    const auto plan = cache.Plan(bytes);
    Require(plan.has_value(), "available cache admission failed");
    cache.Commit(*plan, std::move(candidate), Resource(new int(id)), bytes, stats);
    return plan->slot;
  };
  constexpr auto large = Cache::kCandidateBudget;
  std::array<std::size_t, 4> slots{};
  for (unsigned i = 0; i < slots.size(); ++i)
    slots[i] = admit(i, large);
  const auto ownedBytes = stats.retainedCpuBytes;
  Require(stats.nativeAllocationBytes == Cache::kBudget && !cache.Plan(large) &&
              !cache.Plan(large + 1) && !cache.Plan(0),
          "admission exceeded budget or evicted a current unsubmitted lease");
  cache.BeginFrame();
  vertices[0].uv[0] = 0;
  const auto view = *MeshGeometryView::From(draw, {0, 3, 0, 1});
  Require(cache.Find(view, stats) == slots[0], "retained content was not reusable next frame");
  const auto plan = cache.Plan(large);
  Require(plan && plan->retire.count() == 1 && plan->retire[slots[1]] && !plan->retire[slots[0]] &&
              Destroy::released == 0,
          "LRU planning retired resources before completion or ignored a new lease");
  // Abandoning a staged allocation/failing completion must not publish the plan.
  Require(cache.At(slots[1]).resource && stats.evictions == 0 &&
              stats.retainedCpuBytes == ownedBytes && stats.nativeAllocationBytes == Cache::kBudget,
          "abandoned plan mutated resident ownership/accounting");
  admit(4, large);
  vertices[0].uv[0] = 0;
  Require(Destroy::released == 1 && stats.evictions == 1 &&
              stats.nativeAllocationBytes == Cache::kBudget &&
              stats.retainedCpuBytes == ownedBytes && cache.Find(view, stats) == slots[0],
          "completed eviction lost protected content or inflated accounting");
  cache.Clear(stats);
  Require(Destroy::released == 5 && stats.retainedCpuBytes == 0 &&
              stats.nativeAllocationBytes == 0 && stats.uploads == 5,
          "teardown retained resource/key ownership or reset cumulative counters");
  cache.Clear(stats);
  Require(Destroy::released == 5, "idempotent teardown released resources twice");

  for (unsigned i = 0; i < Cache::kEntries; ++i)
    admit(i, 4096);
  Require(!cache.Plan(4096), "entry cap evicted a current draw lease");
  cache.BeginFrame();
  Require(cache.Plan(4096).has_value(), "entry cap never became reusable after completion");
  cache.Clear(stats);
  Require(Destroy::released == 69 && stats.retainedCpuBytes == 0 &&
              stats.nativeAllocationBytes == 0,
          "entry-cap teardown retained ownership");
}
} // namespace
int main() {
  try {
    Run();
    CheckBindings();
    CheckPages();
    CheckTexturePages();
    CheckSparseAtlas();
    CheckSparseLayers();
    std::cout << "Canonical mesh residency, budget and lease contracts passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
