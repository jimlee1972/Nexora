#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

namespace nexora::animation {
namespace {
struct SourceStamp final {
  std::uint64_t id{};
  double duration{};
  std::uint64_t poses{}, root{};
  bool looping{};
};
std::uint64_t PoseHash(const AnimationPoseStorage &poses) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  for (const auto byte : poses.Bytes()) {
    hash ^= byte;
    hash *= 1099511628211ULL;
  }
  return hash;
}
std::uint32_t PacketCrc(std::span<const std::uint8_t> bytes) noexcept {
  std::uint32_t crc = 0xffffffffU;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    crc ^= i >= 16 && i < 20 ? 0 : bytes[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}
void Put(std::vector<std::uint8_t> &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(std::uint8_t(value >> (8 * i)));
}
void PutFloat(std::vector<std::uint8_t> &bytes, float value) {
  Put(bytes, std::bit_cast<std::uint32_t>(value == 0 ? 0.F : value), 4);
}
// Every read follows the exact checked header/payload size equation in Load.
struct PacketReader final {
  std::span<const std::uint8_t> bytes;
  std::size_t at{};
  std::uint64_t Get(unsigned count) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < count; ++i)
      value |= std::uint64_t(bytes[at++]) << (8 * i);
    return value;
  }
  float Float() { return std::bit_cast<float>(std::uint32_t(Get(4))); }
};
std::uint64_t PacketSize(std::size_t rig, std::size_t clips, std::size_t joints,
                         std::size_t horizons, std::size_t dimensions, std::size_t samples) {
  return 64ULL + 4ULL * rig + 40ULL * clips + 4ULL * joints + 4ULL * horizons + 4ULL * dimensions +
         samples * (20ULL + 4ULL * dimensions);
}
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
                                                std::span<const std::uint32_t> selected,
                                                bool strip_root_rotation) {
  const auto duration = clip.root_translation.Duration();
  auto poses = clip.poses.Sample(Phase(time, duration, clip.looping) / duration *
                                 (clip.poses.FrameCount() - 1));
  if (!poses)
    return std::nullopt;
  // Sample owns validated NPS1 poses; this changes only the feature evaluation's root basis.
  if (strip_root_rotation)
    poses->front().rotation = {};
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
  std::vector<std::int32_t> parents;
  std::vector<SourceStamp> sources;
  bool loaded{};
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
      const auto now = Points(evaluator, clip, time, layout.joints, layout.strip_root_rotation);
      const auto old = Points(evaluator, clip, double(time) - layout.derivative_seconds,
                              layout.joints, layout.strip_root_rotation);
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
  next->parents.assign(parents.begin(), parents.end());
  for (const auto &clip : clips)
    next->sources.push_back({clip.id, clip.root_translation.Duration(), PoseHash(clip.poses),
                             clip.root_translation.Fingerprint(), clip.looping});
  std::ranges::sort(next->sources, {}, &SourceStamp::id);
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
bool MotionFeatureBaker::IsLoaded() const noexcept {
  return implementation_ && implementation_->loaded;
}
bool MotionFeatureBaker::MatchesSources(std::span<const std::int32_t> parents,
                                        std::span<const MotionMatchingClip> clips) const noexcept {
  if (!implementation_ || !std::ranges::equal(parents, implementation_->parents) ||
      clips.size() != implementation_->sources.size())
    return false;
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < clips.size(); ++i) {
    const auto &clip = clips[i];
    for (std::size_t j = 0; j < i; ++j)
      if (clips[j].id == clip.id)
        return false;
    if (clip.poses.JointCount() != parents.size() || !clip.poses.FrameCount() ||
        clip.root_translation.KeyCount() < 2 ||
        clip.poses.Bytes().size() > MaximumPacketBytes - bytes)
      return false;
    bytes += clip.poses.Bytes().size();
  }
  for (const auto &clip : clips) {
    const auto found = std::ranges::find(implementation_->sources, clip.id, &SourceStamp::id);
    if (found == implementation_->sources.end() || found->looping != clip.looping ||
        found->duration != clip.root_translation.Duration() ||
        found->poses != PoseHash(clip.poses) || found->root != clip.root_translation.Fingerprint())
      return false;
  }
  return true;
}
std::optional<std::vector<std::uint8_t>>
MotionFeatureBaker::Encode(MotionFeaturePacketLimits limits) const {
  if (!implementation_ || !limits.maximum_bytes || limits.maximum_bytes > MaximumPacketBytes ||
      !limits.maximum_samples || limits.maximum_samples > PoseDatabase::MaximumSamples ||
      Samples().size() > limits.maximum_samples)
    return std::nullopt;
  const auto &data = *implementation_;
  const auto size = PacketSize(data.parents.size(), data.sources.size(), data.layout.joints.size(),
                               data.layout.trajectory_seconds.size(), data.schema.weights.size(),
                               Samples().size());
  if (size > limits.maximum_bytes)
    return std::nullopt;
  std::vector<std::uint8_t> bytes;
  bytes.reserve(std::size_t(size));
  Put(bytes, 0x464d584e, 4);
  Put(bytes, data.layout.strip_root_rotation ? 2 : 1, 4);
  Put(bytes, size, 8);
  Put(bytes, 0, 4); // Whole-packet CRC field is zero during calculation.
  Put(bytes, data.layout.strip_root_rotation ? 1 : 0, 4);
  for (const auto count : {data.parents.size(), data.sources.size(), data.layout.joints.size(),
                           data.layout.trajectory_seconds.size()})
    Put(bytes, count, 4);
  Put(bytes, data.schema.version, 4);
  Put(bytes, Samples().size(), 4);
  PutFloat(bytes, data.layout.derivative_seconds);
  Put(bytes, data.schema.weights.size(), 4);
  Put(bytes, Fingerprint(), 8);
  for (const auto parent : data.parents)
    Put(bytes, std::bit_cast<std::uint32_t>(parent), 4);
  for (const auto &source : data.sources) {
    Put(bytes, source.id, 8);
    Put(bytes, std::bit_cast<std::uint64_t>(source.duration), 8);
    Put(bytes, source.poses, 8);
    Put(bytes, source.root, 8);
    Put(bytes, source.looping ? 1 : 0, 4);
    Put(bytes, 0, 4);
  }
  for (const auto joint : data.layout.joints)
    Put(bytes, joint, 4);
  for (const auto horizon : data.layout.trajectory_seconds)
    PutFloat(bytes, horizon);
  for (const auto weight : data.schema.weights)
    PutFloat(bytes, weight);
  for (const auto &sample : Samples()) {
    Put(bytes, sample.clip, 8);
    PutFloat(bytes, sample.time);
    Put(bytes, sample.tags, 8);
    for (const auto feature : sample.features)
      PutFloat(bytes, feature);
  }
  const auto crc = PacketCrc(bytes);
  for (unsigned i = 0; i < 4; ++i)
    bytes[16 + i] = std::uint8_t(crc >> (8 * i));
  return bytes;
}
bool MotionFeatureBaker::Load(std::span<const std::uint8_t> bytes,
                              MotionFeaturePacketLimits limits) {
  if (!limits.maximum_bytes || limits.maximum_bytes > MaximumPacketBytes ||
      !limits.maximum_samples || limits.maximum_samples > PoseDatabase::MaximumSamples ||
      bytes.size() < 64 || bytes.size() > limits.maximum_bytes)
    return false;
  PacketReader reader{bytes};
  if (reader.Get(4) != 0x464d584e)
    return false;
  const auto packet_version = reader.Get(4);
  if ((packet_version != 1 && packet_version != 2) || reader.Get(8) != bytes.size())
    return false;
  const auto crc = reader.Get(4);
  const auto flags = reader.Get(4);
  // Preserve rejection of old format1/reserved1 and mutated version2/flags0 packets.
  if ((packet_version == 1 && flags != 0) || (packet_version == 2 && flags != 1))
    return false;
  const auto rig = reader.Get(4), clips = reader.Get(4), joints = reader.Get(4),
             horizons = reader.Get(4), version = reader.Get(4), samples = reader.Get(4);
  const auto derivative = reader.Float();
  const auto dimensions = reader.Get(4), fingerprint = reader.Get(8);
  if (!rig || rig > AnimationPoseStorage::MaximumJoints || !clips || clips > MaximumClips ||
      !joints || joints > MaximumJoints || horizons > MaximumHorizons || !version || !samples ||
      samples > limits.maximum_samples || dimensions != joints * 6 + horizons * 3 ||
      PacketSize(rig, clips, joints, horizons, dimensions, samples) != bytes.size() ||
      PacketCrc(bytes) != crc)
    return false;
  auto next = std::make_unique<Implementation>();
  next->parents.reserve(std::size_t(rig));
  for (std::size_t i = 0; i < rig; ++i) {
    const auto parent = std::bit_cast<std::int32_t>(std::uint32_t(reader.Get(4)));
    if ((i == 0 && parent != -1) || (i != 0 && (parent < 0 || std::size_t(parent) >= i)))
      return false;
    next->parents.push_back(parent);
  }
  for (std::size_t i = 0; i < clips; ++i) {
    SourceStamp source;
    source.id = reader.Get(8);
    source.duration = std::bit_cast<double>(reader.Get(8));
    source.poses = reader.Get(8);
    source.root = reader.Get(8);
    const auto looping = reader.Get(4), reserved = reader.Get(4);
    if (!source.id || (i && source.id <= next->sources.back().id) ||
        !std::isfinite(source.duration) || source.duration < 1e-6 || source.duration > 86400 ||
        looping > 1 || reserved)
      return false;
    source.looping = looping != 0;
    next->sources.push_back(source);
  }
  next->layout.joints.clear();
  next->layout.trajectory_seconds.clear();
  next->layout.derivative_seconds = derivative;
  next->layout.strip_root_rotation = packet_version == 2;
  for (std::size_t i = 0; i < joints; ++i)
    next->layout.joints.push_back(std::uint32_t(reader.Get(4)));
  for (std::size_t i = 0; i < horizons; ++i)
    next->layout.trajectory_seconds.push_back(reader.Float());
  next->schema.version = std::uint32_t(version);
  for (std::size_t i = 0; i < dimensions; ++i)
    next->schema.weights.push_back(reader.Float());
  if (!ValidLayout(next->layout, std::size_t(rig), next->schema))
    return false;
  std::array<bool, MaximumClips> used{};
  std::vector<PoseSample> table;
  table.reserve(std::size_t(samples));
  for (std::size_t i = 0; i < samples; ++i) {
    PoseSample sample;
    sample.clip = reader.Get(8);
    sample.time = reader.Float();
    sample.tags = reader.Get(8);
    const auto source = std::ranges::find(next->sources, sample.clip, &SourceStamp::id);
    if (source == next->sources.end() || !std::isfinite(sample.time) || sample.time < 0 ||
        double(sample.time) > source->duration ||
        (source->looping && double(sample.time) == source->duration))
      return false;
    used[std::size_t(source - next->sources.begin())] = true;
    for (std::size_t j = 0; j < dimensions; ++j)
      sample.features.push_back(reader.Float());
    table.push_back(std::move(sample));
  }
  if (std::find(used.begin(), used.begin() + std::ptrdiff_t(clips), false) !=
          used.begin() + std::ptrdiff_t(clips) ||
      !next->database.Build(next->schema, table) || next->database.Fingerprint() != fingerprint)
    return false;
  for (auto &weight : next->schema.weights)
    if (weight == 0)
      weight = 0;
  next->loaded = true;
  implementation_ = std::move(next);
  return true;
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

struct MotionFeatureObserver::Implementation final {
  std::uint64_t generation{};
  std::uint32_t schema_version{};
  std::size_t joint_count{};
  MotionFeatureLayout layout;
  // Bound immutable identity-inverse-bind evaluator, copied per capture; no persistent pose
  // history.
  CharacterPoseRuntime evaluator;
  std::vector<FeaturePoint> previous;
};
static_assert(std::is_nothrow_move_constructible_v<std::optional<MotionFeatureObservation>>);
MotionFeatureObserver::MotionFeatureObserver() = default;
MotionFeatureObserver::~MotionFeatureObserver() = default;
std::unique_ptr<MotionFeatureObserver> MotionFeatureObserver::Clone() const {
  auto copy = std::make_unique<MotionFeatureObserver>();
  if (implementation_)
    copy->implementation_ = std::make_unique<Implementation>(*implementation_);
  copy->last_tick_ = last_tick_;
  return copy;
}
bool MotionFeatureObserver::Bind(std::uint64_t generation, std::span<const std::int32_t> parents,
                                 std::span<const MotionMatchingClip> clips,
                                 const MotionFeatureBaker &features) {
  if (!generation || generation <= Generation() || !features.Layout() || !features.Schema() ||
      !features.MatchesSources(parents, clips))
    return false;
  auto next = std::make_unique<Implementation>();
  const std::vector<math::Matrix4> identity(parents.size());
  if (!next->evaluator.Bind(1, parents, identity))
    return false;
  next->generation = generation;
  next->schema_version = features.Schema()->version;
  next->joint_count = parents.size();
  next->layout = *features.Layout();
  implementation_ = std::move(next);
  return true;
}
void MotionFeatureObserver::ResetHistory() noexcept {
  if (implementation_)
    implementation_->previous.clear();
}
std::uint64_t MotionFeatureObserver::Generation() const noexcept {
  return implementation_ ? implementation_->generation : 0;
}
const MotionFeatureLayout *MotionFeatureObserver::Layout() const noexcept {
  return implementation_ ? &implementation_->layout : nullptr;
}
bool MotionFeatureObserver::HasObservation() const noexcept {
  return implementation_ && !implementation_->previous.empty();
}
std::optional<MotionFeatureObservation>
MotionFeatureObserver::Observe(std::span<const JointPose> local_poses,
                               std::span<const FeaturePoint> trajectory, std::uint64_t tick,
                               double seconds) {
  if (!implementation_ || (last_tick_ && tick <= *last_tick_) || !std::isfinite(seconds) ||
      seconds < 0 || seconds > 1 || (seconds > 0 && seconds < 1e-6) ||
      (!HasObservation() && seconds != 0) ||
      trajectory.size() != implementation_->layout.trajectory_seconds.size() ||
      local_poses.size() != implementation_->joint_count)
    return std::nullopt;
  if (implementation_->layout.strip_root_rotation) {
    // Validate the raw root before neutralizing it; never sanitize an invalid caller pose.
    const auto q = local_poses.front().rotation;
    if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w) ||
        std::hypot(std::hypot(double(q.x), double(q.y)), std::hypot(double(q.z), double(q.w))) <=
            1e-12)
      return std::nullopt;
  }
  auto evaluator = implementation_->evaluator;
  std::vector<JointPose> neutral;
  auto evaluated = local_poses;
  if (implementation_->layout.strip_root_rotation) {
    neutral.assign(local_poses.begin(), local_poses.end());
    neutral.front().rotation = {};
    evaluated = neutral;
  }
  const auto frame = evaluator.Update(1, evaluated, 0);
  if (!frame)
    return std::nullopt;
  std::vector<FeaturePoint> points;
  points.reserve(implementation_->layout.joints.size());
  for (const auto joint : implementation_->layout.joints) {
    const auto &matrix = frame->skinning_matrices[joint];
    points.push_back({matrix[3], matrix[7], matrix[11]});
  }
  const std::span<const FeaturePoint> old = seconds == 0 ? points : implementation_->previous;
  auto features = Extract(
      points, old, seconds == 0 ? implementation_->layout.derivative_seconds : float(seconds),
      trajectory);
  if (!features)
    return std::nullopt;
  std::optional<MotionFeatureObservation> result{MotionFeatureObservation{
      Generation(), tick, implementation_->schema_version, std::move(*features)}};
  implementation_->previous = std::move(points);
  last_tick_ = tick;
  return result;
}
} // namespace nexora::animation
