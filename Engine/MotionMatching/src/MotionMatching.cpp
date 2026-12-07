#include "Nexora/MotionMatching/MotionMatching.h"
#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace nexora::animation {
bool MotionMatchingRuntime::BindBaked(std::uint64_t generation, std::uint64_t skeleton,
                                      std::span<const std::int32_t> parents,
                                      std::span<const math::Matrix4> inverse_bind,
                                      std::span<const MotionMatchingClip> clips,
                                      const MotionFeatureBaker &features,
                                      MotionMatchingConfig config, math::Vector3 root_translation) {
  if (!features.Schema() || !features.MatchesSources(parents, clips))
    return false;
  return Bind(generation, skeleton, parents, inverse_bind, clips, *features.Schema(),
              features.Samples(), config, root_translation);
}
namespace {
bool ValidConfig(const MotionMatchingConfig &c) {
  const auto duration = [](double v) { return std::isfinite(v) && v >= 0 && v <= 60; };
  return duration(c.search_interval_seconds) && duration(c.minimum_hold_seconds) &&
         duration(c.continuation_window_seconds) && duration(c.transition_seconds) &&
         (c.transition_seconds == 0 || c.transition_seconds >= 1e-6) &&
         std::isfinite(c.minimum_cost_improvement) && c.minimum_cost_improvement >= 0 &&
         duration(c.maximum_step_seconds) && c.maximum_step_seconds >= 1e-6 &&
         c.maximum_events_per_update > 0 &&
         c.maximum_events_per_update <= ClipEventTrack::MaximumEvents;
}
bool Eligible(std::uint64_t tags, const PoseQuery &query) {
  return (tags & query.required_tags) == query.required_tags && !(tags & query.forbidden_tags);
}
double Phase(double time, double duration) {
  const double phase = std::fmod(time, duration);
  return phase < 0 ? phase + duration : phase == 0 ? 0 : phase;
}
std::optional<std::vector<JointPose>> Sample(const MotionMatchingClip &clip, double time,
                                             bool strip_rotation) {
  const double duration = clip.root_translation.Duration();
  const double phase = clip.looping ? Phase(time, duration) : std::clamp(time, 0.0, duration);
  auto target = clip.poses.Sample(phase / duration * (clip.poses.FrameCount() - 1));
  if (strip_rotation) {
    if (!target || target->empty())
      return std::nullopt;
    target->front().rotation = {};
  }
  return target;
}
static_assert(std::is_nothrow_move_assignable_v<CharacterPoseRuntime>);
static_assert(std::is_nothrow_move_constructible_v<std::optional<MotionMatchingFrame>>);
} // namespace
struct MotionMatchingRuntime::Implementation final {
  struct Clip final {
    MotionMatchingClip asset;
    std::size_t first{}, end{};
    RootRotationTrack rotation{};
  };
  struct Data final {
    std::uint64_t generation{}, skeleton{};
    MotionMatchingConfig config;
    PoseSearchSchema schema;
    PoseDatabase database;
    std::vector<Clip> clips;
  };
  struct Cursor final {
    std::size_t clip{};
    double time{}, since_search{}, since_switch{}, previous_step{};
  };
  std::shared_ptr<const Data> data;
  CharacterPoseRuntime pose;
  std::optional<Cursor> cursor;
  std::optional<std::uint64_t> tick;

  static bool ValidQuery(const Data &d, const PoseQuery &query) {
    return query.schema_version == d.schema.version &&
           query.features.size() == d.schema.weights.size() &&
           !(query.required_tags & query.forbidden_tags) &&
           std::ranges::all_of(query.features, [](float v) { return std::isfinite(v); });
  }
  static double Cost(const Data &d, const PoseSample &sample, const PoseQuery &query) {
    double total = 0;
    for (std::size_t i = 0; i < query.features.size(); ++i) {
      const double delta = double(sample.features[i]) - query.features[i];
      total += double(d.schema.weights[i]) * delta * delta;
    }
    return total;
  }
  static std::size_t Nearest(const Data &d, const Cursor &cursor) {
    const auto &clip = d.clips[cursor.clip];
    const auto samples = d.database.Samples();
    auto first = samples.begin() + clip.first, end = samples.begin() + clip.end;
    auto next = std::lower_bound(first, end, cursor.time, [](const auto &sample, double time) {
      return sample.time < time;
    });
    auto best = next == end ? end - 1 : next;
    if (next != first) {
      auto previous = next - 1;
      if (cursor.time - previous->time <= std::abs(double(best->time) - cursor.time))
        best = previous;
    }
    if (clip.asset.looping) {
      const double duration = clip.asset.root_translation.Duration();
      const double direct = std::abs(double(best->time) - cursor.time);
      const double wrap_first = duration - cursor.time + first->time;
      if (wrap_first <= direct)
        best = first;
      const double current = std::min(std::abs(double(best->time) - cursor.time), wrap_first);
      const double wrap_last = cursor.time + duration - (end - 1)->time;
      if (wrap_last < current)
        best = end - 1;
    }
    return static_cast<std::size_t>(best - samples.begin());
  }
};
MotionMatchingRuntime::MotionMatchingRuntime()
    : implementation_(std::make_unique<Implementation>()) {}
