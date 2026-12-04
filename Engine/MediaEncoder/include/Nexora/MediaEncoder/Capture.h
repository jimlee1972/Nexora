#pragma once
#include "Nexora/Core/JobSystem.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#if defined(NEXORA_MEDIA_ENCODER_STATIC)
#define NEXORA_MEDIA_ENCODER_API
#elif defined(_WIN32)
#if defined(NEXORA_MEDIA_ENCODER_EXPORTS)
#define NEXORA_MEDIA_ENCODER_API __declspec(dllexport)
#else
#define NEXORA_MEDIA_ENCODER_API __declspec(dllimport)
#endif
#else
#define NEXORA_MEDIA_ENCODER_API __attribute__((visibility("default")))
#endif
namespace nexora::media {
struct CpuCaptureInput final {
  std::uint64_t clip{}, epoch{1};
  std::uint32_t width{}, height{}, frames_per_second{30};
  // Tight opaque RGBA8, fixed CFR and clip-relative origin zero. No texture/readback borrowing.
  std::vector<std::vector<std::byte>> rgba;
  // Optional normalized interleaved mono/stereo float PCM at 44100/48000. Both zero means absent.
  std::uint32_t audio_rate{}, audio_channels{};
  std::vector<float> pcm;
};
struct CaptureEncodeLimits final {
  std::size_t maximum_output_bytes{16U * 1024U * 1024U};
};
enum class CaptureEncodeError : std::uint8_t {
  None,
  InvalidInput,
  Unsupported,
  Codec,
  Capacity,
  Cancelled,
  Unavailable
};
struct EncodedCaptureClip final {
  std::uint64_t clip{}, epoch{};
  std::uint32_t width{}, height{}, frames_per_second{}, video_frames{}, audio_rate{},
      audio_channels{}, audio_sample_frames{};
  std::string video_encoder, audio_encoder;
  std::vector<std::byte> mp4;
};
struct CaptureEncodeResult final {
  CaptureEncodeError error{CaptureEncodeError::None};
  std::optional<EncodedCaptureClip> output{};
};
// Actual linked avformat/avcodec/avutil/swscale versions. No synthetic SDK capability claim.
[[nodiscard]] NEXORA_MEDIA_ENCODER_API std::array<std::uint32_t, 4>
EncoderLibraryVersions() noexcept;
// Synchronous memory-only native worker operation, complete clip or no output. No path/URL I/O.
[[nodiscard]] NEXORA_MEDIA_ENCODER_API CaptureEncodeResult
EncodeCaptureClip(const CpuCaptureInput &input, CaptureEncodeLimits limits = {},
                  const core::CancellationToken &token = {});
enum class CaptureEncoderState : std::uint8_t { Idle, Encoding, Ready, Failed, Cancelled };
class NEXORA_MEDIA_ENCODER_API CaptureClipEncoder final {
public:
  explicit CaptureClipEncoder(CaptureEncodeLimits limits = {});
  ~CaptureClipEncoder();
  CaptureClipEncoder(const CaptureClipEncoder &) = delete;
  CaptureClipEncoder &operator=(const CaptureClipEncoder &) = delete;
  // Caller-thread/non-reentrant; one active/cancelled job or one unconsumed ready clip.
  // Copies bounded input. Stopped/rejecting pool preserves caller input/live owner state.
  bool Begin(core::JobSystem &jobs, const CpuCaptureInput &input);
  bool Collect();
  [[nodiscard]] std::optional<EncodedCaptureClip> Take();
  void Cancel();
  bool Reset(std::uint64_t epoch);
  [[nodiscard]] CaptureEncoderState State() const noexcept;
  [[nodiscard]] CaptureEncodeError Error() const noexcept;
  [[nodiscard]] bool Active() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::media
