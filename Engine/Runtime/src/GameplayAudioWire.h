#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

namespace nexora::runtime::audio::detail {
// Always little endian. PCM uses a contiguous copy on supported native targets.
struct Writer {
  std::vector<std::byte> bytes;
  template <class T> void Put(T value) {
    auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
    if constexpr (std::endian::native == std::endian::big)
      std::ranges::reverse(bits);
    bytes.insert(bytes.end(), bits.begin(), bits.end());
  }
  void Pcm(std::span<const float> samples) {
    if constexpr (std::endian::native == std::endian::little) {
      auto bits = std::as_bytes(samples);
      bytes.insert(bytes.end(), bits.begin(), bits.end());
    } else {
      for (auto v : samples)
        Put(v);
    }
  }
};

struct Reader {
  std::span<const std::byte> bytes;
  template <class T> bool Get(T &value) {
    if (bytes.size() < sizeof(T))
      return false;
    std::array<std::byte, sizeof(T)> bits;
    std::memcpy(bits.data(), bytes.data(), sizeof(T));
    bytes = bytes.subspan(sizeof(T));
    if constexpr (std::endian::native == std::endian::big)
      std::ranges::reverse(bits);
    value = std::bit_cast<T>(bits);
    return true;
  }
  bool Pcm(std::vector<float> &samples, std::size_t count) {
    if (count > bytes.size() / sizeof(float))
      return false;
    samples.resize(count);
    if constexpr (std::endian::native == std::endian::little) {
      std::memcpy(samples.data(), bytes.data(), count * sizeof(float));
      bytes = bytes.subspan(count * sizeof(float));
    } else {
      for (auto &v : samples)
        if (!Get(v))
          return false;
    }
    return true;
  }
};
} // namespace nexora::runtime::audio::detail
