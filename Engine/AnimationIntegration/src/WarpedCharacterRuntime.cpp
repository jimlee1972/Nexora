#include "Nexora/AnimationIntegration/WarpedCharacterRuntime.h"

#include <cmath>
#include <type_traits>
#include <utility>

namespace nexora::animation::integration {
namespace {
bool Finite(runtime::SimulationVector value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
static_assert(std::is_nothrow_move_assignable_v<CharacterPoseRuntime>);
static_assert(std::is_nothrow_move_assignable_v<RootTranslationWarp>);
static_assert(std::is_nothrow_move_assignable_v<std::optional<CharacterPoseFrame>>);
} // namespace

bool WarpedCharacterRuntime::Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
                                  std::span<const math::Matrix4> inverse_bind,
                                  const RootTranslationWarp &warp, double clip_seconds,
                                  math::Vector3 root_translation) {
  if (!warp.Displacement(clip_seconds, clip_seconds))
    return false;
  CharacterPoseRuntime pose;
  if (!pose.Bind(skeleton, parents, inverse_bind, root_translation))
    return false;
  auto owned_warp = warp;
  warp_ = std::move(owned_warp);
  pose_ = std::move(pose);
  motor_ = {};
  skeleton_ = skeleton;
  time_ = clip_seconds;
  visible_.reset();
  return true;
}
bool WarpedCharacterRuntime::Seek(double clip_seconds) {
  if (!skeleton_ || !warp_.Displacement(clip_seconds, clip_seconds))
    return false;
  time_ = clip_seconds;
  pose_.ResetHistory();
  motor_ = {};
  visible_.reset();
  return true;
}
bool WarpedCharacterRuntime::Retarget(const runtime::CharacterState &state,
                                      runtime::SimulationVector world_target) {
  if (!skeleton_ || !Finite(state.position) || !Finite(world_target))
    return false;
  return warp_.Retarget(time_, {state.position.x, state.position.y, state.position.z},
                        {world_target.x, world_target.y, world_target.z});
}
bool WarpedCharacterRuntime::BeginTransition(std::span<const JointPose> target,
                                             std::span<const JointPose> previous_target,
                                             double duration) {
  return visible_ && pose_.BeginTransition(skeleton_, target, previous_target, duration);
}
std::optional<WarpedCharacterFrame>
WarpedCharacterRuntime::Tick(runtime::CharacterState &state, std::span<const JointPose> target,
                             double seconds, const runtime::PhysicsWorld &physics,
                             const runtime::CharacterController &controller, std::uint64_t tick,
                             bool ground_ready, runtime::SimulationVector external_velocity) {
  if (!skeleton_ || (last_tick_ && tick <= *last_tick_) || !std::isfinite(seconds) || seconds < 0 ||
      !Finite(state.position) || !Finite(state.velocity) || !Finite(external_velocity) ||
      (!visible_ && seconds != 0))
    return std::nullopt;
  const bool held = !ground_ready;
  const double next = held ? time_ : time_ + seconds;
  if (!std::isfinite(next) || (!held && seconds > 0 && next <= time_))
    return std::nullopt;
  const auto delta = warp_.Displacement(time_, next);
  if (!delta)
    return std::nullopt;
  auto pose = pose_;
  auto frame = pose.Update(skeleton_, target, held ? 0 : seconds, held ? math::Vector3{} : *delta);
  if (!frame)
    return std::nullopt;
  if (held && visible_) {
    frame = *visible_;
    frame->root_motion = {};
  }
  auto motor = motor_;
  auto candidate = state;
  runtime::CharacterMoveResult movement;
  if (seconds > 0) {
    const auto result = motor.TickRootMotion(
        candidate, {frame->root_motion.x, frame->root_motion.y, frame->root_motion.z},
        external_velocity, seconds, physics, controller, ground_ready);
    if (!result)
      return std::nullopt;
    movement = *result;
  } else if (held) {
    candidate.velocity = {};
    motor = {};
    movement = controller.Move(candidate, {}, physics, false);
  } else {
    movement.ground = candidate.ground;
  }
  WarpedCharacterFrame output{tick, next, std::move(*frame), movement, held};
  // Allocate the retained visual sample before publishing actor, clock or motor state.
  std::optional<CharacterPoseFrame> visible{output.pose};
  visible->root_motion = {};
  if (!held || !visible_)
    pose_ = std::move(pose);
  visible_ = std::move(visible);
  motor_ = motor;
  state = candidate;
  time_ = next;
  last_tick_ = tick;
  return output;
}
} // namespace nexora::animation::integration
