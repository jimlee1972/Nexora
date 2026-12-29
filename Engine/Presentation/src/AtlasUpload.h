#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/TextureSource.h"

namespace Nexora::Presentation::detail {
inline std::size_t AtlasLevelBytes(unsigned w, unsigned h, unsigned block) {
  return block ? std::size_t((w + 3) / 4) * ((h + 3) / 4) * block : std::size_t(w) * h * 4;
}
// The source must have passed ValidLevels before decoding.
inline void ExpandAtlas(UiTextureUpload &item, std::vector<std::byte> &output) {
  using namespace nexora::rhi;
  const auto levels = item.ValidLevels();
  auto pixels = item.pixels;
  auto w = item.width, h = item.height;
  for (unsigned i = 0; i < levels; ++i) {
    auto n = AtlasLevelBytes(w, h, item.blockBytes);
    auto rgba = nexora::rhi::detail::ExpandBlocks(
        {w, h, TextureFormat::Rgba8Unorm, ResourceState::ShaderRead, "Atlas"},
        item.blockBytes == 8 ? TextureEncoding::BC1 : TextureEncoding::BC3, pixels.first(n));
    output.insert(output.end(), rgba.begin(), rgba.end());
    pixels = pixels.subspan(n);
    w = w > 1 ? w / 2 : 1;
    h = h > 1 ? h / 2 : 1;
  }
  item.pixels = output;
  item.rowPitch = item.width * 4;
  item.blockBytes = 0;
}
} // namespace Nexora::Presentation::detail
