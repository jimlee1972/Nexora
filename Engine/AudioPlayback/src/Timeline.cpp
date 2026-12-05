#include "Nexora/AudioPlayback/Timeline.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <vector>
namespace nexora::runtime::audio {
namespace {
bool ValidValue(DspAutomationTarget target, float value) noexcept {
  if (!std::isfinite(value))
    return false;
  if (target.parameter == DspParameter::EdgeGain)
    return target.node != DspGraphOutput && target.to != DspGraphInput &&
           target.node != target.to && value >= -16 && value <= 16;
  if (!target.node || target.node == DspGraphOutput || target.to)
    return false;
  switch (target.parameter) {
  case DspParameter::NodeGain:
    return value >= 0 && value <= 16;
  case DspParameter::Threshold:
    return value >= .0001F && value <= 1;
  case DspParameter::ConvolutionWet:
  case DspParameter::DelayWet:
    return value >= 0 && value <= 1;
  case DspParameter::DelayFeedback:
    return value >= 0 && value <= .95F;
  default:
    return false;
  }
}
std::uint64_t FirstSample(double time, std::uint32_t rate) noexcept {
  auto n = static_cast<std::uint64_t>(std::ceil(time * rate));
  // Compare using the same time expression as EvaluateAt, including nonintegral keys.
  while (double(n) / rate < time)
    ++n;
  while (n && double(n - 1) / rate >= time)
    --n;
  return n;
}
} // namespace
struct DspTimelinePlayer::Implementation final {
  struct Track final {
    std::string name;
    DspAutomationTarget target;
    std::vector<std::uint64_t> boundaries;
  };
  presentation_v2::Timeline source;
  std::vector<Track> tracks;
  std::uint32_t rate{};
  std::uint64_t duration{}, cursor{}, loops{};
  bool loop{}, playing{};
  std::array<DspAutomationEvent, MaximumDspAutomationEvents> events{};
};
DspTimelinePlayer::DspTimelinePlayer(std::unique_ptr<Implementation> s)
    : implementation_(std::move(s)) {}
DspTimelinePlayer::~DspTimelinePlayer() = default;
std::unique_ptr<DspTimelinePlayer>
DspTimelinePlayer::Create(const presentation_v2::Timeline &source,
                          std::span<const DspTimelineBinding> bindings, std::uint32_t rate,
                          bool loop, DspTimelineLimits limits) {
  const auto tracks = source.Tracks();
  if (rate < 8000 || rate > 192000 || !std::isfinite(source.Duration()) || source.Duration() <= 0 ||
      source.Duration() > 86400 || !limits.maximum_tracks || limits.maximum_tracks > 64 ||
      !limits.maximum_keys || limits.maximum_keys > 8192 || !limits.maximum_keys_per_track ||
      limits.maximum_keys_per_track > 1024 || tracks.empty() ||
      tracks.size() > limits.maximum_tracks || bindings.size() != tracks.size())
    return {};
  std::size_t keys = 0;
  for (const auto &track : tracks) {
    if (track.binding.empty() || track.binding.size() > 128 ||
        !std::ranges::all_of(track.binding, [](unsigned char c) { return c >= 32 && c != 127; }) ||
        track.keys.empty() || track.keys.size() > limits.maximum_keys_per_track ||
        track.keys.size() > limits.maximum_keys - keys)
      return {};
    keys += track.keys.size();
    const auto binding = std::ranges::find(bindings, track.binding, &DspTimelineBinding::track);
    if (binding == bindings.end() ||
        std::ranges::count(bindings, track.binding, &DspTimelineBinding::track) != 1 ||
        std::ranges::count(bindings, binding->target, &DspTimelineBinding::target) != 1 ||
        !std::ranges::all_of(
            track.keys, [&](const auto &key) { return ValidValue(binding->target, key.value); }))
      return {};
  }
  auto s = std::make_unique<Implementation>();
  s->source = source;
  s->source.Seek(0);
  s->rate = rate;
  s->loop = loop;
  s->duration = FirstSample(source.Duration(), rate);
  for (const auto &track : tracks) {
    const auto binding = std::ranges::find(bindings, track.binding, &DspTimelineBinding::track);
    Implementation::Track prepared{track.binding, binding->target, {}};
    prepared.boundaries.reserve(track.keys.size());
    for (const auto &key : track.keys) {
      const auto boundary = FirstSample(key.time, rate);
      if (prepared.boundaries.empty() || prepared.boundaries.back() != boundary)
        prepared.boundaries.push_back(boundary);
    }
    s->tracks.push_back(std::move(prepared));
  }
  return std::unique_ptr<DspTimelinePlayer>(new DspTimelinePlayer(std::move(s)));
}
bool DspTimelinePlayer::Play() noexcept {
  auto &s = *implementation_;
  if (s.cursor == s.duration)
    return false;
  s.playing = true;
  return true;
}
void DspTimelinePlayer::Pause() noexcept { implementation_->playing = false; }
bool DspTimelinePlayer::Seek(std::uint64_t frame) noexcept {
  auto &s = *implementation_;
  if (frame > s.duration)
    return false;
  s.cursor = s.loop && frame == s.duration ? 0 : frame;
  s.loops = 0;
  if (s.cursor == s.duration)
    s.playing = false;
  return true;
}
DspTimelineStep DspTimelinePlayer::Pump(AudioPlayback &audio, std::uint32_t frames) {
  auto &s = *implementation_;
  if (!frames || frames > DspChain::MaximumFrames || audio.SampleRate() != s.rate)
    return {DspTimelineStatus::Invalid, 0};
  if (s.cursor == s.duration)
    return {DspTimelineStatus::Completed, 0};
  if (!s.playing)
    return {DspTimelineStatus::Paused, 0};
  if (!audio.OutputAvailable())
    return {DspTimelineStatus::Unavailable, 0};
  const auto count =
      s.loop ? frames
             : static_cast<std::uint32_t>(std::min<std::uint64_t>(frames, s.duration - s.cursor));
  if (count > UINT64_MAX - audio.MixedFrames())
    return {DspTimelineStatus::Invalid, 0};
  std::size_t event_count = 0;
  const auto append = [&](std::uint32_t frame, const Implementation::Track &track,
                          std::uint64_t sample, std::uint32_t ramp) {
    if (event_count == s.events.size())
      return false;
    const auto value = s.source.EvaluateAt(track.name, double(sample) / s.rate);
    s.events[event_count++] = {frame, track.target, *value, ramp};
    return true;
  };
  for (const auto &track : s.tracks) {
    std::uint32_t offset = 0;
    std::uint64_t cursor = s.cursor;
    while (offset < count) {
      const auto first = cursor + 1;
      const auto next = std::ranges::upper_bound(track.boundaries, first);
      const auto last =
          next == track.boundaries.end() ? s.duration : std::min(s.duration, *next - 1);
      const auto span =
          static_cast<std::uint32_t>(std::min<std::uint64_t>(last - first + 1, count - offset));
      if (!append(offset, track, first, 0) ||
          (span > 1 && !append(offset + 1, track, first + span - 1, span - 1)))
        return {DspTimelineStatus::Capacity, 0};
      offset += span;
      cursor += span;
      if (s.loop && cursor == s.duration)
        cursor = 0;
    }
  }
  auto events = std::span(s.events).first(event_count);
  std::ranges::sort(events, {}, [](const DspAutomationEvent &e) {
    return std::tuple(e.frame, e.target.node, e.target.to, e.target.parameter);
  });
  const auto total = s.cursor + count;
  const auto loops = s.loop ? total / s.duration : 0;
  if (loops > UINT64_MAX - s.loops || !audio.ValidateDspAutomation(count, events))
    return {DspTimelineStatus::Invalid, 0};
  const auto before = audio.MixedFrames();
  const bool accepted = audio.Pump(count, events);
  const auto mixed = audio.MixedFrames() - before;
  if (mixed != count)
    return {DspTimelineStatus::Unavailable, 0};
  s.cursor = s.loop ? total % s.duration : total;
  s.loops += loops;
  if (s.cursor == s.duration)
    s.playing = false;
  return {accepted ? DspTimelineStatus::Accepted : DspTimelineStatus::ConsumedOutputFailure, count};
}
std::uint64_t DspTimelinePlayer::Frame() const noexcept { return implementation_->cursor; }
std::uint64_t DspTimelinePlayer::DurationFrames() const noexcept {
  return implementation_->duration;
}
std::uint64_t DspTimelinePlayer::LoopCount() const noexcept { return implementation_->loops; }
bool DspTimelinePlayer::Playing() const noexcept { return implementation_->playing; }
double DspTimelinePlayer::Time() const noexcept {
  const auto &s = *implementation_;
  return std::min(s.source.Duration(), double(s.cursor) / s.rate);
}
} // namespace nexora::runtime::audio
