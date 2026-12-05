#include "Nexora/AudioPlayback/Dsp.h"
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
bool Valid(const DspNode &node, std::uint32_t rate, std::size_t &delay_bytes) {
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
        else {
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
} // namespace
struct DspChain::Implementation final {
  enum class Kind { Gain, Filter, Compressor, Limiter, Delay };
  struct Node final {
    Kind kind{};
    double gain{1}, threshold{1}, exponent{}, attack{}, release{}, envelope{}, wet{}, feedback{};
    double b0{1}, b1{}, b2{}, a1{}, a2{};
    std::array<double, 2> z1{}, z2{};
    std::vector<double> delay;
    std::size_t position{};
    Node(const DspNode &config, std::uint32_t rate) {
      std::visit(
          [&](const auto &c) {
            using T = std::decay_t<decltype(c)>;
            if constexpr (std::is_same_v<T, DspGain>) {
              kind = Kind::Gain;
              gain = c.gain;
            } else if constexpr (std::is_same_v<T, DspFilter>) {
              kind = Kind::Filter;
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
              kind = Kind::Compressor;
              threshold = c.threshold;
              exponent = 1. / c.ratio - 1;
              attack =
                  c.attack_seconds == 0 ? 0 : std::exp(-1. / (double(c.attack_seconds) * rate));
              release =
                  c.release_seconds == 0 ? 0 : std::exp(-1. / (double(c.release_seconds) * rate));
            } else if constexpr (std::is_same_v<T, DspLimiter>) {
              kind = Kind::Limiter;
              threshold = c.threshold;
            } else {
              kind = Kind::Delay;
              wet = c.wet;
              feedback = c.feedback;
              delay.resize(std::size_t(c.frames) * 2);
            }
          },
          config);
    }
    void Process(std::span<double> stereo) noexcept {
      for (std::size_t frame = 0; frame < stereo.size(); frame += 2) {
        if (kind == Kind::Compressor || kind == Kind::Limiter) {
          const double peak = std::max(std::abs(stereo[frame]), std::abs(stereo[frame + 1]));
          double factor = 1;
          if (kind == Kind::Compressor) {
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
          if (kind == Kind::Gain)
            value = Bounded(input * gain);
          else if (kind == Kind::Filter) {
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
        if (kind == Kind::Delay && ++position == delay.size() / 2)
          position = 0;
      }
    }
  };
  std::uint32_t rate{};
  std::size_t delay_bytes{};
  std::vector<Node> nodes;
  std::array<double, MaximumFrames * 2> scratch{};
};
DspChain::DspChain(std::unique_ptr<Implementation> implementation)
    : implementation_(std::move(implementation)) {}
DspChain::~DspChain() = default;
std::unique_ptr<DspChain> DspChain::Create(std::uint32_t rate, std::span<const DspNode> configs,
                                           DspLimits limits) {
  if (rate < 8000 || rate > 192000 || !limits.maximum_nodes ||
      limits.maximum_nodes > MaximumNodes || configs.size() > limits.maximum_nodes ||
      limits.maximum_delay_bytes > MaximumDelayBytes)
    return {};
  std::size_t delay_bytes = 0;
  for (const auto &config : configs)
    if (!Valid(config, rate, delay_bytes) || delay_bytes > limits.maximum_delay_bytes)
      return {};
  auto result = std::make_unique<Implementation>();
  result->rate = rate;
  result->delay_bytes = delay_bytes;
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
  for (auto &node : implementation_->nodes) {
    node.z1 = node.z2 = {};
    node.envelope = 0;
    node.position = 0;
    std::ranges::fill(node.delay, 0);
  }
}
std::size_t DspChain::NodeCount() const noexcept { return implementation_->nodes.size(); }
std::size_t DspChain::DelayBytes() const noexcept { return implementation_->delay_bytes; }
std::uint32_t DspChain::SampleRate() const noexcept { return implementation_->rate; }
} // namespace nexora::runtime::audio
