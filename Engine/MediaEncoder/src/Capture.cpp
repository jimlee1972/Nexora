#include "Nexora/MediaEncoder/Capture.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libswscale/swscale.h>
}
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace nexora::media {
namespace {
#if defined(AV_PROFILE_AAC_LOW)
constexpr int AacLow = AV_PROFILE_AAC_LOW;
#else
constexpr int AacLow = FF_PROFILE_AAC_LOW;
#endif
bool Limits(CaptureEncodeLimits l) {
  return l.maximum_output_bytes && l.maximum_output_bytes <= 16U * 1024U * 1024U;
}
bool Input(const CpuCaptureInput &v) {
  if (!v.clip || !v.epoch || v.width < 16 || v.height < 16 || v.width > 1920 || v.height > 1080 ||
      v.width % 2 || v.height % 2 || !v.frames_per_second || v.frames_per_second > 60 ||
      v.rgba.empty() || v.rgba.size() > 120 || v.rgba.size() > 10U * v.frames_per_second)
    return false;
  const auto bytes = std::size_t(v.width) * v.height * 4;
  if (bytes * v.rgba.size() > 64U * 1024U * 1024U)
    return false;
  for (const auto &frame : v.rgba) {
    if (frame.size() != bytes)
      return false;
    for (std::size_t i = 3; i < frame.size(); i += 4)
      if (frame[i] != std::byte{255})
        return false;
  }
  if (!v.audio_rate && !v.audio_channels)
    return v.pcm.empty();
  if ((v.audio_rate != 44100 && v.audio_rate != 48000) || !v.audio_channels || v.audio_channels > 2)
    return false;
  const auto samples = std::uint64_t(v.rgba.size()) * v.audio_rate;
  return samples % v.frames_per_second == 0 &&
         v.pcm.size() == samples / v.frames_per_second * v.audio_channels &&
         std::ranges::all_of(v.pcm, [](float f) { return std::isfinite(f) && f >= -1 && f <= 1; });
}
struct Native final {
  std::vector<std::byte> bytes;
  std::size_t at{}, maximum{}, packets{};
  const core::CancellationToken &token;
  bool capacity{}, unavailable{};
  AVFormatContext *format{};
  AVIOContext *io{};
  AVCodecContext *video{}, *audio{};
  AVFrame *rgb{}, *vf{}, *af{};
  AVPacket *packet{};
  SwsContext *conversion{};
  AVStream *vs{}, *as{};
  Native(std::size_t limit, const core::CancellationToken &t) : maximum(limit), token(t) {}
  ~Native() {
    sws_freeContext(conversion);
    av_packet_free(&packet);
    av_frame_free(&rgb);
    av_frame_free(&vf);
    av_frame_free(&af);
    avcodec_free_context(&video);
    avcodec_free_context(&audio);
    avformat_free_context(format);
    if (io) {
      av_freep(&io->buffer);
      avio_context_free(&io);
    }
  }
  static int Write(void *context, const std::uint8_t *data, int count) noexcept {
    auto &n = *static_cast<Native *>(context);
    if (n.token.IsCancellationRequested())
      return AVERROR_EXIT;
    if (count < 0)
      return AVERROR(EINVAL);
    if (count == 0)
      return 0;
    if (std::size_t(count) > n.maximum - n.at) {
      n.capacity = true;
      return AVERROR(ENOSPC);
    }
    try {
      const auto end = n.at + static_cast<std::size_t>(count);
      if (end > n.bytes.size())
        n.bytes.resize(end);
      if (count)
        std::memcpy(n.bytes.data() + n.at, data, static_cast<std::size_t>(count));
      n.at = end;
      return count;
    } catch (...) {
      n.unavailable = true;
      return AVERROR(ENOMEM);
    }
  }
  // FFmpeg5/6 and7/8 use different constness in this callback signature.
  static int Write(void *p, std::uint8_t *data, int count) noexcept {
    return Write(p, static_cast<const std::uint8_t *>(data), count);
  }
  static std::int64_t Seek(void *context, std::int64_t offset, int whence) noexcept {
    auto &n = *static_cast<Native *>(context);
    if (n.token.IsCancellationRequested())
      return AVERROR_EXIT;
    whence &= ~AVSEEK_FORCE;
    if (whence == AVSEEK_SIZE)
      return static_cast<std::int64_t>(n.bytes.size());
    const std::int64_t base = whence == SEEK_SET   ? 0
                              : whence == SEEK_CUR ? static_cast<std::int64_t>(n.at)
                              : whence == SEEK_END ? static_cast<std::int64_t>(n.bytes.size())
                                                   : -1;
    if (base < 0 || offset < -base)
      return AVERROR(EINVAL);
    if (offset > static_cast<std::int64_t>(n.maximum) - base) {
      n.capacity = true;
      return AVERROR(ENOSPC);
    }
    n.at = static_cast<std::size_t>(base + offset);
    return static_cast<std::int64_t>(n.at);
  }
  bool Receive(AVCodecContext *codec, AVStream *stream, bool draining = false) {
    for (;;) {
      if (token.IsCancellationRequested())
        return false;
      const auto status = avcodec_receive_packet(codec, packet);
      if (status == AVERROR_EOF)
        return true;
      if (status == AVERROR(EAGAIN))
        return !draining;
      if (status < 0)
        return false;
      if (++packets > 2048) {
        capacity = true;
        return false;
      }
      if (packet->duration <= 0)
        packet->duration = codec == video ? 1 : codec->frame_size;
      av_packet_rescale_ts(packet, codec->time_base, stream->time_base);
      packet->stream_index = stream->index;
      if (av_interleaved_write_frame(format, packet) < 0)
        return false;
      av_packet_unref(packet);
    }
  }
};
} // namespace
std::array<std::uint32_t, 4> EncoderLibraryVersions() noexcept {
  return {avformat_version(), avcodec_version(), avutil_version(), swscale_version()};
}
CaptureEncodeResult EncodeCaptureClip(const CpuCaptureInput &input, CaptureEncodeLimits limits,
                                      const core::CancellationToken &token) {
  if (!Limits(limits) || !Input(input))
    return {CaptureEncodeError::InvalidInput};
  if (token.IsCancellationRequested())
    return {CaptureEncodeError::Cancelled};
  Native n(limits.maximum_output_bytes, token);
  const auto fail = [&](CaptureEncodeError error = CaptureEncodeError::Codec) {
    return CaptureEncodeResult{token.IsCancellationRequested() ? CaptureEncodeError::Cancelled
                               : n.capacity                    ? CaptureEncodeError::Capacity
                               : n.unavailable                 ? CaptureEncodeError::Unavailable
                                                               : error};
  };
  const auto *video_codec = avcodec_find_encoder_by_name("libx264");
  const auto *audio_codec = input.audio_rate ? avcodec_find_encoder_by_name("aac") : nullptr;
  if (!video_codec || (input.audio_rate && !audio_codec))
    return fail(CaptureEncodeError::Unsupported);
  if (avformat_alloc_output_context2(&n.format, nullptr, "mp4", nullptr) < 0 || !n.format)
    return fail(CaptureEncodeError::Unavailable);
  auto *buffer = static_cast<unsigned char *>(av_malloc(32768));
  if (!buffer)
    return fail(CaptureEncodeError::Unavailable);
  n.io = avio_alloc_context(buffer, 32768, 1, &n, nullptr, &Native::Write, &Native::Seek);
  if (!n.io) {
    av_free(buffer);
    return fail(CaptureEncodeError::Unavailable);
  }
  n.format->pb = n.io;
  n.io->seekable = AVIO_SEEKABLE_NORMAL;
  n.format->flags |= AVFMT_FLAG_CUSTOM_IO;
  n.format->io_open = [](AVFormatContext *, AVIOContext **, const char *, int, AVDictionary **) {
    return AVERROR(EACCES);
  };
  n.format->interrupt_callback = {
      [](void *p) { return static_cast<Native *>(p)->token.IsCancellationRequested() ? 1 : 0; },
      &n};
  n.video = avcodec_alloc_context3(video_codec);
  n.vs = avformat_new_stream(n.format, nullptr);
  n.packet = av_packet_alloc();
  n.vf = av_frame_alloc();
  n.rgb = av_frame_alloc();
  if (!n.video || !n.vs || !n.packet || !n.vf || !n.rgb)
    return fail(CaptureEncodeError::Unavailable);
  n.video->width = static_cast<int>(input.width);
  n.video->height = static_cast<int>(input.height);
  n.video->time_base = {1, static_cast<int>(input.frames_per_second)};
  n.video->framerate = {static_cast<int>(input.frames_per_second), 1};
  n.video->pix_fmt = AV_PIX_FMT_YUV420P;
  n.video->thread_count = 1;
  n.video->gop_size = static_cast<int>(input.frames_per_second);
  n.video->max_b_frames = 2;
  n.video->color_range = AVCOL_RANGE_MPEG;
  n.video->colorspace = AVCOL_SPC_BT709;
  n.video->color_primaries = AVCOL_PRI_BT709;
  n.video->color_trc = AVCOL_TRC_BT709;
  n.video->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  AVDictionary *options{};
  av_dict_set(&options, "preset", "veryfast", 0);
  av_dict_set(&options, "crf", "18", 0);
  const auto video_open = avcodec_open2(n.video, video_codec, &options);
  const bool extra_options = av_dict_count(options) != 0;
  av_dict_free(&options);
  if (video_open < 0 || extra_options)
    return fail();
  if (n.video->extradata_size > 65536)
    return fail(CaptureEncodeError::Capacity);
  n.vs->time_base = n.video->time_base;
  n.vs->avg_frame_rate = n.video->framerate;
  if (avcodec_parameters_from_context(n.vs->codecpar, n.video) < 0)
    return fail();
  n.vf->format = n.video->pix_fmt;
  n.vf->width = n.video->width;
  n.vf->height = n.video->height;
  n.vf->color_range = n.video->color_range;
  n.vf->colorspace = n.video->colorspace;
  n.vf->color_primaries = n.video->color_primaries;
  n.vf->color_trc = n.video->color_trc;
  if (av_frame_get_buffer(n.vf, 32) < 0)
    return fail(CaptureEncodeError::Unavailable);
  n.rgb->format = AV_PIX_FMT_RGBA;
  n.rgb->width = n.video->width;
  n.rgb->height = n.video->height;
  if (av_frame_get_buffer(n.rgb, 32) < 0)
    return fail(CaptureEncodeError::Unavailable);
  n.conversion =
      sws_getContext(n.video->width, n.video->height, AV_PIX_FMT_RGBA, n.video->width,
                     n.video->height, n.video->pix_fmt, SWS_BILINEAR, nullptr, nullptr, nullptr);
  if (!n.conversion ||
      sws_setColorspaceDetails(n.conversion, sws_getCoefficients(SWS_CS_ITU709), 1,
                               sws_getCoefficients(SWS_CS_ITU709), 0, 0, 1 << 16, 1 << 16) < 0)
    return fail();
  if (input.audio_rate) {
    n.audio = avcodec_alloc_context3(audio_codec);
    n.as = avformat_new_stream(n.format, nullptr);
    n.af = av_frame_alloc();
    if (!n.audio || !n.as || !n.af)
      return fail(CaptureEncodeError::Unavailable);
    n.audio->sample_rate = static_cast<int>(input.audio_rate);
    n.audio->sample_fmt = AV_SAMPLE_FMT_FLTP;
    n.audio->time_base = {1, static_cast<int>(input.audio_rate)};
    n.audio->profile = AacLow;
    n.audio->thread_count = 1;
    n.audio->bit_rate = input.audio_channels == 1 ? 64000 : 128000;
    av_channel_layout_default(&n.audio->ch_layout, static_cast<int>(input.audio_channels));
    n.audio->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(n.audio, audio_codec, nullptr) < 0 || n.audio->frame_size != 1024 ||
        !(audio_codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME))
      return fail(CaptureEncodeError::Unsupported);
    if (n.audio->extradata_size > 65536)
      return fail(CaptureEncodeError::Capacity);
    n.as->time_base = n.audio->time_base;
    if (avcodec_parameters_from_context(n.as->codecpar, n.audio) < 0)
      return fail();
    n.af->format = n.audio->sample_fmt;
    n.af->sample_rate = n.audio->sample_rate;
    n.af->nb_samples = n.audio->frame_size;
    if (av_channel_layout_copy(&n.af->ch_layout, &n.audio->ch_layout) < 0 ||
        av_frame_get_buffer(n.af, 0) < 0)
      return fail(CaptureEncodeError::Unavailable);
  }
  if (avformat_write_header(n.format, nullptr) < 0)
    return fail();
  std::size_t video_at = 0, audio_at = 0;
  const auto audio_frames = input.audio_channels ? input.pcm.size() / input.audio_channels : 0;
  while (video_at < input.rgba.size() || audio_at < audio_frames) {
    if (token.IsCancellationRequested())
      return fail();
    if (video_at < input.rgba.size() &&
        (audio_at == audio_frames || video_at * std::uint64_t(input.audio_rate) <=
                                         audio_at * std::uint64_t(input.frames_per_second))) {
      if (av_frame_make_writable(n.vf) < 0 || av_frame_make_writable(n.rgb) < 0)
        return fail(CaptureEncodeError::Unavailable);
      // Caller frames are tightly packed; swscale receives native padded planes, including at
      // non-SIMD-aligned widths, so optimized readers cannot overread the caller allocation.
      for (std::uint32_t row = 0; row < input.height; ++row)
        std::memcpy(n.rgb->data[0] + row * n.rgb->linesize[0],
                    input.rgba[video_at].data() + std::size_t(row) * input.width * 4,
                    input.width * 4);
      if (sws_scale(n.conversion, n.rgb->data, n.rgb->linesize, 0, n.video->height, n.vf->data,
                    n.vf->linesize) != n.video->height)
        return fail();
      n.vf->pts = static_cast<std::int64_t>(video_at++);
      if (avcodec_send_frame(n.video, n.vf) < 0 || !n.Receive(n.video, n.vs))
        return fail();
    } else {
      n.af->nb_samples = static_cast<int>(std::min<std::size_t>(1024, audio_frames - audio_at));
      if (av_frame_make_writable(n.af) < 0)
        return fail(CaptureEncodeError::Unavailable);
      for (std::uint32_t c = 0; c < input.audio_channels; ++c)
        for (int i = 0; i < n.af->nb_samples; ++i)
          reinterpret_cast<float *>(n.af->data[c])[i] =
              input.pcm[(audio_at + static_cast<std::size_t>(i)) * input.audio_channels + c];
      n.af->pts = static_cast<std::int64_t>(audio_at);
      audio_at += static_cast<std::size_t>(n.af->nb_samples);
      if (avcodec_send_frame(n.audio, n.af) < 0 || !n.Receive(n.audio, n.as))
        return fail();
    }
  }
  if (avcodec_send_frame(n.video, nullptr) < 0 || !n.Receive(n.video, n.vs, true))
    return fail();
  if (n.audio && (avcodec_send_frame(n.audio, nullptr) < 0 || !n.Receive(n.audio, n.as, true)))
    return fail();
  if (av_write_trailer(n.format) < 0)
    return fail();
  avio_flush(n.io);
  if (n.io->error < 0 || n.capacity || n.unavailable || token.IsCancellationRequested() ||
      n.bytes.empty())
    return fail();
  EncodedCaptureClip output{input.clip,
                            input.epoch,
                            input.width,
                            input.height,
                            input.frames_per_second,
                            static_cast<std::uint32_t>(input.rgba.size()),
                            input.audio_rate,
                            input.audio_channels,
                            static_cast<std::uint32_t>(audio_frames),
                            n.video->codec->name,
                            n.audio ? n.audio->codec->name : "",
                            std::move(n.bytes)};
  return {CaptureEncodeError::None, std::move(output)};
}

