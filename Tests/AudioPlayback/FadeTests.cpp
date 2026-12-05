#include "Nexora/AudioPlayback/Preparation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>
#include <thread>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
} // namespace allocation_probe
using namespace nexora;
using namespace nexora::runtime;
using namespace nexora::runtime::audio;
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double a, double b, std::source_location at = std::source_location::current()) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-6) {
    std::cerr << "fade line " << at.line() << " actual=" << a << " expected=" << b << '\n';
    throw std::runtime_error("independent live DSP fade oracle");
  }
}
const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
std::array<DspGraphNode, 1> Gain(float value) { return {{{41, DspGain{value}}}}; }
std::unique_ptr<DspGraph> Graph(float value, std::uint32_t rate = 48000) {
  return DspGraph::Create(rate, Gain(value), edges);
}
struct Sink {
  std::array<float, 8192> samples{};
  bool fail{};
  static bool Write(void *p, const float *v, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && frames <= 4096, "actual fade output");
    std::copy_n(v, frames * 2, s.samples.begin());
    return !s.fail;
  }
};
std::uint64_t Setup(AudioPlayback &audio, Sink &sink, std::span<const float> pcm,
                    bool loop = true) {
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "real fade PCM");
  auto voice = audio.Play({1, "Master", 1, false}, loop);
  Require(voice.has_value(), "real fade voice");
  return *voice;
}
void Begin(AudioPlayback &audio, float value, std::uint32_t frames) {
  auto prepared = Graph(value);
  Require(prepared && audio.SetPreparedDspGraph(prepared, frames) && !prepared,
          "exact prepared-state handoff");
}
} // namespace
void FadeSignal() {
  const std::array<float, 1> pcm{.5F};
  AudioPlayback whole, part;
  Sink a, b;
  Setup(whole, a, pcm);
  Setup(part, b, pcm);
  const std::array<DspNode, 1> old{DspGain{.2F}};
  Require(whole.SetDsp(old) && part.SetDsp(old), "retiring serial chains");
  Begin(whole, .8F, 73);
  Begin(part, .8F, 73);
  const auto info = whole.FadeInfo();
  Require(info.frames == 73 && info.elapsed == 0 && info.source == DspFadeSource::Chain &&
              info.retiring_nodes == 1 && info.retiring_scratch_bytes == 65536 &&
              info.scratch_bytes == 32768,
          "bounded fade progress/payload query");
  Require(whole.Pump(96), "one interval crossing fade end");
  const auto full = a.samples;
  for (unsigned frame = 0; frame < 96; ++frame) {
    const double alpha = std::min(frame + 1, 73U) / 73.;
    Near(full[frame * 2], .1 * (1 - alpha) + .4 * alpha);
    Near(full[frame * 2 + 1], full[frame * 2]);
  }
  unsigned offset = 0;
  for (unsigned n : {1U, 2U, 17U, 3U, 31U, 42U}) {
    Require(part.Pump(n), "arbitrary fade partitions");
    for (unsigned i = 0; i < n * 2; ++i)
      Require(b.samples[i] == full[offset * 2 + i], "exact block partition equivalence");
    offset += n;
  }
  Require(whole.FadeInfo().frames == 0 && part.FadeInfo().source == DspFadeSource::None &&
              part.FadeInfo().retiring_nodes == 0,
          "completed processors retired after Pump");
  // Warm delay state and a fresh convolution state consume the same source time independently.
  AudioPlayback history;
  Sink capture;
  const std::array<float, 8> impulse{1, .5F, .25F, .125F, 0, 0, 0, 0};
  Setup(history, capture, impulse, false);
  const std::array<DspNode, 1> delay{DspDelay{2, 1, 0}};
  Require(history.SetDsp(delay) && history.Pump(2), "warm delay before transition");
  DspConvolution ir;
  ir.impulse = {.5F, .25F};
  const std::array<DspGraphNode, 1> reverb{{{41, ir}}};
  auto prepared = DspGraph::Create(48000, reverb, edges);
  Require(prepared && history.SetPreparedDspGraph(prepared, 4) &&
              history.FadeInfo().retiring_delay_bytes == 32 && history.DspConvolutionBytes() > 0,
          "delay-to-IR ownership");
  Require(history.Pump(4), "actual old/new histories");
  const std::array<double, 4> expected{.78125, .3125, .0859375, 0};
  for (unsigned i = 0; i < 4; ++i)
    Near(capture.samples[i * 2], expected[i]);
  Require(history.Pump(2) && history.ResourceReferences(1) == 0,
          "new history and source cleanup continue");
  // New events target the installed graph; a retiring graph continues only its old ramp.
  AudioPlayback controls;
  Sink output;
  Setup(controls, output, pcm);
  Require(controls.SetDspGraph(Gain(0), edges), "old controlled graph");
  const DspAutomationTarget target{41, 0, DspParameter::NodeGain};
  const std::array<DspAutomationEvent, 1> up{{{0, target, 1, 8}}}, down{{{0, target, 0, 4}}};
  Require(controls.Pump(2, up) && controls.DspActiveRamps() == 1, "old partial ramp");
  Begin(controls, 1, 4);
  Require(controls.FadeInfo().source == DspFadeSource::Graph && controls.Pump(4, down),
          "independent old/new control histories");
  const std::array<double, 4> ramp_expected{.234375, .25, .171875, 0};
  for (unsigned i = 0; i < 4; ++i)
    Near(output.samples[i * 2], ramp_expected[i]);
  Require(controls.DspParameterValue(target) == 0. && controls.DspActiveRamps() == 0,
          "current-only control queries");
  // 1024 actual variable-block calls, fixed storage, independent scalar fade trajectory.
  AudioPlayback replay;
  Sink samples;
  Setup(replay, samples, pcm);
  Require(replay.SetDspGraph(Gain(.2F), edges), "replay old graph");
  Begin(replay, .8F, 16384);
  std::uint32_t consumed = 0;
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned i = 0; i < 1024; ++i) {
    const unsigned count = 1 + i % 17;
    Require(replay.Pump(count), "actual fade1024 calls");
    for (unsigned f = 0; f < count; ++f)
      Near(samples.samples[f * 2], .1 + .3 * double(consumed + f + 1) / 16384);
    consumed += count;
  }
  Require(replay.FadeInfo().elapsed == consumed, "exact partial fade clock");
  while (consumed < 16384) {
    const auto n = std::min(4096U, 16384 - consumed);
    Require(replay.Pump(n), "complete variable replay");
    consumed += n;
  }
  allocation_probe::active = false;
  Require(allocation_probe::calls == 0 && replay.FadeInfo().frames == 0 &&
              replay.ResourceReferences(1) == 1,
          "no C++ allocation during mixed fade or completion");
  // Entire maximum frame count, not just metadata acceptance.
  Require(replay.SetDspGraph(Gain(0), edges), "maximum fade old graph");
  Begin(replay, 1, MaximumDspFadeFrames);
  for (std::uint32_t base = 0; base < MaximumDspFadeFrames; base += 4096) {
    Require(replay.Pump(4096), "full maximum fade interval");
    for (unsigned f = 0; f < 4096; ++f)
      Near(samples.samples[f * 2], .5 * double(base + f + 1) / MaximumDspFadeFrames);
  }
  Require(replay.FadeInfo().frames == 0, "maximum exact endpoint retirement");
  std::cout << "AUDIO_DSP_FADE_SIGNAL linear=1 partition=1 endpoint=1 history=1 old_new_ramps=1 "
               "payload=1 max1048576=1 replay1024=1 no_allocation=1\n";
}
void FadeLimits() {
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> pcm{.5F};
  auto voice = Setup(audio, sink, pcm);
  auto wrong = Graph(0, 44100);
  const auto *wrong_identity = wrong.get();
  Require(wrong && !audio.SetPreparedDspGraph(wrong, 4) && wrong.get() == wrong_identity &&
              audio.FadeInfo().frames == 0,
          "rate refusal preserves pointer");
  auto oversized = Graph(0);
  const auto *identity = oversized.get();
  Require(oversized && !audio.SetPreparedDspGraph(oversized, MaximumDspFadeFrames + 1) &&
              oversized.get() == identity && audio.MixedFrames() == 0,
          "oversize fade transaction");
  Require(audio.SetPreparedDspGraph(oversized, 8) && !oversized &&
              audio.FadeInfo().source == DspFadeSource::Bypass,
          "explicit bypass transition");
  auto busy = Graph(1);
  const auto *busy_identity = busy.get();
  Require(!audio.SetPreparedDspGraph(busy, 4) && busy.get() == busy_identity &&
              audio.FadeInfo().frames == 8 && audio.FadeInfo().elapsed == 0,
          "overlapping fades reject without third state");
  std::thread foreign([&] {
    Require(!audio.SetPreparedDspGraph(busy, 0) && busy.get() == busy_identity,
            "foreign owner cannot cancel fade");
  });
  foreign.join();
  const std::array<DspAutomationEvent, 1> invalid{{{0, {99, 0, DspParameter::NodeGain}, 1, 0}}};
  Require(!audio.Pump(0) && !audio.Pump(4097) && !audio.Pump(1, invalid) &&
              audio.MixedFrames() == 0 && audio.FadeInfo().elapsed == 0,
          "invalid interval/control does not advance either fade state");
  const std::array<DspNode, 1> invalid_chain{DspGain{-1}};
  Require(!audio.SetDsp(invalid_chain) && audio.FadeInfo().frames == 8 && audio.Pump(1),
          "invalid replacement preserves transition");
  Near(sink.samples[0], .4375);
  Require(audio.SetPaused(voice, true) && audio.Pump(1) && audio.FadeInfo().elapsed == 2,
          "mixer time drives fade even when source paused");
  Near(sink.samples[0], 0);
  Require(audio.SetPaused(voice, false) && audio.SetPreparedDspGraph(busy, 0) && !busy &&
              audio.FadeInfo().frames == 0 && audio.Pump(1),
          "explicit immediate override retires both old states");
  Near(sink.samples[0], .5);
  Begin(audio, .5F, 8);
  Require(audio.Pump(1), "new active fade before reset");
  audio.ResetDsp();
  Require(audio.FadeInfo().frames == 0 && audio.Pump(1),
          "reset retires old graph and resets installed state");
  Near(sink.samples[0], .25);
  Begin(audio, 1, 8);
  const std::array<DspNode, 1> serial{DspGain{.25F}};
  Require(audio.SetDsp(serial) && audio.FadeInfo().source == DspFadeSource::None &&
              audio.DspEdges() == 0 && audio.Pump(1),
          "valid serial replacement cancels transition");
  Near(sink.samples[0], .125);
  Begin(audio, 1, 8);
  audio.ClearDsp();
  Require(audio.FadeInfo().frames == 0 && audio.DspNodes() == 0 && audio.Pump(1),
          "clear returns to legacy bypass");
  Near(sink.samples[0], .5);
  Begin(audio, 0, 1);
  Require(audio.Pump(1) && audio.FadeInfo().frames == 0, "one-frame exact new endpoint");
  Near(sink.samples[0], 0);
  // Both processors keep their existing per-graph limits; diagnostics expose retiring state.
  std::array<DspNode, 32> maximum{};
  Require(audio.SetDsp(maximum), "maximum retiring node set");
  Begin(audio, 1, 4);
  Require(audio.FadeInfo().retiring_nodes == 32 && audio.DspNodes() == 1 &&
              audio.FadeInfo().retiring_scratch_bytes == 65536 &&
              audio.FadeInfo().scratch_bytes == 32768,
          "bounded retiring versus installed payloads");
  Require(audio.Pump(4) && audio.FadeInfo().retiring_nodes == 0, "full retiring set reclaimed");
  std::cout << "AUDIO_DSP_FADE_LIMITS metadata=1 busy=1 rate_thread=1 transactional=1 controls=1 "
               "mixer_time=1 immediate=1 reset_clear=1 serial=1 retiring_bounds=1\n";
}
void FadeRuntime() {
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> impulse{1};
  Setup(audio, sink, impulse, false);
  DspConvolution ir;
  ir.impulse.resize(97);
  ir.impulse[0] = .5F;
  ir.impulse[64] = .5F;
  ir.impulse[96] = .25F;
  const std::array<DspGraphNode, 1> old{{{41, ir}}};
  Require(audio.SetDspGraph(old, edges) && audio.Pump(1) && audio.ResourceReferences(1) == 0,
          "old IR persists after natural source completion");
  Near(sink.samples[0], .5);
  const auto old_bytes = audio.DspConvolutionBytes();
  Begin(audio, 0, 128);
  Require(audio.FadeInfo().retiring_convolution_bytes == old_bytes && old_bytes > 0 &&
              audio.DspConvolutionBytes() == 0,
          "both processor payloads visible");
  Require(audio.Pump(63) && audio.FadeInfo().elapsed == 63,
          "post-voice fade clocks and tail history");
  sink.fail = true;
  const auto submitted = audio.SubmittedFrames();
  Require(!audio.Pump(1) && audio.MixedFrames() == 65 && audio.SubmittedFrames() == submitted &&
              audio.FadeInfo().elapsed == 64 && !audio.OutputAvailable(),
          "failed consumed output commits fade once");
  Near(sink.samples[0], .25);
  const auto elapsed = audio.FadeInfo().elapsed;
  Require(!audio.Pump(1) && audio.FadeInfo().elapsed == elapsed,
          "closed output leaves fade unchanged");
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(31) && audio.Pump(1) && audio.FadeInfo().elapsed == 96,
          "reopen resumes correctly phased old tail");
  Near(sink.samples[0], .0625);
  Require(audio.Pump(32) && audio.FadeInfo().frames == 0 &&
              audio.FadeInfo().retiring_convolution_bytes == 0 && audio.ResourceReferences(1) == 0,
          "fade completion reclaims old IR after output");
  // Real Core-prepared replacements remain Ready during a busy fade and retry afterward.
  core::JobSystem jobs(1);
  jobs.Start();
  DspPreparationQueue queue(jobs);
  auto request = queue.Submit(48000, Gain(.25F), edges);
  const auto ready = queue.Wait(request.request);
  Require(ready.status == DspPreparationStatus::Ready && ready.prepared_on_worker,
          "actual prepared replacement on Core worker");
  const std::array<float, 1> pcm{.5F};
  Require(audio.RegisterPcm(2, 48000, 1, pcm) && audio.Play({2, "Master", 1, false}, true),
          "actual continuing loop source");
  Begin(audio, .5F, 8);
  Require(queue.ApplyLatest(audio, 4).status == DspPreparationStatus::Incompatible &&
              queue.Poll(request.request).status == DspPreparationStatus::Ready &&
              audio.FadeInfo().elapsed == 0,
          "busy fade preserves queue result and live owner");
  Require(queue.ApplyLatest(audio, MaximumDspFadeFrames + 1).status ==
                  DspPreparationStatus::Invalid &&
              queue.Poll(request.request).status == DspPreparationStatus::Ready,
          "queue invalid fade preserves Ready");
  Require(audio.Pump(8) && queue.ApplyLatest(audio, 4).status == DspPreparationStatus::Applied &&
              queue.Stats().outstanding == 0,
          "same prepared result retries when fade idle");
  Require(audio.Pump(4), "actual Core-to-fade path");
  const std::array<double, 4> expected{.21875, .1875, .15625, .125};
  for (unsigned i = 0; i < 4; ++i)
    Near(sink.samples[i * 2], expected[i]);
  Require(audio.FadeInfo().frames == 0 && audio.ResourceReferences(2) == 1,
          "queue fade completion retains voice authority");
  std::cout << "AUDIO_DSP_FADE_RUNTIME actual_pcm=1 source_cleanup=1 old_ir_tail=1 "
               "consumed_failure=1 no_replay=1 closed_output=1 retiring_reclaimed=1 "
               "actual_core_worker=1 ready_busy_retry=1 queue_fade=1\n";
}
} // namespace audio_dsp_tests
