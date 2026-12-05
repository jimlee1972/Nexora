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
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *s) {
  if (!ok)
    throw std::runtime_error(s);
}
void Near(double a, double b, std::source_location at = std::source_location::current()) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-6) {
    std::cerr << "convolution line " << at.line() << " actual=" << a << " expected=" << b << '\n';
    throw std::runtime_error("independent convolution oracle");
  }
}
DspConvolution Impulse(unsigned frames = 257, unsigned channels = 2) {
  DspConvolution c;
  c.channels = channels;
  c.impulse.resize(frames * channels);
  for (unsigned i = 0; i < frames; ++i)
    for (unsigned ch = 0; ch < channels; ++ch)
      c.impulse[i * channels + ch] = float(int((i * 13 + ch * 7) % 19) - 9) * .002F;
  return c;
}
std::unique_ptr<DspChain> Chain(const DspConvolution &c, DspLimits limits = {}) {
  const std::array<DspNode, 1> configs{c};
  return DspChain::Create(48000, configs, limits);
}
constexpr DspAutomationTarget wet{41, 0, DspParameter::ConvolutionWet};
const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
std::unique_ptr<DspGraph> Graph(const DspConvolution &c) {
  const std::array<DspGraphNode, 1> configs{{{41, c}}};
  return DspGraph::Create(48000, configs, edges);
}
// Scalar FIR dot product over owning signal history; independent from FFT/block scheduling.
struct Reference {
  DspConvolution c;
  std::vector<std::array<double, 2>> samples;
  explicit Reference(DspConvolution config) : c(std::move(config)) { samples.reserve(2048); }
  std::array<double, 2> Tick(double l, double r, double mix) {
    samples.push_back({l, r});
    std::array<double, 2> out{};
    const auto n = samples.size();
    for (std::size_t ch = 0; ch < 2; ++ch) {
      double sum = 0;
      for (std::size_t tap = 0; tap < std::min(n, c.impulse.size() / c.channels); ++tap)
        sum += samples[n - 1 - tap][ch] * c.impulse[tap * c.channels + (c.channels == 1 ? 0 : ch)];
      out[ch] = (1 - mix) * (ch ? r : l) + mix * sum;
    }
    return out;
  }
};
} // namespace
void ConvolutionSignal() {
  for (unsigned count : {1U, 63U, 64U, 65U, 127U, 128U, 129U, 257U})
    for (unsigned channels : {1U, 2U}) {
      auto c = Impulse(count, channels);
      c.wet = .7F;
      auto chain = Chain(c);
      auto graph = Graph(c);
      Require(chain && graph, "convolution chain/DAG admission");
      std::vector<float> input(768 * 2);
      for (std::size_t f = 0; f < 768; ++f) {
        input[f * 2] = float(int((f * 17) % 31) - 15) * .01F;
        input[f * 2 + 1] = float(int((f * 11) % 23) - 11) * .013F;
      }
      auto whole = input, parts = input;
      Require(chain->Process(whole), "whole FIR interval");
      Reference scalar(c);
      for (std::size_t f = 0; f < 768; ++f) {
        const auto v = scalar.Tick(input[f * 2], input[f * 2 + 1], c.wet);
        Near(whole[f * 2], v[0]);
        Near(whole[f * 2 + 1], v[1]);
      }
      std::size_t offset = 0;
      while (offset < 768) {
        const auto n = std::min<std::size_t>(1 + (offset * 7) % 93, 768 - offset);
        Require(graph->Process(std::span(parts).subspan(offset * 2, n * 2)), "partitioned DAG FIR");
        offset += n;
      }
      Require(parts == whole, "exact external partitions and serial/DAG parity");
      chain->Reset();
      Require(chain->Process(input) && input == whole, "reset reproduces head/spectral/ring state");
    }
  auto c = Impulse(257);
  c.wet = .5F;
  auto a = Graph(c), b = Graph(c);
  Require(a && b, "owning copies");
  Reference scalar(c);
  c.impulse.clear();
  c.channels = 1;
  c.wet = 0;
  std::uint32_t random = 73;
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned f = 0; f < 1024; ++f) {
    random = random * 1664525U + 1013904223U;
    const float l = float(int((random >> 16) % 1001) - 500) * .0005F;
    const float r = float(int((random >> 8) % 701) - 350) * .0004F;
    std::array<float, 2> sample{l, r}, other = sample;
    Require(a->Process(sample) && b->Process(other) && sample == other,
            "owned IR1024 no-allocation calls");
    // Reference storage was reserved before probing, so this also checks the actual loop path.
    const auto expected = scalar.Tick(l, r, .5);
    Near(sample[0], expected[0]);
    Near(sample[1], expected[1]);
  }
  allocation_probe::active = false;
  Require(allocation_probe::calls == 0, "prepared FIR performs no C++ allocation");
  // A shared convolution node executes exactly once before fanout; routes remain canonical.
  auto original = Impulse(129, 1);
  const std::array<DspGraphNode, 3> nodes{{{41, original}, {2, DspGain{.5F}}, {3, DspGain{.25F}}}};
  const std::array<DspGraphEdge, 5> routing{
      {{0, 41}, {41, 2}, {41, 3}, {2, DspGraphOutput}, {3, DspGraphOutput}}};
  auto diamond = DspGraph::Create(48000, nodes, routing);
  Require(diamond != nullptr, "shared convolution fanout");
  auto direct = Chain(original);
  std::array<float, 300> x{}, y{};
  x[0] = y[0] = .5F;
  x[1] = y[1] = .25F;
  Require(diamond->Process(x) && direct->Process(y), "shared once-only convolution state");
  for (std::size_t i = 0; i < x.size(); ++i)
    Near(x[i], y[i] * .75);
  // Wet automation uses the same state kernel and preserves history while dry.
  original.impulse.assign(65, 0);
  original.impulse[64] = .5F;
  original.wet = 0;
  auto controlled = Graph(original);
  Require(controlled != nullptr, "wet control graph");
  std::array<float, 128> first{};
  first[0] = 1;
  first[1] = .5F;
  Require(controlled->Process(first), "dry interval still advances history");
  std::array<float, 2> next{};
  const std::array<DspAutomationEvent, 1> event{{{0, wet, 1, 0}}};
  Require(controlled->Process(next, event) && controlled->ParameterValue(wet) == 1.,
          "convolution-specific wet target");
  Near(next[0], .5);
  Near(next[1], .25);
  controlled->Reset();
  Require(controlled->ParameterValue(wet) == 0. && controlled->Process(next),
          "reset restores authored wet and clears tails");
  const std::array<DspAutomationEvent, 1> ramp{{{0, wet, 1, 4}}};
  next.fill(0);
  Require(controlled->Process(next, ramp) && controlled->ActiveRamps() == 1, "wet ramp");
  Near(*controlled->ParameterValue(wet), .25);
  controlled->CancelAutomation();
  Require(controlled->ActiveRamps() == 0 && controlled->ParameterValue(wet) == .25,
          "wet cancel holds");
  std::cout
      << "AUDIO_CONVOLUTION_SIGNAL scalar_fir=1 boundaries=1 stereo=1 zero_latency=1 partition=1 "
         "reset=1 ownership=1 shared_once=1 wet_controls=1 replay1024=1 no_allocation=1\n";
}
void ConvolutionLimits() {
  auto valid = Impulse(129, 1);
  for (unsigned kind = 0; kind < 9; ++kind) {
    auto bad = valid;
    switch (kind) {
    case 0:
      bad.impulse.clear();
      break;
    case 1:
      bad.channels = 0;
      break;
    case 2:
      bad.channels = 3;
      break;
    case 3:
      bad.channels = 2;
      break;
    case 4:
      bad.sample_rate = 44100;
      break;
    case 5:
      bad.wet = 1.1F;
      break;
    case 6:
      bad.impulse[128] = NAN;
      break;
    case 7:
      bad.impulse[0] = 16.01F;
      break;
    case 8:
      bad.impulse.resize(MaximumDspImpulseFrames + 1);
      break;
    }
    const auto chain = Chain(bad);
    Require(!chain, "malformed impulse metadata");
  }
  DspLimits disabled;
  disabled.maximum_convolution_bytes = 0;
  Require(!Chain(valid, disabled), "zero payload budget disables convolution");
  const std::array<DspNode, 1> gain{DspGain{}};
  Require(DspChain::Create(48000, gain, disabled) != nullptr,
          "zero convolution budget retains existing nodes");
  DspLimits overflow;
  overflow.maximum_convolution_bytes = MaximumDspConvolutionBytes + 1;
  Require(!Chain(valid, overflow), "absolute64MiB metadata bound");
  DspConvolution maximum;
  maximum.impulse.resize(MaximumDspImpulseFrames * 2);
  maximum.channels = 2;
  maximum.impulse[(MaximumDspImpulseFrames - 1) * 2] = .25F;
  maximum.impulse[(MaximumDspImpulseFrames - 1) * 2 + 1] = -.125F;
  constexpr std::size_t payload = 8390784;
  DspLimits exact;
  exact.maximum_convolution_bytes = payload;
  auto chain = Chain(maximum, exact);
  Require(chain && chain->ConvolutionBytes() == payload && chain->DelayBytes() == 0,
          "65536stereo IR and exact payload");
  --exact.maximum_convolution_bytes;
  Require(!Chain(maximum, exact), "one-byte-short payload refusal");
  const std::array<DspGraphNode, 2> two{{{1, maximum}, {2, maximum}}};
  const std::array<DspGraphEdge, 3> serial{{{0, 1}, {1, 2}, {2, DspGraphOutput}}};
  Require(!DspGraph::Create(48000, two, serial), "aggregate convolution budget, not per node");
  DspGraphLimits cap;
  cap.maximum_convolution_bytes = MaximumDspConvolutionBytes + 1;
  Require(!DspGraph::Create(48000, two, serial, cap), "graph absolute budget metadata");
  // Full maximum impulse reaches the final authored tap without an extra block delay.
  std::array<float, 8192> block{};
  block[0] = block[1] = 1;
  for (unsigned base = 0; base < 65536; base += 4096) {
    Require(chain->Process(block), "maximum full impulse replay");
    for (unsigned f = 0; f < 4096; ++f) {
      Near(block[f * 2], base + f == 65535 ? .25 : 0);
      Near(block[f * 2 + 1], base + f == 65535 ? -.125 : 0);
    }
    block.fill(0);
  }
  Require(chain->Process(block), "finite completed tail");
  for (float v : block)
    Near(v, 0);
  // Late invalid input refuses before history mutation, independently observable next sample.
  auto state = Graph(valid), control = Graph(valid);
  Require(state && control, "transactional input graphs");
  std::array<float, 130> signal{};
  signal[0] = .5F;
  auto seed = signal;
  Require(state->Process(signal) && control->Process(seed), "seed convolution state");
  std::array<float, 4> bad{0, 0, 0, NAN}, copy = bad;
  Require(!state->Process(bad) && std::equal(bad.begin(), bad.begin() + 3, copy.begin()) &&
              std::isnan(bad.back()),
          "finite preflight preserves input");
  std::array<float, 4> x{}, y{};
  Require(state->Process(x) && control->Process(y) && x == y,
          "refused block preserves head/tail phase");
  const std::array<DspAutomationEvent, 1> wrong{{{0, {41, 0, DspParameter::DelayWet}, 1, 0}}};
  Require(!state->Process(x, wrong), "typed convolution wet is distinct from delay wet");
  std::cout << "AUDIO_CONVOLUTION_LIMITS metadata=1 impulse65536=1 payload8390784=1 aggregate=1 "
               "absolute67108864=1 frames4096=1 transactional=1 typed_controls=1\n";
}
namespace {
struct Sink {
  std::array<float, 8192> data{};
  bool fail{};
  static bool Write(void *p, const float *v, std::uint32_t n, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && n <= 4096, "actual convolution PCM format");
    std::copy_n(v, n * 2, s.data.begin());
    return !s.fail;
  }
};
} // namespace
void ConvolutionRuntime() {
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  DspConvolution c;
  c.impulse.resize(131);
  c.impulse[0] = .5F;
  c.impulse[64] = .25F;
  c.impulse[130] = .125F;
  const std::array<DspNode, 1> serial{c};
  Require(audio.SetDsp(serial) && audio.DspConvolutionBytes() > 0 && audio.DspDelayBytes() == 0,
          "owned convolution stats");
  const auto bytes = audio.DspConvolutionBytes();
  c.impulse.clear(); // Caller storage not retained.
  const std::array<float, 1> pcm{1};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "real source");
  auto voice = audio.Play({1, "Master", 1, false});
  Require(voice && audio.Pump(1) && !audio.Playing(*voice) && audio.ResourceReferences(1) == 0,
          "zero-latency response and natural voice cleanup");
  Near(sink.data[0], .5);
  Near(sink.data[1], .5);
  const std::array<DspNode, 1> invalid{c};
  Require(!audio.SetDsp(invalid) && audio.DspConvolutionBytes() == bytes && audio.Pump(63),
          "bad replacement preserves old tail phase");
  for (unsigned i = 0; i < 126; ++i)
    Near(sink.data[i], 0);
  sink.fail = true;
  const auto submitted = audio.SubmittedFrames();
  Require(!audio.Pump(1) && audio.MixedFrames() == 65 && audio.SubmittedFrames() == submitted &&
              !audio.OutputAvailable(),
          "failed wet-tail write consumed exactly once");
  Near(sink.data[0], .25);
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(65), "reopen skips consumed tail sample");
  for (unsigned i = 0; i < 130; ++i)
    Near(sink.data[i], 0);
  Require(audio.Pump(1), "later authored tail remains correctly phased");
  Near(sink.data[0], .125);
  audio.ResetDsp();
  Require(audio.Pump(128), "reset clears all direct/spectral overlap histories");
  for (unsigned i = 0; i < 256; ++i)
    Near(sink.data[i], 0);
  // Timeline wet parameter feeds the actual graph without another curve or IR owner.
  c.impulse.resize(65);
  c.impulse[0] = .5F;
  c.impulse[64] = .25F;
  c.wet = 0;
  const std::array<DspGraphNode, 1> nodes{{{41, c}}};
  Require(audio.SetDspGraph(nodes, edges) && audio.DspConvolutionBytes() > 0, "graph-owned IR");
  presentation_v2::Timeline source(128. / 48000);
  Require(source.AddTrack({"reverb", {{0, 0}, {128. / 48000, 1}}}), "authored wet track");
  const std::array<DspTimelineBinding, 1> binding{{{"reverb", wet}}};
  auto player = DspTimelinePlayer::Create(source, binding, 48000);
  Require(player && player->Play() && audio.Play({1, "Master", 1, false}),
          "bound wet player and actual source");
  Require(player->Pump(audio, 128).mixed_frames == 128 && audio.DspActiveRamps() == 0,
          "Timeline controls share actual prepared convolution");
  Near(sink.data[0], 1 - .5 / 128);
  Near(sink.data[128], .25 * 65 / 128);
  Require(audio.DspParameterValue(wet) == 1. && audio.ResourceReferences(1) == 0,
          "controls complete independently of source lifetime");
  audio.ResetDsp();
  Require(audio.DspParameterValue(wet) == 0., "authored wet reset");
  audio.ClearDsp();
  Require(audio.DspConvolutionBytes() == 0, "convolution state ownership retired");
  std::cout << "AUDIO_CONVOLUTION_RUNTIME actual_pcm=1 zero_latency=1 ownership=1 replacement=1 "
               "tail=1 consumed_failure=1 no_replay=1 reset=1 timeline_wet=1 cleanup=1\n";
}
} // namespace audio_dsp_tests
