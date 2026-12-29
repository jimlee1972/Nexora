#pragma once
#include "Nexora/RHI/Types.h"
#include <array>
#include <span>
#include <stdexcept>

namespace nexora::rhi {
enum class TextureEncoding { Raw, BC1, BC3 };
struct SampledUpload {
  struct Level {
    std::span<const std::byte> bytes;
    std::uint32_t width{}, height{}, pitch{}, rows{};
  };
  TextureDescriptor descriptor;
  TextureEncoding encoding;
  std::array<Level, 32> levels{};
  std::uint32_t count{}, base{}, virtualWidth{}, virtualHeight{};
  SampledUpload(const TextureDescriptor &d, TextureEncoding e,
                std::span<const std::span<const std::byte>> data, unsigned first = 0,
                unsigned width = 0, unsigned height = 0)
      : descriptor(d), encoding(e) {
    if (first) {
      if (first > 14 || width > 16384 || height > 16384 || !width || !height ||
          (!(width >> first) && !(height >> first)) ||
          d.width != ((width >> first) ? width >> first : 1U) ||
          d.height != ((height >> first) ? height >> first : 1U))
        throw std::invalid_argument("invalid sparse mip range");
      base = first;
      virtualWidth = width;
      virtualHeight = height;
    }
    const bool raw = e == TextureEncoding::Raw;
    if (!d.width || !d.height || d.width > 16384 || d.height > 16384 ||
        d.initial_state != ResourceState::ShaderRead || data.empty() ||
        (d.format != TextureFormat::Rgba8Unorm &&
         !(raw &&
           (d.format == TextureFormat::Bgra8Unorm || d.format == TextureFormat::Rgba16Float))) ||
        (!raw && e != TextureEncoding::BC1 && e != TextureEncoding::BC3))
      throw std::invalid_argument("invalid sampled texture");
    auto w = d.width, h = d.height;
    for (auto bytes : data) {
      if (!w)
        throw std::invalid_argument("extra mip level");
      const auto pitch = raw ? w * (d.format == TextureFormat::Rgba16Float ? 8U : 4U)
                             : (w + 3) / 4 * (e == TextureEncoding::BC1 ? 8U : 16U);
      const auto rows = raw ? h : (h + 3) / 4;
      if (bytes.size() != std::size_t(pitch) * rows)
        throw std::invalid_argument("invalid mip payload");
      levels[count++] = {bytes, w, h, pitch, rows};
      if (w == 1 && h == 1)
        w = 0;
      else {
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
      }
    }
    if (w)
      throw std::invalid_argument("missing mip tail");
  }
};
} // namespace nexora::rhi
