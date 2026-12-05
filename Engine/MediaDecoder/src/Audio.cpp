#include "Nexora/MediaDecoder/Audio.h"
#include "SegmentInput.h"
#include "TrackDecode.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace nexora::media {
namespace {
using detail::Input;
bool Limits(AudioDecodeLimits l) {
  return l.maximum_sample_rate >= 8000 && l.maximum_sample_rate <= 48000 &&
         l.maximum_channels >= 1 && l.maximum_channels <= 2 && l.maximum_sample_frames &&
         l.maximum_sample_frames <= 48000 * 60 && l.maximum_output_bytes &&
         l.maximum_output_bytes <= 24U * 1024U * 1024U;
}
bool Layout(const AVChannelLayout &layout, int channels) {
  const AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO, stereo = AV_CHANNEL_LAYOUT_STEREO;
  return layout.nb_channels == channels &&
         av_channel_layout_compare(&layout, channels == 1 ? &mono : &stereo) == 0;
}
struct Native final : detail::MemorySegment {
  using MemorySegment::MemorySegment;
  AVCodecContext *codec{};
  AVPacket *packet{};
  AVFrame *frame{};
  ~Native() {
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec);
  }
};
bool Terminal(core::JobStatus s) {
  return s != core::JobStatus::Queued && s != core::JobStatus::Running;
}
#if defined(AV_PROFILE_AAC_LOW)
constexpr int kAacLow = AV_PROFILE_AAC_LOW;
#else
constexpr int kAacLow = FF_PROFILE_AAC_LOW;
#endif
} // namespace

