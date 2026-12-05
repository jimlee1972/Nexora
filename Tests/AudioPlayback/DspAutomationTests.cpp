#include "Nexora/AudioPlayback/AudioPlayback.h"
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
using namespace nexora::runtime::audio;
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double a, double b, std::source_location at = std::source_location::current()) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-6) {
    std::cerr << "automation line " << at.line() << " actual=" << a << " expected=" << b << '\n';
    throw std::runtime_error("independent DSP automation oracle");
  }
}
DspAutomationTarget Node(std::uint32_t id, DspParameter parameter = DspParameter::NodeGain) {
  return {id, 0, parameter};
}
DspAutomationTarget Edge(std::uint32_t from, std::uint32_t to) {
  return {from, to, DspParameter::EdgeGain};
}
std::unique_ptr<DspGraph> GainGraph(float gain = 1) {
  const std::array<DspGraphNode, 1> nodes{{{41, DspGain{gain}}}};
  const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
  auto graph = DspGraph::Create(48000, nodes, edges);
  Require(graph != nullptr, "prepared gain automation graph");
  return graph;
}
struct ReferenceRamp {
  double value{}, start{}, target{};
  std::uint32_t length{}, position{};
  void Set(float destination, std::uint32_t n) {
    if (n <= 1) {
      value = destination;
      length = 0;
      return;
    }
    start = value;
    target = destination;
    length = n;
    position = 0;
  }
  void Tick() {
    if (length) {
      ++position;
      value = start + (target - start) * double(position) / length;
      if (position == length)
        length = 0;
    }
  }
};
} // namespace
void AutomationSignal() {
  auto graph = GainGraph(0), partitioned = GainGraph(0);
  const std::array<DspAutomationEvent, 4> events{
      {{0, Node(41), 1, 8}, {3, Node(41), .2F, 4}, {10, Node(41), .8F, 0}, {12, Node(41), 0, 6}}};
  std::vector<float> whole(40, .5F), parts = whole;
  Require(graph->Process(whole, events), "sample-accurate stepped/interrupted ramps");
  ReferenceRamp reference;
  std::size_t next = 0;
  for (std::size_t frame = 0; frame < 20; ++frame) {
    while (next < events.size() && events[next].frame == frame) {
      reference.Set(events[next].value, events[next].ramp_frames);
      ++next;
    }
    reference.Tick();
    Near(whole[2 * frame], reference.value * .5);
    Near(whole[2 * frame + 1], reference.value * .5);
  }
  std::size_t offset = 0;
  for (std::size_t count : {2U, 3U, 1U, 7U, 7U}) {
    std::array<DspAutomationEvent, 4> local{};
    std::size_t n = 0;
    for (auto event : events)
      if (event.frame >= offset && event.frame < offset + count) {
        event.frame -= static_cast<std::uint32_t>(offset);
        local[n++] = event;
      }
    Require(partitioned->Process(std::span(parts).subspan(offset * 2, count * 2),
                                 std::span(local).first(n)),
            "partition-local frame mapping");
    offset += count;
  }
  Require(parts == whole && graph->ActiveRamps() == 0 && graph->ParameterValue(Node(41)) == 0.,
          "exact partition and final parameter");
  graph->Reset();
  Require(graph->ParameterValue(Node(41)) == 0., "reset authored gain");
  std::array<DspAutomationEvent, 1> ramp{{{0, Node(41), 1, 8}}};
  std::array<float, 4> two{1, 1, 1, 1};
  Require(graph->Process(two, ramp) && graph->ActiveRamps() == 1, "persistent ramp accepted");
  Near(*graph->ParameterValue(Node(41)), .25);
  graph->CancelAutomation();
  two.fill(1);
  Require(graph->Process(two) && graph->ActiveRamps() == 0, "cancel holds last used parameter");
  Near(two[0], .25);
  // Signed routing and a node ramp change simultaneously; event order cannot change the sample.
  auto a = GainGraph(), b = GainGraph();
  std::array<DspAutomationEvent, 2> simultaneous{{{0, Node(41), .5F, 4}, {0, Edge(0, 41), -1, 4}}};
  std::array<float, 8> wa{1, 1, 1, 1, 1, 1, 1, 1}, wb = wa;
  Require(a->Process(wa, simultaneous), "simultaneous independent controls");
  std::reverse(simultaneous.begin(), simultaneous.end());
  Require(b->Process(wb, simultaneous) && wa == wb, "same-frame distinct target permutation");
  for (unsigned f = 0; f < 4; ++f)
    Near(wa[2 * f], (1. - .5 * (f + 1) / 4) * (1. - 2. * (f + 1) / 4));
  // Threshold changes retain compressor envelope and limiter stereo linkage.
  for (bool compressor : {false, true}) {
    const DspNode processor =
        compressor ? DspNode{DspCompressor{1, 2, 0, 0}} : DspNode{DspLimiter{1}};
    const std::array<DspGraphNode, 1> nodes{{{5, processor}}};
    const std::array<DspGraphEdge, 2> edges{{{0, 5}, {5, DspGraphOutput}}};
    auto threshold = DspGraph::Create(48000, nodes, edges);
    Require(threshold != nullptr, "dynamic threshold graph");
    std::array<DspAutomationEvent, 1> control{{{0, Node(5, DspParameter::Threshold), .25F, 4}}};
    std::array<float, 8> input{1, .5F, 1, .5F, 1, .5F, 1, .5F};
    Require(threshold->Process(input, control), "threshold automation");
    for (unsigned f = 0; f < 4; ++f) {
      const double limit = 1. - .75 * (f + 1) / 4;
      const auto factor = compressor ? std::sqrt(limit) : limit;
      Near(input[2 * f], factor);
      Near(input[2 * f + 1], factor * .5);
    }
  }
  // Independent delay ring, wet/feedback ramps and cancellation preserve native tail history.
  const std::array<DspGraphNode, 1> delay_node{{{9, DspDelay{3, 0, 0}}}};
  const std::array<DspGraphEdge, 2> delay_edges{{{0, 9}, {9, DspGraphOutput}}};
  auto delay = DspGraph::Create(48000, delay_node, delay_edges);
  Require(delay != nullptr, "dynamic delay graph");
  std::array<DspAutomationEvent, 2> changes{{{0, Node(9, DspParameter::DelayWet), 1, 8},
                                             {0, Node(9, DspParameter::DelayFeedback), .5F, 8}}};
  std::array<float, 32> impulse{1, -.5F};
  Require(delay->Process(impulse, changes), "wet and feedback ramps");
  std::array<std::array<double, 2>, 3> ring{};
  std::size_t cursor = 0;
  for (unsigned f = 0; f < 16; ++f) {
    const double wet = std::min(f + 1, 8U) / 8., feedback = .5 * std::min(f + 1, 8U) / 8.;
    for (unsigned c = 0; c < 2; ++c) {
      const double dry = f == 0 ? (c == 0 ? 1. : -.5) : 0., old = ring[cursor][c];
      Near(impulse[2 * f + c], dry * (1 - wet) + old * wet);
      ring[cursor][c] = dry + old * feedback;
    }
    cursor = (cursor + 1) % 3;
  }
  Require(delay->ParameterValue(Node(9, DspParameter::DelayWet)) == 1. && delay->ActiveRamps() == 0,
          "dynamic delay endpoints");
  delay->CancelAutomation();
  std::array<float, 12> tail{};
  Require(delay->Process(tail), "cancel preserves existing feedback history");
  for (unsigned f = 0; f < 6; ++f) {
    for (unsigned c = 0; c < 2; ++c) {
      Near(tail[2 * f + c], ring[cursor][c]);
      ring[cursor][c] *= .5;
    }
    cursor = (cursor + 1) % 3;
  }
  delay->Reset();
  Require(delay->ParameterValue(Node(9, DspParameter::DelayWet)) == 0. &&
              delay->ParameterValue(Node(9, DspParameter::DelayFeedback)) == 0.,
          "reset restores authored delay parameters");
  // 1024 independently evaluated event frames, including repeated in-flight interruptions.
  auto streamed = GainGraph(.25F);
  ReferenceRamp scalar;
  scalar.value = .25;
  double error = 0;
  bool ok = true;
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned f = 0; f < 1024; ++f) {
    std::array<float, 2> sample{.5F, -.25F};
    std::array<DspAutomationEvent, 1> event{};
    std::size_t n = 0;
    if (f % 17 == 0) {
      event[0] = {0, Node(41), float((f / 17) % 5) * .2F, 31};
      scalar.Set(event[0].value, 31);
      n = 1;
    }
    scalar.Tick();
    ok &= streamed->Process(sample, std::span(event).first(n));
    error = std::max(error, std::abs(sample[0] - scalar.value * .5));
    error = std::max(error, std::abs(sample[1] + scalar.value * .25));
  }
  allocation_probe::active = false;
  Require(ok && error < 2e-6 && allocation_probe::calls == 0,
          "1024 independent automated frames allocate no C++ memory");
  std::cout
      << "AUDIO_DSP_AUTOMATION_SIGNAL steps=1 ramps=1 interruption=1 partition=1 simultaneous=1 "
         "signed_edges=1 thresholds=1 delay=1 cancel_reset=1 replay1024=1 no_allocation=1\n";
}
void AutomationLimits() {
  auto graph = GainGraph(.25F), reference = GainGraph(.25F);
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  const std::vector<DspAutomationEvent> invalid{{2, Node(41), 1, 0},
                                                {0, Node(99), 1, 0},
                                                {0, Node(0), 1, 0},
                                                {0, {41, 1, DspParameter::NodeGain}, 1, 0},
                                                {0, Node(41, DspParameter::Threshold), .5F, 0},
                                                {0, Node(41, DspParameter::DelayWet), .5F, 0},
                                                {0, Edge(41, 99), 1, 0},
                                                {0, Node(41), nan, 0},
                                                {0, Node(41), -1, 0},
                                                {0, Node(41), 17, 0},
                                                {0, Edge(0, 41), 17, 0},
                                                {0, Node(41, static_cast<DspParameter>(255)), 1, 0},
                                                {0, Node(41), 1, MaximumDspRampFrames + 1}};
  for (const auto &event : invalid) {
    std::array<float, 4> source{.1F, .2F, .3F, .4F};
    const auto copy = source;
    Require(!graph->ValidateAutomation(2, {&event, 1}) && !graph->Process(source, {&event, 1}) &&
                source == copy && graph->ParameterValue(Node(41)) == .25,
            "invalid event batch preserves samples/parameters");
  }
  std::array<DspAutomationEvent, 2> duplicate{{{0, Node(41), 1, 4}, {0, Node(41), 0, 0}}};
  Require(!graph->ValidateAutomation(2, duplicate), "same-frame target collision rejected");
  duplicate = {{{1, Node(41), 1, 0}, {0, Edge(0, 41), 1, 0}}};
  Require(!graph->ValidateAutomation(2, duplicate), "unsorted frames rejected");
  std::array<DspAutomationEvent, 1> seed{{{0, Node(41), 1, 8}}};
  std::array<float, 2> first{1, 1}, first_copy = first;
  Require(graph->Process(first, seed) && reference->Process(first_copy, seed),
          "seed equal running ramps");
  const auto value = graph->ParameterValue(Node(41));
  std::array<DspAutomationEvent, 2> late{{{0, Node(41), .5F, 4}, {1, Node(99), 1, 0}}};
  std::array<float, 4> data{1, 1, 1, 1};
  const auto old = data;
  Require(!graph->Process(data, late) && data == old && graph->ParameterValue(Node(41)) == value &&
              graph->ActiveRamps() == 1,
          "invalid final event cannot apply earlier events or advance live ramp");
  std::array<float, 2> bad{1, nan};
  Require(!graph->Process(bad, seed) && graph->ParameterValue(Node(41)) == value,
          "nonfinite source cannot consume valid control batch");
  std::array<float, 8> subsequent{1, 1, 1, 1, 1, 1, 1, 1}, expected = subsequent;
  Require(graph->Process(subsequent) && reference->Process(expected) && subsequent == expected,
          "rejected calls preserve exact remaining ramp state");
  std::vector<DspAutomationEvent> full;
  for (std::uint32_t i = 0; i < 256; ++i)
    full.push_back({i, Node(41), float(i % 2), 0});
  std::vector<float> pcm(512, 1);
  Require(graph->Process(pcm, full), "exact256 event batch admitted");
  for (unsigned i = 0; i < 256; ++i)
    Near(pcm[2 * i], float(i % 2));
  full.push_back({256, Node(41), 1, 0});
  pcm.assign(514, 1);
  Require(!graph->Process(pcm, full), "event257 denied");
  Require(!graph->ValidateAutomation(0, {}) && !graph->ValidateAutomation(4097, {}),
          "frame admission");
  // Maximum ramp duration reaches its endpoint without accumulated step drift.
  const std::array<DspGraphEdge, 1> bypass{{{0, DspGraphOutput, 0}}};
  auto longest = DspGraph::Create(48000, {}, bypass);
  Require(longest != nullptr, "long routing ramp graph");
  std::array<DspAutomationEvent, 1> maximum{
      {{0, Edge(0, DspGraphOutput), 1, MaximumDspRampFrames}}};
  std::array<float, 8192> block{};
  block.fill(1);
  Require(longest->Process(block, maximum), "start maximum1048576 ramp");
  Near(block[0], 1. / MaximumDspRampFrames);
  for (unsigned i = 1; i < MaximumDspRampFrames / 4096; ++i) {
    block.fill(1);
    Require(longest->Process(block), "advance maximum ramp bounded blocks");
  }
  Require(longest->ActiveRamps() == 0 && longest->ParameterValue(Edge(0, DspGraphOutput)) == 1. &&
              block.back() == 1,
          "exact maximum-ramp completion");
  longest->Reset();
  Require(longest->ParameterValue(Edge(0, DspGraphOutput)) == 0. && longest->ActiveRamps() == 0,
          "reset restores authored routing gain");
  Require(!graph->ParameterValue(Node(99)) &&
              !graph->ParameterValue(Node(41, DspParameter::Threshold)),
          "invalid parameter query has no value");
  std::cout << "AUDIO_DSP_AUTOMATION_LIMITS metadata=1 events256=1 ramps1048576=1 frames4096=1 "
               "kind_range=1 sorted_unique=1 finite=1 transactional=1\n";
}
namespace {
struct Capture {
  std::vector<float> samples;
  bool fail{};
  unsigned calls{};
  static bool Write(void *context, const float *samples, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Capture *>(context);
    Require(rate == 48000, "actual automation mixer rate");
    s.samples.assign(samples, samples + frames * 2);
    ++s.calls;
    return !s.fail;
  }
};
} // namespace
void AutomationRuntime() {
  AudioPlayback audio;
  Capture capture;
  audio.SetOutput(Capture::Write, &capture);
  const std::array<float, 8> samples{.8F, .6F, .4F, .2F, .8F, .8F, .8F, .8F};
  Require(audio.RegisterPcm(1, 48000, 1, samples), "real PCM source");
  const std::array<DspGraphNode, 1> nodes{{{41, DspGain{0}}}};
  const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
  Require(audio.SetDspGraph(nodes, edges), "owned automated graph");
  auto voice = audio.Play({1, "Master", 1, false});
  Require(voice && audio.ResourceReferences(1) == 1, "actual voice authority");
  const std::array<DspAutomationEvent, 1> invalid{{{0, Node(99), 1, 0}}},
      ramp{{{0, Node(41), 1, 4}}};
  Require(!audio.Pump(2, invalid) && audio.Playing(*voice) && audio.SubmittedFrames() == 0 &&
              capture.calls == 0 && audio.DspParameterValue(Node(41)) == 0.,
          "invalid controls refuse before native voice consumption");
  Require(audio.Pump(2, ramp) && audio.DspActiveRamps() == 1,
          "actual mixer starts persistent automation");
  Near(capture.samples[0], .2);
  Near(capture.samples[2], .3);
  capture.fail = true;
  Require(!audio.Pump(1) && !audio.OutputAvailable() && audio.SubmittedFrames() == 2,
          "failed sink consumes next ramp step");
  Near(capture.samples[0], .3);
  Near(*audio.DspParameterValue(Node(41)), .75);
  capture.fail = false;
  audio.SetOutput(Capture::Write, &capture);
  Require(audio.Pump(1) && audio.DspActiveRamps() == 0 && audio.SubmittedFrames() == 3,
          "reopen continues consumed ramp without replay");
  Near(capture.samples[0], .2);
  Require(audio.Pump(4) && audio.ResourceReferences(1) == 0 && !audio.Playing(*voice),
          "natural completion retains event cleanup");
  audio.ResetDsp();
  Require(audio.DspParameterValue(Node(41)) == 0. && audio.DspActiveRamps() == 0,
          "reset authored parameters and tails");
  Require(audio.Play({1, "Master", 1, false}) && audio.Pump(1, ramp), "second voice and ramp");
  audio.CancelDspAutomation();
  Require(audio.DspActiveRamps() == 0 && audio.Pump(1),
          "cancel retains current parameter and voice cursor");
  Near(capture.samples[0], .15);
  const std::array<DspNode, 1> chain{DspGain{.5F}};
  Require(audio.SetDsp(chain) && !audio.DspParameterValue(Node(41)) && !audio.Pump(1, ramp),
          "serial mode refuses graph automation before consumption");
  Require(audio.Pump(1), "rejected mode batch leaves ordinary serial mixing available");
  Near(capture.samples[0], .2);
  Require(audio.SetDspGraph(nodes, edges) && audio.DspActiveRamps() == 0 &&
              audio.DspParameterValue(Node(41)) == 0.,
          "new graph resets authored control state");
  audio.CloseOutput();
  Require(!audio.Pump(1, ramp) && audio.DspActiveRamps() == 0 &&
              audio.DspParameterValue(Node(41)) == 0.,
          "closed output does not consume event batch");
  audio.SetOutput(Capture::Write, &capture);
  Require(audio.Pump(1), "staged events never replay on later empty pump");
  Near(capture.samples[0], 0);
  std::cout
      << "AUDIO_DSP_AUTOMATION_RUNTIME actual_mixer=1 prevalidation=1 voice_cursor=1 "
         "consumed_failure=1 no_replay=1 residency=1 cancel_reset=1 mode=1 staged_lifetime=1\n";
}
} // namespace audio_dsp_tests
