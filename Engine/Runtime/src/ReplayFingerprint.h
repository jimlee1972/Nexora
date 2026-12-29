#pragma once
#include <bit>
#include <cstdint>

namespace nexora::runtime::detail {
// Stable replay diagnostics. Mix individual fields, never object padding or addresses.
struct ReplayFingerprint {
  std::uint64_t value{14695981039346656037ULL};
  void Add(std::uint64_t word) noexcept {
    for (unsigned i = 0; i != 8; ++i) {
      value = (value ^ (word & 255)) * 1099511628211ULL;
      word >>= 8;
    }
  }
  void Scalar(float v) noexcept { Add(std::bit_cast<std::uint32_t>(v)); }
  void Scalar(double v) noexcept { Add(std::bit_cast<std::uint64_t>(v)); }
};
} // namespace nexora::runtime::detail
