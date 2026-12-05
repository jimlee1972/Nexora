#pragma once
#include "Nexora/AudioPlayback/AudioPlayback.h"
namespace nexora::runtime::audio {
struct DspTimelineBinding final {
  std::string track;
  DspAutomationTarget target;
};
struct DspTimelineLimits final {
  std::size_t maximum_tracks{64}, maximum_keys{8192}, maximum_keys_per_track{1024};
};
enum class DspTimelineStatus : std::uint8_t {
  Accepted,
  ConsumedOutputFailure,
  Paused,
  Completed,
  Invalid,
  Capacity,
  Unavailable
};
struct DspTimelineStep final {
  DspTimelineStatus status{DspTimelineStatus::Invalid};
  std::uint32_t mixed_frames{};
};
// Owns a copied scalar Timeline and stable DSP target identities; never retains an audio owner.
// Calls/destruction and the passed AudioPlayback owner must be externally serialized, no reentry.
class NEXORA_AUDIO_PLAYBACK_API DspTimelinePlayer final {
public:
  ~DspTimelinePlayer();
  DspTimelinePlayer(const DspTimelinePlayer &) = delete;
  DspTimelinePlayer &operator=(const DspTimelinePlayer &) = delete;
  [[nodiscard]] static std::unique_ptr<DspTimelinePlayer>
  Create(const presentation_v2::Timeline &source, std::span<const DspTimelineBinding> bindings,
         std::uint32_t sample_rate, bool loop = false, DspTimelineLimits limits = {});
  bool Play() noexcept;
  void Pause() noexcept;
  // Changes only the control cursor. Does not seek PCM voices or clear DSP history.
  bool Seek(std::uint64_t frame) noexcept;
  // Samples at interval-end n/rate, n=1..DurationFrames; no bound ramps survive a block.
  // Capacity refuses the whole interval; retry with fewer frames. A failed consumed sink
  // commits control time even though submission failed. Nonloop completion can consume less.
  [[nodiscard]] DspTimelineStep Pump(AudioPlayback &audio, std::uint32_t frames);
  [[nodiscard]] std::uint64_t Frame() const noexcept;
  [[nodiscard]] std::uint64_t DurationFrames() const noexcept;
  [[nodiscard]] std::uint64_t LoopCount() const noexcept;
  [[nodiscard]] bool Playing() const noexcept;
  [[nodiscard]] double Time() const noexcept;

private:
  struct Implementation;
  explicit DspTimelinePlayer(std::unique_ptr<Implementation> implementation);
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::audio
