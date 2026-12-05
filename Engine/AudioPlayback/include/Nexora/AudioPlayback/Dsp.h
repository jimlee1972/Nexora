#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <variant>
#if defined(NEXORA_AUDIO_PLAYBACK_STATIC)
#define NEXORA_AUDIO_PLAYBACK_API
#elif defined(_WIN32)
#if defined(NEXORA_AUDIO_PLAYBACK_EXPORTS)
#define NEXORA_AUDIO_PLAYBACK_API __declspec(dllexport)
#else
#define NEXORA_AUDIO_PLAYBACK_API __declspec(dllimport)
#endif
#else
#define NEXORA_AUDIO_PLAYBACK_API __attribute__((visibility("default")))
#endif
namespace nexora::runtime::audio {
struct DspGain final {
  float gain{1};
};
enum class DspFilterKind : std::uint8_t { LowPass, HighPass, PeakingEq };
struct DspFilter final {
  DspFilterKind kind{DspFilterKind::LowPass};
  float frequency{1000}, q{.70710678F}, gain_db{};
};
struct DspCompressor final {
  float threshold{.5F}, ratio{4}, attack_seconds{.01F}, release_seconds{.1F};
};
struct DspLimiter final {
  float threshold{1};
};
struct DspDelay final {
  std::uint32_t frames{4800};
  float wet{.5F}, feedback{.25F};
};
using DspNode = std::variant<DspGain, DspFilter, DspCompressor, DspLimiter, DspDelay>;
struct DspLimits final {
  std::size_t maximum_nodes{32}, maximum_delay_bytes{4U * 1024U * 1024U};
};
// Prepared owning serial stereo graph. All methods/destruction externally serialized; no reentry.
class NEXORA_AUDIO_PLAYBACK_API DspChain final {
public:
  static constexpr std::size_t MaximumNodes = 32, MaximumFrames = 4096,
                               MaximumDelayBytes = 16U * 1024U * 1024U;
  ~DspChain();
  DspChain(const DspChain &) = delete;
  DspChain &operator=(const DspChain &) = delete;
  [[nodiscard]] static std::unique_ptr<DspChain>
  Create(std::uint32_t sample_rate, std::span<const DspNode> nodes, DspLimits limits = {});
  // In-place interleaved stereo,1..4096 frames. Invalid/nonfinite input preserves data and state.
  // Valid processing has no allocation, locks or IO; final samples clip to [-1,1].
  bool Process(std::span<float> stereo) noexcept;
  void Reset() noexcept;
  [[nodiscard]] std::size_t NodeCount() const noexcept;
  [[nodiscard]] std::size_t DelayBytes() const noexcept;
  [[nodiscard]] std::uint32_t SampleRate() const noexcept;

private:
  struct Implementation;
  explicit DspChain(std::unique_ptr<Implementation> implementation);
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::audio
