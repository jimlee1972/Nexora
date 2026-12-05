#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace nexora::animation {
namespace {
bool ValidLayout(const MotionFeatureLayout &layout, std::size_t joints,
                 const PoseSearchSchema &schema) {
  if (layout.joints.empty() || layout.joints.size() > MotionFeatureBaker::MaximumJoints ||
      layout.joints.front() != 0 ||
      layout.trajectory_seconds.size() > MotionFeatureBaker::MaximumHorizons ||
      !std::isfinite(layout.derivative_seconds) || layout.derivative_seconds < 1e-6F ||
      layout.derivative_seconds > 1 || !schema.version ||
      schema.weights.size() != layout.joints.size() * 6 + layout.trajectory_seconds.size() * 3 ||
      std::ranges::any_of(schema.weights, [](float v) { return !std::isfinite(v) || v < 0; }) ||
      !std::ranges::any_of(schema.weights, [](float v) { return v > 0; }))
    return false;
  std::array<bool, AnimationPoseStorage::MaximumJoints> used{};
  for (const auto joint : layout.joints) {
    if (joint >= joints || used[joint])
      return false;
    used[joint] = true;
  }
  float previous = 0;
  for (const auto horizon : layout.trajectory_seconds) {
    if (!std::isfinite(horizon) || horizon <= previous || horizon > 60)
      return false;
    previous = horizon;
  }
  return true;
}
double Phase(double time, double duration, bool looping) {
  if (!looping)
    return std::clamp(time, 0.0, duration);
  double phase = std::fmod(time, duration);
  if (phase < 0)
    phase += duration;
  return phase >= duration ? 0 : phase;
}
std::optional<std::vector<FeaturePoint>> Points(CharacterPoseRuntime &evaluator,
                                                const MotionMatchingClip &clip, double time,
                                                std::span<const std::uint32_t> selected) {
  const auto duration = clip.root_translation.Duration();
  const auto poses = clip.poses.Sample(Phase(time, duration, clip.looping) / duration *
                                       (clip.poses.FrameCount() - 1));
  if (!poses)
    return std::nullopt;
  const auto frame = evaluator.Update(1, *poses, 0);
  if (!frame)
    return std::nullopt;
  std::vector<FeaturePoint> points;
  points.reserve(selected.size());
  for (const auto joint : selected) {
    const auto &matrix = frame->skinning_matrices[joint]; // Identity inverse binds: global joints.
    points.push_back({matrix[3], matrix[7], matrix[11]});
  }
  return points;
}
std::optional<std::vector<float>> Extract(std::span<const FeaturePoint> positions,
                                          std::span<const FeaturePoint> previous, float seconds,
                                          std::span<const FeaturePoint> trajectory) {
  if (positions.empty() || positions.size() != previous.size() || !std::isfinite(seconds) ||
      seconds < 1e-6F || seconds > 1)
    return std::nullopt;
  auto relative =
      [](std::span<const FeaturePoint> source) -> std::optional<std::vector<FeaturePoint>> {
    std::vector<FeaturePoint> out;
    out.reserve(source.size());
    const auto root = source.front();
    for (const auto p : source) {
      const std::array<double, 3> delta{double(p.x) - root.x, double(p.y) - root.y,
                                        double(p.z) - root.z};
      if (std::ranges::any_of(delta, [](double v) {
            return !std::isfinite(v) || std::abs(v) > std::numeric_limits<float>::max();
          }))
        return std::nullopt;
      out.push_back({float(delta[0]), float(delta[1]), float(delta[2])});
    }
    return out;
  };
  const auto now = relative(positions), old = relative(previous);
  if (!now || !old)
    return std::nullopt;
  return FeatureExtractor::Extract(*now, *old, seconds, trajectory);
}
} // namespace
struct MotionFeatureBaker::Implementation final {
  MotionFeatureLayout layout;
  PoseSearchSchema schema;
  PoseDatabase database;
  std::size_t joint_evaluations{};
};
MotionFeatureBaker::MotionFeatureBaker() = default;
MotionFeatureBaker::~MotionFeatureBaker() = default;
MotionFeatureBaker::MotionFeatureBaker(MotionFeatureBaker &&) noexcept = default;
MotionFeatureBaker &MotionFeatureBaker::operator=(MotionFeatureBaker &&) noexcept = default;
bool MotionFeatureBaker::Build(std::span<const std::int32_t> parents,
                               std::span<const MotionMatchingClip> clips,
                               MotionFeatureLayout layout, PoseSearchSchema schema,
                               std::span<const std::uint64_t> tags,
                               MotionFeatureBakeLimits limits) {
  if (parents.empty() || parents.size() > AnimationPoseStorage::MaximumJoints || clips.empty() ||
      clips.size() > MaximumClips || (!tags.empty() && tags.size() != clips.size()) ||
      !limits.maximum_samples || limits.maximum_samples > PoseDatabase::MaximumSamples ||
      !limits.maximum_joint_evaluations ||
      limits.maximum_joint_evaluations > MaximumJointEvaluations ||
      !ValidLayout(layout, parents.size(), schema))
    return false;
  std::size_t samples = 0, bytes = 0;
  std::vector<std::uint64_t> ids;
  for (const auto &clip : clips) {
    if (!clip.id || clip.poses.JointCount() != parents.size() || !clip.poses.FrameCount() ||
        !clip.root_translation.Duration() || clip.root_translation.KeyCount() < 2 ||
        clip.poses.Bytes().size() > 64U * 1024U * 1024U - bytes ||
        (clip.events && (clip.events->Duration() != clip.root_translation.Duration() ||
                         clip.events->Looping() != clip.looping)))
      return false;
    const auto count =
        clip.poses.FrameCount() == 1 ? 1 : clip.poses.FrameCount() - (clip.looping ? 1 : 0);
    if (count > limits.maximum_samples - samples)
      return false;
    samples += count;
    bytes += clip.poses.Bytes().size();
    ids.push_back(clip.id);
  }
  std::ranges::sort(ids);
  if (std::ranges::adjacent_find(ids) != ids.end() ||
      samples > limits.maximum_joint_evaluations / (2 * parents.size()))
    return false;
  CharacterPoseRuntime evaluator;
  const std::vector<math::Matrix4> identity(parents.size());
  if (!evaluator.Bind(1, parents, identity))
    return false;
  std::vector<PoseSample> baked;
  baked.reserve(samples);
  for (std::size_t c = 0; c < clips.size(); ++c) {
    const auto &clip = clips[c];
    const auto duration = clip.root_translation.Duration();
    const auto count =
        clip.poses.FrameCount() == 1 ? 1 : clip.poses.FrameCount() - (clip.looping ? 1 : 0);
    float previous_time = -1;
    for (std::uint32_t frame = 0; frame < count; ++frame) {
      const double authored = clip.poses.FrameCount() == 1
                                  ? 0
                                  : duration * (double(frame) / (clip.poses.FrameCount() - 1));
      float time = float(authored);
      if (double(time) > duration || (clip.looping && double(time) == duration))
        time = std::nextafter(time, 0.F);
      if (!std::isfinite(time) || time < 0 || time <= previous_time)
        return false;
      previous_time = time;
      const auto now = Points(evaluator, clip, time, layout.joints);
      const auto old =
          Points(evaluator, clip, double(time) - layout.derivative_seconds, layout.joints);
      if (!now || !old)
        return false;
      std::vector<FeaturePoint> trajectory;
      trajectory.reserve(layout.trajectory_seconds.size());
      for (const auto horizon : layout.trajectory_seconds) {
        const double end =
            clip.looping ? double(time) + horizon : std::min(double(time) + horizon, duration);
        const auto delta = clip.root_translation.Displacement(time, end, clip.looping);
        if (!delta)
          return false;
        trajectory.push_back({delta->x, delta->y, delta->z});
      }
      auto features = Extract(*now, *old, layout.derivative_seconds, trajectory);
      if (!features)
        return false;
      baked.push_back({clip.id, time, tags.empty() ? 0 : tags[c], std::move(*features)});
    }
  }
  auto next = std::make_unique<Implementation>();
  next->layout = std::move(layout);
  for (auto &weight : schema.weights)
    if (weight == 0)
      weight = 0;
  next->schema = std::move(schema);
  if (!next->database.Build(next->schema, baked))
    return false;
  next->joint_evaluations = samples * 2 * parents.size();
  implementation_ = std::move(next);
  return true;
}
std::span<const PoseSample> MotionFeatureBaker::Samples() const noexcept {
  return implementation_ ? implementation_->database.Samples() : std::span<const PoseSample>{};
}
const PoseSearchSchema *MotionFeatureBaker::Schema() const noexcept {
  return implementation_ ? &implementation_->schema : nullptr;
}
const MotionFeatureLayout *MotionFeatureBaker::Layout() const noexcept {
  return implementation_ ? &implementation_->layout : nullptr;
}
std::uint64_t MotionFeatureBaker::Fingerprint() const noexcept {
  return implementation_ ? implementation_->database.Fingerprint() : 0;
}
std::size_t MotionFeatureBaker::JointEvaluations() const noexcept {
  return implementation_ ? implementation_->joint_evaluations : 0;
}
std::optional<std::vector<float>>
MotionFeatureBaker::ExtractQueryFeatures(std::span<const FeaturePoint> positions,
                                         std::span<const FeaturePoint> previous, float seconds,
                                         std::span<const FeaturePoint> trajectory) const {
  if (!implementation_ || positions.size() != implementation_->layout.joints.size() ||
      previous.size() != positions.size() ||
      trajectory.size() != implementation_->layout.trajectory_seconds.size())
    return std::nullopt;
  return Extract(positions, previous, seconds, trajectory);
}
} // namespace nexora::animation
