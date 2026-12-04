#include "Nexora/AnimationIntegration/AuthoredCharacterPlayer.h"
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>
namespace nexora::animation::integration {
namespace {
bool Finite(runtime::SimulationVector v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
bool Time(const AuthoredCharacterClip &clip, double seconds) {
  return std::isfinite(seconds) && seconds >= 0 &&
         (clip.looping ? seconds < clip.duration : seconds <= clip.duration);
}
double Phase(const AuthoredCharacterClip &clip, double seconds) {
  if (!clip.looping)
    return std::clamp(seconds, 0.0, clip.duration);
  double result = std::fmod(seconds, clip.duration);
  if (result < 0)
    result += clip.duration;
  return result >= clip.duration ? 0 : result;
}
std::optional<std::vector<JointPose>> Sample(const AuthoredCharacterClip &clip, double seconds) {
  return clip.poses.Sample((Phase(clip, seconds) / clip.duration) *
                           double(clip.poses.FrameCount() - 1));
}
struct Catalog final {
  std::uint64_t generation{}, skeleton{};
  std::vector<AuthoredCharacterClip> clips;
  AuthoredCharacterConfig config;
  const AuthoredCharacterClip *Find(std::uint64_t id) const {
    const auto found = std::ranges::lower_bound(clips, id, {}, &AuthoredCharacterClip::id);
    return found == clips.end() || found->id != id ? nullptr : &*found;
  }
};
static_assert(std::is_nothrow_copy_assignable_v<runtime::CharacterState>);
static_assert(std::is_nothrow_move_constructible_v<AuthoredCharacterFrame>);
} // namespace
struct AuthoredCharacterPlayer::Implementation final {
  std::shared_ptr<const Catalog> catalog;
  CharacterPoseRuntime pose;
  runtime::StandardCharacterMotor motor;
  std::optional<CharacterPoseFrame> visible;
  std::optional<std::uint64_t> last_tick;
  std::uint64_t clip{};
  double time{}, history_seconds{};
};
AuthoredCharacterPlayer::AuthoredCharacterPlayer() = default;
AuthoredCharacterPlayer::~AuthoredCharacterPlayer() = default;
AuthoredCharacterPlayer::AuthoredCharacterPlayer(AuthoredCharacterPlayer &&) noexcept = default;
AuthoredCharacterPlayer &
AuthoredCharacterPlayer::operator=(AuthoredCharacterPlayer &&) noexcept = default;
std::unique_ptr<AuthoredCharacterPlayer> AuthoredCharacterPlayer::Clone() const {
  auto result = std::make_unique<AuthoredCharacterPlayer>();
  if (implementation_)
    result->implementation_ = std::make_unique<Implementation>(*implementation_);
  return result;
}
bool AuthoredCharacterPlayer::Bind(std::uint64_t generation, std::uint64_t skeleton,
                                   std::span<const std::int32_t> parents,
                                   std::span<const math::Matrix4> inverse_bind,
                                   std::span<const AuthoredCharacterClip> clips,
                                   AuthoredCharacterConfig config, math::Vector3 root_translation) {
  if (!generation || generation <= Generation() || clips.empty() || clips.size() > MaximumClips ||
      !std::isfinite(config.maximum_step_seconds) || config.maximum_step_seconds < 1e-6 ||
      config.maximum_step_seconds > 1 || !config.maximum_events ||
      config.maximum_events > ClipEventTrack::MaximumEvents)
    return false;
  std::size_t samples = 0, keys = 0;
  for (const auto &clip : clips) {
    if (!clip.id || !std::isfinite(clip.duration) || clip.duration < 1e-6 ||
        clip.duration > 86400 || clip.poses.JointCount() != parents.size() ||
        !clip.poses.FrameCount() || (clip.root && clip.root->Duration() != clip.duration) ||
        (clip.events &&
         (clip.events->Duration() != clip.duration || clip.events->Looping() != clip.looping)))
      return false;
    const auto count = std::size_t(clip.poses.JointCount()) * clip.poses.FrameCount();
    if (count > MaximumSamples - samples)
      return false;
    samples += count;
    if (clip.events) {
      if (clip.events->KeyCount() > MaximumEventKeys - keys)
        return false;
      keys += clip.events->KeyCount();
    }
  }
  auto next = std::make_unique<Implementation>();
  if (!next->pose.Bind(skeleton, parents, inverse_bind, root_translation))
    return false;
  auto catalog = std::make_shared<Catalog>();
  catalog->clips.assign(clips.begin(), clips.end());
  std::ranges::sort(catalog->clips, {}, &AuthoredCharacterClip::id);
  if (std::ranges::adjacent_find(catalog->clips, {}, &AuthoredCharacterClip::id) !=
      catalog->clips.end())
    return false;
  catalog->generation = generation;
  catalog->skeleton = skeleton;
  catalog->config = config;
  next->catalog = std::move(catalog);
  next->last_tick = LastTick();
  implementation_ = std::move(next);
  return true;
}
void AuthoredCharacterPlayer::Reset() noexcept {
  if (!implementation_)
    return;
  implementation_->pose.ResetHistory();
  implementation_->motor = {};
  implementation_->visible.reset();
  implementation_->clip = 0;
  implementation_->time = implementation_->history_seconds = 0;
}
bool AuthoredCharacterPlayer::Seek(double clip_seconds) {
  if (!implementation_)
    return false;
  const auto *clip = implementation_->catalog->Find(implementation_->clip);
  if (!clip || !Time(*clip, clip_seconds))
    return false;
  implementation_->pose.ResetHistory();
  implementation_->motor = {};
  implementation_->visible.reset();
  implementation_->time = clip_seconds;
  implementation_->history_seconds = 0;
  return true;
}
std::uint64_t AuthoredCharacterPlayer::Generation() const noexcept {
  return implementation_ ? implementation_->catalog->generation : 0;
}
std::optional<std::uint64_t> AuthoredCharacterPlayer::CurrentClip() const noexcept {
  return implementation_ && implementation_->clip ? std::optional{implementation_->clip}
                                                  : std::nullopt;
}
double AuthoredCharacterPlayer::CurrentTime() const noexcept {
  return implementation_ ? implementation_->time : 0;
}
std::optional<std::uint64_t> AuthoredCharacterPlayer::LastTick() const noexcept {
  return implementation_ ? implementation_->last_tick : std::nullopt;
}
std::optional<AuthoredCharacterFrame>
AuthoredCharacterPlayer::Tick(runtime::CharacterState &state, const AuthoredClipCommand &command,
                              std::uint64_t tick, double seconds, double yaw,
                              const runtime::PhysicsWorld &physics,
                              const runtime::CharacterController &controller, bool ground_ready,
                              runtime::SimulationVector external_velocity) {
  if (!implementation_ || !std::isfinite(seconds) || seconds < 0 ||
      seconds > implementation_->catalog->config.maximum_step_seconds || !std::isfinite(yaw) ||
      !Finite(state.position) || !Finite(state.velocity) || !Finite(external_velocity) ||
      (LastTick() && tick <= *LastTick()) ||
      (!implementation_->visible && (!ground_ready || seconds != 0)) ||
      !std::isfinite(command.transition_seconds) || command.transition_seconds < 0 ||
      command.transition_seconds > 60)
    return std::nullopt;
  const auto *selected = implementation_->catalog->Find(command.clip);
  if (!selected || !Time(*selected, command.start_seconds))
    return std::nullopt;
  auto next = std::make_unique<Implementation>(*implementation_);
  auto candidate = state;
  if (!ground_ready) {
    AuthoredCharacterFrame output;
    output.tick = tick;
    output.clip = next->clip;
    output.clip_seconds = next->time;
    output.pose = *next->visible;
    const auto *current = next->catalog->Find(next->clip);
    output.completed = !current->looping && next->time == current->duration;
    output.streaming_pending = true;
    candidate.velocity = {};
    next->motor = {};
    output.movement = controller.Move(candidate, {}, physics, false);
    next->last_tick = tick;
    implementation_ = std::move(next);
    state = candidate;
    return output;
  }
  const bool switched = next->clip != command.clip || command.restart;
  if (switched) {
    next->time = command.start_seconds;
    next->clip = command.clip;
    if (next->visible && command.transition_seconds > 0) {
      const auto target = Sample(*selected, next->time);
      std::optional<std::vector<JointPose>> previous;
      if (next->history_seconds > 0 && next->pose.HasVelocityHistory())
        previous = Sample(*selected, next->time - next->history_seconds);
      if (!target ||
          ((next->history_seconds > 0 && next->pose.HasVelocityHistory()) && !previous) ||
          !next->pose.BeginTransition(next->catalog->skeleton, *target,
                                      previous ? std::span<const JointPose>(*previous)
                                               : std::span<const JointPose>{},
                                      command.transition_seconds))
        return std::nullopt;
    } else {
      next->pose.ResetHistory();
      next->history_seconds = 0;
    }
  }
  const double end =
      selected->looping ? next->time + seconds : std::min(selected->duration, next->time + seconds);
  if (!std::isfinite(end) || (seconds > 0 && next->time < selected->duration && end <= next->time))
    return std::nullopt;
  auto target = Sample(*selected, end);
  if (!target)
    return std::nullopt;
  auto pose = next->pose.Update(next->catalog->skeleton, *target, seconds);
  if (!pose)
    return std::nullopt;
  math::Vector3 delta{};
  if (selected->root) {
    const auto motion = selected->root->Displacement(next->time, end, selected->looping);
    if (!motion)
      return std::nullopt;
    delta = *motion;
  }
  std::vector<ClipEventOccurrence> events;
  if (selected->events) {
    auto occurrences =
        selected->events->Collect(next->time, end, next->catalog->config.maximum_events);
    if (!occurrences)
      return std::nullopt;
    events = std::move(*occurrences);
  }
  const double cosine = std::cos(yaw), sine = std::sin(yaw);
  runtime::SimulationVector world_delta{cosine * delta.x + sine * delta.z, delta.y,
                                        -sine * delta.x + cosine * delta.z};
  runtime::CharacterMoveResult movement;
  if (seconds > 0) {
    const auto moved = next->motor.TickRootMotion(candidate, world_delta, external_velocity,
                                                  seconds, physics, controller);
    if (!moved)
      return std::nullopt;
    movement = *moved;
  } else
    movement.ground = candidate.ground;
  AuthoredCharacterFrame output{tick,
                                selected->id,
                                Phase(*selected, end),
                                std::move(*pose),
                                world_delta,
                                movement,
                                std::move(events),
                                switched,
                                !selected->looping && end == selected->duration,
                                false};
  next->visible = output.pose;
  if (seconds > 0)
    next->history_seconds = seconds;
  next->time = output.clip_seconds;
  next->last_tick = tick;
  implementation_ = std::move(next);
  state = candidate;
  return output;
}
} // namespace nexora::animation::integration
