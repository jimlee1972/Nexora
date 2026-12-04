#include "Nexora/Animation/AdditivePose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace nexora::animation {
namespace {
using Rotation = std::array<double, 4>;
Rotation Normalize(Rotation q) {
  const double norm = std::hypot(std::hypot(q[0], q[1]), std::hypot(q[2], q[3]));
  for (auto &v : q)
    v /= norm;
  for (std::size_t i : {3U, 2U, 1U, 0U}) {
    if (q[i] == 0)
      continue;
    if (q[i] < 0)
      for (auto &v : q)
        v = -v;
    break;
  }
  return q;
}
Rotation RotationOf(const JointPose &p) {
  return Normalize({p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w});
}
Rotation Multiply(Rotation a, Rotation b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
          a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
          a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
bool Valid(const JointPose &p) {
  const std::array<float, 10> v{p.translation.x, p.translation.y, p.translation.z, p.rotation.x,
                                p.rotation.y,    p.rotation.z,    p.rotation.w,    p.scale.x,
                                p.scale.y,       p.scale.z};
  return std::ranges::all_of(v, [](float f) { return std::isfinite(f); }) && p.scale.x > 0 &&
         p.scale.y > 0 && p.scale.z > 0 &&
         std::hypot(std::hypot(double(p.rotation.x), double(p.rotation.y)),
                    std::hypot(double(p.rotation.z), double(p.rotation.w))) > 1e-12;
}
void Canonicalize(JointPose &pose) {
  const auto q = RotationOf(pose);
  pose.rotation = {float(q[0]), float(q[1]), float(q[2]), float(q[3])};
}
// Five exact product/sum parts avoid losing a small sample/reference before large anchors cancel.
// Each grow-expansion step preserves its rounding residual in fixed bounded storage.
double Translation(float base, float reference, float sample, double weight) {
  const double positive = weight * sample, negative = -weight * reference;
  const std::array terms{double(base), positive, negative,
                         std::fma(weight, double(sample), -positive),
                         std::fma(-weight, double(reference), -negative)};
  std::array<double, 5> partials{};
  std::size_t count = 0;
  for (double x : terms) {
    std::size_t kept = 0;
    for (std::size_t i = 0; i < count; ++i) {
      double y = partials[i];
      if (std::abs(x) < std::abs(y))
        std::swap(x, y);
      const double sum = x + y;
      const double error = y - (sum - x);
      if (error != 0)
        partials[kept++] = error;
      x = sum;
    }
    partials[kept++] = x;
    count = kept;
  }
  double result = 0;
  while (count)
    result += partials[--count];
  return result;
}
std::optional<float> Scale(float base, float reference, float sample, double weight) {
  if (reference == sample)
    return base;
  if (weight == 1 && base == reference)
    return sample;
  const double maximum = (std::numeric_limits<float>::max)();
  const double value = std::fma(weight, std::log(double(sample)) - std::log(double(reference)),
                                std::log(double(base)));
  if (!std::isfinite(value) || value > std::log(maximum))
    return std::nullopt;
  const double reconstructed = std::exp(value);
  if (!std::isfinite(reconstructed))
    return std::nullopt;
  const float result = float(std::min(reconstructed, maximum));
  if (!(result > 0))
    return std::nullopt;
  return result;
}
std::optional<JointPose> Apply(JointPose base, const JointPose &reference, const JointPose &sample,
                               double weight) {
  if (weight == 0)
    return base;
  const std::array t{
      Translation(base.translation.x, reference.translation.x, sample.translation.x, weight),
      Translation(base.translation.y, reference.translation.y, sample.translation.y, weight),
      Translation(base.translation.z, reference.translation.z, sample.translation.z, weight)};
  const auto sx = Scale(base.scale.x, reference.scale.x, sample.scale.x, weight);
  const auto sy = Scale(base.scale.y, reference.scale.y, sample.scale.y, weight);
  const auto sz = Scale(base.scale.z, reference.scale.z, sample.scale.z, weight);
  const double maximum = (std::numeric_limits<float>::max)();
  if (!sx || !sy || !sz || std::ranges::any_of(t, [maximum](double v) {
        return !std::isfinite(v) || std::abs(v) > maximum;
      }))
    return std::nullopt;
  auto inverse = RotationOf(reference);
  for (std::size_t i = 0; i < 3; ++i)
    inverse[i] = -inverse[i];
  auto delta = Normalize(Multiply(RotationOf(sample), inverse));
  if (weight != 1) {
    const double sine = std::hypot(delta[0], delta[1], delta[2]);
    if (sine != 0) {
      const double half = weight * std::atan2(sine, delta[3]);
      const double factor = std::sin(half) / sine;
      for (std::size_t i = 0; i < 3; ++i)
        delta[i] *= factor;
      delta[3] = std::cos(half);
    }
  }
  const auto rotation = Normalize(Multiply(delta, RotationOf(base)));
  base.translation = {float(t[0]), float(t[1]), float(t[2])};
  base.scale = {*sx, *sy, *sz};
  base.rotation = {float(rotation[0]), float(rotation[1]), float(rotation[2]), float(rotation[3])};
  if (!Valid(base))
    return std::nullopt;
  return base;
}
} // namespace

AdditivePoseMixer &AdditivePoseMixer::operator=(const AdditivePoseMixer &other) {
  if (this != &other) {
    auto staged = other.layers_;
    layers_ = std::move(staged);
    skeleton_ = other.skeleton_;
    joints_ = other.joints_;
  }
  return *this;
}
AdditivePoseMixer::AdditivePoseMixer(AdditivePoseMixer &&other) noexcept
    : skeleton_(std::exchange(other.skeleton_, 0)), joints_(std::exchange(other.joints_, 0)),
      layers_(std::move(other.layers_)) {}
AdditivePoseMixer &AdditivePoseMixer::operator=(AdditivePoseMixer &&other) noexcept {
  if (this != &other) {
    skeleton_ = std::exchange(other.skeleton_, 0);
    joints_ = std::exchange(other.joints_, 0);
    layers_ = std::move(other.layers_);
  }
  return *this;
}
bool AdditivePoseMixer::Bind(std::uint64_t skeleton, std::span<const AdditivePoseLayer> layers) {
  if (!skeleton || layers.empty() || layers.size() > MaximumLayers)
    return false;
  const auto joints = layers[0].poses.JointCount();
  if (!joints || joints > AnimationPoseStorage::MaximumJoints)
    return false;
  std::size_t total = 0;
  for (std::size_t i = 0; i < layers.size(); ++i) {
    const auto &layer = layers[i];
    if (!layer.id || layer.poses.JointCount() != joints || !layer.poses.FrameCount() ||
        layer.reference.size() != joints || (!layer.mask.empty() && layer.mask.size() != joints) ||
        !std::ranges::all_of(layer.reference, Valid) ||
        !std::ranges::all_of(layer.mask,
                             [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; }))
      return false;
    for (std::size_t j = 0; j < i; ++j)
      if (layers[j].id == layer.id)
        return false;
    const auto samples = std::size_t(joints) * layer.poses.FrameCount();
    if (samples > MaximumSamples - total)
      return false;
    total += samples;
  }
  std::vector<AdditivePoseLayer> staged(layers.begin(), layers.end());
  for (auto &layer : staged)
    for (auto &pose : layer.reference)
      Canonicalize(pose);
  layers_ = std::move(staged);
  skeleton_ = skeleton;
  joints_ = joints;
  return true;
}
std::optional<std::vector<JointPose>>
AdditivePoseMixer::Evaluate(std::uint64_t skeleton, std::span<const JointPose> base,
                            std::span<const AdditivePoseSample> samples) const {
  if (!skeleton_ || skeleton != skeleton_ || base.size() != joints_ ||
      samples.size() > MaximumLayers || !std::ranges::all_of(base, Valid))
    return std::nullopt;
  std::array<const AdditivePoseSample *, MaximumLayers> selected{};
  for (const auto &input : samples) {
    const auto layer =
        std::ranges::find_if(layers_, [&](const auto &entry) { return entry.id == input.layer; });
    if (layer == layers_.end() || !std::isfinite(input.frame) || input.frame < 0 ||
        input.frame > double(layer->poses.FrameCount() - 1) || !std::isfinite(input.weight) ||
        input.weight < 0 || input.weight > 1)
      return std::nullopt;
    const auto i = std::size_t(layer - layers_.begin());
    if (selected[i])
      return std::nullopt;
    selected[i] = &input;
  }
  std::vector<JointPose> output(base.begin(), base.end());
  for (auto &pose : output)
    Canonicalize(pose);
  for (std::size_t i = 0; i < layers_.size(); ++i) {
    const auto *input = selected[i];
    if (!input || input->weight == 0)
      continue;
    const auto &layer = layers_[i];
    const auto sampled = layer.poses.Sample(input->frame);
    if (!sampled)
      return std::nullopt;
    for (std::size_t j = 0; j < output.size(); ++j) {
      const double weight =
          double(input->weight) * (layer.mask.empty() ? 1 : double(layer.mask[j]));
      const auto next = Apply(output[j], layer.reference[j], (*sampled)[j], weight);
      if (!next)
        return std::nullopt;
      output[j] = *next;
    }
  }
  return output;
}
} // namespace nexora::animation