AudioDecodeResult detail::DecodeAudioTrack(const EncodedSegment &encoded, AudioDecodeLimits limits,
                                           const core::CancellationToken &token, bool multiplexed,
                                           TrackTimestamp *origin) {
  if (!Limits(limits) || !Input(encoded))
    return {AudioDecodeError::InvalidInput};
  if (token.IsCancellationRequested())
    return {AudioDecodeError::Cancelled};
  if (!detail::Boxes(encoded.initialization, true) || !detail::Boxes(encoded.media, false))
    return {AudioDecodeError::Container};
  Native n(encoded, token);
  const auto fail = [&](AudioDecodeError error) {
    return AudioDecodeResult{token.IsCancellationRequested() ? AudioDecodeError::Cancelled : error};
  };
  const auto opened = n.Open();
  if (opened != detail::OpenError::None)
    return fail(opened == detail::OpenError::Container ? AudioDecodeError::Container
                                                       : AudioDecodeError::Unavailable);
  const auto track = detail::SelectTrack(*n.format, false, multiplexed);
  if (track < 0)
    return fail(AudioDecodeError::Unsupported);
  const auto *stream = n.format->streams[track];
  const auto *p = stream->codecpar;
  if (p->codec_type != AVMEDIA_TYPE_AUDIO || p->codec_id != AV_CODEC_ID_AAC ||
      p->extradata_size <= 0 || p->extradata_size > 65536 || stream->time_base.num <= 0 ||
      stream->time_base.den <= 0)
    return fail(AudioDecodeError::Unsupported);
  const auto *decoder = avcodec_find_decoder_by_name("aac");
  if (!decoder)
    return fail(AudioDecodeError::Unavailable);
  n.codec = avcodec_alloc_context3(decoder);
  if (!n.codec || avcodec_parameters_to_context(n.codec, p) < 0)
    return fail(AudioDecodeError::Codec);
  n.codec->thread_count = 1;
  n.codec->thread_type = 0;
  n.codec->pkt_timebase = stream->time_base;
  n.codec->request_sample_fmt = AV_SAMPLE_FMT_FLTP;
  n.codec->err_recognition = AV_EF_CAREFUL | AV_EF_EXPLODE;
  if (avcodec_open2(n.codec, decoder, nullptr) < 0)
    return fail(AudioDecodeError::Codec);
  // MOV sample entries can carry only an unspecified channel count (even a legacy count of2
  // for mono AAC). Native initialization parses the AudioSpecificConfig and owns the effective
  // channel layout. Validate that layout, then require every emitted frame to preserve it.
  const auto channels = n.codec->ch_layout.nb_channels, rate = n.codec->sample_rate;
  if (rate < 8000 || rate > static_cast<int>(limits.maximum_sample_rate) || channels < 1 ||
      channels > static_cast<int>(limits.maximum_channels) || !Layout(n.codec->ch_layout, channels))
    return fail(AudioDecodeError::Unsupported);
  n.packet = av_packet_alloc();
  n.frame = av_frame_alloc();
  if (!n.packet || !n.frame)
    return fail(AudioDecodeError::Unavailable);
  CpuAudioSegment output{encoded.ticket,
                         static_cast<std::uint32_t>(rate),
                         static_cast<std::uint32_t>(channels),
                         {},
                         0};
  std::uint64_t frames = 0;
  std::optional<std::int64_t> first_pts, previous_pts;
  auto error = AudioDecodeError::None;
  const auto drain = [&]() {
    for (;;) {
      if (token.IsCancellationRequested()) {
        error = AudioDecodeError::Cancelled;
        return false;
      }
      const auto received = avcodec_receive_frame(n.codec, n.frame);
      if (received == AVERROR(EAGAIN) || received == AVERROR_EOF)
        return true;
      if (received < 0 || n.frame->best_effort_timestamp == AV_NOPTS_VALUE ||
          (n.frame->flags & AV_FRAME_FLAG_CORRUPT) || n.frame->decode_error_flags) {
        error = AudioDecodeError::Codec;
        return false;
      }
      if (n.codec->profile != kAacLow || n.frame->format != AV_SAMPLE_FMT_FLTP ||
          n.frame->sample_rate != rate || !Layout(n.frame->ch_layout, channels) ||
          n.frame->nb_samples <= 0 || n.frame->nb_samples > 2048) {
        error = AudioDecodeError::Unsupported;
        return false;
      }
      const auto pts = n.frame->best_effort_timestamp;
      if (previous_pts && pts <= *previous_pts) {
        error = AudioDecodeError::Codec;
        return false;
      }
      if (!first_pts)
        first_pts = pts;
      const long double relative_samples = (static_cast<long double>(pts) - *first_pts) *
                                           stream->time_base.num * rate / stream->time_base.den;
      if (!std::isfinite(relative_samples) || std::abs(relative_samples - frames) > 1 ||
          frames + n.frame->nb_samples >
              static_cast<long double>(encoded.ticket.duration) * rate + 1) {
        error = AudioDecodeError::Codec;
        return false;
      }
      const auto count = static_cast<std::size_t>(n.frame->nb_samples) * channels;
      if (frames + n.frame->nb_samples > limits.maximum_sample_frames ||
          count > limits.maximum_output_bytes / sizeof(float) - output.samples.size()) {
        error = AudioDecodeError::Capacity;
        return false;
      }
      for (int channel = 0; channel < channels; ++channel)
        if (!n.frame->extended_data || !n.frame->extended_data[channel]) {
          error = AudioDecodeError::Codec;
          return false;
        }
      const auto at = output.samples.size();
      output.samples.resize(at + count);
      for (int sample = 0; sample < n.frame->nb_samples; ++sample) {
        for (int channel = 0; channel < channels; ++channel) {
          const auto value =
              reinterpret_cast<const float *>(n.frame->extended_data[channel])[sample];
          if (!std::isfinite(value)) {
            error = AudioDecodeError::Codec;
            return false;
          }
          output.clipped_samples += value < -1 || value > 1 ? 1 : 0;
          output.samples[at + static_cast<std::size_t>(sample) * channels + channel] =
              std::clamp(value, -1.F, 1.F);
        }
      }
      frames += static_cast<std::uint32_t>(n.frame->nb_samples);
      previous_pts = pts;
      av_frame_unref(n.frame);
    }
  };
  unsigned packets = 0;
  for (;;) {
    if (token.IsCancellationRequested())
      return fail(AudioDecodeError::Cancelled);
    const auto read = av_read_frame(n.format, n.packet);
    if (read == AVERROR_EOF)
      break;
    if (read < 0 || ++packets > 4096 || n.packet->size <= 0 ||
        static_cast<std::size_t>(n.packet->size) > MaximumSegmentBytes)
      return fail(AudioDecodeError::Codec);
    if (n.packet->stream_index != track) {
      if (!multiplexed || n.packet->stream_index < 0 || n.packet->stream_index >= 2)
        return fail(AudioDecodeError::Codec);
      av_packet_unref(n.packet);
      continue;
    }
    const auto sent = avcodec_send_packet(n.codec, n.packet);
    av_packet_unref(n.packet);
    if (sent < 0 || !drain())
      return fail(error == AudioDecodeError::None ? AudioDecodeError::Codec : error);
  }
  if (avcodec_send_packet(n.codec, nullptr) < 0 || !drain())
    return fail(error == AudioDecodeError::None ? AudioDecodeError::Codec : error);
  if (output.samples.empty())
    return fail(AudioDecodeError::Codec);
  if (token.IsCancellationRequested())
    return fail(AudioDecodeError::Cancelled);
  if (origin)
    *origin = {*first_pts, stream->time_base.num, stream->time_base.den};
  return {AudioDecodeError::None, std::move(output)};
}
AudioDecodeResult DecodeAudioSegment(const EncodedSegment &encoded, AudioDecodeLimits limits,
                                     const core::CancellationToken &token) {
  return detail::DecodeAudioTrack(encoded, limits, token, false, nullptr);
}
struct AudioSegmentDecoder::Implementation final {
  AudioDecodeLimits limits;
  core::JobHandle job;
  core::CancellationSource cancellation;
  std::shared_ptr<AudioDecodeResult> result;
  std::optional<CpuAudioSegment> ready;
  std::uint64_t epoch{1}, work_epoch{};
  AudioDecoderState state{AudioDecoderState::Idle};
  AudioDecodeError error{AudioDecodeError::None};
  bool active{}, cancelled{};
  explicit Implementation(AudioDecodeLimits options) : limits(options) {
    if (!Limits(limits))
      throw std::invalid_argument("invalid audio decode bounds");
  }
  ~Implementation() {
    if (active)
      cancellation.Cancel();
  }
};
AudioSegmentDecoder::AudioSegmentDecoder(AudioDecodeLimits limits)
    : implementation_(std::make_unique<Implementation>(limits)) {}
