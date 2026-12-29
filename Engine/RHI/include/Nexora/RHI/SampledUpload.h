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
  SampledRegion Coverage(unsigned w, unsigned h, unsigned tileWidth, unsigned tileHeight) const {
    if (!w || !h || w > 16384 || h > 16384 || !tileWidth || !tileHeight || tileWidth > 65536 ||
        tileHeight > 65536)
      throw std::invalid_argument("invalid tile dimensions");
    Validate(w, h);
    if (Full())
      return {0, 0, w, h};
    const auto left = (x ? x - 1 : 0) / tileWidth * tileWidth;
    const auto top = (y ? y - 1 : 0) / tileHeight * tileHeight;
    const auto right = (std::min)(w, (x + width + tileWidth) / tileWidth * tileWidth);
    const auto bottom = (std::min)(h, (y + height + tileHeight) / tileHeight * tileHeight);
    return {left, top, right - left, bottom - top};
  }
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
  static constexpr unsigned MaxPatches = 32;
  struct TilePatch {
    unsigned page{}; // One-based spare page index.
    SampledRegion region{}, release{};
  };
  // Borrowed through SubmitColor. The first patch is also exposed in the
  // legacy fields for backends implementing a single transfer per ticket.
  std::span<const TilePatch> patches{};
  unsigned patch{};
  SampledRegion release{};
  SampledRegion region{};
  bool SparseRequested() const { return base || !region.Full(); }
  unsigned CopyCount() const {
    return patches.empty() ? count : static_cast<unsigned>(patches.size());
  }
  unsigned Mip(unsigned i) const { return patch ? 0 : i; }
  bool Recycling() const {
    return std::ranges::any_of(patches, [](auto item) { return !item.release.Full(); });
  }
  void SetPatches(std::span<const TilePatch> batch, Pages pages) {
    if (batch.empty() || batch.size() > MaxPatches || !pages.width || !pages.height ||
        pages.width > 65536 || pages.height > 65536 || pages.capacity > 256)
      throw std::invalid_argument("invalid sparse patch batch");
    const auto &level = levels.front();
    auto validate = [&](SampledRegion box) {
      box.Validate(level.width, level.height);
      if (box.Full() || box.x % pages.width || box.y % pages.height ||
          box.width != (std::min)(pages.width, level.width - box.x) ||
          box.height != (std::min)(pages.height, level.height - box.y) ||
          (encoding != TextureEncoding::Raw && (box.x % 4 || box.y % 4)))
        throw std::invalid_argument("unaligned sparse patch");
    };
    for (std::size_t i = 0; i < batch.size(); ++i) {
      auto &item = batch[i];
      validate(item.region);
      if (!item.release.Full())
        validate(item.release);
      if (!item.page || item.page > pages.capacity || item.release == item.region)
        throw std::invalid_argument("invalid sparse patch page");
      for (auto previous : batch.first(i))
        if (previous.page == item.page || previous.region == item.region ||
            previous.region == item.release || previous.release == item.region ||
            (!item.release.Full() && previous.release == item.release))
          throw std::invalid_argument("conflicting sparse patches");
    }
    patches = batch;
    region = batch.front().region;
    release = batch.front().release;
    patch = batch.front().page;
    count = 1;
  }
  SampledRegion Coverage(unsigned i, unsigned tileWidth, unsigned tileHeight) const {
    const auto &level = levels.at(i);
    if (!tileWidth || !tileHeight || tileWidth > 65536 || tileHeight > 65536)
      throw std::invalid_argument("invalid tile dimensions");
    if (patch)
      return region;
    if (i || region.Full())
      return {0, 0, level.width, level.height};
    return region.Coverage(level.width, level.height, tileWidth, tileHeight);
  }
  struct Level {
    std::span<const std::byte> bytes;
    std::uint32_t width{}, height{}, pitch{}, rows{};
  };
  struct PatchLayout {
    unsigned pitch{}, rows{}, offset{}, stride{};
    std::span<const std::byte> bytes;
  };
  // For unsupported BC storage the source still describes the compressed
  // mip chain, but each staged patch can use an independently decoded tile.
  std::span<const std::span<const std::byte>> expanded{};
  PatchLayout Patch(unsigned index = 0) const {
    const auto &level = levels[0];
    const auto &box = patches.empty() ? region : patches[index].region;
    if (!expanded.empty())
      return {box.width * 4, box.height, 0, box.width * 4, expanded[index]};
    const unsigned block = encoding == TextureEncoding::Raw ? 1u : 4u;
    const auto unit = level.pitch / ((level.width + block - 1) / block);
    return {((box.width + block - 1) / block) * unit, (box.height + block - 1) / block,
            (box.y / block) * level.pitch + (box.x / block) * unit, level.pitch, level.bytes};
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
