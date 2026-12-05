#include "Nexora/MediaDecoder/Decoder.h"
#include "SegmentInput.h"
#include "TrackDecode.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace nexora::media {
namespace {
using detail::Boxes;
using detail::Input;
bool Limits(VideoDecodeLimits l) {
  return l.maximum_width && l.maximum_width <= 1920 && l.maximum_height &&
         l.maximum_height <= 1080 && l.maximum_frames && l.maximum_frames <= 120 &&
         l.maximum_output_bytes && l.maximum_output_bytes <= 64U * 1024U * 1024U;
}
struct Native final : detail::MemorySegment {
  using MemorySegment::MemorySegment;
  AVCodecContext *codec{};
  AVPacket *packet{};
  AVFrame *frame{};
  SwsContext *conversion{};
  ~Native() {
    sws_freeContext(conversion);
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec);
  }
};
bool Terminal(core::JobStatus s) {
  return s != core::JobStatus::Queued && s != core::JobStatus::Running;
}
} // namespace
std::array<std::uint32_t, 4> DecoderLibraryVersions() noexcept {
  return {avformat_version(), avcodec_version(), avutil_version(), swscale_version()};
}
VideoDecodeResult detail::DecodeVideoTrack(const EncodedSegment &encoded, VideoDecodeLimits limits,
                                           const core::CancellationToken &token, bool multiplexed,
                                           TrackTimestamp *origin) {
  if (!Limits(limits) || !Input(encoded))
    return {VideoDecodeError::InvalidInput};
  if (token.IsCancellationRequested())
    return {VideoDecodeError::Cancelled};
  if (!Boxes(encoded.initialization, true) || !Boxes(encoded.media, false))
    return {VideoDecodeError::Container};
  Native n(encoded, token);
  const auto fail = [&](VideoDecodeError error) {
    return VideoDecodeResult{token.IsCancellationRequested() ? VideoDecodeError::Cancelled : error};
  };
  const auto opened = n.Open();
  if (opened != detail::OpenError::None)
    return fail(opened == detail::OpenError::Container ? VideoDecodeError::Container
                                                       : VideoDecodeError::Unavailable);
  // mov's initialization carries the complete codec parameters; no unbounded stream-info probing.
  const auto track = detail::SelectTrack(*n.format, true, multiplexed);
  if (track < 0)
    return fail(VideoDecodeError::Unsupported);
  const auto *stream = n.format->streams[track];
  const auto *parameters = stream->codecpar;
  if (parameters->codec_type != AVMEDIA_TYPE_VIDEO || parameters->codec_id != AV_CODEC_ID_H264 ||
      parameters->extradata_size <= 0 || parameters->extradata_size > 65536 ||
      parameters->width <= 0 || parameters->height <= 0 ||
      parameters->width > static_cast<int>(limits.maximum_width) ||
      parameters->height > static_cast<int>(limits.maximum_height) || stream->time_base.num <= 0 ||
      stream->time_base.den <= 0)
    return fail(VideoDecodeError::Unsupported);
  const int width = parameters->width, height = parameters->height;
  const auto *decoder = avcodec_find_decoder_by_name("h264");
  if (!decoder)
    return fail(VideoDecodeError::Unavailable);
  n.codec = avcodec_alloc_context3(decoder);
  if (!n.codec || avcodec_parameters_to_context(n.codec, parameters) < 0)
    return fail(VideoDecodeError::Codec);
  n.codec->thread_count = 1;
  n.codec->thread_type = 0;
  n.codec->max_pixels = static_cast<std::int64_t>(limits.maximum_width) * limits.maximum_height;
  n.codec->err_recognition = AV_EF_CAREFUL | AV_EF_EXPLODE;
  if (avcodec_open2(n.codec, decoder, nullptr) < 0)
    return fail(VideoDecodeError::Codec);
  n.frame = av_frame_alloc();
  n.packet = av_packet_alloc();
  if (!n.frame || !n.packet)
    return fail(VideoDecodeError::Unavailable);
  CpuVideoSegment output{encoded.ticket, {}};
  std::size_t output_bytes = 0;
  std::optional<std::int64_t> first_pts, previous_pts;
  VideoDecodeError error = VideoDecodeError::None;
  const auto drain = [&]() {
    for (;;) {
      if (token.IsCancellationRequested()) {
        error = VideoDecodeError::Cancelled;
        return false;
      }
      const int result = avcodec_receive_frame(n.codec, n.frame);
      if (result == AVERROR(EAGAIN) || result == AVERROR_EOF)
        return true;
      if (result < 0 || n.frame->best_effort_timestamp == AV_NOPTS_VALUE) {
        error = VideoDecodeError::Codec;
        return false;
      }
      if (n.frame->width != width || n.frame->height != height ||
          n.frame->format != AV_PIX_FMT_YUV420P ||
          (n.frame->colorspace != AVCOL_SPC_UNSPECIFIED && n.frame->colorspace != AVCOL_SPC_BT709 &&
           n.frame->colorspace != AVCOL_SPC_BT470BG &&
           n.frame->colorspace != AVCOL_SPC_SMPTE170M) ||
          (n.frame->color_range != AVCOL_RANGE_UNSPECIFIED &&
           n.frame->color_range != AVCOL_RANGE_MPEG && n.frame->color_range != AVCOL_RANGE_JPEG)) {
        error = VideoDecodeError::Unsupported;
        return false;
      }
      const auto pts = n.frame->best_effort_timestamp;
      if (previous_pts && pts <= *previous_pts) {
        error = VideoDecodeError::Codec;
        return false;
      }
      if (!first_pts)
        first_pts = pts;
      const long double relative = (static_cast<long double>(pts) - *first_pts) *
                                   stream->time_base.num / stream->time_base.den;
      if (relative < 0 || relative >= encoded.ticket.duration) {
        error = VideoDecodeError::Codec;
        return false;
      }
      const double presentation = encoded.ticket.start + static_cast<double>(relative);
      if (!std::isfinite(presentation) || presentation < encoded.ticket.start ||
          presentation >= encoded.ticket.start + encoded.ticket.duration ||
          (!output.frames.empty() && presentation <= output.frames.back().presentation_time)) {
        error = VideoDecodeError::Codec;
        return false;
      }
      const auto bytes = static_cast<std::size_t>(n.frame->width) * n.frame->height * 4;
      if (output.frames.size() >= limits.maximum_frames ||
          bytes > limits.maximum_output_bytes - output_bytes) {
        error = VideoDecodeError::Capacity;
        return false;
      }
      n.conversion = sws_getCachedContext(n.conversion, n.frame->width, n.frame->height,
                                          AV_PIX_FMT_YUV420P, n.frame->width, n.frame->height,
                                          AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
      if (!n.conversion) {
        error = VideoDecodeError::Unavailable;
        return false;
      }
      const auto *coefficients = sws_getCoefficients(
          n.frame->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_ITU601);
      if (sws_setColorspaceDetails(n.conversion, coefficients,
                                   n.frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0, coefficients,
                                   1, 0, 1 << 16, 1 << 16) < 0) {
        error = VideoDecodeError::Codec;
        return false;
      }
      CpuVideoFrame frame{presentation, static_cast<std::uint32_t>(n.frame->width),
                          static_cast<std::uint32_t>(n.frame->height),
                          static_cast<std::uint32_t>(n.frame->width) * 4,
                          std::vector<std::byte>(bytes)};
      std::uint8_t *destination[]{reinterpret_cast<std::uint8_t *>(frame.rgba.data()), nullptr,
                                  nullptr, nullptr};
      int strides[]{static_cast<int>(frame.row_bytes), 0, 0, 0};
      if (sws_scale(n.conversion, n.frame->data, n.frame->linesize, 0, n.frame->height, destination,
                    strides) != n.frame->height) {
        error = VideoDecodeError::Codec;
        return false;
      }
      output_bytes += bytes;
      output.frames.push_back(std::move(frame));
      previous_pts = pts;
      av_frame_unref(n.frame);
    }
  };
  unsigned packets = 0, selected_packets = 0;
  for (;;) {
    if (token.IsCancellationRequested())
      return fail(VideoDecodeError::Cancelled);
    const int read = av_read_frame(n.format, n.packet);
    if (read == AVERROR_EOF)
      break;
    if (read < 0 || ++packets > 4096 || n.packet->size <= 0 ||
        static_cast<std::size_t>(n.packet->size) > MaximumSegmentBytes)
      return fail(VideoDecodeError::Codec);
    if (n.packet->stream_index != track) {
      if (!multiplexed || n.packet->stream_index < 0 || n.packet->stream_index >= 2)
        return fail(VideoDecodeError::Codec);
      av_packet_unref(n.packet);
      continue;
    }
    if (++selected_packets == 1 && !(n.packet->flags & AV_PKT_FLAG_KEY))
      return fail(VideoDecodeError::Codec);
    const int sent = avcodec_send_packet(n.codec, n.packet);
    av_packet_unref(n.packet);
    if (sent < 0 || !drain())
      return fail(error == VideoDecodeError::None ? VideoDecodeError::Codec : error);
  }
  if (avcodec_send_packet(n.codec, nullptr) < 0 || !drain())
    return fail(error == VideoDecodeError::None ? VideoDecodeError::Codec : error);
  if (output.frames.empty())
    return fail(VideoDecodeError::Codec);
  if (token.IsCancellationRequested())
    return fail(VideoDecodeError::Cancelled);
  if (origin)
    *origin = {*first_pts, stream->time_base.num, stream->time_base.den};
  return {VideoDecodeError::None, std::move(output)};
}
VideoDecodeResult DecodeVideoSegment(const EncodedSegment &encoded, VideoDecodeLimits limits,
                                     const core::CancellationToken &token) {
  return detail::DecodeVideoTrack(encoded, limits, token, false, nullptr);
}
struct VideoSegmentDecoder::Implementation final {
  VideoDecodeLimits limits;
  core::JobHandle job;
  core::CancellationSource cancellation;
  std::shared_ptr<VideoDecodeResult> result;
  std::optional<CpuVideoSegment> ready;
  std::uint64_t epoch{1}, work_epoch{};
  VideoDecoderState state{VideoDecoderState::Idle};
  VideoDecodeError error{VideoDecodeError::None};
  bool active{}, cancelled{};
  explicit Implementation(VideoDecodeLimits options) : limits(options) {
    if (!Limits(limits))
      throw std::invalid_argument("invalid video decode bounds");
  }
  ~Implementation() {
    if (active)
      cancellation.Cancel();
  }
};
VideoSegmentDecoder::VideoSegmentDecoder(VideoDecodeLimits limits)
    : implementation_(std::make_unique<Implementation>(limits)) {}
VideoSegmentDecoder::~VideoSegmentDecoder() = default;
bool VideoSegmentDecoder::Begin(core::JobSystem &jobs, const EncodedSegment &encoded) {
  auto &s = *implementation_;
  if (jobs.IsWorkerThread() || s.active || s.ready || !Input(encoded) ||
      encoded.ticket.epoch != s.epoch)
    return false;
  auto input = std::make_shared<EncodedSegment>(encoded);
  auto result = std::make_shared<VideoDecodeResult>();
  core::CancellationSource cancellation;
  core::JobDescriptor descriptor;
  descriptor.cancellation = cancellation.Token();
  descriptor.debug_name = "Media.H264CpuDecode";
  descriptor.function = [input, result, limits = s.limits](const core::CancellationToken &token) {
    *result = DecodeVideoSegment(*input, limits, token);
  };
  core::JobHandle handle;
  try {
    handle = jobs.Submit(std::move(descriptor));
  } catch (const std::logic_error &) {
    return false;
  }
  s.job = std::move(handle);
  s.cancellation = std::move(cancellation);
  s.result = std::move(result);
  s.work_epoch = encoded.ticket.epoch;
  s.active = true;
  s.cancelled = false;
  s.state = VideoDecoderState::Decoding;
  s.error = VideoDecodeError::None;
  return true;
}
bool VideoSegmentDecoder::Collect() {
  auto &s = *implementation_;
  if (!s.active || !Terminal(s.job.Status()))
    return false;
  const auto status = s.job.Status();
  if (s.cancelled || s.work_epoch != s.epoch || status == core::JobStatus::Cancelled) {
    s.state = VideoDecoderState::Cancelled;
    s.error = VideoDecodeError::Cancelled;
  } else if (status == core::JobStatus::Failed) {
    s.state = VideoDecoderState::Failed;
    s.error = VideoDecodeError::Unavailable;
  } else if (s.result->error != VideoDecodeError::None || !s.result->segment) {
    s.state = VideoDecoderState::Failed;
    s.error = s.result->error == VideoDecodeError::None ? VideoDecodeError::Codec : s.result->error;
  } else {
    s.ready = std::move(s.result->segment);
    s.state = VideoDecoderState::Ready;
    s.error = VideoDecodeError::None;
  }
  s.result.reset();
  s.job = {};
  s.active = false;
  return true;
}
std::optional<CpuVideoSegment> VideoSegmentDecoder::Take() {
  auto &s = *implementation_;
  if (!s.ready)
    return std::nullopt;
  auto ready = std::move(s.ready);
  s.ready.reset();
  s.state = VideoDecoderState::Idle;
  return ready;
}
void VideoSegmentDecoder::Cancel() {
  auto &s = *implementation_;
  if (s.active) {
    s.cancellation.Cancel();
    s.cancelled = true;
  }
  s.ready.reset();
  s.state = VideoDecoderState::Cancelled;
  s.error = VideoDecodeError::Cancelled;
}
bool VideoSegmentDecoder::Reset(std::uint64_t epoch) {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch)
    return false;
  Cancel();
  s.epoch = epoch;
  if (!s.active) {
    s.state = VideoDecoderState::Idle;
    s.error = VideoDecodeError::None;
  }
  return true;
}
VideoDecoderState VideoSegmentDecoder::State() const noexcept { return implementation_->state; }
VideoDecodeError VideoSegmentDecoder::Error() const noexcept { return implementation_->error; }
std::uint64_t VideoSegmentDecoder::Epoch() const noexcept { return implementation_->epoch; }
bool VideoSegmentDecoder::Active() const noexcept { return implementation_->active; }
} // namespace nexora::media
