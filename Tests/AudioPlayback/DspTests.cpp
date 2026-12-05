#include "Nexora/AudioPlayback/AudioPlayback.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <new>
#include <numbers>
#include <source_location>
#include <stdexcept>
#include <string_view>
#include <vector>
#if defined(_MSC_VER)
#include <malloc.h>
#endif
// Native Linux executable interposition covers C++ scalar/array/aligned allocation during Process.
namespace allocation_probe {
thread_local bool active = false;
thread_local std::size_t calls = 0;
thread_local std::size_t frees = 0;
void Record() noexcept {
  if (active)
    ++calls;
}
void Release(void *p) noexcept {
  if (active && p)
    ++frees;
  std::free(p);
}
} // namespace allocation_probe
void *operator new(std::size_t size) {
  allocation_probe::Record();
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { allocation_probe::Release(p); }
void operator delete[](void *p) noexcept { allocation_probe::Release(p); }
void operator delete(void *p, std::size_t) noexcept { allocation_probe::Release(p); }
void operator delete[](void *p, std::size_t) noexcept { allocation_probe::Release(p); }
void *operator new(std::size_t size, std::align_val_t align) {
  allocation_probe::Record();
  const auto a = static_cast<std::size_t>(align);
  if (size > SIZE_MAX - (a - 1))
    throw std::bad_alloc();
#if defined(_MSC_VER)
  if (auto *p = _aligned_malloc(size ? size : a, a))
    return p;
#else
  if (auto *p = std::aligned_alloc(a, size ? (size + a - 1) / a * a : a))
    return p;
#endif
  throw std::bad_alloc();
}
void *operator new[](std::size_t size, std::align_val_t align) {
  return ::operator new(size, align);
}
void operator delete(void *p, std::align_val_t) noexcept {
  if (allocation_probe::active && p)
    ++allocation_probe::frees;
#if defined(_MSC_VER)
  _aligned_free(p);
#else
  std::free(p);
#endif
}
void operator delete[](void *p, std::align_val_t align) noexcept { ::operator delete(p, align); }
void operator delete(void *p, std::size_t, std::align_val_t align) noexcept {
  ::operator delete(p, align);
}
void operator delete[](void *p, std::size_t, std::align_val_t align) noexcept {
  ::operator delete(p, align);
}
using namespace nexora::runtime;
using namespace nexora::runtime::audio;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b, double tolerance = 2e-6,
          std::source_location where = std::source_location::current()) {
  if (!std::isfinite(a) || !std::isfinite(b) || std::abs(a - b) >= tolerance)
    std::cerr << "DSP sample line " << where.line() << ": actual=" << a << " expected=" << b
              << " tolerance=" << tolerance << '\n';
  Require(std::isfinite(a) && std::isfinite(b) && std::abs(a - b) < tolerance,
          "independent DSP sample oracle");
}
std::unique_ptr<DspChain> Chain(std::initializer_list<DspNode> nodes) {
  auto result = DspChain::Create(48000, {nodes.begin(), nodes.size()});
  Require(result != nullptr, "prepared owning stereo DSP chain");
  return result;
}
struct Coefficients {
  double b0, b1, b2, a1, a2;
};
// Independent direct-form-I recurrence, rather than production transposed delay registers.
Coefficients Reference(DspFilterKind kind, double frequency, double q, double db) {
  const double angle = 2 * std::numbers::pi * frequency / 48000;
  const double c = std::cos(angle), alpha = std::sin(angle) / (2 * q);
  double denominator = 1 + alpha, a1 = -2 * c, a2 = 1 - alpha;
  double b0, b1, b2;
  if (kind == DspFilterKind::LowPass) {
    b0 = b2 = (1 - c) / 2;
    b1 = 1 - c;
  } else if (kind == DspFilterKind::HighPass) {
    b0 = b2 = (1 + c) / 2;
    b1 = -1 - c;
  } else {
    const auto a = std::pow(10., db / 40);
    denominator = 1 + alpha / a;
    a2 = 1 - alpha / a;
    b0 = 1 + alpha * a;
    b1 = -2 * c;
    b2 = 1 - alpha * a;
  }
  return {b0 / denominator, b1 / denominator, b2 / denominator, a1 / denominator, a2 / denominator};
}
void Filters() {
  for (auto kind : {DspFilterKind::LowPass, DspFilterKind::HighPass, DspFilterKind::PeakingEq}) {
    const float q = .70710678F, db = kind == DspFilterKind::PeakingEq ? 6.F : 0.F;
    auto dsp = Chain({DspFilter{kind, 1000, q, db}});
    std::vector<float> input(4096 * 2);
    for (std::size_t i = 0; i < 4096; ++i) {
      input[2 * i] = static_cast<float>((i == 0 ? .25 : 0) + .1 * std::sin(i * .13));
      input[2 * i + 1] = static_cast<float>(.1 * (i < 2000));
    }
    const auto original = input;
    Require(dsp->Process(input), "native filter processing");
    const auto c = Reference(kind, 1000, q, db);
    for (std::size_t channel = 0; channel < 2; ++channel) {
      double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
      for (std::size_t i = channel; i < input.size(); i += 2) {
        const auto x = original[i];
        const double y = c.b0 * x + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
        Near(input[i], y);
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
      }
    }
    dsp->Reset();
    auto replay = original;
    Require(dsp->Process(replay) && replay == input, "filter Reset restores exact initial state");
    // Independent transfer-function magnitude at two authored frequencies, after settling.
    for (double hz : {250., 8000.}) {
      dsp->Reset();
      std::vector<float> tone(4096 * 2);
      for (unsigned block = 0; block < 3; ++block) {
        for (std::size_t f = 0; f < 4096; ++f)
          tone[f * 2] = tone[f * 2 + 1] = static_cast<float>(
              .1 * std::sin(2 * std::numbers::pi * hz * (block * 4096 + f) / 48000));
        Require(dsp->Process(tone), "steady native tone");
      }
      const auto z = std::exp(std::complex<double>(0, -2 * std::numbers::pi * hz / 48000));
      const auto magnitude =
          std::abs((c.b0 + c.b1 * z + c.b2 * z * z) / (1. + c.a1 * z + c.a2 * z * z));
      double energy = 0;
      for (std::size_t i = 0; i < tone.size(); i += 2)
        energy += double(tone[i]) * tone[i];
      const double measured = std::sqrt(energy / 4096 * 2) / .1;
      Near(measured, magnitude, .004);
    }
  }
}
void DynamicsDelayAndPartition() {
  auto compressor = Chain({DspCompressor{.25F, 4, 0, 0}});
  std::array<float, 6> dynamics{1, .5F, -.5F, .25F, .1F, -.05F};
  Require(compressor->Process(dynamics), "instant stereo linked compressor");
  const auto a = std::pow(4., -.75), b = std::pow(2., -.75);
  Near(dynamics[0], a);
  Near(dynamics[1], a * .5);
  Near(dynamics[2], -.5 * b);
  Near(dynamics[3], .25 * b);
  Near(dynamics[4], .1);
  Near(dynamics[5], -.05);
  compressor = Chain({DspCompressor{.25F, 3, .002F, .01F}});
  double envelope = 0;
  const auto attack = std::exp(-1. / (double(.002F) * 48000));
  const auto release = std::exp(-1. / (double(.01F) * 48000));
  for (unsigned i = 0; i < 1024; ++i) {
    const float source = i < 200 ? .9F : .05F;
    std::array<float, 2> frame{source, source * .5F};
    const auto smoothing = source > envelope ? attack : release;
    envelope = smoothing * envelope + (1 - smoothing) * source;
    const auto factor = envelope > .25 ? std::pow(envelope / .25, 1. / 3 - 1) : 1;
    Require(compressor->Process(frame), "smoothed compressor");
    Near(frame[0], source * factor);
    Near(frame[1], source * .5 * factor);
  }
  auto limiter = Chain({DspLimiter{.5F}});
  std::array<float, 4> limited{4, -2, -.2F, .1F};
  Require(limiter->Process(limited), "stereo linked limiter");
  Near(limited[0], .5);
  Near(limited[1], -.25);
  Near(limited[2], -.2);
  auto delay = Chain({DspDelay{2, 1, .5F}});
  std::array<float, 14> impulse{1, -.5F};
  Require(delay->Process(impulse), "native bounded delay impulse");
  for (std::size_t frame = 0; frame < 7; ++frame) {
    const double echo = frame >= 2 && frame % 2 == 0 ? std::pow(.5, double(frame / 2 - 1)) : 0;
    Near(impulse[2 * frame], echo);
    Near(impulse[2 * frame + 1], -.5 * echo);
  }
  std::vector<DspNode> nodes{DspGain{.5F}, DspFilter{}, DspCompressor{}, DspDelay{17, .4F, .8F},
                             DspLimiter{.9F}};
  auto whole = DspChain::Create(48000, nodes), partitioned = DspChain::Create(48000, nodes);
  Require(whole && partitioned, "mixed prepared chain");
  std::vector<float> stream(4096 * 2);
  for (std::size_t i = 0; i < stream.size(); ++i)
    stream[i] = float(std::sin(i * .3) * .7);
  auto parts = stream;
  nodes.clear();
  Require(whole->Process(stream), "full block");
  std::size_t frame = 0;
  std::uint32_t random = 17;
  while (frame < 4096) {
    random = random * 1664525U + 1013904223U;
    const auto count = std::min<std::size_t>(1 + random % 113, 4096 - frame);
    Require(partitioned->Process(std::span(parts).subspan(frame * 2, count * 2)),
            "variable block partition");
    frame += count;
  }
  Require(parts == stream, "processing independent of caller block partition and source lifetime");
  whole->Reset();
  partitioned->Reset();
  std::array<float, 128> block{};
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  bool ok = true;
  for (unsigned i = 0; i < 1024; ++i) {
    std::ranges::fill(block, .1F);
    ok &= whole->Process(block);
  }
  allocation_probe::active = false;
  Require(ok && allocation_probe::calls == 0,
          "1024 prepared processing calls allocate no C++ memory");
}
void Limits() {
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  const auto inf = std::numeric_limits<float>::infinity();
  std::vector<DspNode> invalid{DspGain{-1},
                               DspGain{17},
                               DspGain{nan},
                               DspFilter{static_cast<DspFilterKind>(255)},
                               DspFilter{DspFilterKind::LowPass, 0},
                               DspFilter{DspFilterKind::HighPass, 22000},
                               DspFilter{DspFilterKind::LowPass, 1000, 0},
                               DspFilter{DspFilterKind::LowPass, 1000, nan},
                               DspFilter{DspFilterKind::LowPass, 1000, 1, 1},
                               DspFilter{DspFilterKind::PeakingEq, 1000, 1, 25},
                               DspCompressor{0},
                               DspCompressor{.5F, 0},
                               DspCompressor{.5F, 4, -1},
                               DspCompressor{.5F, 4, .1F, inf},
                               DspLimiter{0},
                               DspLimiter{nan},
                               DspDelay{0},
                               DspDelay{96001},
                               DspDelay{1, 2},
                               DspDelay{1, .5F, 1}};
  for (const auto &node : invalid)
    Require(!DspChain::Create(48000, {&node, 1}), "invalid DSP metadata refused");
  Require(!DspChain::Create(7999, {}) && !DspChain::Create(192001, {}) &&
              !DspChain::Create(48000, {}, {0, 0}) && !DspChain::Create(48000, {}, {33, 0}) &&
              !DspChain::Create(48000, {}, {32, DspChain::MaximumDelayBytes + 1}),
          "rate and public limits admission");
  std::vector<DspNode> gains(33, DspGain{16});
  Require(!DspChain::Create(48000, gains), "node33 refuses");
  gains.pop_back();
  auto maximum = DspChain::Create(48000, gains);
  Require(maximum && maximum->NodeCount() == 32, "node32 admitted");
  std::array<float, 2> overdrive{std::numeric_limits<float>::max(), -1};
  Require(maximum->Process(overdrive) && overdrive[0] == 1 && overdrive[1] == -1,
          "bounded extreme overdrive remains finite");
  std::array<DspNode, 2> taps{DspDelay{2}, DspDelay{2}};
  Require(!DspChain::Create(48000, taps, {32, 63}) && DspChain::Create(48000, taps, {32, 64}),
          "aggregate exact delay budget");
  Require(!DspChain::Create(48000, taps, {32, 0}), "zero delay budget denies stateful delay");
  std::array<DspNode, 3> full{DspDelay{384000}, DspDelay{384000}, DspDelay{280576}};
  auto full_delay = DspChain::Create(192000, full, {32, DspChain::MaximumDelayBytes});
  Require(full_delay && full_delay->DelayBytes() == DspChain::MaximumDelayBytes,
          "exact16MiB owning delay cap");
  full[2] = DspDelay{280577};
  Require(!DspChain::Create(192000, full, {32, DspChain::MaximumDelayBytes}),
          "over aggregate hard quota refuses");
  std::vector<float> maximum_block(DspChain::MaximumFrames * 2, .25F);
  Require(maximum->Process(maximum_block) && maximum_block.size() == 8192,
          "exact4096-frame block admitted at32-node cap");
  auto state = Chain({DspDelay{2, 1, .5F}}), reference = Chain({DspDelay{2, 1, .5F}});
  std::array<float, 2> seed{1, .5F}, seed_copy = seed;
  Require(state->Process(seed) && reference->Process(seed_copy), "seed actual delay state");
  std::array<float, 3> odd{.1F, .2F, .3F};
  const auto original_odd = odd;
  std::vector<float> oversized(8194, .25F);
  const auto original_large = oversized;
  std::array<float, 4> bad{.1F, .2F, nan, .4F};
  Require(!state->Process({}) && !state->Process(odd) && odd == original_odd &&
              !state->Process(oversized) && oversized == original_large && !state->Process(bad) &&
              bad[0] == .1F && bad[3] == .4F && std::isnan(bad[2]),
          "input preflight never publishes partial samples");
  std::array<float, 8> zeros{}, expected{};
  Require(state->Process(zeros) && reference->Process(expected) && zeros == expected,
          "invalid calls leave delay state untouched");
  auto bypass = Chain({});
  std::array<float, 4> bypass_input{2, -2, .3F, -.4F};
  Require(bypass->NodeCount() == 0 && bypass->DelayBytes() == 0 && bypass->Process(bypass_input),
          "empty chain admits bypass with final clip");
  Near(bypass_input[0], 1);
  Near(bypass_input[1], -1);
  std::cout << "AUDIO_DSP_LIMITS metadata=1 nodes32=1 delay16777216=1 frames4096=1 finite=1 "
               "transactional=1 ownership=1\n";
}
struct Capture {
  std::vector<float> samples;
  bool fail{};
  unsigned calls{};
  static bool Write(void *context, const float *pcm, std::uint32_t frames, std::uint32_t rate) {
    auto &self = *static_cast<Capture *>(context);
    Require(rate == 48000, "actual sink rate");
    self.samples.assign(pcm, pcm + frames * 2);
    ++self.calls;
    return !self.fail;
  }
};
struct Processor {
  float gain{.25F};
  unsigned calls{};
  bool fail{}, nonfinite{};
  static bool Run(void *context, float *pcm, std::uint32_t frames, std::uint32_t rate) noexcept {
    auto &self = *static_cast<Processor *>(context);
    ++self.calls;
    if (rate != 48000 || self.fail)
      return false;
    for (std::size_t i = 0; i < frames * 2; ++i)
      pcm[i] *= self.gain;
    if (self.nonfinite)
      pcm[0] = std::numeric_limits<float>::quiet_NaN();
    return true;
  }
};
void Runtime() {
  AudioPlayback audio;
  Capture capture;
  audio.SetOutput(Capture::Write, &capture);
  const std::array<float, 1> pcm{.8F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm) && audio.SetBusGain("Master", .5F) &&
              audio.SetBusGain("Music", .5F),
          "real mixer source and buses");
  std::array<DspNode, 1> gain{DspGain{.25F}};
  Require(audio.SetDsp(gain) && audio.DspNodes() == 1 && audio.DspDelayBytes() == 0,
          "owned DSP install");
  auto a = audio.Play({1, "Music", 4, false}), b = audio.Play({1, "Music", 4, false});
  Require(a && b && audio.ResourceReferences(1) == 2 && audio.Pump(1),
          "actual event/mixer preclip DSP");
  Near(capture.samples[0], .4);
  Near(capture.samples[1], .4);
  Require(audio.ResourceReferences(1) == 0 && audio.SubmittedFrames() == 1,
          "natural event cleanup and accepted counters");
  audio.ClearDsp();
  Require(audio.DspNodes() == 0 && audio.Play({1, "Music", 4, false}) && audio.Pump(1),
          "clear leaves normal mixer behavior");
  Near(capture.samples[0], .8);
  AudioPlayback tail;
  Capture output;
  tail.SetOutput(Capture::Write, &output);
  const std::array<float, 1> impulse{1};
  std::array<DspNode, 1> delay{DspDelay{2, 1, .5F}}, invalid{DspGain{-1}};
  Require(tail.SetDsp(delay) && tail.DspDelayBytes() == 32 &&
              tail.RegisterPcm(2, 48000, 1, impulse) && tail.Play({2, "Master", 1, false}) &&
              tail.Pump(1),
          "delay starts with live PCM");
  Near(output.samples[0], 0);
  Require(!tail.SetDsp(invalid) && tail.DspNodes() == 1 && tail.DspDelayBytes() == 32 &&
              tail.ActiveVoices() == 0 && tail.ResourceReferences(2) == 0 && tail.Pump(1),
          "invalid graph preserves old tail after voice release");
  output.fail = true;
  Require(!tail.Pump(1) && !tail.OutputAvailable() && tail.SubmittedFrames() == 2,
          "failed sink consumes DSP tail without accepted count");
  Near(output.samples[0], 1);
  output.fail = false;
  tail.SetOutput(Capture::Write, &output);
  Require(tail.Pump(1), "reopen retains consumed delay position");
  Near(output.samples[0], 0);
  Require(tail.Pump(1) && tail.SubmittedFrames() == 4, "later feedback arrives once");
  Near(output.samples[0], .5);
  tail.ResetDsp();
  Require(tail.Pump(2), "reset clears delay without voices/output replacement");
  for (auto value : output.samples)
    Near(value, 0);
  GameplayAudio owner;
  Capture first, second;
  Processor processor;
  owner.SetOutput(Capture::Write, &first);
  owner.SetProcessor(Processor::Run, &processor);
  const std::array<float, 6> original{1, 1, 1, 1, 1, 1};
  Require(owner.RegisterPcm(9, 48000, 1, original), "reload source");
  auto api = owner.Api();
  const NexoraAudioPlayDesc desc{9, NEXORA_AUDIO_BUS_SFX, 0, 1};
  std::uint64_t voice{};
  Require(api.play(api.context, &desc, &voice) == 0, "actual core voice");
  auto branch = owner.ForkForReload();
  Require(branch != nullptr, "actual reload branch");
  branch->SetOutput(Capture::Write, &second);
  Require(branch->Pump(2) && processor.calls == 0, "reload fork never copies borrowed processor");
  Near(second.samples[0], 1);
  Require(owner.Pump(2) && processor.calls == 1, "live processor remains attached");
  Near(first.samples[0], .25);
  Require(owner.SwapReloadMixer(*branch) && owner.Pump(2) && processor.calls == 2,
          "reload swap preserves owner DSP hook");
  Near(first.samples[0], .25);
  processor.nonfinite = true;
  const auto calls = first.calls;
  Require(!owner.Pump(1) && first.calls == calls,
          "nonfinite processor result disables output before sink");
  owner.SetOutput(Capture::Write, &first);
  processor.nonfinite = false;
  processor.fail = true;
  Require(!owner.Pump(1) && first.calls == calls,
          "processor failure consumes without sink invocation");
  std::cout << "AUDIO_DSP_RUNTIME actual_mixer=1 preclip=1 buses=1 residency=1 tail=1 "
               "failed_sink=1 no_replay=1 reset_clear=1 reload=1 hook_failure=1\n";
}
} // namespace
namespace audio_dsp_tests {
void AuxiliaryFadeSignal();
void AuxiliaryFadeLimits();
void AuxiliaryFadeRuntime();
void AuxiliarySignal();
void AuxiliaryLimits();
void AuxiliaryRuntime();
void ImpulseDecode();
void ImpulseLimits();
void ImpulseJobs();
void FadeSignal();
void FadeLimits();
void FadeRuntime();
void PreparationControl();
void PreparationLimits();
void PreparationRuntime();
void ConvolutionSignal();
void ConvolutionLimits();
void ConvolutionRuntime();
void SpatialSignal();
void SpatialLimits();
void SpatialRuntime();
void TimelineSampling();
void TimelineLimits();
void TimelineRuntime();
void AutomationSignal();
void AutomationLimits();
void AutomationRuntime();
void GraphSignal();
void GraphLimits();
void GraphRuntime();
} // namespace audio_dsp_tests
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "signal";
    if (mode == "auxiliary-fade-signal")
      audio_dsp_tests::AuxiliaryFadeSignal();
    else if (mode == "auxiliary-fade-limits")
      audio_dsp_tests::AuxiliaryFadeLimits();
    else if (mode == "auxiliary-fade-runtime")
      audio_dsp_tests::AuxiliaryFadeRuntime();
    else if (mode == "auxiliary-signal")
      audio_dsp_tests::AuxiliarySignal();
    else if (mode == "auxiliary-limits")
      audio_dsp_tests::AuxiliaryLimits();
    else if (mode == "auxiliary-runtime")
      audio_dsp_tests::AuxiliaryRuntime();
    else if (mode == "impulse-decode")
      audio_dsp_tests::ImpulseDecode();
    else if (mode == "impulse-limits")
      audio_dsp_tests::ImpulseLimits();
    else if (mode == "impulse-jobs")
      audio_dsp_tests::ImpulseJobs();
    else if (mode == "fade-signal")
      audio_dsp_tests::FadeSignal();
    else if (mode == "fade-limits")
      audio_dsp_tests::FadeLimits();
    else if (mode == "fade-runtime")
      audio_dsp_tests::FadeRuntime();
    else if (mode == "preparation-control")
      audio_dsp_tests::PreparationControl();
    else if (mode == "preparation-limits")
      audio_dsp_tests::PreparationLimits();
    else if (mode == "preparation-runtime")
      audio_dsp_tests::PreparationRuntime();
    else if (mode == "convolution-signal")
      audio_dsp_tests::ConvolutionSignal();
    else if (mode == "convolution-limits")
      audio_dsp_tests::ConvolutionLimits();
    else if (mode == "convolution-runtime")
      audio_dsp_tests::ConvolutionRuntime();
    else if (mode == "spatial-signal")
      audio_dsp_tests::SpatialSignal();
    else if (mode == "spatial-limits")
      audio_dsp_tests::SpatialLimits();
    else if (mode == "spatial-runtime")
      audio_dsp_tests::SpatialRuntime();
    else if (mode == "timeline-sampling")
      audio_dsp_tests::TimelineSampling();
    else if (mode == "timeline-limits")
      audio_dsp_tests::TimelineLimits();
    else if (mode == "timeline-runtime")
      audio_dsp_tests::TimelineRuntime();
    else if (mode == "automation-signal")
      audio_dsp_tests::AutomationSignal();
    else if (mode == "automation-limits")
      audio_dsp_tests::AutomationLimits();
    else if (mode == "automation-runtime")
      audio_dsp_tests::AutomationRuntime();
    else if (mode == "graph-signal")
      audio_dsp_tests::GraphSignal();
    else if (mode == "graph-limits")
      audio_dsp_tests::GraphLimits();
    else if (mode == "graph-runtime")
      audio_dsp_tests::GraphRuntime();
    else if (mode == "limits")
      Limits();
    else if (mode == "runtime")
      Runtime();
    else {
      Filters();
      DynamicsDelayAndPartition();
      std::cout << "AUDIO_DSP_SIGNAL filters=1 transfer=1 compressor=1 limiter=1 delay=1 stereo=1 "
                   "partition=1 reset=1 no_allocation=1 replay1024=1\n";
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_probe::active = false;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
