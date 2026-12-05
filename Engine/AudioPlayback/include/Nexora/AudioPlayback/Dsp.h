#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>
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
inline constexpr std::size_t MaximumDspImpulseFrames = 65536,
                             MaximumDspConvolutionBytes = 64U * 1024U * 1024U;
[[nodiscard]] NEXORA_AUDIO_PLAYBACK_API std::optional<std::size_t>
DspConvolutionPayloadBytes(std::size_t frames, std::uint32_t channels) noexcept;
struct DspConvolution final {
  std::uint32_t sample_rate{48000}, channels{1};
  std::vector<float> impulse; // Copied/prepared, mono or interleaved independent stereo.
  float wet{1};
};
using DspNode =
    std::variant<DspGain, DspFilter, DspCompressor, DspLimiter, DspDelay, DspConvolution>;
struct DspLimits final {
  std::size_t maximum_nodes{32}, maximum_delay_bytes{4U * 1024U * 1024U},
      maximum_convolution_bytes{16U * 1024U * 1024U};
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
  [[nodiscard]] std::size_t ConvolutionBytes() const noexcept;
  [[nodiscard]] std::uint32_t SampleRate() const noexcept;

private:
  struct Implementation;
  explicit DspChain(std::unique_ptr<Implementation> implementation);
  std::unique_ptr<Implementation> implementation_;
};
inline constexpr std::uint32_t DspGraphInput = 0, DspGraphOutput = UINT32_MAX;
inline constexpr std::size_t MaximumDspGraphEdges = 128,
                             MaximumDspGraphScratchBytes = (DspChain::MaximumNodes + 2) *
                                                           DspChain::MaximumFrames * 2 *
                                                           sizeof(double);
struct DspGraphNode final {
  std::uint32_t id{}; // Neither reserved input nor output; unique within this graph.
  DspNode processor{DspGain{}};
};
struct DspGraphEdge final {
  std::uint32_t from{}, to{};
  float gain{1}; // Signed routing gain, -16..16.
};
struct DspGraphLimits final {
  std::size_t maximum_nodes{DspChain::MaximumNodes}, maximum_edges{MaximumDspGraphEdges},
      maximum_delay_bytes{4U * 1024U * 1024U}, maximum_scratch_bytes{MaximumDspGraphScratchBytes},
      maximum_convolution_bytes{16U * 1024U * 1024U};
};
enum class DspParameter : std::uint8_t {
  NodeGain,
  Threshold,
  DelayWet,
  DelayFeedback,
  EdgeGain,
  ConvolutionWet
};
struct DspAutomationTarget final {
  std::uint32_t node{}, to{}; // Node ID; EdgeGain uses from=node/to, other parameters require to=0.
  DspParameter parameter{DspParameter::NodeGain};
  friend bool operator==(const DspAutomationTarget &, const DspAutomationTarget &) = default;
};
struct DspAutomationEvent final {
  std::uint32_t frame{}; // Relative to this Process/Pump interval.
  DspAutomationTarget target;
  float value{};
  std::uint32_t ramp_frames{}; // 0/1 step; N>1 reaches the target on its Nth processed sample.
};
inline constexpr std::size_t MaximumDspAutomationEvents = 256;
inline constexpr std::uint32_t MaximumDspRampFrames = 1048576;
struct DspGraphFootprint final {
  std::size_t delay_bytes{}, convolution_bytes{}, scratch_bytes{};
};
// Prepared owning DAG. No graph cycles, even through delay processors. One shared stereo
// input/output.
class NEXORA_AUDIO_PLAYBACK_API DspGraph final {
public:
  // Pure metadata/topology admission shared with Create; no allocation or preparation.
  [[nodiscard]] static std::optional<DspGraphFootprint>
  Inspect(std::uint32_t sample_rate, std::span<const DspGraphNode> nodes,
          std::span<const DspGraphEdge> edges, DspGraphLimits limits = {}) noexcept;
  ~DspGraph();
  DspGraph(const DspGraph &) = delete;
  DspGraph &operator=(const DspGraph &) = delete;
  [[nodiscard]] static std::unique_ptr<DspGraph> Create(std::uint32_t sample_rate,
                                                        std::span<const DspGraphNode> nodes,
                                                        std::span<const DspGraphEdge> edges,
                                                        DspGraphLimits limits = {});
  // Same finite, in-place1..4096 stereo admission as DspChain; no allocation/locks/IO.
  bool Process(std::span<float> stereo) noexcept;
  bool Process(std::span<float> stereo, std::span<const DspAutomationEvent> events) noexcept;
  [[nodiscard]] bool ValidateAutomation(std::uint32_t frames,
                                        std::span<const DspAutomationEvent> events) const noexcept;
  [[nodiscard]] std::optional<double> ParameterValue(DspAutomationTarget target) const noexcept;
  [[nodiscard]] std::size_t ActiveRamps() const noexcept;
  void CancelAutomation() noexcept; // Hold last used values; preserve DSP history.
  void Reset() noexcept;            // Clear history/ramps and restore authored parameters.
  [[nodiscard]] std::uint32_t SampleRate() const noexcept;
  [[nodiscard]] std::size_t NodeCount() const noexcept;
  [[nodiscard]] std::size_t EdgeCount() const noexcept;
  [[nodiscard]] std::size_t DelayBytes() const noexcept;
  [[nodiscard]] std::size_t ConvolutionBytes() const noexcept;
  [[nodiscard]] std::size_t ScratchBytes() const noexcept;

private:
  struct Implementation;
  explicit DspGraph(std::unique_ptr<Implementation> implementation);
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::audio