AudioSegmentDecoder::~AudioSegmentDecoder() = default;
bool AudioSegmentDecoder::Begin(core::JobSystem &jobs, const EncodedSegment &encoded) {
  auto &s = *implementation_;
  if (jobs.IsWorkerThread() || s.active || s.ready || !Input(encoded) ||
      encoded.ticket.epoch != s.epoch)
    return false;
  auto input = std::make_shared<EncodedSegment>(encoded);
  auto result = std::make_shared<AudioDecodeResult>();
  core::CancellationSource cancellation;
  core::JobDescriptor descriptor;
  descriptor.cancellation = cancellation.Token();
  descriptor.debug_name = "Media.AACCpuDecode";
  descriptor.function = [input, result, limits = s.limits](const core::CancellationToken &token) {
    *result = DecodeAudioSegment(*input, limits, token);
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
  s.state = AudioDecoderState::Decoding;
  s.error = AudioDecodeError::None;
  return true;
}
bool AudioSegmentDecoder::Collect() {
  auto &s = *implementation_;
  if (!s.active || !Terminal(s.job.Status()))
    return false;
  const auto status = s.job.Status();
  if (s.cancelled || s.work_epoch != s.epoch || status == core::JobStatus::Cancelled) {
    s.state = AudioDecoderState::Cancelled;
    s.error = AudioDecodeError::Cancelled;
  } else if (status == core::JobStatus::Failed) {
    s.state = AudioDecoderState::Failed;
    s.error = AudioDecodeError::Unavailable;
  } else if (s.result->error != AudioDecodeError::None || !s.result->segment) {
    s.state = AudioDecoderState::Failed;
    s.error = s.result->error == AudioDecodeError::None ? AudioDecodeError::Codec : s.result->error;
  } else {
    s.ready = std::move(s.result->segment);
    s.state = AudioDecoderState::Ready;
    s.error = AudioDecodeError::None;
  }
  s.result.reset();
  s.job = {};
  s.active = false;
  return true;
}
std::optional<CpuAudioSegment> AudioSegmentDecoder::Take() {
  auto &s = *implementation_;
  if (!s.ready)
    return std::nullopt;
  auto ready = std::move(s.ready);
  s.ready.reset();
  s.state = AudioDecoderState::Idle;
  return ready;
}
void AudioSegmentDecoder::Cancel() {
  auto &s = *implementation_;
  if (s.active) {
    s.cancellation.Cancel();
    s.cancelled = true;
  }
  s.ready.reset();
  s.state = AudioDecoderState::Cancelled;
  s.error = AudioDecodeError::Cancelled;
}
bool AudioSegmentDecoder::Reset(std::uint64_t epoch) {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch)
    return false;
  Cancel();
  s.epoch = epoch;
  if (!s.active) {
    s.state = AudioDecoderState::Idle;
    s.error = AudioDecodeError::None;
  }
  return true;
}
AudioDecoderState AudioSegmentDecoder::State() const noexcept { return implementation_->state; }
AudioDecodeError AudioSegmentDecoder::Error() const noexcept { return implementation_->error; }
std::uint64_t AudioSegmentDecoder::Epoch() const noexcept { return implementation_->epoch; }
bool AudioSegmentDecoder::Active() const noexcept { return implementation_->active; }
} // namespace nexora::media
