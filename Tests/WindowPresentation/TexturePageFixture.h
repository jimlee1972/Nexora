#pragma once
#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <array>
#include <vector>

namespace Nexora::Presentation::test {
// Fill several native pages, retire all but the first and last allocations,
// and sample the survivor across slot reuse without uploading it again.
template <class Surface>
bool TexturePagePixels(Surface &surface, unsigned width, unsigned height,
                       bool requirePacking = false) {
  constexpr unsigned side = 128;
  constexpr std::uint64_t base = 46001;
  std::array<UiTextureUpload, 12> uploads{};
  std::vector<std::byte> red(side * side * 4), green(red.size());
  for (std::size_t i = 0; i < red.size(); i += 4) {
    red[i] = green[i + 1] = red[i + 3] = green[i + 3] = std::byte{255};
  }
  for (unsigned i = 0; i < uploads.size(); ++i)
    uploads[i] = {base + i, side, side, side * 4, i + 1 == uploads.size() ? green : red,
                  true,     true};
  const auto w = static_cast<float>(width), h = static_cast<float>(height);
  const std::array<UiVertex, 4> vertices{{{{0, 0}, {0, 0}, UINT32_MAX},
                                          {{w, 0}, {1, 0}, UINT32_MAX},
                                          {{w, h}, {1, 1}, UINT32_MAX},
                                          {{0, h}, {0, 1}, UINT32_MAX}}};
  const std::array<std::uint16_t, 6> indices{0, 1, 2, 0, 2, 3};
  const std::array commands{UiDrawCommand{0, 0, width, height, uploads.back().textureId, 6, 0, 0}};
  UiDrawData packet{vertices, std::as_bytes(std::span(indices)), commands, uploads};
  const auto before = surface.ProfileGpuMemory();
  std::uint64_t firstMoves{};
  bool pooled{};
  for (unsigned frame = 0; frame < 10; ++frame) {
    if (surface.Acquire() != SurfaceStatus::Ready ||
        surface.RenderUi(packet) != SurfaceStatus::Ready)
      return false;
    auto pixels = surface.PresentRgba8();
    const auto center = (std::size_t(height / 2) * width + width / 2) * 4;
    if (pixels.size() != std::size_t(width) * height * 4 ||
        std::to_integer<unsigned>(pixels[center + 1]) < 240 ||
        std::to_integer<unsigned>(pixels[center]) > 16)
      return false;
    if (!frame) {
      packet.textureUploads = {};
      const auto full = surface.ProfileGpuMemory();
      firstMoves = full.textureMoves;
      pooled = full.texturePages.size() >= before.texturePages.size() + 2;
      if (requirePacking && !pooled)
        return false;
      std::array<std::uint64_t, 10> removed{};
      for (unsigned i = 0; i < removed.size(); ++i)
        removed[i] = base + i + 1;
      if (surface.ReleaseSpriteTextures(removed) != SurfaceStatus::Ready)
        return false;
    }
  }
  const auto packed = surface.ProfileGpuMemory();
  const std::array retained{base, uploads.back().textureId};
  return (!pooled || packed.textureMoves > firstMoves) &&
         surface.ReleaseSpriteTextures(retained) == SurfaceStatus::Ready;
}

// Sample distant pieces of one immutable source and exhaust its initial
// spare tiles. An unsupported driver must produce the same pixels with a
// single dense upload. Also exercise queued reads before page recycling.
template <class Surface>
bool SparseAtlasPixels(Surface &surface, unsigned width, unsigned height,
                       bool requireSparseIfSupported = false, bool keepQueued = false) {
  constexpr unsigned side = 1024;
  constexpr std::uint64_t id = (1ULL << 62) + 47101;
  std::vector<std::byte> rgba(side * side * 4);
  for (unsigned y = 0; y < side; ++y)
    for (unsigned x = 0; x < side; ++x) {
      auto *p = rgba.data() + 4 * (y * side + x);
      p[(x / 256 + (y >= 512 ? 1 : 0)) % 3] = p[3] = std::byte{255};
    }
  const UiTextureUpload upload{id, side, side, side * 4, rgba, true, true, 1, 1};
  std::array<UiVertex, 8> vertices{};
  const std::array<std::uint16_t, 12> indices{0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
  const std::array commands{UiDrawCommand{0, 0, width, height, id, 12, 0, 0}};
  UiDrawData packet{vertices, std::as_bytes(std::span(indices)), commands, std::span(&upload, 1)};
  const auto before = surface.Diagnostics();
  if (!before.sparseAtlases.enabled)
    return false;
  bool sparse{};
  for (unsigned frame = 0; frame < 8; ++frame) {
    const auto col = frame % 4;
    for (unsigned half = 0; half < 2; ++half) {
      const float x = float(col * 256 + 32) / side, y = float(half * 768 + 32) / side;
      for (unsigned corner = 0; corner < 4; ++corner) {
        const bool right = corner == 1 || corner == 2, bottom = corner >= 2;
        auto &v = vertices[half * 4 + corner];
        v = {{(float(half) + right) * width * .5f, bottom ? float(height) : 0.f},
             {x + (right ? 8.f / side : 0), y + (bottom ? 8.f / side : 0)},
             UINT32_MAX};
        if (frame == 6)
          v.uv[0] = right ? 0.55f : 0.03f;
        if (frame == 7) {
          v.uv[0] = right ? 1.f : 0.f;
          v.uv[1] = bottom ? 1.f : 0.f;
        }
      }
    }
    if (surface.Acquire() != SurfaceStatus::Ready ||
        surface.RenderUi(packet) != SurfaceStatus::Ready)
      return false;
    packet.textureUploads = {};
    if (!frame)
      std::fill(rgba.begin(), rgba.end(), std::byte{});
    const auto observed = surface.Diagnostics();
    if (const auto &coverage = observed.gpuTiming.copyOverlap) {
      if (!coverage->graphicsSamples || !coverage->copySamples ||
          coverage->graphicsSamples + coverage->copySamples > 32 ||
          !(coverage->copyMilliseconds > 0 && coverage->graphicsMilliseconds > 0 &&
            coverage->overlapMilliseconds >= 0 &&
            coverage->overlapMilliseconds <= coverage->copyMilliseconds &&
            coverage->overlapMilliseconds <= coverage->graphicsMilliseconds &&
            coverage->concurrentCopyPercent >= 0 && coverage->concurrentCopyPercent <= 100))
        return false;
    }
    const auto &stats = observed.sparseAtlases;
    if (stats.tileProbeHits > stats.tileProbes || stats.frameMaps > stats.tileMaps ||
        stats.tileMaps - stats.frameMaps > stats.visibilitySamples ||
        stats.mapTiles < stats.tileMaps || stats.mapTiles > 256 * stats.tileMaps ||
        stats.mapTiles > stats.tileProbes ||
        stats.tileProbes - stats.mapTiles >
            stats.visibilitySamples - (stats.tileMaps - stats.frameMaps) ||
        (stats.tileProbes > before.sparseAtlases.tileProbes &&
         stats.tileProbeHits == before.sparseAtlases.tileProbeHits))
      return false;
    if (stats.visibleDraws > stats.visibilitySamples ||
        (stats.visibilitySamples > before.sparseAtlases.visibilitySamples &&
         stats.visibleDraws == before.sparseAtlases.visibleDraws))
      return false;
    const auto batches = stats.creations + stats.updates + stats.replacements;
    if (stats.copyQueueBatches > batches || stats.copyQueueBytes > stats.uploadedBytes ||
        bool(stats.copyQueueBatches) != bool(stats.copyQueueBytes) ||
        (stats.copyQueueBatches == batches) != (stats.copyQueueBytes == stats.uploadedBytes))
      return false;
    if (!frame) {
      sparse = stats.creations > before.sparseAtlases.creations;
      if ((!sparse && ((requireSparseIfSupported && stats.supported) ||
                       stats.denseFallbacks <= before.sparseAtlases.denseFallbacks)) ||
          (sparse && (stats.mappedTiles < 2 || stats.backingBytes >= stats.sourceBytes ||
                      stats.backingBytes > observed.gpuMemory.resourceBytes)))
        return false;
    }
    if (frame < 6 && observed.nativeUiTextureUploads != before.nativeUiTextureUploads + 1)
      return false;
    if (sparse && frame == 5 &&
        (stats.updates < before.sparseAtlases.updates + 4 ||
         stats.recycledTiles <= before.sparseAtlases.recycledTiles ||
         stats.uploadedBytes - before.sparseAtlases.uploadedBytes >= rgba.size()))
      return false;
    if (sparse && frame == 6 &&
        (stats.extensions + stats.replacements !=
             before.sparseAtlases.extensions + before.sparseAtlases.replacements + 1 ||
         stats.atlases != before.sparseAtlases.atlases + 1 ||
         stats.backingBytes >= stats.sourceBytes ||
         observed.nativeUiTextureUploads != before.nativeUiTextureUploads + 1 + stats.replacements -
                                                before.sparseAtlases.replacements))
      return false;
    if (frame == 7 && (stats.atlases != before.sparseAtlases.atlases ||
                       stats.sourceBytes != before.sparseAtlases.sourceBytes ||
                       stats.denseFallbacks <= before.sparseAtlases.denseFallbacks))
      return false;
    // Let the soak exercise device replacement with mappings, staging and
    // the last draw still owned by the previous device.
    if (keepQueued && frame == 6)
      return surface.Present() == SurfaceStatus::Ready;
    if (frame == 1 || frame == 2) {
      if (surface.Present() != SurfaceStatus::Ready)
        return false;
      continue;
    }
    auto pixels = surface.PresentRgba8();
    if (pixels.size() != std::size_t(width) * height * 4)
      return false;
    for (unsigned half = 0; half < 2; ++half) {
      const auto offset = 4 * (std::size_t(frame == 7 ? height / 4 : height / 2) * width +
                               half * width / 2 + (frame == 7 ? width / 16 : width / 4));
      const auto expected = frame == 7 ? 0U : frame == 6 ? 1U + half : (col + half) % 3;
      for (unsigned channel = 0; channel < 3; ++channel) {
        const auto value = std::to_integer<unsigned>(pixels[offset + channel]);
        if (channel == expected ? value < 240 : value > 16)
          return false;
      }
    }
  }
  return surface.ReleaseSpriteTextures(std::span(&id, 1)) == SurfaceStatus::Ready;
}
} // namespace Nexora::Presentation::test
