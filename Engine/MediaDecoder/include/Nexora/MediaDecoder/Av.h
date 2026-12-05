#pragma once
#include "Nexora/MediaDecoder/Audio.h"
namespace nexora::media {
struct AvDecodeLimits final {
  VideoDecodeLimits video;
  AudioDecodeLimits audio;
  std::size_t maximum_output_bytes{88U * 1024U * 1024U};
};
enum class AvDecodeError : std::uint8_t {
  None,
  InvalidInput,
  Container,
  Unsupported,
  Codec,
  Capacity,
  Cancelled,
  Unavailable,
  Timing
};
struct CpuAvSegment final {
  CpuVideoSegment video;
  CpuAudioSegment audio;
  // Video PTS and this PCM origin share the earliest emitted native track PTS at ticket.start.
  // Both tickets retain the exact original identity/range. No padding/trimming or device clock.
  double audio_presentation_time{};
};
struct AvDecodeResult final {
  AvDecodeError error{AvDecodeError::None};
  std::optional<CpuAvSegment> segment{};
};
[[nodiscard]] NEXORA_MEDIA_DECODER_API AvDecodeResult DecodeAvSegment(
    const EncodedSegment &, AvDecodeLimits limits = {}, const core::CancellationToken &token = {});
enum class AvDecoderState : std::uint8_t { Idle, Decoding, Ready, Failed, Cancelled };
// One owning copied-input Core job and one complete paired result. Caller-thread serialized;
// cancellation/epoch reset wins before terminal collection. Never waits, including destruction.
class NEXORA_MEDIA_DECODER_API AvSegmentDecoder final {
public:
  explicit AvSegmentDecoder(AvDecodeLimits limits = {});
  ~AvSegmentDecoder();
  AvSegmentDecoder(const AvSegmentDecoder &) = delete;
  AvSegmentDecoder &operator=(const AvSegmentDecoder &) = delete;
  bool Begin(core::JobSystem &, const EncodedSegment &);
  bool Collect();
  [[nodiscard]] std::optional<CpuAvSegment> Take();
  void Cancel();
  bool Reset(std::uint64_t epoch);
  [[nodiscard]] AvDecoderState State() const noexcept;
  [[nodiscard]] AvDecodeError Error() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] bool Active() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::media
