#pragma once
#include "Nexora/RHI/SampledUpload.h"
#include <algorithm>
#include <vector>

namespace nexora::rhi {
// Borrowed, single-image, complete 2D UNORM mip chains. No transcoding.
struct BlockTexture {
  std::uint32_t width{}, height{};
  TextureEncoding encoding{};
  std::vector<std::span<const std::byte>> levels;
  static BlockTexture Parse(std::span<const std::byte> file) {
    auto check = [](bool valid) {
      if (!valid)
        throw std::invalid_argument("invalid or unsupported DDS/KTX2 texture");
    };
    auto read = [&](std::size_t offset, unsigned bytes = 4) {
      check(offset <= file.size() && bytes <= file.size() - offset);
      std::uint64_t value{};
      for (unsigned i = 0; i < bytes; ++i)
        value |= std::to_integer<std::uint64_t>(file[offset + i]) << (i * 8);
      return value;
    };
    auto word = [&](auto at) { return static_cast<std::uint32_t>(read(at)); };
    BlockTexture result;
    const bool dds = word(0) == 0x20534444;
    std::size_t cursor = 128;
    unsigned count{};
    std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
    auto add = [&](std::uint64_t start, std::uint64_t size) {
      check(start <= file.size() && size <= file.size() - start);
      for (auto [a, b] : ranges)
        check(start >= b || start + size <= a);
      if (size)
        ranges.emplace_back(start, start + size);
    };
    if (dds) {
      check(file.size() >= 128 && word(4) == 124 && word(76) == 32 && (word(80) & 4) &&
            !word(112) && word(24) <= 1);
      result.width = word(16);
      result.height = word(12);
      count = (std::max)(1U, word(28));
      auto code = word(84);
      if (code == 0x30315844) {
        check(file.size() >= 148 && word(132) == 3 && !(word(136) & 4) && word(140) == 1);
        cursor = 148;
        check(word(128) == 71 || word(128) == 77);
        code = word(128) == 71 ? 0x31545844 : 0x35545844;
      }
      check(code == 0x31545844 || code == 0x35545844);
      result.encoding = code == 0x31545844 ? TextureEncoding::BC1 : TextureEncoding::BC3;
    } else {
      check(file.size() >= 80 && read(0, 8) == 0xbb30322058544babULL && word(8) == 0x0a1a0a0d);
      check((word(12) == 133 || word(12) == 137) && word(16) == 1 && !word(28) && !word(32) &&
            word(36) == 1 && !word(44) && !read(64, 8) && !read(72, 8));
      result.width = word(20);
      result.height = word(24);
      count = word(40);
      result.encoding = word(12) == 133 ? TextureEncoding::BC1 : TextureEncoding::BC3;
      add(0, 80 + 24ULL * count);
      add(word(48), word(52));
      check(word(52) >= 28 && word(word(48)) == word(52));
      if (word(60))
        add(word(56), word(60));
    }
    auto w = result.width, h = result.height;
    check(w && h && w <= 16384 && h <= 16384 && count && count <= 15);
    const auto block = result.encoding == TextureEncoding::BC1 ? 8U : 16U;
    for (unsigned level = 0; level < count; ++level) {
      check(w != 0);
      const auto bytes = std::size_t((w + 3) / 4) * ((h + 3) / 4) * block;
      if (!dds) {
        const auto index = 80 + 24 * level;
        const auto offset = read(index, 8);
        check(offset % block == 0 && read(index + 8, 8) == bytes && read(index + 16, 8) == bytes);
        add(offset, bytes);
        cursor = static_cast<std::size_t>(offset);
      }
      check(cursor <= file.size() && bytes <= file.size() - cursor);
      result.levels.push_back(file.subspan(cursor, bytes));
      cursor += bytes;
      if (w == 1 && h == 1)
        w = 0;
      else {
        w = (std::max)(1U, w / 2);
        h = (std::max)(1U, h / 2);
      }
    }
    check(!w && (!dds || cursor == file.size()));
    return result;
  }
};
} // namespace nexora::rhi
