#pragma once
#include "Nexora/RHI/Types.h"
#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>

namespace nexora::rhi {
enum class TextureEncoding { Raw, BC1, BC3 };
// Texels in the finest exposed mip. Empty means full coverage. Coarser levels
// stay resident for filtering and fallback. Coordinates use a clamped address mode.
struct SampledRegion {
  std::uint32_t x{}, y{}, width{}, height{};
  bool operator==(const SampledRegion &) const = default;
  bool Full() const { return *this == SampledRegion{}; }
  void Validate(std::uint32_t w, std::uint32_t h) const {
    if (!Full() && (!width || !height || x >= w || y >= h || width > w - x || height > h - y))
      throw std::invalid_argument("invalid sampled region");
  }
};
struct SampledUpload {
  struct Pages {
    unsigned width{}, height{}, capacity{};
  };
  Pages *reserve{};
  unsigned patch{};        // One-based spare page index. Zero initializes the mip chain.
  SampledRegion release{}; // Old virtual address of a recycled patch page.
  SampledRegion region{};
  bool SparseRequested() const { return base || !region.Full(); }
  SampledRegion Coverage(unsigned i, unsigned tileWidth, unsigned tileHeight) const {
    const auto &level = levels.at(i);
    if (!tileWidth || !tileHeight || tileWidth > 65536 || tileHeight > 65536)
      throw std::invalid_argument("invalid tile dimensions");
    if (patch)
      return region;
    if (i || region.Full())
      return {0, 0, level.width, level.height};
    // Include one filtering texel on each side before rounding out to tile edges.
    const auto left = (region.x ? region.x - 1 : 0) / tileWidth * tileWidth;
    const auto top = (region.y ? region.y - 1 : 0) / tileHeight * tileHeight;
    const auto right =
        (std::min)(level.width, (region.x + region.width + tileWidth) / tileWidth * tileWidth);
    const auto bottom =
        (std::min)(level.height, (region.y + region.height + tileHeight) / tileHeight * tileHeight);
    return {left, top, right - left, bottom - top};
  }
  struct Level {
    std::span<const std::byte> bytes;
    std::uint32_t width{}, height{}, pitch{}, rows{};
  };
  struct PatchLayout {
    unsigned pitch{}, rows{}, offset{};
  };
  PatchLayout Patch() const {
    const auto &level = levels[0];
    const unsigned block = encoding == TextureEncoding::Raw ? 1u : 4u;
    const auto unit = level.pitch / ((level.width + block - 1) / block);
    return {((region.width + block - 1) / block) * unit, (region.height + block - 1) / block,
            (region.y / block) * level.pitch + (region.x / block) * unit};
  }
  TextureDescriptor descriptor;
  TextureEncoding encoding;
  std::array<Level, 32> levels{};
  std::uint32_t count{}, base{}, virtualWidth{}, virtualHeight{};
  SampledUpload(const TextureDescriptor &d, TextureEncoding e,
                std::span<const std::span<const std::byte>> data, unsigned first = 0,
                unsigned width = 0, unsigned height = 0, SampledRegion area = {})
      : region(area), descriptor(d), encoding(e) {
    area.Validate(d.width, d.height);
    if (!first && !area.Full()) {
      virtualWidth = d.width;
      virtualHeight = d.height;
    }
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
