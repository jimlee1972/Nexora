#pragma once
#include "Nexora/MediaDecoder/Decoder.h"

namespace nexora::media {
struct AudioDecodeLimits final {
  std::uint32_t maximum_sample_rate{48000}, maximum_channels{2};
  std::uint32_t maximum_sample_frames{48000 * 60};
  std::size_t maximum_output_bytes{24U * 1024U * 1024U};
};
enum class AudioDecodeError : std::uint8_t {
  None,
  InvalidInput,
  Container,
  Unsupported,
  Codec,
  Capacity,
  Cancelled,
  Unavailable
};
struct CpuAudioSegment final {
  SegmentTicket ticket;
  std::uint32_t sample_rate{}, channels{};
  // Owning interleaved normalized finite PCM. First emitted PTS anchors ticket.start.
  std::vector<float> samples;
  std::uint64_t clipped_samples{};
};
struct AudioDecodeResult final {
  AudioDecodeError error{AudioDecodeError::None};
  std::optional<CpuAudioSegment> segment{};
};
// Memory-only independent one-stream AAC-LC fMP4; no resampling/device or muxed A/V clock.
[[nodiscard]] NEXORA_MEDIA_DECODER_API AudioDecodeResult
DecodeAudioSegment(const EncodedSegment &encoded, AudioDecodeLimits limits = {},
                   const core::CancellationToken &token = {});
enum class AudioDecoderState : std::uint8_t { Idle, Decoding, Ready, Failed, Cancelled };
// Single caller-thread owner, one active job or unconsumed ready output. Never waits.
// Workers own input/result/token, not this owner. Retire jobs before unloading decoder code.
class NEXORA_MEDIA_DECODER_API AudioSegmentDecoder final {
public:
  explicit AudioSegmentDecoder(AudioDecodeLimits limits = {});
  ~AudioSegmentDecoder();
  AudioSegmentDecoder(const AudioSegmentDecoder &) = delete;
  AudioSegmentDecoder &operator=(const AudioSegmentDecoder &) = delete;
  bool Begin(core::JobSystem &jobs, const EncodedSegment &encoded);
  bool Collect();
  [[nodiscard]] std::optional<CpuAudioSegment> Take();
  void Cancel();
  bool Reset(std::uint64_t epoch);
  [[nodiscard]] AudioDecoderState State() const noexcept;
  [[nodiscard]] AudioDecodeError Error() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] bool Active() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::media
