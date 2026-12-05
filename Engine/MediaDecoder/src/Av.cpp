#include "Nexora/MediaDecoder/Av.h"
#include "TrackDecode.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace nexora::media {
namespace {
using detail::Input;
bool Limits(const AvDecodeLimits &l) {
  return l.video.maximum_width && l.video.maximum_width <= 1920 && l.video.maximum_height &&
         l.video.maximum_height <= 1080 && l.video.maximum_frames &&
         l.video.maximum_frames <= 120 && l.video.maximum_output_bytes &&
         l.video.maximum_output_bytes <= 64U * 1024U * 1024U &&
         l.audio.maximum_sample_rate >= 8000 && l.audio.maximum_sample_rate <= 48000 &&
         l.audio.maximum_channels && l.audio.maximum_channels <= 2 &&
         l.audio.maximum_sample_frames && l.audio.maximum_sample_frames <= 48000U * 60U &&
         l.audio.maximum_output_bytes && l.audio.maximum_output_bytes <= 24U * 1024U * 1024U &&
         l.maximum_output_bytes && l.maximum_output_bytes <= 88U * 1024U * 1024U;
}
bool Terminal(core::JobStatus s) {
  return s != core::JobStatus::Queued && s != core::JobStatus::Running;
}
template <class Error> AvDecodeError Translate(Error error) {
  switch (error) {
  case Error::None:
    return AvDecodeError::None;
  case Error::InvalidInput:
    return AvDecodeError::InvalidInput;
  case Error::Container:
    return AvDecodeError::Container;
  case Error::Unsupported:
    return AvDecodeError::Unsupported;
  case Error::Codec:
    return AvDecodeError::Codec;
  case Error::Capacity:
    return AvDecodeError::Capacity;
  case Error::Cancelled:
    return AvDecodeError::Cancelled;
  case Error::Unavailable:
    return AvDecodeError::Unavailable;
  }
  return AvDecodeError::Unavailable;
}
std::optional<long double> Seconds(detail::TrackTimestamp t) {
  if (t.numerator <= 0 || t.denominator <= 0)
    return {};
  const auto seconds = static_cast<long double>(t.pts) * t.numerator / t.denominator;
  if (!std::isfinite(seconds) || std::abs(seconds) > 1e9L)
    return {};
  return seconds;
}
} // namespace
AvDecodeResult DecodeAvSegment(const EncodedSegment &encoded, AvDecodeLimits limits,
                               const core::CancellationToken &token) {
  if (!Limits(limits) || !Input(encoded))
    return {AvDecodeError::InvalidInput};
  if (token.IsCancellationRequested())
    return {AvDecodeError::Cancelled};
  detail::TrackTimestamp vclock, aclock;
  limits.video.maximum_output_bytes =
      std::min(limits.video.maximum_output_bytes, limits.maximum_output_bytes);
  auto video = detail::DecodeVideoTrack(encoded, limits.video, token, true, &vclock);
  if (video.error != VideoDecodeError::None || !video.segment)
    return {video.error == VideoDecodeError::None ? AvDecodeError::Codec : Translate(video.error)};
  std::size_t video_bytes = 0;
  for (const auto &frame : video.segment->frames)
    video_bytes += frame.rgba.size();
  if (video_bytes >= limits.maximum_output_bytes)
    return {AvDecodeError::Capacity};
  limits.audio.maximum_output_bytes =
      std::min(limits.audio.maximum_output_bytes, limits.maximum_output_bytes - video_bytes);
  auto audio = detail::DecodeAudioTrack(encoded, limits.audio, token, true, &aclock);
  if (audio.error != AudioDecodeError::None || !audio.segment)
    return {audio.error == AudioDecodeError::None ? AvDecodeError::Codec : Translate(audio.error)};
  const auto v = Seconds(vclock), a = Seconds(aclock);
  if (!v || !a)
    return {AvDecodeError::Timing};
  const auto origin = std::min(*v, *a);
  const double video_delay = static_cast<double>(*v - origin),
               audio_delay = static_cast<double>(*a - origin);
  const double start = encoded.ticket.start, end = start + encoded.ticket.duration;
  if (!std::isfinite(video_delay) || !std::isfinite(audio_delay) || video_delay < 0 ||
      audio_delay < 0 || video_delay >= encoded.ticket.duration ||
      audio_delay >= encoded.ticket.duration)
    return {AvDecodeError::Timing};
  std::optional<double> previous;
  for (auto &frame : video.segment->frames) {
    frame.presentation_time += video_delay;
    if (!std::isfinite(frame.presentation_time) || frame.presentation_time < start ||
        frame.presentation_time >= end || (previous && frame.presentation_time <= *previous))
      return {AvDecodeError::Timing};
    previous = frame.presentation_time;
  }
  const double audio_start = start + audio_delay;
  const auto &sound = *audio.segment;
  const auto frames = sound.samples.size() / sound.channels;
  const long double audio_end =
      static_cast<long double>(audio_start) + static_cast<long double>(frames) / sound.sample_rate;
  if (!std::isfinite(audio_start) || audio_start < start || audio_start >= end ||
      audio_end > static_cast<long double>(end) + 1.L / sound.sample_rate)
    return {AvDecodeError::Timing};
  if (token.IsCancellationRequested())
    return {AvDecodeError::Cancelled};
  return {AvDecodeError::None,
          CpuAvSegment{std::move(*video.segment), std::move(*audio.segment), audio_start}};
}
struct AvSegmentDecoder::Implementation final {
  AvDecodeLimits limits;
  core::JobHandle job;
  core::CancellationSource cancellation;
  std::shared_ptr<AvDecodeResult> result;
  std::optional<CpuAvSegment> ready;
  std::uint64_t epoch{1}, work_epoch{};
  AvDecoderState state{AvDecoderState::Idle};
  AvDecodeError error{AvDecodeError::None};
  bool active{}, cancelled{};
  explicit Implementation(AvDecodeLimits options) : limits(options) {
    if (!Limits(limits))
      throw std::invalid_argument("invalid A/V decode bounds");
  }
  ~Implementation() {
    if (active)
      cancellation.Cancel();
  }
};
AvSegmentDecoder::AvSegmentDecoder(AvDecodeLimits limits)
    : implementation_(std::make_unique<Implementation>(limits)) {}
