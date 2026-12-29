#pragma once
#include "Nexora/Foundation/CheckpointLimits.h"
#include <algorithm>
#include <array>
#include <istream>
#include <ostream>
#include <span>
#include <string>

namespace nexora::player::session_wire {
// The private pipe is text on Windows. Stream hex through a fixed buffer, with
// only one final newline, even if the header ends halfway through a chunk.
inline constexpr std::size_t kInlineBytes = 8u << 20;
inline constexpr std::size_t kMaxBytes =
    2 * foundation::kCheckpointSectionBytes + foundation::kCheckpointMixerBytes + 128;
inline constexpr std::size_t kChunkBytes = 64u << 10;

inline void WriteHex(std::ostream &out, std::span<const std::byte> data) {
  constexpr char digits[] = "0123456789abcdef";
  std::array<char, 2 * kChunkBytes> buffer;
  while (!data.empty() && out) {
    const auto n = (std::min)(kChunkBytes, data.size());
    for (std::size_t i = 0; i < n; ++i) {
      const auto b = std::to_integer<unsigned>(data[i]);
      buffer[2 * i] = digits[b >> 4];
      buffer[2 * i + 1] = digits[b & 15];
    }
    out.write(buffer.data(), static_cast<std::streamsize>(2 * n));
    data = data.subspan(n);
  }
}

inline bool ReadHex(std::istream &in, std::size_t bytes, std::string &output) {
  if (!bytes || bytes > kMaxBytes)
    return false;
  const auto digit = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return 16;
  };
  std::array<char, 2 * kChunkBytes> buffer;
  std::string result(bytes, '\0');
  for (std::size_t start = 0; start < bytes; start += kChunkBytes) {
    const auto n = (std::min)(kChunkBytes, bytes - start);
    if (!in.read(buffer.data(), static_cast<std::streamsize>(2 * n)))
      return false;
    for (std::size_t i = 0; i < n; ++i) {
      const auto hi = digit(buffer[2 * i]), lo = digit(buffer[2 * i + 1]);
      if (hi > 15 || lo > 15)
        return false;
      result[start + i] = static_cast<char>((hi << 4) | lo);
    }
  }
  if (in.get() != '\n')
    return false;
  output.swap(result);
  return true;
}
} // namespace nexora::player::session_wire
