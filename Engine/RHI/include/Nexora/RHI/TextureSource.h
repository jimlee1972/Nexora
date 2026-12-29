#pragma once
#include "Nexora/RHI/Device.h"
#include <array>

namespace nexora::rhi {
enum class TextureEncoding { Raw, BC1, BC3 };

namespace detail {
inline void CheckBlocks(const TextureDescriptor &d, TextureEncoding encoding, std::size_t bytes) {
  if ((encoding != TextureEncoding::BC1 && encoding != TextureEncoding::BC3) ||
      (d.format != TextureFormat::Rgba8Unorm && d.format != TextureFormat::Bgra8Unorm) ||
      !d.width || !d.height || d.width > UINT32_MAX / 4 ||
      std::uint64_t(d.width) * 4 * d.height > SIZE_MAX ||
      std::uint64_t((d.width - 1) / 4 + 1) * ((d.height - 1) / 4 + 1) *
              (encoding == TextureEncoding::BC1 ? 8 : 16) !=
          bytes)
    throw std::invalid_argument("invalid compressed color payload");
}

// Decode little-endian blocks one level at a time. Edge blocks include padding texels.
inline std::vector<std::byte> ExpandBlocks(const TextureDescriptor &d, TextureEncoding encoding,
                                           std::span<const std::byte> blocks) {
  CheckBlocks(d, encoding, blocks.size());
  const bool bc3 = encoding == TextureEncoding::BC3;
  std::vector<std::byte> result(std::size_t(d.width) * 4 * d.height);
  using Color = std::array<unsigned, 4>;
  const auto rgb = [](unsigned value) {
    const auto r = value >> 11, g = (value >> 5) & 63, b = value & 31;
    return Color{(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255};
  };
  for (std::uint64_t y = 0; y < d.height; y += 4)
    for (std::uint64_t x = 0; x < d.width; x += 4) {
      const auto take = [&](unsigned count) {
        std::uint64_t value{};
        for (unsigned i = 0; i < count; ++i)
          value |= std::to_integer<std::uint64_t>(blocks[i]) << (8 * i);
        blocks = blocks.subspan(count);
        return value;
      };
      std::array<unsigned, 8> alpha{};
      std::uint64_t alphaBits{};
      if (bc3) {
        alpha[0] = static_cast<unsigned>(take(1));
        alpha[1] = static_cast<unsigned>(take(1));
        alphaBits = take(6);
        const unsigned n = alpha[0] > alpha[1] ? 7 : 5;
        alpha[7] = 255;
        for (unsigned i = 1; i < n; ++i)
          alpha[i + 1] = ((n - i) * alpha[0] + i * alpha[1]) / n;
      }
      const unsigned a = static_cast<unsigned>(take(2)), b = static_cast<unsigned>(take(2));
      auto indices = take(4);
      std::array<Color, 4> colors{rgb(a), rgb(b), {}, {}};
      const unsigned n = bc3 || a > b ? 3 : 2;
      for (unsigned i = 1; i < n; ++i)
        for (unsigned c = 0; c < 4; ++c)
          colors[i + 1][c] = ((n - i) * colors[0][c] + i * colors[1][c]) / n;
      for (unsigned i = 0; i < 16; ++i) {
        const auto px = x + i % 4, py = y + i / 4;
        if (px >= d.width || py >= d.height)
          continue;
        auto color = colors[(indices >> (2 * i)) & 3];
        if (bc3)
          color[3] = alpha[(alphaBits >> (3 * i)) & 7];
        for (unsigned c = 0; c < 4; ++c)
          result[(py * d.width + px) * 4 + c] = static_cast<std::byte>(color[c]);
      }
    }
  return result;
}
} // namespace detail
} // namespace nexora::rhi
