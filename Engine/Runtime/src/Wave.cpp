#include "Nexora/Runtime/Wave.h"
#include <cmath>
#include <cstring>
#include <limits>
namespace nexora::runtime::audio {
namespace {
std::uint16_t U16(const std::byte *p) noexcept {
  return static_cast<std::uint16_t>(std::to_integer<unsigned>(p[0]) |
                                    (std::to_integer<unsigned>(p[1]) << 8));
}
std::uint32_t U32(const std::byte *p) noexcept {
  return U16(p) | (std::uint32_t(U16(p + 2)) << 16);
}
bool Tag(const std::byte *p, const char *s) noexcept { return std::memcmp(p, s, 4) == 0; }
} // namespace
std::optional<WavePcmView> InspectWave(std::span<const std::byte> bytes,
                                       std::size_t maximum) noexcept {
  if (maximum < 12 || maximum > MaximumWaveBytes || bytes.size() > maximum || bytes.size() < 12 ||
      !Tag(bytes.data(), "RIFF") || !Tag(bytes.data() + 8, "WAVE") ||
      U32(bytes.data() + 4) != bytes.size() - 8)
    return {};
  std::span<const std::byte> fmt, data;
  bool seen_fmt = false, seen_data = false;
  std::size_t offset = 12;
  while (offset < bytes.size()) {
    if (bytes.size() - offset < 8)
      return {};
    const auto size = U32(bytes.data() + offset + 4);
    if (size > bytes.size() - offset - 8)
      return {};
    const auto chunk = bytes.subspan(offset + 8, size);
    if (Tag(bytes.data() + offset, "fmt ")) {
      if (seen_fmt)
        return {};
      seen_fmt = true;
      fmt = chunk;
    }
    if (Tag(bytes.data() + offset, "data")) {
      if (seen_data)
        return {};
      seen_data = true;
      data = chunk;
    }
    offset += 8 + std::size_t(size);
    if (size & 1) {
      if (offset == bytes.size())
        return {};
      ++offset;
    }
  }
  if (fmt.size() < 16 || data.empty())
    return {};
  const auto format = U16(fmt.data()), channels = U16(fmt.data() + 2), bits = U16(fmt.data() + 14);
  const auto rate = U32(fmt.data() + 4);
  if ((channels != 1 && channels != 2) ||
      !((format == 1 && bits == 16) || (format == 3 && bits == 32)) || rate < 8000 || rate > 192000)
    return {};
  const auto alignment = std::uint32_t(channels * bits / 8);
  if (U16(fmt.data() + 12) != alignment || std::uint64_t(rate) * alignment != U32(fmt.data() + 8) ||
      data.size() % alignment)
    return {};
  return WavePcmView(data, rate, channels, bits / 8);
}
std::optional<std::vector<float>> WavePcmView::CopySamples(float maximum) const {
  static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
  if (!std::isfinite(maximum) || maximum <= 0 || maximum > 16)
    return {};
  std::vector<float> samples(data_.size() / sample_bytes_);
  for (std::size_t i = 0; i < samples.size(); ++i) {
    if (sample_bytes_ == 2) {
      const auto n = U16(data_.data() + i * 2);
      samples[i] = static_cast<float>(n >= 32768 ? int(n) - 65536 : n) / 32768.F;
    } else {
      const auto n = U32(data_.data() + i * 4);
      std::memcpy(&samples[i], &n, 4);
    }
    if (!std::isfinite(samples[i]) || samples[i] < -maximum || samples[i] > maximum)
      return {};
  }
  return samples;
}
} // namespace nexora::runtime::audio