MotionMatchingRuntime::~MotionMatchingRuntime() = default;
std::unique_ptr<MotionMatchingRuntime> MotionMatchingRuntime::Clone() const {
  auto result = std::make_unique<MotionMatchingRuntime>();
  *result->implementation_ = *implementation_;
  return result;
}
bool MotionMatchingRuntime::Bind(std::uint64_t generation, std::uint64_t skeleton,
                                 std::span<const std::int32_t> parents,
                                 std::span<const math::Matrix4> inverse_bind,
                                 std::span<const MotionMatchingClip> clips, PoseSearchSchema schema,
                                 std::span<const PoseSample> samples, MotionMatchingConfig config,
                                 math::Vector3 root_translation) {
  auto &s = *implementation_;
  if (!generation || (s.data && generation <= s.data->generation) || clips.empty() ||
      clips.size() > 32 || !ValidConfig(config))
    return false;
  CharacterPoseRuntime pose;
  if (!pose.Bind(skeleton, parents, inverse_bind, root_translation))
    return false;
  std::size_t bytes = 0;
  for (const auto &clip : clips) {
    if (!clip.id || clip.poses.JointCount() != parents.size() || !clip.poses.FrameCount() ||
        !clip.root_translation.Duration() || clip.root_translation.KeyCount() < 2 ||
        clip.poses.Bytes().size() > 64U * 1024U * 1024U - bytes)
      return false;
    if (clip.events && (clip.events->Duration() != clip.root_translation.Duration() ||
                        clip.events->Looping() != clip.looping))
      return false;
    bytes += clip.poses.Bytes().size();
  }
  auto data = std::make_shared<Implementation::Data>();
  if (!data->database.Build(schema, samples))
    return false;
  data->schema = std::move(schema);
  data->generation = generation;
  data->skeleton = skeleton;
  data->config = config;
  for (const auto &clip : clips) {
    Implementation::Clip owned{clip};
    if (config.extract_root_rotation &&
        !owned.rotation.BuildFromPoseStorage(clip.root_translation.Duration(), clip.poses))
      return false;
    data->clips.push_back(std::move(owned));
  }
  std::ranges::sort(data->clips, {}, [](const auto &c) { return c.asset.id; });
  for (std::size_t i = 1; i < data->clips.size(); ++i)
    if (data->clips[i - 1].asset.id == data->clips[i].asset.id)
      return false;
  const auto canonical = data->database.Samples();
  std::size_t index = 0;
  for (auto &clip : data->clips) {
    clip.first = index;
    while (index < canonical.size() && canonical[index].clip == clip.asset.id) {
      const auto time = canonical[index].time;
      const auto duration = clip.asset.root_translation.Duration();
      if (time > duration || (clip.asset.looping && time == duration))
        return false;
      ++index;
    }
    clip.end = index;
    if (clip.first == clip.end)
      return false;
  }
  if (index != canonical.size())
    return false;
  s.data = std::move(data);
  s.pose = std::move(pose);
  s.cursor.reset();
  return true;
}
std::optional<MotionMatchingFrame>
MotionMatchingRuntime::Update(const PoseQuery &query, std::uint64_t tick, double seconds) {
  return UpdateImpl(query, tick, seconds, false);
}
std::optional<MotionMatchingFrame>
MotionMatchingRuntime::UpdateOriented(const PoseQuery &query, std::uint64_t tick, double seconds) {
  return UpdateImpl(query, tick, seconds, true);
}
std::optional<MotionMatchingFrame> MotionMatchingRuntime::UpdateImpl(const PoseQuery &query,
                                                                     std::uint64_t tick,
                                                                     double seconds,
                                                                     bool oriented) {
  auto &s = *implementation_;
  if (!s.data || s.data->config.extract_root_rotation != oriented || (s.tick && tick <= *s.tick) ||
      !std::isfinite(seconds) || seconds < 0 || seconds > s.data->config.maximum_step_seconds ||
      (!s.cursor && seconds != 0) || !Implementation::ValidQuery(*s.data, query))
    return std::nullopt;
  const auto &d = *s.data;
  const auto &config = d.config;
  auto cursor = s.cursor.value_or(Implementation::Cursor{});
  auto staged = s.pose;
  std::size_t anchor = 0;
  bool eligible = false, switched = !s.cursor;
  if (s.cursor) {
    anchor = Implementation::Nearest(d, cursor);
    eligible = Eligible(d.database.Samples()[anchor].tags, query);
  }
  bool searched = !s.cursor || !eligible || cursor.since_search >= config.search_interval_seconds;
  double cost = s.cursor ? Implementation::Cost(d, d.database.Samples()[anchor], query) : 0;
  if (searched) {
    const auto best = d.database.Search(query);
    if (!best)
      return std::nullopt;
    auto found =
        std::lower_bound(d.clips.begin(), d.clips.end(), best->clip,
                         [](const auto &clip, std::uint64_t id) { return clip.asset.id < id; });
    const auto selected = static_cast<std::size_t>(found - d.clips.begin());
    double distance = std::abs(double(best->time) - cursor.time);
    if (s.cursor && selected == cursor.clip && found->asset.looping)
      distance = std::min(distance, found->asset.root_translation.Duration() - distance);
    const bool continuous =
        s.cursor && selected == cursor.clip && distance <= config.continuation_window_seconds;
    switched = !s.cursor || !eligible ||
               (!continuous && cursor.since_switch >= config.minimum_hold_seconds &&
                cost - best->squared_distance > config.minimum_cost_improvement);
    if (switched) {
      cursor.clip = selected;
      cursor.time = best->time;
      cursor.since_switch = 0;
      auto target = Sample(found->asset, cursor.time, oriented);
      if (!target)
        return std::nullopt;
      std::vector<JointPose> previous;
      if (staged.HasVelocityHistory() && cursor.previous_step > 0 &&
          (found->asset.looping || cursor.time >= cursor.previous_step)) {
        auto old = Sample(found->asset, cursor.time - cursor.previous_step, oriented);
        if (!old)
          return std::nullopt;
        previous = std::move(*old);
      }
      if (s.cursor && config.transition_seconds > 0 &&
          !staged.BeginTransition(d.skeleton, *target, previous, config.transition_seconds))
        return std::nullopt;
      cost = best->squared_distance;
      anchor = Implementation::Nearest(d, cursor);
    }
    cursor.since_search = 0;
  }
  const auto &clip = d.clips[cursor.clip].asset;
  const double end = clip.looping
                         ? cursor.time + seconds
                         : std::min(cursor.time + seconds, clip.root_translation.Duration());
  auto displacement = clip.root_translation.Displacement(cursor.time, end, clip.looping);
  auto target = Sample(clip, end, oriented);
  const auto rotation = oriented
                            ? d.clips[cursor.clip].rotation.Delta(cursor.time, end, clip.looping)
                            : std::optional{math::Quaternion{}};
  if (!displacement || !target || !rotation)
    return std::nullopt;
  auto events = clip.events
                    ? clip.events->Collect(cursor.time, end, config.maximum_events_per_update)
                    : std::optional{std::vector<ClipEventOccurrence>{}};
  if (!events)
    return std::nullopt;
  auto pose = staged.Update(d.skeleton, *target, seconds);
  if (!pose)
    return std::nullopt;
  cursor.time = clip.looping ? Phase(end, clip.root_translation.Duration()) : end;
  cursor.since_search = std::min(60.0, cursor.since_search + seconds);
  cursor.since_switch = std::min(60.0, cursor.since_switch + seconds);
  if (seconds > 0)
    cursor.previous_step = seconds;
  std::optional<MotionMatchingFrame> result{
      MotionMatchingFrame{tick, d.generation, d.database.Fingerprint(), clip.id, cursor.time,
                          d.database.Samples()[anchor].time, cost, searched, switched,
                          std::move(*pose), *displacement, std::move(*events), *rotation}};
  s.pose = std::move(staged);
  s.cursor = cursor;
  s.tick = tick;
  return result;
}
void MotionMatchingRuntime::Reset() noexcept {
  implementation_->cursor.reset();
  implementation_->pose.ResetHistory();
}
std::uint64_t MotionMatchingRuntime::Generation() const noexcept {
  return implementation_->data ? implementation_->data->generation : 0;
}
bool MotionMatchingRuntime::RootRotationEnabled() const noexcept {
  return implementation_->data && implementation_->data->config.extract_root_rotation;
}
std::optional<std::uint64_t> MotionMatchingRuntime::LastTick() const noexcept {
  return implementation_->tick;
}
std::optional<std::uint64_t> MotionMatchingRuntime::CurrentClip() const noexcept {
  const auto &s = *implementation_;
  return s.cursor ? std::optional<std::uint64_t>{s.data->clips[s.cursor->clip].asset.id}
                  : std::nullopt;
}
double MotionMatchingRuntime::CurrentTime() const noexcept {
  return implementation_->cursor ? implementation_->cursor->time : 0;
}
} // namespace nexora::animation