struct CaptureClipEncoder::Implementation final {
  CaptureEncodeLimits limits;
  CaptureEncoderState state{CaptureEncoderState::Idle};
  CaptureEncodeError error{CaptureEncodeError::None};
  std::uint64_t epoch{1}, work_epoch{};
  bool active{}, cancelled{};
  core::JobHandle job;
  core::CancellationSource cancellation;
  std::shared_ptr<CaptureEncodeResult> result;
  std::optional<EncodedCaptureClip> ready;
  explicit Implementation(CaptureEncodeLimits l) : limits(l) {
    if (!Limits(l))
      throw std::invalid_argument("invalid capture output limit");
  }
  ~Implementation() {
    if (active)
      cancellation.Cancel();
  }
};
CaptureClipEncoder::CaptureClipEncoder(CaptureEncodeLimits limits)
    : implementation_(std::make_unique<Implementation>(limits)) {}
CaptureClipEncoder::~CaptureClipEncoder() = default;
bool CaptureClipEncoder::Begin(core::JobSystem &jobs, const CpuCaptureInput &input) {
  auto &s = *implementation_;
  if (jobs.IsWorkerThread() || jobs.WorkerCount() == 0 || s.active || s.ready ||
      input.epoch != s.epoch || !Input(input))
    return false;
  auto owned = std::make_shared<const CpuCaptureInput>(input);
  auto result = std::make_shared<CaptureEncodeResult>();
  core::CancellationSource cancellation;
  core::JobDescriptor d;
  d.cancellation = cancellation.Token();
  d.debug_name = "Media.CaptureCpuEncode";
  d.function = [owned, result, limits = s.limits](const auto &token) {
    *result = EncodeCaptureClip(*owned, limits, token);
  };
  core::JobHandle job;
  try {
    job = jobs.Submit(std::move(d));
  } catch (const std::logic_error &) {
    return false;
  }
  s.job = std::move(job);
  s.result = std::move(result);
  s.cancellation = std::move(cancellation);
  s.work_epoch = input.epoch;
  s.active = true;
  s.cancelled = false;
  s.state = CaptureEncoderState::Encoding;
  s.error = CaptureEncodeError::None;
  return true;
}
bool CaptureClipEncoder::Collect() {
  auto &s = *implementation_;
  if (!s.active)
    return false;
  const auto status = s.job.Status();
  if (status == core::JobStatus::Queued || status == core::JobStatus::Running)
    return false;
  if (s.cancelled || s.work_epoch != s.epoch || status == core::JobStatus::Cancelled) {
    s.state = CaptureEncoderState::Cancelled;
    s.error = CaptureEncodeError::Cancelled;
  } else if (status == core::JobStatus::Failed) {
    s.state = CaptureEncoderState::Failed;
    s.error = CaptureEncodeError::Unavailable;
  } else if (s.result->error != CaptureEncodeError::None || !s.result->output) {
    s.state = s.result->error == CaptureEncodeError::Cancelled ? CaptureEncoderState::Cancelled
                                                               : CaptureEncoderState::Failed;
    s.error =
        s.result->error == CaptureEncodeError::None ? CaptureEncodeError::Codec : s.result->error;
  } else {
    s.ready = std::move(s.result->output);
    s.state = CaptureEncoderState::Ready;
    s.error = CaptureEncodeError::None;
  }
  s.job = {};
  s.result.reset();
  s.active = false;
  return true;
}
std::optional<EncodedCaptureClip> CaptureClipEncoder::Take() {
  auto &s = *implementation_;
  if (!s.ready)
    return {};
  auto output = std::move(s.ready);
  s.ready.reset();
  s.state = CaptureEncoderState::Idle;
  return output;
}
void CaptureClipEncoder::Cancel() {
  auto &s = *implementation_;
  if (s.active) {
    s.cancellation.Cancel();
    s.cancelled = true;
  }
  s.ready.reset();
  s.state = CaptureEncoderState::Cancelled;
  s.error = CaptureEncodeError::Cancelled;
}
bool CaptureClipEncoder::Reset(std::uint64_t epoch) {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch)
    return false;
  Cancel();
  s.epoch = epoch;
  if (!s.active) {
    s.state = CaptureEncoderState::Idle;
    s.error = CaptureEncodeError::None;
  }
  return true;
}
CaptureEncoderState CaptureClipEncoder::State() const noexcept { return implementation_->state; }
CaptureEncodeError CaptureClipEncoder::Error() const noexcept { return implementation_->error; }
bool CaptureClipEncoder::Active() const noexcept { return implementation_->active; }
std::uint64_t CaptureClipEncoder::Epoch() const noexcept { return implementation_->epoch; }
} // namespace nexora::media
