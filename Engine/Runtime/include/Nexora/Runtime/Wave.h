#pragma once
#include "Nexora/Runtime/Api.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
namespace nexora::runtime::audio {
inline constexpr std::size_t MaximumWaveBytes = 64U * 1024U * 1024U;
class WavePcmView;
[[nodiscard]] NEXORA_RUNTIME_API std::optional<WavePcmView>
InspectWave(std::span<const std::byte> bytes,
            std::size_t maximum_bytes = MaximumWaveBytes) noexcept;
// Borrowed immutable encoded storage; caller keeps bytes unchanged/alive while using this view.
class NEXORA_RUNTIME_API WavePcmView final {
public:
  [[nodiscard]] std::uint32_t SampleRate() const noexcept { return rate_; }
  [[nodiscard]] std::uint32_t Channels() const noexcept { return channels_; }
  [[nodiscard]] std::size_t Frames() const noexcept {
    return data_.size() / (sample_bytes_ * channels_);
  }
  [[nodiscard]] std::size_t DecodedBytes() const noexcept {
    return data_.size() / sample_bytes_ * sizeof(float);
  }
  // Copies finite samples, without normalization/resampling. Positive finite bound<=16.
  // Metadata preflight allocates nothing; this owning decode can throw allocation exceptions.
  [[nodiscard]] std::optional<std::vector<float>> CopySamples(float maximum_absolute = 1) const;

private:
  WavePcmView(std::span<const std::byte> data, std::uint32_t rate, std::uint32_t channels,
              std::uint32_t sample_bytes)
      : data_(data), rate_(rate), channels_(channels), sample_bytes_(sample_bytes) {}
  std::span<const std::byte> data_;
  std::uint32_t rate_{}, channels_{}, sample_bytes_{};
  friend NEXORA_RUNTIME_API std::optional<WavePcmView> InspectWave(std::span<const std::byte>,
                                                                   std::size_t) noexcept;
};
} // namespace nexora::runtime::audio
