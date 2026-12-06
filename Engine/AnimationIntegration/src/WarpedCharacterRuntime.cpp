#include "Nexora/AnimationIntegration/WarpedCharacterRuntime.h"
#include "Nexora/AnimationIntegration/OrientedCharacterRuntime.h"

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

namespace nexora::animation::integration {
namespace {
std::optional<math::Quaternion> OrientedUnit(math::Quaternion q,
                                             bool require_unit = false) noexcept {
  std::array<double, 4> channels{q.x, q.y, q.z, q.w};
  if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w))
    return std::nullopt;
  const double norm =
      std::hypot(std::hypot(channels[0], channels[1]), std::hypot(channels[2], channels[3]));
  if (norm <= 1e-12 || (require_unit && std::abs(norm - 1) > 1e-5))
    return std::nullopt;
  std::array<float, 4> values{};
  for (unsigned n = 0; n < 4; ++n)
    values[n] = static_cast<float>(channels[n] / norm);
  for (unsigned n : {3U, 2U, 1U, 0U}) {
    if (values[n] == 0)
      continue;
    if (values[n] < 0)
      for (auto &v : values)
        v = -v;
    break;
  }
  for (auto &v : values)
    if (v == 0)
      v = 0;
  return math::Quaternion{values[0], values[1], values[2], values[3]};
}
std::optional<math::Quaternion> OrientedProduct(math::Quaternion a, math::Quaternion b) noexcept {
  return OrientedUnit({static_cast<float>(double(a.w) * b.x + double(a.x) * b.w +
                                          double(a.y) * b.z - double(a.z) * b.y),
                       static_cast<float>(double(a.w) * b.y - double(a.x) * b.z +
                                          double(a.y) * b.w + double(a.z) * b.x),
                       static_cast<float>(double(a.w) * b.z + double(a.x) * b.y -
                                          double(a.y) * b.x + double(a.z) * b.w),
                       static_cast<float>(double(a.w) * b.w - double(a.x) * b.x -
                                          double(a.y) * b.y - double(a.z) * b.z)});
}
std::optional<std::vector<JointPose>> OrientedTargets(std::span<const JointPose> target,
                                                      math::Quaternion reference) {
  if (target.empty() || target.size() > AnimationPoseStorage::MaximumJoints ||
      !OrientedUnit(target.front().rotation))
    return std::nullopt;
  std::vector<JointPose> owned(target.begin(), target.end());
  owned.front().rotation = reference;
  return owned;
}
static_assert(std::is_nothrow_move_constructible_v<WarpedCharacterRuntime>);
static_assert(std::is_nothrow_move_constructible_v<RootRotationWarp>);
static_assert(std::is_nothrow_copy_constructible_v<math::Quaternion>);
static_assert(std::is_nothrow_move_assignable_v<WarpedCharacterRuntime>);
static_assert(std::is_nothrow_move_assignable_v<RootRotationWarp>);
static_assert(std::is_nothrow_copy_assignable_v<math::Quaternion>);
static_assert(std::is_nothrow_move_constructible_v<WarpedCharacterFrame>);
static_assert(std::is_nothrow_move_constructible_v<OrientedCharacterFrame>);
static_assert(std::is_nothrow_move_assignable_v<WarpedCharacterFrame>);
static_assert(std::is_nothrow_move_constructible_v<std::optional<OrientedCharacterFrame>>);
} // namespace
OrientedCharacterRuntime::OrientedCharacterRuntime(OrientedCharacterRuntime &&other) noexcept
    : owner_(std::move(other.owner_)), rotation_(std::move(other.rotation_)),
      root_reference_(other.root_reference_) {
  other.owner_ = {};
  other.rotation_ = {};
  other.root_reference_ = {};
}
OrientedCharacterRuntime &
OrientedCharacterRuntime::operator=(OrientedCharacterRuntime &&other) noexcept {
  if (this != &other) {
    owner_ = std::move(other.owner_);
    rotation_ = std::move(other.rotation_);
    root_reference_ = other.root_reference_;
    other.owner_ = {};
    other.rotation_ = {};
    other.root_reference_ = {};
  }
  return *this;
}
OrientedCharacterRuntime &
OrientedCharacterRuntime::operator=(const OrientedCharacterRuntime &other) {
  if (this != &other) {
    auto staged = other;
    *this = std::move(staged);
  }
  return *this;
}
bool OrientedCharacterRuntime::Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
                                    std::span<const math::Matrix4> inverse_bind,
                                    const RootTranslationWarp &translation,
                                    const RootRotationWarp &rotation, double clip_seconds,
                                    math::Vector3 root_translation,
                                    math::Quaternion root_rotation) {
  const auto reference = OrientedUnit(root_rotation);
  if (!reference || !rotation.Delta(clip_seconds, clip_seconds) ||
      !translation.Displacement(clip_seconds, clip_seconds))
    return false;
  auto candidate = owner_; // Preserve its accepted tick fence across rebinds.
  if (!candidate.Bind(skeleton, parents, inverse_bind, translation, clip_seconds, root_translation))
    return false;
  auto owned_rotation = rotation;
  owner_ = std::move(candidate);
  rotation_ = std::move(owned_rotation);
  root_reference_ = *reference;
  return true;
}
bool OrientedCharacterRuntime::Seek(double seconds) {
  return rotation_.Delta(seconds, seconds) && owner_.Seek(seconds);
}
bool OrientedCharacterRuntime::RetargetTranslation(const runtime::CharacterState &state,
                                                   runtime::SimulationVector target) {
  return owner_.Retarget(state, target);
}
bool OrientedCharacterRuntime::RetargetRotation(math::Quaternion orientation,
                                                math::Quaternion target) noexcept {
  return OrientedUnit(orientation, true) && rotation_.Retarget(Time(), orientation, target);
}
bool OrientedCharacterRuntime::RetargetRotationContinuous(math::Quaternion orientation,
                                                          math::Quaternion target) noexcept {
  return OrientedUnit(orientation, true) &&
         rotation_.RetargetContinuous(Time(), orientation, target);
}
bool OrientedCharacterRuntime::RetargetTransform(const runtime::CharacterState &state,
                                                 math::Quaternion orientation,
                                                 runtime::SimulationVector position,
                                                 math::Quaternion rotation) {
  const double seconds = Time();
  if (!Finite(state.position) || !Finite(position) || !OrientedUnit(orientation, true) ||
      !OrientedUnit(rotation) || seconds < rotation_.WindowBegin() ||
      seconds >= rotation_.WindowEnd() || !rotation_.Delta(seconds, seconds))
    return false;
  auto staged = rotation_; // Copy only bounded rotation source data, not the pose/motor owner.
  if (!staged.RetargetContinuous(seconds, orientation, rotation))
    return false;
  // Existing translation rebase is the LAST fallible gate and preserves its old binding on
  // refusal/exception. After its success the statically no-throw rotation move completes
  // publication.
  if (!owner_.Retarget(state, position))
    return false;
  rotation_ = std::move(staged);
  return true;
}
bool OrientedCharacterRuntime::BeginTransition(std::span<const JointPose> target,
                                               std::span<const JointPose> previous_target,
                                               double duration) {
  if (!rotation_.Delta(Time(), Time()))
    return false;
  auto incoming = OrientedTargets(target, root_reference_);
  if (!incoming)
    return false;
  std::vector<JointPose> previous;
  if (!previous_target.empty()) {
    auto staged = OrientedTargets(previous_target, root_reference_);
    if (!staged)
      return false;
    previous = std::move(*staged);
  }
  return owner_.BeginTransition(*incoming, previous, duration);
}
std::optional<OrientedCharacterFrame>
OrientedCharacterRuntime::Tick(runtime::CharacterState &state, math::Quaternion &orientation,
                               std::span<const JointPose> target, double seconds,
                               const runtime::PhysicsWorld &physics,
                               const runtime::CharacterController &controller, std::uint64_t tick,
                               bool ground_ready, runtime::SimulationVector external_velocity) {
  const auto unit = OrientedUnit(orientation, true);
  if (!unit || (LastTick() && tick <= *LastTick()) || !std::isfinite(seconds) || seconds < 0 ||
      !Finite(state.position) || !Finite(state.velocity) || !Finite(external_velocity))
    return std::nullopt;
  const double next = ground_ready ? Time() + seconds : Time();
  if (!std::isfinite(next) || (ground_ready && seconds > 0 && next <= Time()))
    return std::nullopt;
  const auto delta = rotation_.Delta(Time(), next);
  if (!delta)
    return std::nullopt;
  auto output_orientation = orientation;
  if (ground_ready && seconds > 0) {
    const auto staged = OrientedProduct(*unit, *delta);
    if (!staged)
      return std::nullopt;
    output_orientation = *staged;
  }
  auto stripped = OrientedTargets(target, root_reference_);
  if (!stripped)
    return std::nullopt;
  // Value construction need not be declared noexcept by the standard library. Prepare the
  // optional before the actor gate; afterward only nothrow assignment/optional moves remain.
  std::optional<OrientedCharacterFrame> output{
      OrientedCharacterFrame{{}, output_orientation, *delta}};
  auto frame = owner_.Tick(state, *stripped, seconds, physics, controller, tick, ground_ready,
                           external_velocity);
  if (!frame)
    return std::nullopt;
  // Last fallible gate has returned. No math/refusal/allocation remains after actor publication.
  output->character = std::move(*frame);
  orientation = output_orientation;
  return output;
}
} // namespace nexora::animation::integration
