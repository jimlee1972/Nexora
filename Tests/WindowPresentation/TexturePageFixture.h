#pragma once
#include "Nexora/Presentation/Surface.h"
#include <array>
#include <vector>

namespace Nexora::Presentation::test {
// Fill several native pages, retire all but the first and last allocations,
// and sample the survivor across slot reuse without uploading it again.
inline bool TexturePagePixels(ISurface &surface, unsigned width, unsigned height,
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
} // namespace Nexora::Presentation::test