AvSegmentDecoder::~AvSegmentDecoder() = default;
bool AvSegmentDecoder::Begin(core::JobSystem &jobs, const EncodedSegment &encoded) {
  auto &s = *implementation_;
  if (jobs.IsWorkerThread() || s.active || s.ready || !Input(encoded) ||
      encoded.ticket.epoch != s.epoch)
    return false;
  auto input = std::make_shared<EncodedSegment>(encoded);
  auto result = std::make_shared<AvDecodeResult>();
  core::CancellationSource cancellation;
  core::JobDescriptor descriptor;
  descriptor.cancellation = cancellation.Token();
  descriptor.debug_name = "Media.AVCpuDecode";
  descriptor.function = [input, result, limits = s.limits](const core::CancellationToken &token) {
    *result = DecodeAvSegment(*input, limits, token);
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
  s.state = AvDecoderState::Decoding;
  s.error = AvDecodeError::None;
  return true;
}
bool AvSegmentDecoder::Collect() {
  auto &s = *implementation_;
  if (!s.active || !Terminal(s.job.Status()))
    return false;
  const auto status = s.job.Status();
  if (s.cancelled || s.work_epoch != s.epoch || status == core::JobStatus::Cancelled) {
    s.state = AvDecoderState::Cancelled;
    s.error = AvDecodeError::Cancelled;
  } else if (status == core::JobStatus::Failed) {
    s.state = AvDecoderState::Failed;
    s.error = AvDecodeError::Unavailable;
  } else if (s.result->error != AvDecodeError::None || !s.result->segment) {
    s.state = AvDecoderState::Failed;
    s.error = s.result->error == AvDecodeError::None ? AvDecodeError::Codec : s.result->error;
  } else {
    s.ready = std::move(s.result->segment);
    s.state = AvDecoderState::Ready;
    s.error = AvDecodeError::None;
  }
  s.result.reset();
  s.job = {};
  s.active = false;
  return true;
}
std::optional<CpuAvSegment> AvSegmentDecoder::Take() {
  auto &s = *implementation_;
  if (!s.ready)
    return std::nullopt;
  auto ready = std::move(s.ready);
  s.ready.reset();
  s.state = AvDecoderState::Idle;
  return ready;
}
void AvSegmentDecoder::Cancel() {
  auto &s = *implementation_;
  if (s.active) {
    s.cancellation.Cancel();
    s.cancelled = true;
  }
  s.ready.reset();
  s.state = AvDecoderState::Cancelled;
  s.error = AvDecodeError::Cancelled;
}
bool AvSegmentDecoder::Reset(std::uint64_t epoch) {
  auto &s = *implementation_;
  if (!epoch || epoch <= s.epoch)
    return false;
  Cancel();
  s.epoch = epoch;
  if (!s.active) {
    s.state = AvDecoderState::Idle;
    s.error = AvDecodeError::None;
  }
  return true;
}
AvDecoderState AvSegmentDecoder::State() const noexcept { return implementation_->state; }
AvDecodeError AvSegmentDecoder::Error() const noexcept { return implementation_->error; }
std::uint64_t AvSegmentDecoder::Epoch() const noexcept { return implementation_->epoch; }
bool AvSegmentDecoder::Active() const noexcept { return implementation_->active; }
} // namespace nexora::media
