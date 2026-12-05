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
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double actual, double expected,
          std::source_location where = std::source_location::current()) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > 2e-6) {
    std::cerr << "graph line " << where.line() << " actual=" << actual << " expected=" << expected
              << '\n';
    throw std::runtime_error("independent DSP graph sample oracle");
  }
}
struct Recipe {
  // Backward ID dependencies force real topology: delay90 precedes wet12 and wet80.
  std::vector<DspGraphNode> nodes{
      {12, DspGain{.5F}}, {90, DspDelay{5, 1, .5F}}, {80, DspGain{.25F}}, {7, DspGain{.25F}}};
  std::vector<DspGraphEdge> edges{{12, DspGraphOutput}, {90, 80}, {0, 90}, {7, DspGraphOutput},
                                  {80, DspGraphOutput}, {90, 12}, {0, 7}};
};

std::unique_ptr<DspGraph> Build(const Recipe &r) {
  auto graph = DspGraph::Create(48000, r.nodes, r.edges);
  Require(graph && graph->NodeCount() == 4 && graph->EdgeCount() == 7 && graph->DelayBytes() == 80,
          "prepared owned shared-delay DAG");
  return graph;
}
std::vector<float> Source(std::size_t frames) {
  std::vector<float> result(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    result[2 * i] = static_cast<float>(.3 * std::sin(i * .17));
    result[2 * i + 1] = static_cast<float>(.2 * std::cos(i * .11));
  }
  return result;
}
} // namespace
void GraphSignal() {
  Recipe recipe;
  auto graph = Build(recipe), partitioned = Build(recipe);
  auto original = Source(4096), whole = original, parts = original;
  Require(graph->Process(whole), "actual full DAG block");
  // Independent scalar delay ring: shared delay must advance once despite two consumers.
  std::array<std::array<double, 2>, 5> ring{};
  std::size_t cursor = 0;
  for (std::size_t f = 0; f < 4096; ++f) {
    for (std::size_t c = 0; c < 2; ++c) {
      const double dry = original[f * 2 + c], delayed = ring[cursor][c];
      Near(whole[f * 2 + c], dry * .25 + delayed * .75);
      ring[cursor][c] = dry + delayed * .5;
    }
    cursor = (cursor + 1) % 5;
  }
  for (std::size_t f = 0; f < 4096;) {
    const auto count = std::min<std::size_t>(1 + (f * 37) % 111, 4096 - f);
    Require(partitioned->Process(std::span(parts).subspan(f * 2, count * 2)),
            "partitioned branch graph");
    f += count;
  }
  Require(parts == whole, "exact block partition invariance");
  for (unsigned permutation = 0; permutation < 8; ++permutation) {
    std::rotate(recipe.nodes.begin(), recipe.nodes.begin() + 1, recipe.nodes.end());
    std::rotate(recipe.edges.begin(), recipe.edges.begin() + 2, recipe.edges.end());
    if (permutation % 2)
      std::reverse(recipe.edges.begin(), recipe.edges.end());
    auto reordered = Build(recipe);
    auto replay = original;
    Require(reordered->Process(replay) && replay == whole,
            "authored node-edge order cannot change topology or sums");
  }
  recipe.nodes.clear();
  recipe.edges.clear();
  graph->Reset();
  auto replay = original;
  Require(graph->Process(replay) && replay == whole,
          "reset/source destruction retains owned schedule and coefficients");
  // Preserve over-unity intermediate branches until a downstream gain attenuates the combined sum.
  std::array<DspGraphNode, 3> diamond{{{3, DspGain{.1F}}, {1, DspGain{2}}, {2, DspGain{3}}}};
  std::array<DspGraphEdge, 5> links{{{0, 1}, {0, 2}, {1, 3}, {2, 3}, {3, DspGraphOutput}}};
  auto mix = DspGraph::Create(48000, diamond, links);
  std::array<float, 2> loud{.8F, -.4F};
  Require(mix && mix->Process(loud), "double branch merge");
  Near(loud[0], .4);
  Near(loud[1], -.2);
  links[3].gain = -1;
  mix = DspGraph::Create(48000, diamond, links);
  loud = {.8F, -.4F};
  Require(mix && mix->Process(loud), "signed weighted cancellation");
  Near(loud[0], -.08);
  Near(loud[1], .04);
  // Serial graphs share the exact prepared kernel and only clip once, like the original chain.
  std::vector<DspNode> configs{DspGain{.7F}, DspFilter{}, DspCompressor{}, DspDelay{13, .3F, .4F},
                               DspLimiter{.8F}};
  std::vector<DspGraphNode> serial;
  std::vector<DspGraphEdge> edges;
  for (std::size_t i = 0; i < configs.size(); ++i) {
    serial.push_back({static_cast<std::uint32_t>(i + 1), configs[i]});
    edges.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(i + 1), 1});
  }
  edges.push_back({static_cast<std::uint32_t>(configs.size()), DspGraphOutput, 1});
  auto chain = DspChain::Create(48000, configs);
  auto serial_graph = DspGraph::Create(48000, serial, edges);
  auto a = original, b = original;
  Require(chain && serial_graph && chain->Process(a) && serial_graph->Process(b) && a == b,
          "exact legacy chain/kernel parity");
  Recipe scalar;
  auto streamed = Build(scalar);
  ring = {};
  cursor = 0;
  bool ok = true;
  double error = 0;
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned frame = 0; frame < 1024; ++frame) {
    std::array<float, 2> sample{static_cast<float>((int(frame % 11) - 5) * .04),
                                static_cast<float>((int(frame % 7) - 3) * .03)};
    const auto dry = sample;
    ok &= streamed->Process(sample);
    for (std::size_t c = 0; c < 2; ++c) {
      const auto delayed = ring[cursor][c];
      error = std::max(error, std::abs(sample[c] - (dry[c] * .25 + delayed * .75)));
      ring[cursor][c] = dry[c] + delayed * .5;
    }
    cursor = (cursor + 1) % 5;
  }
  allocation_probe::active = false;
  Require(ok && error < 2e-6 && allocation_probe::calls == 0,
          "1024 independent scalar graph samples with no C++ allocation");
  std::cout << "AUDIO_DSP_GRAPH_SIGNAL dry_wet=1 diamond=1 signed=1 shared_once=1 permutation=1 "
               "partition=1 reset=1 chain_parity=1 ownership=1 replay1024=1 no_allocation=1\n";
}
void GraphLimits() {
  const std::array<DspGraphNode, 2> nodes{{{1, DspGain{}}, {2, DspGain{}}}};
  auto refuse = [&](std::vector<DspGraphNode> n, std::vector<DspGraphEdge> e) {
    Require(!DspGraph::Create(48000, n, e), "malformed topology or metadata rejected");
  };
  refuse({{0, DspGain{}}}, {{0, DspGraphOutput}});
  refuse({{DspGraphOutput, DspGain{}}}, {{0, DspGraphOutput}});
  refuse({nodes[0], nodes[0]}, {{0, 1}, {1, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}, {1, 1}, {1, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}, {0, 1}, {1, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}, {DspGraphOutput, 1}, {1, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}, {1, 0}, {1, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}, {99, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 99}, {1, DspGraphOutput}});
  refuse({nodes[0], nodes[1]}, {{0, 1}, {1, 2}, {2, 1}, {2, DspGraphOutput}});
  refuse({{1, DspDelay{1}}, {2, DspDelay{1}}}, {{0, 1}, {1, 2}, {2, 1}, {2, DspGraphOutput}});
  refuse({nodes[0], nodes[1]}, {{0, 1}, {1, DspGraphOutput}, {2, DspGraphOutput}});
  refuse({nodes[0], nodes[1]}, {{0, 1}, {0, 2}, {2, DspGraphOutput}});
  refuse({nodes[0]}, {{0, 1}});
  refuse({nodes[0]}, {});
  refuse({}, {});
  refuse({{1, DspGain{-1}}}, {{0, 1}, {1, DspGraphOutput}});
  for (float gain : {-17.F, 17.F, std::numeric_limits<float>::infinity(),
                     std::numeric_limits<float>::quiet_NaN()})
    refuse({nodes[0]}, {{0, 1, gain}, {1, DspGraphOutput}});
  std::vector<DspGraphNode> full;
  std::vector<DspGraphEdge> routing;
  for (std::uint32_t id = 1; id <= 32; ++id) {
    full.push_back({id, DspGain{}});
    routing.push_back({id - 1, id, 1});
  }
  routing.push_back({32, DspGraphOutput, 1});
  for (std::uint32_t id = 2; id <= 32; ++id)
    routing.push_back({0, id, 0});
  for (std::uint32_t id = 1; id < 32; ++id)
    routing.push_back({id, DspGraphOutput, 0});
  routing.push_back({0, DspGraphOutput, 0});
  for (std::uint32_t id = 3; id <= 32; ++id)
    routing.push_back({1, id, 0});
  routing.push_back({2, 4, 0});
  routing.push_back({2, 5, 0});
  Require(full.size() == 32 && routing.size() == 128, "independent exact graph capacity fixture");
  auto maximum = DspGraph::Create(48000, full, routing);
  Require(maximum && maximum->NodeCount() == 32 && maximum->EdgeCount() == 128 &&
              maximum->ScratchBytes() == 2228224 && MaximumDspGraphScratchBytes == 2228224,
          "exact node/edge/workspace capacities");
  std::vector<float> block(8192, .25F);
  Require(maximum->Process(block), "maximum4096-frame graph");
  for (auto value : block)
    Near(value, .25);
  routing.push_back({2, 6, 0});
  Require(!DspGraph::Create(48000, full, routing), "edge129 refused");
  routing.pop_back();
  full.push_back({33, DspGain{}});
  Require(!DspGraph::Create(48000, full, routing), "node33 refused");
  full.pop_back();
  auto limits = DspGraphLimits{};
  limits.maximum_scratch_bytes = 2228223;
  Require(!DspGraph::Create(48000, full, routing, limits), "one-byte scratch excess refused");
  limits.maximum_scratch_bytes = 2228224;
  Require(DspGraph::Create(48000, full, routing, limits) != nullptr, "exact scratch admission");
  limits.maximum_scratch_bytes = MaximumDspGraphScratchBytes + 1;
  Require(!DspGraph::Create(48000, full, routing, limits), "invalid public scratch maximum");
  const std::array<DspGraphEdge, 1> bypass{{{0, DspGraphOutput, 1}}};
  limits = {};
  limits.maximum_scratch_bytes = 131072;
  auto empty = DspGraph::Create(48000, {}, bypass, limits);
  Require(empty && empty->NodeCount() == 0 && empty->ScratchBytes() == 131072,
          "explicit zero-node dry bypass");
  limits.maximum_scratch_bytes = 131071;
  Require(!DspGraph::Create(48000, {}, bypass, limits),
          "minimum exact workspace refused below bound");
  limits = {};
  limits.maximum_edges = 0;
  Require(!DspGraph::Create(48000, {}, bypass, limits), "invalid zero edge bound");
  limits = {};
  limits.maximum_edges = 129;
  Require(!DspGraph::Create(48000, {}, bypass, limits), "invalid129 public bound");
  limits = {};
  limits.maximum_nodes = 0;
  Require(!DspGraph::Create(48000, {}, bypass, limits), "invalid node bound");
  Require(!DspGraph::Create(7999, {}, bypass) && !DspGraph::Create(192001, {}, bypass),
          "rate bounds");
  std::array<DspGraphNode, 3> delays{
      {{1, DspDelay{384000}}, {2, DspDelay{384000}}, {3, DspDelay{280576}}}};
  std::array<DspGraphEdge, 4> delay_edges{{{0, 1}, {1, 2}, {2, 3}, {3, DspGraphOutput}}};
  limits = {};
  limits.maximum_delay_bytes = DspChain::MaximumDelayBytes;
  auto delayed = DspGraph::Create(192000, delays, delay_edges, limits);
  Require(delayed && delayed->DelayBytes() == 16777216, "exact aggregate shared delay budget");
  delays[2].processor = DspDelay{280577};
  Require(!DspGraph::Create(192000, delays, delay_edges, limits), "aggregate delay excess refused");
  Recipe recipe;
  auto live = Build(recipe), reference = Build(recipe);
  std::array<float, 2> seed{.8F, -.2F}, seed_copy = seed;
  Require(live->Process(seed) && reference->Process(seed_copy), "seed actual node histories");
  std::array<float, 3> odd{.1F, .2F, .3F};
  const auto old = odd;
  std::array<float, 4> nan{.1F, .2F, std::numeric_limits<float>::quiet_NaN(), .3F};
  std::vector<float> excess(8194, .3F);
  Require(!live->Process({}) && !live->Process(odd) && odd == old && !live->Process(nan) &&
              nan[0] == .1F && nan[3] == .3F && std::isnan(nan[2]) && !live->Process(excess),
          "input validation is transactional");
  std::array<float, 32> zeros{}, expected{};
  Require(live->Process(zeros) && reference->Process(expected) && zeros == expected,
          "invalid input preserves all node history");
  std::cout << "AUDIO_DSP_GRAPH_LIMITS metadata=1 topology=1 cycles=1 reachability=1 nodes32=1 "
               "edges128=1 scratch2228224=1 delay16777216=1 frames4096=1 transactional=1\n";
}
namespace {
struct Capture {
  std::vector<float> samples;
  bool fail{};
  static bool Write(void *context, const float *pcm, std::uint32_t frames, std::uint32_t rate) {
    Require(rate == 48000, "actual graph sink rate");
    auto &s = *static_cast<Capture *>(context);
    s.samples.assign(pcm, pcm + frames * 2);
    return !s.fail;
  }
};
} // namespace
void GraphRuntime() {
  AudioPlayback audio;
  Capture capture;
  audio.SetOutput(Capture::Write, &capture);
  const std::array<float, 1> source{.8F};
  Require(audio.RegisterPcm(1, 48000, 1, source) && audio.SetBusGain("Master", .5F) &&
              audio.SetBusGain("Music", .5F),
          "real PCM event/bus authority");
  std::array<DspNode, 1> chain{DspGain{.25F}}, bad_chain{DspGain{-1}};
  const std::array<DspGraphNode, 3> diamond{{{3, DspGain{.1F}}, {1, DspGain{2}}, {2, DspGain{3}}}};
  const std::array<DspGraphEdge, 5> edges{{{0, 1}, {0, 2}, {1, 3}, {2, 3}, {3, DspGraphOutput}}};
  const std::array<DspGraphEdge, 1> invalid{{{0, 99}}};
  Require(audio.SetDsp(chain) && !audio.SetDspGraph(diamond, invalid) && audio.DspNodes() == 1 &&
              audio.DspEdges() == 0 && audio.DspScratchBytes() == 65536,
          "invalid graph preserves installed chain");
  Require(audio.Play({1, "Music", 4, false}) && audio.Pump(1),
          "old chain still consumes actual PCM");
  Near(capture.samples[0], .2);
  Require(audio.SetDspGraph(diamond, edges) && audio.DspNodes() == 3 && audio.DspEdges() == 5 &&
              audio.DspScratchBytes() == 327680,
          "owned graph replaces chain");
  auto a = audio.Play({1, "Music", 4, false}), b = audio.Play({1, "Music", 4, false});
  Require(a && b && audio.ResourceReferences(1) == 2 && !audio.SetDsp(bad_chain) &&
              audio.DspEdges() == 5 && audio.Pump(1),
          "invalid chain preserves active graph and real voices");
  Near(capture.samples[0], .8);
  Near(capture.samples[1], .8);
  Require(audio.ResourceReferences(1) == 0 && audio.ActiveVoices() == 0,
          "graph never creates voice/resource authority");
  const std::array<DspGraphNode, 2> tails{{{1, DspGain{.25F}}, {2, DspDelay{2, 1, .5F}}}};
  const std::array<DspGraphEdge, 4> routes{
      {{0, 1}, {1, DspGraphOutput}, {0, 2}, {2, DspGraphOutput, .5F}}};
  AudioPlayback tail;
  Capture output;
  tail.SetOutput(Capture::Write, &output);
  const std::array<float, 1> impulse{1};
  Require(tail.RegisterPcm(2, 48000, 1, impulse) && tail.SetDspGraph(tails, routes) &&
              tail.DspDelayBytes() == 32 && tail.Play({2, "Master", 1, false}) && tail.Pump(1),
          "real dry-wet impulse");
  Near(output.samples[0], .25);
  Require(!tail.SetDspGraph(tails, invalid) && tail.Pump(1) && tail.ResourceReferences(2) == 0,
          "invalid replacement preserves tail after source voice release");
  Near(output.samples[0], 0);
  output.fail = true;
  Require(!tail.Pump(1) && !tail.OutputAvailable() && tail.SubmittedFrames() == 2,
          "failed consumed graph output");
  Near(output.samples[0], .5);
  output.fail = false;
  tail.SetOutput(Capture::Write, &output);
  Require(tail.Pump(1), "reopen preserves graph position");
  Near(output.samples[0], 0);
  Require(tail.Pump(1) && tail.SubmittedFrames() == 4, "later shared delay feedback, no replay");
  Near(output.samples[0], .25);
  tail.ResetDsp();
  Require(tail.Pump(2), "reset all prepared graph state");
  for (auto v : output.samples)
    Near(v, 0);
  Require(tail.SetDsp(chain) && tail.DspEdges() == 0 && tail.DspNodes() == 1 &&
              tail.DspDelayBytes() == 0,
          "chain replaces graph and releases tail");
  tail.ClearDsp();
  Require(tail.DspNodes() == 0 && tail.DspEdges() == 0 && tail.DspScratchBytes() == 0,
          "clear removes either owned mode");
  std::cout << "AUDIO_DSP_GRAPH_RUNTIME actual_mixer=1 preclip=1 buses=1 residency=1 replacement=1 "
               "tail=1 failed_sink=1 no_replay=1 reset_clear=1\n";
}
} // namespace audio_dsp_tests
