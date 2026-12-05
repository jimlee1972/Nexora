#include "Nexora/AudioPlayback/Timeline.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>
#include <vector>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
} // namespace allocation_probe
using namespace nexora::runtime;
using namespace nexora::runtime::audio;
using presentation_v2::Timeline;
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected,
          std::source_location at = std::source_location::current()) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > 2e-6) {
    std::cerr << "timeline line " << at.line() << " actual=" << actual << " expected=" << expected
              << '\n';
    throw std::runtime_error("independent Timeline sample oracle");
  }
}
constexpr DspAutomationTarget gain{41, 0, DspParameter::NodeGain};
const std::array<DspTimelineBinding, 1> binding{{{"volume", gain}}};
const std::array<DspGraphNode, 1> nodes{{{41, DspGain{0}}}};
const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
struct Sink {
  std::array<float, 8192> data{};
  unsigned frames{}, calls{};
  bool fail{};
  static bool Write(void *p, const float *samples, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && frames <= 4096, "actual PCM rate/shape");
    std::copy_n(samples, frames * 2, s.data.begin());
    s.frames = frames;
    ++s.calls;
    return !s.fail;
  }
};
Timeline Triangle() {
  Timeline source(96. / 48000);
  Require(source.AddTrack({"volume", {{0, 0}, {48. / 48000, 1}, {96. / 48000, 0}}}),
          "triangle authored keys");
  return source;
}
void Setup(AudioPlayback &audio, Sink &sink, std::span<const float> samples) {
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.SetDspGraph(nodes, edges) && audio.RegisterPcm(1, 48000, 1, samples) &&
              audio.Play({1, "Master", 1, false}, true).has_value(),
          "real Timeline PCM/DSP owner");
}
} // namespace
void TimelineSampling() {
  auto source = Triangle();
  Require(source.Seek(37. / 48000), "source cursor staged");
  Near(*source.EvaluateAt("volume", 24. / 48000), .5);
  Require(source.Time() == 37. / 48000 && !source.EvaluateAt("volume", NAN) &&
              !source.EvaluateAt("unknown", 0),
          "pure lookup refuses nonfinite/unknown");
  Timeline extreme(1);
  const float maximum = std::numeric_limits<float>::max();
  Require(extreme.AddTrack({"x", {{0, -maximum}, {1, maximum}}}), "finite extreme curve");
  Near(*extreme.EvaluateAt("x", .5), 0);
  Require(extreme.EvaluateAt("x", -1) == -maximum && extreme.EvaluateAt("x", 2) == maximum,
          "clamped extreme double interpolation");
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> pcm{.5F};
  Setup(audio, sink, pcm);
  auto player = DspTimelinePlayer::Create(source, binding, 48000, true);
  Require(player && player->DurationFrames() == 96 && !player->Playing() && player->Play(),
          "owning prepared clip");
  source = Timeline(1); // Copied curves and names survive source replacement/destruction.
  std::uint64_t consumed = 0;
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned iteration = 0; iteration < 1024; ++iteration) {
    const auto frames = 1 + iteration % 31;
    const auto result = player->Pump(audio, frames);
    Require(result.status == DspTimelineStatus::Accepted && result.mixed_frames == frames,
            "variable-block actual Timeline playback");
    for (unsigned i = 0; i < frames; ++i) {
      const auto phase = (consumed + i) % 96 + 1;
      const double expected = .5 * (phase <= 48 ? double(phase) / 48 : double(96 - phase) / 48);
      Near(sink.data[i * 2], expected);
      Near(sink.data[i * 2 + 1], expected);
    }
    consumed += frames;
    Require(player->Frame() == consumed % 96 && player->LoopCount() == consumed / 96 &&
                audio.DspActiveRamps() == 0,
            "wrapped cursor and no latent ramps");
  }
  allocation_probe::active = false;
  Require(allocation_probe::calls == 0 && audio.MixedFrames() == consumed,
          "1024 actual bounded calls allocate no C++ storage");
  // Nonintegral keys, multiple keys within one sample, held endpoints and nonintegral duration.
  Timeline fractional(20.25 / 48000);
  const std::vector<presentation_v2::TimelineKey> keys{
      {2.2 / 48000, .2F}, {2.3 / 48000, .9F}, {7.4 / 48000, .1F}, {20.25 / 48000, .8F}};
  Require(fractional.AddTrack({"volume", keys}), "fractional key source");
  auto whole = DspTimelinePlayer::Create(fractional, binding, 48000);
  Require(whole && whole->DurationFrames() == 21 && whole->Play(), "ceil duration frame");
  auto result = whole->Pump(audio, 4096);
  Require(result.status == DspTimelineStatus::Accepted && result.mixed_frames == 21 &&
              !whole->Playing(),
          "final nonloop partial block");
  auto full = sink.data;
  for (unsigned frame = 1; frame <= 21; ++frame) {
    const double t = std::min(double(frame) / 48000, fractional.Duration());
    double expected = keys.front().value;
    if (t >= keys.back().time)
      expected = keys.back().value;
    else
      for (std::size_t k = 1; k < keys.size(); ++k)
        if (t < keys[k].time) {
          if (t >= keys[k - 1].time)
            expected = double(keys[k - 1].value) + (double(keys[k].value) - keys[k - 1].value) *
                                                       (t - keys[k - 1].time) /
                                                       (keys[k].time - keys[k - 1].time);
          break;
        }
    Near(full[2 * (frame - 1)], expected * .5);
  }
  auto part = DspTimelinePlayer::Create(fractional, binding, 48000);
  Require(part && part->Play(), "partition clip");
  unsigned offset = 0;
  for (unsigned size : {1U, 4U, 2U, 9U, 5U}) {
    Require(part->Pump(audio, size).mixed_frames == size, "partitioned Timeline");
    for (unsigned i = 0; i < size; ++i)
      Near(sink.data[2 * i], full[2 * (offset + i)]);
    offset += size;
  }
  Require(whole->Pump(audio, 1).status == DspTimelineStatus::Completed && !whole->Play(),
          "no completion replay");
  // Two simultaneous tracks use stable node/edge identities and canonical event ordering.
  Timeline multiple(1);
  Require(multiple.AddTrack({"edge", {{0, .5F}}}) && multiple.AddTrack({"volume", {{0, .5F}}}),
          "multiple source tracks");
  std::array<DspTimelineBinding, 2> map{
      {{"volume", gain}, {"edge", {0, 41, DspParameter::EdgeGain}}}};
  auto multi = DspTimelinePlayer::Create(multiple, map, 48000);
  Require(multi && multi->Play() && multi->Pump(audio, 4).mixed_frames == 4,
          "simultaneous node/edge tracks");
  Near(sink.data[0], .125);
  std::cout << "AUDIO_TIMELINE_SAMPLING pure_curve=1 finite_extremes=1 fractional=1 partition=1 "
               "simultaneous=1 "
               "loop=1 partial=1 ownership=1 replay1024=1 no_allocation=1\n";
}
void TimelineLimits() {
  auto source = Triangle();
  Require(!DspTimelinePlayer::Create(source, binding, 7999) &&
              !DspTimelinePlayer::Create(source, binding, 192001) &&
              !DspTimelinePlayer::Create(Timeline{}, binding, 48000) &&
              !DspTimelinePlayer::Create(Timeline(86400.1), binding, 48000),
          "rate/duration admission");
  auto altered = binding;
  altered[0].track = "missing";
  Require(!DspTimelinePlayer::Create(source, altered, 48000), "exact binding set");
  for (auto target : {DspAutomationTarget{0, 0, DspParameter::NodeGain},
                      DspAutomationTarget{41, 1, DspParameter::NodeGain},
                      DspAutomationTarget{41, 0, static_cast<DspParameter>(255)},
                      DspAutomationTarget{41, 41, DspParameter::EdgeGain},
                      DspAutomationTarget{DspGraphOutput, 41, DspParameter::EdgeGain}}) {
    altered = binding;
    altered[0].target = target;
    Require(!DspTimelinePlayer::Create(source, altered, 48000), "canonical typed targets");
  }
  for (auto pair : {std::pair{DspParameter::NodeGain, -.1F},
                    {DspParameter::Threshold, 0.F},
                    {DspParameter::DelayWet, 1.1F},
                    {DspParameter::DelayFeedback, .96F},
                    {DspParameter::EdgeGain, 16.1F}}) {
    Timeline bad(1);
    Require(bad.AddTrack({"volume", {{0, pair.second}}}), "finite out-of-range authored key");
    altered = binding;
    altered[0].target = {41, pair.first == DspParameter::EdgeGain ? DspGraphOutput : 0, pair.first};
    Require(!DspTimelinePlayer::Create(bad, altered, 48000), "all parameter ranges");
  }
  Timeline maximum(86400);
  std::vector<DspTimelineBinding> mappings;
  for (unsigned track = 0; track < 64; ++track) {
    const auto name = std::to_string(track);
    std::vector<presentation_v2::TimelineKey> keys;
    for (unsigned key = 0; key < 128; ++key)
      keys.push_back({double(key), .5F});
    Require(maximum.AddTrack({name, keys}), "exact 64 tracks/8192 keys");
    mappings.push_back({name, {track + 1, 0, DspParameter::NodeGain}});
  }
  Require(DspTimelinePlayer::Create(maximum, mappings, 192000) != nullptr,
          "maximum metadata accepted");
  auto duplicate = mappings;
  duplicate[1].target = duplicate[0].target;
  Require(!DspTimelinePlayer::Create(maximum, duplicate, 48000), "duplicate target refuses");
  duplicate = mappings;
  duplicate[1].track = duplicate[0].track;
  Require(!DspTimelinePlayer::Create(maximum, duplicate, 48000), "duplicate track refuses");
  Require(!DspTimelinePlayer::Create(maximum, mappings, 48000, false, {63, 8192, 1024}) &&
              !DspTimelinePlayer::Create(maximum, mappings, 48000, false, {64, 8191, 1024}) &&
              !DspTimelinePlayer::Create(source, binding, 48000, false, {0, 8192, 1024}) &&
              !DspTimelinePlayer::Create(source, binding, 48000, false, {65, 8192, 1024}),
          "lower/custom limit admission");
  Timeline dense(1024. / 48000);
  presentation_v2::TimelineTrack track{"volume", {}};
  for (unsigned key = 0; key < 1024; ++key)
    track.keys.push_back({double(key) / 48000, float(key % 2)});
  Require(dense.AddTrack(track) && DspTimelinePlayer::Create(dense, binding, 48000) != nullptr,
          "1024 keys exact");
  track.keys.push_back({1024. / 48000, 1});
  Timeline excess(1024. / 48000);
  Require(excess.AddTrack(track) && !DspTimelinePlayer::Create(excess, binding, 48000),
          "1025 keys refuses");
  for (std::string name : {std::string(128, 'n'), std::string(129, 'n'), std::string("a\nb")}) {
    Timeline named(1);
    Require(named.AddTrack({name, {{0, 1}}}), "legacy opaque track");
    const std::array<DspTimelineBinding, 1> map{{{name, gain}}};
    Require(bool(DspTimelinePlayer::Create(named, map, 48000)) == (name.size() == 128),
            "128-byte control-free names");
  }
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> pcm{.5F};
  Setup(audio, sink, pcm);
  auto player = DspTimelinePlayer::Create(dense, binding, 48000);
  Require(player && player->Play(), "dense playable clip");
  Require(player->Pump(audio, 257).status == DspTimelineStatus::Capacity && player->Frame() == 0 &&
              audio.MixedFrames() == 0 && sink.calls == 0 && audio.DspParameterValue(gain) == 0.,
          "whole-block capacity transaction");
  Require(player->Pump(audio, 256).mixed_frames == 256 && player->Frame() == 256,
          "256 events exact retry");
  Timeline tiny(.25 / 48000);
  Require(tiny.AddTrack({"volume", {{0, 1}}}), "subsample loop");
  auto short_loop = DspTimelinePlayer::Create(tiny, binding, 48000, true);
  Require(short_loop && short_loop->Play() &&
              short_loop->Pump(audio, 257).status == DspTimelineStatus::Capacity &&
              short_loop->LoopCount() == 0 && short_loop->Frame() == 0 &&
              audio.MixedFrames() == 256,
          "short-loop budget refusal");
  Require(short_loop->Pump(audio, 256).mixed_frames == 256 && short_loop->LoopCount() == 256,
          "bounded multiwrap");
  std::cout
      << "AUDIO_TIMELINE_LIMITS tracks64=1 keys8192=1 track_keys1024=1 names128=1 duration86400=1 "
         "mapping=1 kind_range=1 events256=1 transactional=1\n";
}
void TimelineRuntime() {
  auto source = Triangle();
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 8> pcm{.8F, .6F, .4F, .2F, .8F, .8F, .8F, .8F};
  Setup(audio, sink, pcm);
  auto player = DspTimelinePlayer::Create(source, binding, 48000, true);
  Require(player && player->Pump(audio, 1).status == DspTimelineStatus::Paused &&
              audio.MixedFrames() == 0 && player->Play(),
          "paused player does not mix");
  for (unsigned frames : {0U, 4097U})
    Require(player->Pump(audio, frames).status == DspTimelineStatus::Invalid &&
                audio.MixedFrames() == 0,
            "frame refusal");
  AudioPlayback other(44100);
  Require(player->Pump(other, 1).status == DspTimelineStatus::Invalid && player->Frame() == 0,
          "rate refusal");
  audio.CloseOutput();
  Require(player->Pump(audio, 1).status == DspTimelineStatus::Unavailable && player->Frame() == 0,
          "closed output preserves time");
  audio.SetOutput(Sink::Write, &sink);
  audio.ClearDsp();
  Require(player->Pump(audio, 1).status == DspTimelineStatus::Invalid && audio.MixedFrames() == 0,
          "missing graph refuses");
  const std::array<DspGraphNode, 1> wrong{{{41, DspLimiter{}}}};
  Require(audio.SetDspGraph(wrong, edges) &&
              player->Pump(audio, 1).status == DspTimelineStatus::Invalid &&
              audio.MixedFrames() == 0,
          "matching ID/wrong processor kind refuses");
  Require(audio.SetDspGraph(nodes, edges) && player->Pump(audio, 1).mixed_frames == 1,
          "valid consumption");
  Near(sink.data[0], .8 / 48);
  sink.fail = true;
  auto failed = player->Pump(audio, 1);
  Require(failed.status == DspTimelineStatus::ConsumedOutputFailure && failed.mixed_frames == 1 &&
              player->Frame() == 2 && audio.MixedFrames() == 2 && audio.SubmittedFrames() == 1 &&
              !audio.OutputAvailable(),
          "failed sink commits consumed time");
  Near(sink.data[0], .6 * 2 / 48);
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(player->Pump(audio, 1).mixed_frames == 1 && player->Frame() == 3, "reopen no replay");
  Near(sink.data[0], .4 * 3 / 48);
  player->Pause();
  const auto held = audio.DspParameterValue(gain);
  Require(player->Pump(audio, 8).status == DspTimelineStatus::Paused && audio.MixedFrames() == 3 &&
              audio.DspParameterValue(gain) == held && audio.DspActiveRamps() == 0,
          "pause no pending bound ramps");
  Require(player->Seek(48) && player->Time() == 48. / 48000 && !player->Seek(97) &&
              player->Frame() == 48 && audio.DspParameterValue(gain) == held && player->Play(),
          "seek changes only control cursor");
  Require(player->Pump(audio, 1).mixed_frames == 1, "post-seek consume");
  Near(sink.data[0], .2 * 47 / 48); // PCM continues at sample3; control continues at sample49.
  Require(player->Seek(96) && player->Frame() == 0 && player->LoopCount() == 0,
          "loop seek endpoint wraps");
  audio.ResetDsp();
  Require(player->Pump(audio, 1).mixed_frames == 1,
          "subsequent block reestablishes authored value after reset");
  Near(sink.data[0], .8 / 48);
  GameplayAudio mixer;
  mixer.SetOutput(Sink::Write, &sink);
  Require(mixer.Pump(5) && mixer.MixedFrames() == 5, "Core consumption diagnostic");
  auto branch = mixer.ForkForReload();
  Require(branch && branch->MixedFrames() == 0 && !branch->Pump(1) && branch->MixedFrames() == 0,
          "fork starts no output/mixed time");
  branch->SetOutput(Sink::Write, &sink);
  Require(branch->Pump(2) && mixer.SwapReloadMixer(*branch) && mixer.MixedFrames() == 5 &&
              branch->MixedFrames() == 2,
          "reload counter stays with output owner");
  mixer.SetProcessor([](void *, float *, std::uint32_t, std::uint32_t) noexcept { return false; },
                     nullptr);
  Require(!mixer.Pump(3) && mixer.MixedFrames() == 8 && !mixer.Pump(1) && mixer.MixedFrames() == 8,
          "processor failure consumes exactly once");
  std::cout << "AUDIO_TIMELINE_RUNTIME actual_pcm=1 pause_seek=1 prevalidation=1 "
               "consumed_failure=1 no_replay=1 "
               "mode_rate=1 reset=1 reload_owner=1 processor_failure=1\n";
}
} // namespace audio_dsp_tests
