#pragma once
#include "Nexora/MediaStreaming/Streaming.h"
#include <array>
#if defined(NEXORA_MEDIA_DECODER_STATIC)
#define NEXORA_MEDIA_DECODER_API
#elif defined(_WIN32)
#if defined(NEXORA_MEDIA_DECODER_EXPORTS)
#define NEXORA_MEDIA_DECODER_API __declspec(dllexport)
#else
#define NEXORA_MEDIA_DECODER_API __declspec(dllimport)
#endif
#else
#define NEXORA_MEDIA_DECODER_API __attribute__((visibility("default")))
#endif
namespace nexora::media {
struct VideoDecodeLimits final {
  std::uint32_t maximum_width{1920}, maximum_height{1080}, maximum_frames{120};
  std::size_t maximum_output_bytes{64U * 1024U * 1024U};
};
enum class VideoDecodeError : std::uint8_t {
  None,
  InvalidInput,
  Container,
  Unsupported,
  Codec,
  Capacity,
  Cancelled,
  Unavailable
};
struct CpuVideoFrame final {
  double presentation_time{};
  std::uint32_t width{}, height{}, row_bytes{};
  std::vector<std::byte> rgba;
};
struct CpuVideoSegment final {
  SegmentTicket ticket;
  std::vector<CpuVideoFrame> frames;
};
struct VideoDecodeResult final {
  VideoDecodeError error{VideoDecodeError::None};
  std::optional<CpuVideoSegment> segment{};
};
// Actual linked libavformat/libavcodec/libavutil/libswscale integer versions, in that order.
[[nodiscard]] NEXORA_MEDIA_DECODER_API std::array<std::uint32_t, 4>
DecoderLibraryVersions() noexcept;
// Synchronous worker API. Memory-only independent fMP4 video fragments, software H264/YUV420P.
// First decoded PTS anchors ticket.start; subsequent relative PTS must increase within its
// duration.
[[nodiscard]] NEXORA_MEDIA_DECODER_API VideoDecodeResult
DecodeVideoSegment(const EncodedSegment &encoded, VideoDecodeLimits limits = {},
                   const core::CancellationToken &token = {});
enum class VideoDecoderState : std::uint8_t { Idle, Decoding, Ready, Failed, Cancelled };
// Caller-thread owner; one active job or one ready segment. No waits, including destruction.
// Workers own encoded bytes/result/token, never this owner. Drain jobs before unloading code.
class NEXORA_MEDIA_DECODER_API VideoSegmentDecoder final {
public:
  explicit VideoSegmentDecoder(VideoDecodeLimits limits = {});
  ~VideoSegmentDecoder();
  VideoSegmentDecoder(const VideoSegmentDecoder &) = delete;
  VideoSegmentDecoder &operator=(const VideoSegmentDecoder &) = delete;
  // Copies bounded immutable input. Failed submission preserves caller input for retry.
  bool Begin(core::JobSystem &jobs, const EncodedSegment &encoded);
  bool Collect();
  [[nodiscard]] std::optional<CpuVideoSegment> Take();
  void Cancel();
  // Strictly newer nonzero epoch. Cancelled work keeps its slot until terminal Collect.
  bool Reset(std::uint64_t epoch);
  [[nodiscard]] VideoDecoderState State() const noexcept;
  [[nodiscard]] VideoDecodeError Error() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] bool Active() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::media
