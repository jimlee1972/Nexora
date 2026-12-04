#include "Nexora/MediaDecoder/Decoder.h"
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
bool Limits(VideoDecodeLimits l) {
  return l.maximum_width && l.maximum_width <= 1920 && l.maximum_height &&
         l.maximum_height <= 1080 && l.maximum_frames && l.maximum_frames <= 120 &&
         l.maximum_output_bytes && l.maximum_output_bytes <= 64U * 1024U * 1024U;
}
bool Input(const EncodedSegment &s) {
  return s.ticket.id && s.ticket.epoch && std::isfinite(s.ticket.start) && s.ticket.start >= 0 &&
         s.ticket.start <= 1e9 && std::isfinite(s.ticket.duration) && s.ticket.duration >= 1e-6 &&
         s.ticket.duration <= 60 && !s.initialization.empty() && !s.media.empty() &&
         s.initialization.size() <= MaximumInitializationBytes &&
         s.media.size() <= MaximumSegmentBytes;
}
std::uint64_t Big(std::span<const std::byte> bytes) {
  std::uint64_t value = 0;
  for (auto b : bytes)
    value = (value << 8) | std::to_integer<std::uint8_t>(b);
  return value;
}
// Require complete bounded top-level independent-fragment boxes before native parsing.
bool Boxes(std::span<const std::byte> bytes, bool initialization) {
  unsigned count = 0, ftyp = 0, moov = 0, moof = 0, mdat = 0;
  while (!bytes.empty()) {
    if (++count > 64 || bytes.size() < 8)
      return false;
    std::uint64_t size = Big(bytes.first(4));
    const std::string_view type(reinterpret_cast<const char *>(bytes.data() + 4), 4);
    std::size_t header = 8;
    if (size == 1) {
      if (bytes.size() < 16)
        return false;
      size = Big(bytes.subspan(8, 8));
      header = 16;
    }
    if (size < header || size > bytes.size())
      return false;
    if (initialization) {
      if (type == "ftyp") {
        if (count != 1 || ++ftyp != 1)
          return false;
      } else if (type == "moov") {
        if (++moov != 1)
          return false;
      } else if (type != "free")
        return false;
    } else {
      if (type == "moof") {
        if (++moof != 1 || mdat)
          return false;
      } else if (type == "mdat") {
        if (!moof || ++mdat != 1)
          return false;
      } else if (type != "styp" && type != "sidx" && type != "free")
        return false;
    }
    bytes = bytes.subspan(static_cast<std::size_t>(size));
  }
  return initialization ? ftyp == 1 && moov == 1 : moof == 1 && mdat == 1;
}
struct Reader final {
  std::vector<std::byte> bytes;
  std::size_t at{};
  core::CancellationToken token;
  static int Read(void *context, std::uint8_t *destination, int length) {
    auto &r = *static_cast<Reader *>(context);
    if (r.token.IsCancellationRequested())
      return AVERROR_EXIT;
    if (length <= 0)
      return AVERROR(EINVAL);
    if (r.at == r.bytes.size())
      return AVERROR_EOF;
    const auto amount =
        std::min<std::size_t>(static_cast<std::size_t>(length), r.bytes.size() - r.at);
    std::memcpy(destination, r.bytes.data() + r.at, amount);
    r.at += amount;
    return static_cast<int>(amount);
  }
  static std::int64_t Seek(void *context, std::int64_t offset, int whence) {
    auto &r = *static_cast<Reader *>(context);
    if (r.token.IsCancellationRequested())
      return AVERROR_EXIT;
    whence &= ~AVSEEK_FORCE;
    const auto size = static_cast<std::int64_t>(r.bytes.size());
    if (whence == AVSEEK_SIZE)
      return size;
    const auto base = whence == SEEK_SET   ? 0
                      : whence == SEEK_CUR ? static_cast<std::int64_t>(r.at)
                      : whence == SEEK_END ? size
                                           : -1;
    if (base < 0 || offset < -base || offset > size - base)
      return AVERROR(EINVAL);
    r.at = static_cast<std::size_t>(base + offset);
    return static_cast<std::int64_t>(r.at);
  }
};
struct Native final {
  AVFormatContext *format{};
  AVIOContext *io{};
  AVCodecContext *codec{};
  AVPacket *packet{};
  AVFrame *frame{};
  SwsContext *conversion{};
  ~Native() {
    sws_freeContext(conversion);
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec);
    avformat_close_input(&format);
    if (io) {
      av_freep(&io->buffer);
      avio_context_free(&io);
    }
  }
};
bool Terminal(core::JobStatus s) {
  return s != core::JobStatus::Queued && s != core::JobStatus::Running;
}
} // namespace
std::array<std::uint32_t, 4> DecoderLibraryVersions() noexcept {
  return {avformat_version(), avcodec_version(), avutil_version(), swscale_version()};
}
VideoDecodeResult DecodeVideoSegment(const EncodedSegment &encoded, VideoDecodeLimits limits,
                                     const core::CancellationToken &token) {
  if (!Limits(limits) || !Input(encoded))
    return {VideoDecodeError::InvalidInput};
  if (token.IsCancellationRequested())
    return {VideoDecodeError::Cancelled};
  if (!Boxes(encoded.initialization, true) || !Boxes(encoded.media, false))
    return {VideoDecodeError::Container};
  Reader reader{{}, 0, token};
  reader.bytes.reserve(encoded.initialization.size() + encoded.media.size());
  reader.bytes.insert(reader.bytes.end(), encoded.initialization.begin(),
                      encoded.initialization.end());
  reader.bytes.insert(reader.bytes.end(), encoded.media.begin(), encoded.media.end());
  Native n;
  auto *buffer = static_cast<unsigned char *>(av_malloc(32768));
  if (!buffer)
    return {VideoDecodeError::Unavailable};
  n.io = avio_alloc_context(buffer, 32768, 0, &reader, Reader::Read, nullptr, Reader::Seek);
  if (!n.io) {
    av_free(buffer);
    return {VideoDecodeError::Unavailable};
  }
  n.format = avformat_alloc_context();
  if (!n.format)
    return {VideoDecodeError::Unavailable};
  n.format->pb = n.io;
  n.format->flags |= AVFMT_FLAG_CUSTOM_IO;
  n.format->io_open = [](AVFormatContext *, AVIOContext **, const char *, int, AVDictionary **) {
    return AVERROR(EACCES);
  };
  n.format->interrupt_callback = {
      [](void *p) { return static_cast<Reader *>(p)->token.IsCancellationRequested() ? 1 : 0; },
      &reader};
  const auto fail = [&](VideoDecodeError error) {
    return VideoDecodeResult{token.IsCancellationRequested() ? VideoDecodeError::Cancelled : error};
  };
  if (avformat_open_input(&n.format, nullptr, av_find_input_format("mov"), nullptr) < 0)
    return fail(VideoDecodeError::Container);
  // mov's initialization carries the complete codec parameters; no unbounded stream-info probing.
  if (n.format->nb_streams != 1)
    return fail(VideoDecodeError::Unsupported);
  const auto *stream = n.format->streams[0];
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
  unsigned packets = 0;
  for (;;) {
    if (token.IsCancellationRequested())
      return fail(VideoDecodeError::Cancelled);
    const int read = av_read_frame(n.format, n.packet);
    if (read == AVERROR_EOF)
      break;
    if (read < 0 || ++packets > 4096 || n.packet->stream_index != 0 || n.packet->size <= 0 ||
        static_cast<std::size_t>(n.packet->size) > MaximumSegmentBytes ||
        (packets == 1 && !(n.packet->flags & AV_PKT_FLAG_KEY)))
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
  return {VideoDecodeError::None, std::move(output)};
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
