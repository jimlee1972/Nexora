#include "Nexora/AudioPlayback/Dsp.h"
#include "Convolution.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <type_traits>
#include <vector>
namespace nexora::runtime::audio {
namespace {
bool Range(float value, float minimum, float maximum) {
  return std::isfinite(value) && value >= minimum && value <= maximum;
}
double Bounded(double value) noexcept {
  // Explicit overdrive saturation and tiny-state flush; not an unbounded linear transfer claim.
  return std::abs(value) < 1e-30 ? 0 : std::clamp(value, -1e6, 1e6);
}
bool Valid(const DspNode &node, std::uint32_t rate, std::size_t &delay_bytes,
           std::size_t &convolution_bytes) {
  if (node.valueless_by_exception())
    return false;
  return std::visit(
      [&](const auto &config) {
        using T = std::decay_t<decltype(config)>;
        if constexpr (std::is_same_v<T, DspGain>)
          return Range(config.gain, 0, 16);
        else if constexpr (std::is_same_v<T, DspFilter>)
          return static_cast<unsigned>(config.kind) <=
                     static_cast<unsigned>(DspFilterKind::PeakingEq) &&
                 Range(config.frequency, 20, .45F * rate) && Range(config.q, .1F, 20) &&
                 Range(config.gain_db, -24, 24) &&
                 (config.kind == DspFilterKind::PeakingEq || config.gain_db == 0);
        else if constexpr (std::is_same_v<T, DspCompressor>)
          return Range(config.threshold, .0001F, 1) && Range(config.ratio, 1, 20) &&
                 Range(config.attack_seconds, 0, 2) && Range(config.release_seconds, 0, 10);
        else if constexpr (std::is_same_v<T, DspLimiter>)
          return Range(config.threshold, .0001F, 1);
        else if constexpr (std::is_same_v<T, DspConvolution>) {
          if (config.sample_rate != rate || (config.channels != 1 && config.channels != 2) ||
              config.impulse.empty() || config.impulse.size() % config.channels ||
              config.impulse.size() / config.channels > MaximumDspImpulseFrames ||
              !Range(config.wet, 0, 1) || !std::ranges::all_of(config.impulse, [](float value) {
                return Range(value, -16, 16);
              }))
            return false;
          const auto bytes = detail::Convolution::PayloadBytes(config);
          if (bytes > MaximumDspConvolutionBytes - convolution_bytes)
            return false;
          convolution_bytes += bytes;
          return true;
        } else {
          if (!config.frames || config.frames > 2U * rate || !Range(config.wet, 0, 1) ||
              !Range(config.feedback, 0, .95F))
            return false;
          const auto bytes = std::size_t(config.frames) * 2 * sizeof(double);
          if (bytes > DspChain::MaximumDelayBytes - delay_bytes)
            return false;
          delay_bytes += bytes;
          return true;
        }
      },
      node);
}
struct Ramp final {
  double start{}, target{};
  std::uint32_t frames{}, elapsed{};
  void Set(double &value, double destination, std::uint32_t duration) noexcept {
    if (duration <= 1) {
      value = destination;
      *this = {};
      return;
    }
    start = value;
    target = destination;
    frames = duration;
    elapsed = 0;
  }
  void Advance(double &value) noexcept {
    if (!frames)
      return;
    if (++elapsed == frames) {
      value = target;
      frames = 0;
    } else
      value = std::lerp(start, target, double(elapsed) / frames);
  }
};
struct Control final {
  double *value{};
  Ramp *ramp{};
};
bool ControlRange(DspParameter parameter, float value) noexcept {
  switch (parameter) {
  case DspParameter::NodeGain:
    return Range(value, 0, 16);
  case DspParameter::Threshold:
    return Range(value, .0001F, 1);
  case DspParameter::ConvolutionWet:
  case DspParameter::DelayWet:
    return Range(value, 0, 1);
  case DspParameter::DelayFeedback:
    return Range(value, 0, .95F);
  case DspParameter::EdgeGain:
    return Range(value, -16, 16);
  }
  return false;
}
enum class DspKind { Gain, Filter, Compressor, Limiter, Delay, Convolution };
struct PreparedNode final {
  DspKind kind{};
  double gain{1}, threshold{1}, exponent{}, attack{}, release{}, envelope{}, wet{}, feedback{};
  double b0{1}, b1{}, b2{}, a1{}, a2{};
  std::array<double, 2> z1{}, z2{};
  std::vector<double> delay;
  std::unique_ptr<detail::Convolution> convolution;
  std::size_t position{};
  std::array<Ramp, 4> ramps{};
  std::array<double, 4> initial{};
  std::optional<Control> Find(DspParameter parameter) noexcept {
    if (parameter == DspParameter::NodeGain && kind == DspKind::Gain)
      return Control{&gain, &ramps[0]};
    if (parameter == DspParameter::Threshold &&
        (kind == DspKind::Compressor || kind == DspKind::Limiter))
      return Control{&threshold, &ramps[1]};
    if ((parameter == DspParameter::DelayWet && kind == DspKind::Delay) ||
        (parameter == DspParameter::ConvolutionWet && kind == DspKind::Convolution))
      return Control{&wet, &ramps[2]};
    if (parameter == DspParameter::DelayFeedback && kind == DspKind::Delay)
      return Control{&feedback, &ramps[3]};
    return std::nullopt;
  }
  void Advance() noexcept {
    ramps[0].Advance(gain);
    ramps[1].Advance(threshold);
    ramps[2].Advance(wet);
    ramps[3].Advance(feedback);
  }
  PreparedNode(const DspNode &config, std::uint32_t rate) {
    std::visit(
        [&](const auto &c) {
          using T = std::decay_t<decltype(c)>;
          if constexpr (std::is_same_v<T, DspGain>) {
            kind = DspKind::Gain;
            gain = c.gain;
          } else if constexpr (std::is_same_v<T, DspFilter>) {
            kind = DspKind::Filter;
            const double w = 2 * std::numbers::pi * c.frequency / rate;
            const double cosine = std::cos(w), alpha = std::sin(w) / (2 * c.q);
            double a0 = 1 + alpha;
            a1 = -2 * cosine;
            a2 = 1 - alpha;
            if (c.kind == DspFilterKind::LowPass) {
              b0 = b2 = (1 - cosine) / 2;
              b1 = 1 - cosine;
            } else if (c.kind == DspFilterKind::HighPass) {
              b0 = b2 = (1 + cosine) / 2;
              b1 = -(1 + cosine);
            } else {
              const double amplitude = std::pow(10., c.gain_db / 40.);
              b0 = 1 + alpha * amplitude;
              b1 = -2 * cosine;
              b2 = 1 - alpha * amplitude;
              a0 = 1 + alpha / amplitude;
              a2 = 1 - alpha / amplitude;
            }
            b0 /= a0;
            b1 /= a0;
            b2 /= a0;
            a1 /= a0;
            a2 /= a0;
          } else if constexpr (std::is_same_v<T, DspCompressor>) {
            kind = DspKind::Compressor;
            threshold = c.threshold;
            exponent = 1. / c.ratio - 1;
            attack = c.attack_seconds == 0 ? 0 : std::exp(-1. / (double(c.attack_seconds) * rate));
            release =
                c.release_seconds == 0 ? 0 : std::exp(-1. / (double(c.release_seconds) * rate));
          } else if constexpr (std::is_same_v<T, DspLimiter>) {
            kind = DspKind::Limiter;
            threshold = c.threshold;
          } else if constexpr (std::is_same_v<T, DspConvolution>) {
            kind = DspKind::Convolution;
            wet = c.wet;
            convolution = std::make_unique<detail::Convolution>(c);
          } else {
            kind = DspKind::Delay;
            wet = c.wet;
            feedback = c.feedback;
            delay.resize(std::size_t(c.frames) * 2);
          }
        },
        config);
    initial = {gain, threshold, wet, feedback};
  }
  void Process(std::span<double> stereo) noexcept {
    for (std::size_t frame = 0; frame < stereo.size(); frame += 2) {
      if (kind == DspKind::Convolution) {
        const auto result = convolution->Tick(stereo[frame], stereo[frame + 1]);
        for (std::size_t channel = 0; channel < 2; ++channel)
          stereo[frame + channel] =
              Bounded(stereo[frame + channel] * (1 - wet) + result[channel] * wet);
        continue;
      }
      if (kind == DspKind::Compressor || kind == DspKind::Limiter) {
        const double peak = std::max(std::abs(stereo[frame]), std::abs(stereo[frame + 1]));
        double factor = 1;
        if (kind == DspKind::Compressor) {
          const auto smoothing = peak > envelope ? attack : release;
          envelope = Bounded(smoothing * envelope + (1 - smoothing) * peak);
          if (envelope > threshold)
            factor = std::pow(envelope / threshold, exponent);
        } else if (peak > threshold)
          factor = threshold / peak;
        stereo[frame] = Bounded(stereo[frame] * factor);
        stereo[frame + 1] = Bounded(stereo[frame + 1] * factor);
        continue;
      }
      for (std::size_t channel = 0; channel < 2; ++channel) {
        auto &value = stereo[frame + channel];
        const double input = value;
        if (kind == DspKind::Gain)
          value = Bounded(input * gain);
        else if (kind == DspKind::Filter) {
          value = Bounded(b0 * input + z1[channel]);
          z1[channel] = Bounded(b1 * input - a1 * value + z2[channel]);
          z2[channel] = Bounded(b2 * input - a2 * value);
        } else {
          auto &tap = delay[position * 2 + channel];
          const double delayed = tap;
          tap = Bounded(input + delayed * feedback);
          value = Bounded(input * (1 - wet) + delayed * wet);
        }
      }
      if (kind == DspKind::Delay && ++position == delay.size() / 2)
        position = 0;
    }
  }
  void Reset() noexcept {
    gain = initial[0];
    threshold = initial[1];
    wet = initial[2];
    feedback = initial[3];
    ramps = {};
    z1 = z2 = {};
    envelope = 0;
    position = 0;
    std::ranges::fill(delay, 0);
    if (convolution)
      convolution->Reset();
  }
};
} // namespace
std::optional<std::size_t> DspConvolutionPayloadBytes(std::size_t frames,
                                                      std::uint32_t channels) noexcept {
  if (!frames || frames > MaximumDspImpulseFrames || (channels != 1 && channels != 2))
    return {};
  return detail::Convolution::PayloadBytes(frames, channels);
}
struct DspChain::Implementation final {
  std::uint32_t rate{};
  std::size_t delay_bytes{}, convolution_bytes{};
  std::vector<PreparedNode> nodes;
  std::array<double, MaximumFrames * 2> scratch{};
};
DspChain::DspChain(std::unique_ptr<Implementation> implementation)
    : implementation_(std::move(implementation)) {}
DspChain::~DspChain() = default;
std::unique_ptr<DspChain> DspChain::Create(std::uint32_t rate, std::span<const DspNode> configs,
                                           DspLimits limits) {
  if (rate < 8000 || rate > 192000 || !limits.maximum_nodes ||
      limits.maximum_nodes > MaximumNodes || configs.size() > limits.maximum_nodes ||
      limits.maximum_delay_bytes > MaximumDelayBytes ||
      limits.maximum_convolution_bytes > MaximumDspConvolutionBytes)
    return {};
  std::size_t delay_bytes = 0, convolution_bytes = 0;
  for (const auto &config : configs)
    if (!Valid(config, rate, delay_bytes, convolution_bytes) ||
        delay_bytes > limits.maximum_delay_bytes ||
        convolution_bytes > limits.maximum_convolution_bytes)
      return {};
  auto result = std::make_unique<Implementation>();
  result->rate = rate;
  result->delay_bytes = delay_bytes;
  result->convolution_bytes = convolution_bytes;
  result->nodes.reserve(configs.size());
  for (const auto &config : configs)
    result->nodes.emplace_back(config, rate);
  return std::unique_ptr<DspChain>(new DspChain(std::move(result)));
}
bool DspChain::Process(std::span<float> stereo) noexcept {
  if (stereo.empty() || stereo.size() % 2 || stereo.size() > MaximumFrames * 2 ||
      !std::ranges::all_of(stereo, [](float value) { return std::isfinite(value); }))
    return false;
  auto &s = *implementation_;
  auto samples = std::span(s.scratch).first(stereo.size());
  for (std::size_t i = 0; i < stereo.size(); ++i)
    samples[i] = Bounded(stereo[i]);
  for (auto &node : s.nodes)
    node.Process(samples);
  for (std::size_t i = 0; i < stereo.size(); ++i)
    stereo[i] = static_cast<float>(std::clamp(samples[i], -1., 1.));
  return true;
}
void DspChain::Reset() noexcept {
  for (auto &node : implementation_->nodes)
    node.Reset();
}
std::size_t DspChain::NodeCount() const noexcept { return implementation_->nodes.size(); }
std::size_t DspChain::DelayBytes() const noexcept { return implementation_->delay_bytes; }
std::size_t DspChain::ConvolutionBytes() const noexcept {
  return implementation_->convolution_bytes;
}
std::uint32_t DspChain::SampleRate() const noexcept { return implementation_->rate; }
struct DspGraph::Implementation final {
  static constexpr std::size_t Stride = DspChain::MaximumFrames * 2;
  struct Edge final {
    std::size_t source{};
    double gain{};
    std::uint32_t from{}, to{};
    double initial_gain{};
    Ramp ramp;
  };
  struct Operation final {
    std::size_t slot{}, first{}, count{};
    std::uint32_t id{};
    PreparedNode processor;
    Operation(std::size_t destination, std::size_t begin, std::size_t length, const DspNode &config,
              std::uint32_t rate, std::uint32_t node_id)
        : slot(destination), first(begin), count(length), id(node_id), processor(config, rate) {}
  };
  std::uint32_t rate{};
  std::size_t delay_bytes{}, convolution_bytes{}, output_slot{}, output_first{}, output_count{};
  std::vector<Operation> operations;
  std::vector<Edge> edges;
  std::vector<double> workspace;
  std::optional<Control> Find(DspAutomationTarget target) noexcept {
    if (target.parameter == DspParameter::EdgeGain) {
      for (auto &edge : edges)
        if (edge.from == target.node && edge.to == target.to)
          return Control{&edge.gain, &edge.ramp};
    } else if (!target.to) {
      for (auto &operation : operations)
        if (operation.id == target.node)
          return operation.processor.Find(target.parameter);
    }
    return std::nullopt;
  }
  std::size_t Active() const noexcept {
    std::size_t result = 0;
    for (const auto &operation : operations)
      for (const auto &ramp : operation.processor.ramps)
        result += ramp.frames != 0;
    for (const auto &edge : edges)
      result += edge.ramp.frames != 0;
    return result;
  }
  void Advance() noexcept {
    for (auto &operation : operations)
      operation.processor.Advance();
    for (auto &edge : edges)
      edge.ramp.Advance(edge.gain);
  }
  auto Buffer(std::size_t slot, std::size_t samples) noexcept {
    return std::span(workspace).subspan(slot * Stride, samples);
  }
  void Mix(std::size_t destination, std::size_t first, std::size_t count,
           std::size_t samples) noexcept {
    auto output = Buffer(destination, samples);
    std::ranges::fill(output, 0);
    for (const auto &edge : std::span(edges).subspan(first, count)) {
      const auto source = Buffer(edge.source, samples);
      for (std::size_t i = 0; i < samples; ++i)
        output[i] += source[i] * edge.gain;
    }
    for (auto &value : output)
      value = Bounded(value);
  }
  void Run(std::span<float> stereo) noexcept {
    auto input = Buffer(0, stereo.size());
    for (std::size_t i = 0; i < stereo.size(); ++i)
      input[i] = Bounded(stereo[i]);
    for (auto &operation : operations) {
      Mix(operation.slot, operation.first, operation.count, stereo.size());
      operation.processor.Process(Buffer(operation.slot, stereo.size()));
    }
    Mix(output_slot, output_first, output_count, stereo.size());
    const auto output = Buffer(output_slot, stereo.size());
    for (std::size_t i = 0; i < stereo.size(); ++i)
      stereo[i] = static_cast<float>(std::clamp(output[i], -1., 1.));
  }
};
DspGraph::DspGraph(std::unique_ptr<Implementation> implementation)
    : implementation_(std::move(implementation)) {}
DspGraph::~DspGraph() = default;
namespace {
struct GraphPlan final {
  std::size_t count{}, edge_count{};
  DspGraphFootprint footprint;
  std::array<std::uint32_t, DspChain::MaximumNodes> ids{};
  std::array<std::size_t, DspChain::MaximumNodes> order{};
  std::array<DspGraphEdge, MaximumDspGraphEdges> edge_storage{};
  std::size_t Slot(std::uint32_t id) const noexcept {
    const auto names = std::span(ids).first(count);
    if (id == DspGraphInput)
      return 0;
    if (id == DspGraphOutput)
      return count + 1;
    const auto found = std::ranges::lower_bound(names, id);
    return found != names.end() && *found == id ? std::size_t(found - names.begin()) + 1 : SIZE_MAX;
  }
};
std::optional<GraphPlan> Plan(std::uint32_t rate, std::span<const DspGraphNode> configs,
                              std::span<const DspGraphEdge> routing,
                              DspGraphLimits limits) noexcept {
  const auto count = configs.size();
  GraphPlan plan;
  plan.count = count;
  plan.edge_count = routing.size();
  if (rate < 8000 || rate > 192000 || !limits.maximum_nodes ||
      limits.maximum_nodes > DspChain::MaximumNodes || count > limits.maximum_nodes ||
      !limits.maximum_edges || limits.maximum_edges > MaximumDspGraphEdges || routing.empty() ||
      routing.size() > limits.maximum_edges ||
      limits.maximum_delay_bytes > DspChain::MaximumDelayBytes ||
      limits.maximum_scratch_bytes > MaximumDspGraphScratchBytes ||
      limits.maximum_convolution_bytes > MaximumDspConvolutionBytes)
    return {};
  const auto scratch_bytes = (count + 2) * DspChain::MaximumFrames * 2 * sizeof(double);
  if (scratch_bytes > limits.maximum_scratch_bytes)
    return {};
  auto &ids = plan.ids;
  std::size_t delay_bytes = 0, convolution_bytes = 0;
  for (std::size_t i = 0; i < count; ++i) {
    if (configs[i].id == DspGraphInput || configs[i].id == DspGraphOutput ||
        !Valid(configs[i].processor, rate, delay_bytes, convolution_bytes) ||
        delay_bytes > limits.maximum_delay_bytes ||
        convolution_bytes > limits.maximum_convolution_bytes)
      return {};
    ids[i] = configs[i].id;
  }
  auto names = std::span(ids).first(count);
  std::ranges::sort(names);
  if (std::adjacent_find(names.begin(), names.end()) != names.end())
    return {};
  const auto slot = [&](std::uint32_t id) { return plan.Slot(id); };
  auto &edge_storage = plan.edge_storage;
  std::ranges::copy(routing, edge_storage.begin());
  auto canonical = std::span(edge_storage).first(routing.size());
  std::ranges::sort(canonical, [](const auto &a, const auto &b) {
    return a.from != b.from ? a.from < b.from : a.to < b.to;
  });
  std::array<std::size_t, DspChain::MaximumNodes> indegree{};
  auto &order = plan.order;
  for (std::size_t i = 0; i < canonical.size(); ++i) {
    const auto &edge = canonical[i];
    if (!Range(edge.gain, -16, 16) || edge.from == DspGraphOutput || edge.to == DspGraphInput ||
        edge.from == edge.to || slot(edge.from) == SIZE_MAX || slot(edge.to) == SIZE_MAX ||
        (i && canonical[i - 1].from == edge.from && canonical[i - 1].to == edge.to))
      return {};
    if (edge.from != DspGraphInput && edge.to != DspGraphOutput)
      ++indegree[slot(edge.to) - 1];
  }
  std::array<bool, DspChain::MaximumNodes> taken{}, reachable{}, to_output{};
  for (std::size_t step = 0; step < count; ++step) {
    std::size_t chosen = count;
    for (std::size_t i = 0; i < count; ++i)
      if (!taken[i] && !indegree[i]) {
        chosen = i;
        break;
      }
    if (chosen == count)
      return {}; // All cycles reject, even with internal delay processors.
    taken[chosen] = true;
    order[step] = chosen;
    for (const auto &edge : canonical) {
      if (edge.to == names[chosen] &&
          (edge.from == DspGraphInput || reachable[slot(edge.from) - 1]))
        reachable[chosen] = true;
      if (edge.from == names[chosen] && edge.to != DspGraphOutput)
        --indegree[slot(edge.to) - 1];
    }
  }
  bool output = false;
  for (const auto &edge : canonical)
    if (edge.to == DspGraphOutput) {
      output = true;
      if (edge.from != DspGraphInput)
        to_output[slot(edge.from) - 1] = true;
    }
  for (std::size_t step = count; step > 0; --step) {
    const auto source = order[step - 1];
    for (const auto &edge : canonical)
      if (edge.from == names[source] && edge.to != DspGraphOutput && to_output[slot(edge.to) - 1])
        to_output[source] = true;
    if (!reachable[source] || !to_output[source])
      return {};
  }
  if (!output)
    return {};
  plan.footprint = {delay_bytes, convolution_bytes, scratch_bytes};
  return plan;
}
} // namespace
std::optional<DspGraphFootprint> DspGraph::Inspect(std::uint32_t rate,
                                                   std::span<const DspGraphNode> nodes,
                                                   std::span<const DspGraphEdge> edges,
                                                   DspGraphLimits limits) noexcept {
  const auto plan = Plan(rate, nodes, edges, limits);
  return plan ? std::optional{plan->footprint} : std::nullopt;
}
std::unique_ptr<DspGraph> DspGraph::Create(std::uint32_t rate,
                                           std::span<const DspGraphNode> configs,
                                           std::span<const DspGraphEdge> routing,
                                           DspGraphLimits limits) {
  const auto plan = Plan(rate, configs, routing, limits);
  if (!plan)
    return {};
  const auto count = plan->count;
  const auto names = std::span(plan->ids).first(count);
  const auto canonical = std::span(plan->edge_storage).first(plan->edge_count);
  const auto &order = plan->order;
  const auto slot = [&](std::uint32_t id) { return plan->Slot(id); };
  const auto delay_bytes = plan->footprint.delay_bytes;
  const auto convolution_bytes = plan->footprint.convolution_bytes;
  const auto scratch_bytes = plan->footprint.scratch_bytes;
  // All metadata and aggregate budgets admitted before prepared state/workspace allocation.
  auto result = std::make_unique<Implementation>();
  result->rate = rate;
  result->delay_bytes = delay_bytes;
  result->convolution_bytes = convolution_bytes;
  result->output_slot = count + 1;
  result->workspace.resize(scratch_bytes / sizeof(double));
  result->edges.reserve(routing.size());
  result->operations.reserve(count);
  auto incoming = [&](std::uint32_t destination) {
    const auto first = result->edges.size();
    for (const auto &edge : canonical)
      if (edge.to == destination)
        result->edges.push_back({slot(edge.from), edge.gain, edge.from, edge.to, edge.gain, {}});
    return first;
  };
  for (std::size_t i = 0; i < count; ++i) {
    const auto id = names[order[i]];
    const auto first = incoming(id);
    const auto config = std::ranges::find(configs, id, &DspGraphNode::id);
    result->operations.emplace_back(slot(id), first, result->edges.size() - first,
                                    config->processor, rate, id);
  }
  result->output_first = incoming(DspGraphOutput);
  result->output_count = result->edges.size() - result->output_first;
  return std::unique_ptr<DspGraph>(new DspGraph(std::move(result)));
}
bool DspGraph::ValidateAutomation(std::uint32_t frames,
                                  std::span<const DspAutomationEvent> events) const noexcept {
  if (!frames || frames > DspChain::MaximumFrames || events.size() > MaximumDspAutomationEvents)
    return false;
  for (std::size_t i = 0; i < events.size(); ++i) {
    const auto &event = events[i];
    if (event.frame >= frames || event.ramp_frames > MaximumDspRampFrames ||
        (i && event.frame < events[i - 1].frame) ||
        !ControlRange(event.target.parameter, event.value) || !implementation_->Find(event.target))
      return false;
    for (std::size_t j = i; j > 0 && events[j - 1].frame == event.frame; --j)
      if (events[j - 1].target == event.target)
        return false;
  }
  return true;
}
std::optional<double> DspGraph::ParameterValue(DspAutomationTarget target) const noexcept {
  const auto control = implementation_->Find(target);
  return control ? std::optional<double>{*control->value} : std::nullopt;
}
std::size_t DspGraph::ActiveRamps() const noexcept { return implementation_->Active(); }
void DspGraph::CancelAutomation() noexcept {
  for (auto &operation : implementation_->operations)
    operation.processor.ramps = {};
  for (auto &edge : implementation_->edges)
    edge.ramp = {};
}
bool DspGraph::Process(std::span<float> stereo) noexcept { return Process(stereo, {}); }
bool DspGraph::Process(std::span<float> stereo,
                       std::span<const DspAutomationEvent> events) noexcept {
  if (stereo.empty() || stereo.size() % 2 || stereo.size() > DspChain::MaximumFrames * 2 ||
      !std::ranges::all_of(stereo, [](float value) { return std::isfinite(value); }) ||
      !ValidateAutomation(static_cast<std::uint32_t>(stereo.size() / 2), events))
    return false;
  auto &s = *implementation_;
  if (events.empty() && !s.Active()) {
    s.Run(stereo);
    return true;
  }
  std::size_t next = 0;
  for (std::size_t frame = 0; frame < stereo.size() / 2; ++frame) {
    while (next < events.size() && events[next].frame == frame) {
      const auto &event = events[next++];
      const auto control = s.Find(event.target); // All targets and ranges admitted before mutation.
      control->ramp->Set(*control->value, event.value, event.ramp_frames);
    }
    s.Advance();
    s.Run(stereo.subspan(frame * 2, 2));
  }
  return true;
}
void DspGraph::Reset() noexcept {
  for (auto &operation : implementation_->operations)
    operation.processor.Reset();
  for (auto &edge : implementation_->edges) {
    edge.gain = edge.initial_gain;
    edge.ramp = {};
  }
}
std::uint32_t DspGraph::SampleRate() const noexcept { return implementation_->rate; }
std::size_t DspGraph::NodeCount() const noexcept { return implementation_->operations.size(); }
std::size_t DspGraph::EdgeCount() const noexcept { return implementation_->edges.size(); }
std::size_t DspGraph::DelayBytes() const noexcept { return implementation_->delay_bytes; }
std::size_t DspGraph::ConvolutionBytes() const noexcept {
  return implementation_->convolution_bytes;
}
std::size_t DspGraph::ScratchBytes() const noexcept {
  return implementation_->workspace.size() * sizeof(double);
}
} // namespace nexora::runtime::audio
