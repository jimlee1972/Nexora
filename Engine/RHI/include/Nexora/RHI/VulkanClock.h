#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>

namespace nexora::rhi::detail {
// Vulkan guarantees that device timestamp queries from different submissions
// share a time domain only when a calibrated timestamps extension is enabled.
// Match the strings as well on SDKs predating the KHR spelling.
inline const char *VulkanClockExtension(const auto &extensions) noexcept {
  constexpr const char *khr = "VK_KHR_calibrated_timestamps";
  constexpr const char *ext = "VK_EXT_calibrated_timestamps";
  bool available = false;
  for (const auto &extension : extensions) {
    if (std::strcmp(extension.extensionName, khr) == 0)
      return khr;
    available |= std::strcmp(extension.extensionName, ext) == 0;
  }
  return available ? ext : nullptr;
}

// Both queues observe the calibrated device time domain. Mask to their common
// width before subtracting ticks. Host brackets disambiguate wraps, but never
// supply GPU durations or offsets. Out-of-order completions can precede zero.
class VulkanClock {
  using Time = std::chrono::steady_clock::time_point;
  Time earliest_{}, latest_{};
  std::uint64_t anchor_{};
  unsigned bits_{};
  double period_{}, position_{};
  static double Milliseconds(Time a, Time b) noexcept {
    return std::chrono::duration<double, std::milli>(b - a).count();
  }

public:
  struct Starts {
    std::optional<double> graphics, compute;
    bool reset{};
  };
  Starts Align(unsigned graphicsBits, unsigned computeBits, double period, Time submitted,
               Time completed, std::optional<std::uint64_t> graphics,
               std::optional<std::uint64_t> compute) noexcept {
    const unsigned bits = (std::min)(graphicsBits, computeBits);
    const double quantum = period / 1e6;
    const double wall = Milliseconds(submitted, completed);
    const auto invalid = [&] {
      *this = {};
      return Starts{{}, {}, true};
    };
    if (bits < 2 || graphicsBits > 64 || computeBits > 64 || !std::isfinite(quantum) ||
        quantum <= 0 || wall < 0)
      return invalid();
    const auto half = std::uint64_t{1} << (bits - 1);
    const auto mask = half + (half - 1);
    const double bound = static_cast<double>(half) * quantum;
    if (!std::isfinite(bound) || wall + quantum >= bound)
      return invalid();
    if (!graphics && !compute)
      return {};
    auto delta = [&](std::uint64_t from, std::uint64_t to) {
      const auto forward = (to - from) & mask;
      return forward < half ? static_cast<double>(forward) * quantum
                            : -static_cast<double>((from - to) & mask) * quantum;
    };
    const auto tick = graphics ? *graphics : *compute;
    const double separation = compute ? delta(tick, *compute) : 0.;
    if (std::abs(separation) > wall + quantum)
      return invalid();
    Starts result;
    if (bits_) {
      const auto forward = Milliseconds(earliest_, completed);
      const auto backward = Milliseconds(submitted, latest_);
      const double step = delta(anchor_, tick);
      if (bits_ != bits || period_ != period || (std::max)(forward, backward) + quantum >= bound ||
          step > forward + quantum || -step > backward + quantum) {
        // A long pause, discontinuity or clock change starts a fresh window.
        result.reset = true;
        position_ = 0;
      } else
        position_ += step;
    }
    bits_ = bits;
    period_ = period;
    earliest_ = submitted;
    latest_ = completed;
    anchor_ = tick;
    if (graphics)
      result.graphics = position_;
    if (compute)
      result.compute = position_ + separation;
    return result;
  }
};
} // namespace nexora::rhi::detail
