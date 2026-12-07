#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include "Nexora/Runtime/Runtime.h"

#include <array>
#include <cmath>
#include <type_traits>
#include <utility>

namespace nexora::animation::integration {
std::unique_ptr<MotionMatchingCharacterRuntime> MotionMatchingCharacterRuntime::Clone() const {
  auto copy = std::make_unique<MotionMatchingCharacterRuntime>();
  if (playback_)
    copy->playback_ = playback_->Clone();
  copy->motor_ = motor_;
  copy->visible_ = visible_;
  copy->last_tick_ = last_tick_;
  copy->maximum_step_seconds_ = maximum_step_seconds_;
  return copy;
}
bool MotionMatchingCharacterRuntime::BindBaked(std::uint64_t generation, std::uint64_t skeleton,
                                               std::span<const std::int32_t> parents,
                                               std::span<const math::Matrix4> inverse_bind,
                                               std::span<const MotionMatchingClip> clips,
                                               const MotionFeatureBaker &features,
                                               MotionMatchingConfig config,
                                               math::Vector3 root_translation) {
  if (!features.Schema() || !features.MatchesSources(parents, clips))
    return false;
  return Bind(generation, skeleton, parents, inverse_bind, clips, *features.Schema(),
              features.Samples(), config, root_translation);
}
namespace {
bool Finite(runtime::SimulationVector value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
std::optional<math::Quaternion> UnitRotation(math::Quaternion q,
                                             bool require_unit = false) noexcept {
  const double norm =
      std::hypot(std::hypot(double(q.x), double(q.y)), std::hypot(double(q.z), double(q.w)));
  if (!std::isfinite(norm) || norm <= 1e-12 || (require_unit && std::abs(norm - 1) > 1e-5))
    return std::nullopt;
  return math::Quaternion{float(q.x / norm), float(q.y / norm), float(q.z / norm),
                          float(q.w / norm)};
}
std::optional<math::Quaternion> RightProduct(math::Quaternion a, math::Quaternion b) noexcept {
  return UnitRotation(
      {float(double(a.w) * b.x + double(a.x) * b.w + double(a.y) * b.z - double(a.z) * b.y),
       float(double(a.w) * b.y - double(a.x) * b.z + double(a.y) * b.w + double(a.z) * b.x),
       float(double(a.w) * b.z + double(a.x) * b.y - double(a.y) * b.x + double(a.z) * b.w),
       float(double(a.w) * b.w - double(a.x) * b.x - double(a.y) * b.y - double(a.z) * b.z)});
}
static_assert(std::is_nothrow_move_assignable_v<std::optional<MotionMatchingFrame>>);
static_assert(std::is_nothrow_copy_assignable_v<runtime::CharacterState>);
static_assert(std::is_nothrow_copy_assignable_v<math::Quaternion>);
static_assert(std::is_nothrow_move_constructible_v<std::optional<MotionMatchingCharacterFrame>>);
} // namespace
bool MotionMatchingCharacterRuntime::Bind(
    std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
    std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
    PoseSearchSchema schema, std::span<const PoseSample> samples, MotionMatchingConfig config,
    math::Vector3 root_translation) {
  if (generation <= Generation())
    return false;
  auto playback = std::make_unique<MotionMatchingRuntime>();
  if (!playback->Bind(generation, skeleton, parents, inverse_bind, clips, std::move(schema),
                      samples, config, root_translation))
    return false;
  playback_ = std::move(playback);
  motor_ = {};
  visible_.reset();
  maximum_step_seconds_ = config.maximum_step_seconds;
  return true;
}
void MotionMatchingCharacterRuntime::Reset() noexcept {
  if (playback_)
    playback_->Reset();
  motor_ = {};
  visible_.reset();
}
std::uint64_t MotionMatchingCharacterRuntime::Generation() const noexcept {
  return playback_ ? playback_->Generation() : 0;
}
std::optional<std::uint64_t> MotionMatchingCharacterRuntime::CurrentClip() const noexcept {
  return playback_ ? playback_->CurrentClip() : std::nullopt;
}
double MotionMatchingCharacterRuntime::CurrentTime() const noexcept {
  return playback_ ? playback_->CurrentTime() : 0;
}
std::optional<MotionMatchingCharacterFrame> MotionMatchingCharacterRuntime::Tick(
    runtime::CharacterState &state, const PoseQuery &query, std::uint64_t tick, double seconds,
    double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  return TickImpl(state, nullptr, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity);
}
std::optional<MotionMatchingCharacterFrame> MotionMatchingCharacterRuntime::TickOriented(
    runtime::CharacterState &state, math::Quaternion &orientation, const PoseQuery &query,
    std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  return TickImpl(state, &orientation, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity);
}
std::optional<MotionMatchingCharacterFrame> MotionMatchingCharacterRuntime::TickImpl(
    runtime::CharacterState &state, math::Quaternion *orientation, const PoseQuery &query,
    std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity, runtime::World *world, std::uint64_t root_entity) {
  const auto unit =
      orientation ? UnitRotation(*orientation, true) : std::optional{math::Quaternion{}};
  if (!playback_ || (last_tick_ && tick <= *last_tick_) || !std::isfinite(seconds) || seconds < 0 ||
      playback_->RootRotationEnabled() != (orientation != nullptr) || !unit ||
      seconds > maximum_step_seconds_ || !std::isfinite(yaw) || !Finite(state.position) ||
      !Finite(state.velocity) || !Finite(external_velocity) ||
      (!visible_ && (!ground_ready || seconds != 0)))
    return std::nullopt;
  std::optional<runtime::Transform> world_pose;
  if (world) {
    const auto *entity = world->FindEntity(root_entity);
    if (!orientation || !root_entity || !entity || entity->parent ||
        !runtime::IsValidTransform(entity->transform))
      return std::nullopt;
    world_pose = entity->transform; // Retain no entity/vector borrow across staging or publication.
  }
  auto candidate = state;
  auto candidate_orientation = orientation ? *orientation : math::Quaternion{};
  const auto publish_world = [&] {
    if (!world)
      return true;
    auto transform = runtime::WithPosition(*world_pose, candidate.position.x, candidate.position.y,
                                           candidate.position.z);
    transform.qx = candidate_orientation.x;
    transform.qy = candidate_orientation.y;
    transform.qz = candidate_orientation.z;
    transform.qw = candidate_orientation.w;
    return world->SetTransforms(std::array{runtime::TransformWrite{root_entity, transform}});
  };
  if (!ground_ready) {
    std::optional<MotionMatchingCharacterFrame> output{
        MotionMatchingCharacterFrame{tick, *visible_, {}, {}, true}};
    output->animation.clip_displacement = {};
    output->animation.root_rotation = {};
    output->animation.events.clear();
    output->animation.searched = output->animation.switched = false;
    candidate.velocity = {};
    output->movement = controller.Move(candidate, {}, physics, false);
    // LAST fallible gate, including holds. No owner/actor/tick has been published yet.
    if (!publish_world())
      return std::nullopt;
    state = candidate;
    motor_ = {};
    last_tick_ = tick;
    return output;
  }
  auto playback = playback_->Clone();
  auto animation = orientation ? playback->UpdateOriented(query, tick, seconds)
                               : playback->Update(query, tick, seconds);
  if (!animation)
    return std::nullopt;
  if (orientation && seconds > 0) {
    const auto delta = animation->root_rotation;
    // A held nonloop endpoint/constant root is exact identity: do not renormalize host bits.
    if (delta.x != 0 || delta.y != 0 || delta.z != 0 || delta.w != 1) {
      const auto q = RightProduct(*unit, delta);
      if (!q)
        return std::nullopt;
      candidate_orientation = *q;
    }
  }
  const double cosine = std::cos(yaw), sine = std::sin(yaw);
  const auto delta = animation->clip_displacement;
  runtime::SimulationVector world_delta{cosine * delta.x + sine * delta.z, delta.y,
                                        -sine * delta.x + cosine * delta.z};
  auto motor = motor_;
  runtime::CharacterMoveResult movement;
  if (seconds > 0) {
    const auto result = motor.TickRootMotion(candidate, world_delta, external_velocity, seconds,
                                             physics, controller);
    if (!result)
      return std::nullopt;
    movement = *result;
  } else {
    movement.ground = candidate.ground;
  }
  std::optional<MotionMatchingCharacterFrame> output{
      MotionMatchingCharacterFrame{tick, std::move(*animation), world_delta, movement, false}};
  // Allocate the retained snapshot before publishing playback, actor, motor or accepted tick.
  std::optional<MotionMatchingFrame> visible{output->animation};
  // Existing World publication is strong on refusal/exception. Only no-throw moves/assignments
  // and the prepared optional return follow; do not add any allocation after this gate.
  if (!publish_world())
    return std::nullopt;
  playback_ = std::move(playback);
  visible_ = std::move(visible);
  motor_ = motor;
  state = candidate;
  if (orientation)
    *orientation = candidate_orientation;
  last_tick_ = tick;
  return output;
}
std::optional<MotionMatchingCharacterFrame> MotionMatchingCharacterRuntime::TickWorld(
    runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
    math::Quaternion &orientation, const PoseQuery &query, std::uint64_t tick, double seconds,
    double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  return TickImpl(state, &orientation, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity, &world, root_entity);
}

struct MotionMatchingObservedCharacterRuntime::Implementation final {
  std::unique_ptr<MotionMatchingCharacterRuntime> character;
  std::unique_ptr<MotionFeatureObserver> observer;
  std::vector<std::int32_t> parents;
  std::vector<JointPose> visible_pose;
  double visible_seconds{};
  [[nodiscard]] std::unique_ptr<Implementation> Clone() const {
    auto copy = std::make_unique<Implementation>();
    copy->character = character->Clone();
    copy->observer = observer->Clone();
    copy->parents = parents;
    copy->visible_pose = visible_pose;
    copy->visible_seconds = visible_seconds;
    return copy;
  }
};
namespace {
bool ValidSeed(std::span<const std::int32_t> parents, std::span<const JointPose> seed) {
  if (seed.size() != parents.size())
    return false;
  CharacterPoseRuntime evaluator;
  const std::vector<math::Matrix4> identity(parents.size());
  return evaluator.Bind(1, parents, identity) && bool(evaluator.Update(1, seed, 0));
}
static_assert(
    std::is_nothrow_move_constructible_v<std::optional<MotionMatchingObservedCharacterFrame>>);
} // namespace
MotionMatchingObservedCharacterRuntime::MotionMatchingObservedCharacterRuntime() = default;
MotionMatchingObservedCharacterRuntime::~MotionMatchingObservedCharacterRuntime() = default;
std::unique_ptr<MotionMatchingObservedCharacterRuntime>
MotionMatchingObservedCharacterRuntime::Clone() const {
  auto copy = std::make_unique<MotionMatchingObservedCharacterRuntime>();
  if (implementation_)
    copy->implementation_ = implementation_->Clone();
  copy->last_tick_ = last_tick_;
  return copy;
}
bool MotionMatchingObservedCharacterRuntime::Bind(
    std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
    std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
    const MotionFeatureBaker &features, std::span<const JointPose> observation_seed,
    MotionMatchingConfig config, math::Vector3 root_translation) {
  if (!generation || generation <= Generation() || config.maximum_step_seconds > 1 ||
      !features.Layout() || config.extract_root_rotation != features.Layout()->strip_root_rotation)
    return false;
  auto next = std::make_unique<Implementation>();
  next->character = std::make_unique<MotionMatchingCharacterRuntime>();
  if (!next->character->BindBaked(generation, skeleton, parents, inverse_bind, clips, features,
                                  config, root_translation))
    return false;
  next->observer = std::make_unique<MotionFeatureObserver>();
  if (!next->observer->Bind(generation, parents, clips, features) ||
      !ValidSeed(parents, observation_seed))
    return false;
  next->parents.assign(parents.begin(), parents.end());
  next->visible_pose.assign(observation_seed.begin(), observation_seed.end());
  implementation_ = std::move(next);
  return true;
}
bool MotionMatchingObservedCharacterRuntime::Reset(std::span<const JointPose> observation_seed) {
  if (!implementation_ || !ValidSeed(implementation_->parents, observation_seed))
    return false;
  auto next = implementation_->Clone();
  next->character->Reset();
  next->observer->ResetHistory();
  next->visible_pose.assign(observation_seed.begin(), observation_seed.end());
  next->visible_seconds = 0;
  implementation_ = std::move(next);
  return true;
}
std::uint64_t MotionMatchingObservedCharacterRuntime::Generation() const noexcept {
  return implementation_ ? implementation_->character->Generation() : 0;
}
std::optional<std::uint64_t>
MotionMatchingObservedCharacterRuntime::ObservationTick() const noexcept {
  return implementation_ ? implementation_->observer->LastTick() : std::nullopt;
}
bool MotionMatchingObservedCharacterRuntime::HasObservation() const noexcept {
  return implementation_ && implementation_->observer->HasObservation();
}
std::optional<std::uint64_t> MotionMatchingObservedCharacterRuntime::CurrentClip() const noexcept {
  return implementation_ ? implementation_->character->CurrentClip() : std::nullopt;
}
double MotionMatchingObservedCharacterRuntime::CurrentTime() const noexcept {
  return implementation_ ? implementation_->character->CurrentTime() : 0;
}
std::optional<MotionMatchingObservedCharacterFrame> MotionMatchingObservedCharacterRuntime::Tick(
    runtime::CharacterState &state, MotionMatchingTrajectoryQuery query, std::uint64_t tick,
    double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  return TickImpl(state, nullptr, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity);
}
std::optional<MotionMatchingObservedCharacterFrame>
MotionMatchingObservedCharacterRuntime::TickOriented(
    runtime::CharacterState &state, math::Quaternion &orientation,
    MotionMatchingTrajectoryQuery query, std::uint64_t tick, double seconds, double yaw,
    const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
    bool ground_ready, runtime::SimulationVector external_velocity) {
  return TickImpl(state, &orientation, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity);
}
std::optional<MotionMatchingObservedCharacterFrame>
MotionMatchingObservedCharacterRuntime::TickWorld(
    runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
    math::Quaternion &orientation, MotionMatchingTrajectoryQuery query, std::uint64_t tick,
    double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  return TickImpl(state, &orientation, query, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity, &world, root_entity);
}
std::optional<MotionMatchingObservedCharacterFrame>
MotionMatchingObservedCharacterRuntime::TickImpl(
    runtime::CharacterState &state, math::Quaternion *orientation,
    MotionMatchingTrajectoryQuery query, std::uint64_t tick, double seconds, double yaw,
    const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
    bool ground_ready, runtime::SimulationVector external_velocity, runtime::World *world,
    std::uint64_t root_entity) {
  if (!implementation_ || (last_tick_ && tick <= *last_tick_) || !std::isfinite(seconds) ||
      seconds < 0 || seconds > 1 || (seconds > 0 && seconds < 1e-6) ||
      implementation_->observer->Layout()->strip_root_rotation != (orientation != nullptr) ||
      (orientation && !UnitRotation(*orientation, true)))
    return std::nullopt;
  std::optional<runtime::Transform> world_pose;
  if (world) {
    const auto *entity = world->FindEntity(root_entity);
    if (!orientation || !root_entity || !entity || entity->parent ||
        !runtime::IsValidTransform(entity->transform))
      return std::nullopt;
    world_pose = entity->transform;
  }
  auto next = implementation_->Clone();
  std::optional<MotionFeatureObservation> observation;
  PoseQuery features{0, {}};
  if (ground_ready) {
    observation =
        next->observer->Observe(next->visible_pose, query.trajectory, tick, next->visible_seconds);
    if (!observation)
      return std::nullopt;
    features = observation->Query(query.required_tags, query.forbidden_tags);
  }
  auto candidate = state;
  auto candidate_orientation = orientation ? *orientation : math::Quaternion{};
  // Use inner oriented playback only. Its TickWorld would publish before outer fallible work.
  auto frame =
      orientation
          ? next->character->TickOriented(candidate, candidate_orientation, features, tick, seconds,
                                          yaw, physics, controller, ground_ready, external_velocity)
          : next->character->Tick(candidate, features, tick, seconds, yaw, physics, controller,
                                  ground_ready, external_velocity);
  if (!frame)
    return std::nullopt;
  if (ground_ready) {
    next->visible_pose = frame->animation.pose.joints;
    next->visible_seconds = seconds;
  }
  std::optional<MotionMatchingObservedCharacterFrame> output{
      MotionMatchingObservedCharacterFrame{std::move(*frame), std::move(observation)}};
  if (world) {
    auto transform = runtime::WithPosition(*world_pose, candidate.position.x, candidate.position.y,
                                           candidate.position.z);
    transform.qx = candidate_orientation.x;
    transform.qy = candidate_orientation.y;
    transform.qz = candidate_orientation.z;
    transform.qw = candidate_orientation.w;
    // LAST fallible gate after both levels of staging, visible-pose copy and owning return.
    if (!world->SetTransforms(std::array{runtime::TransformWrite{root_entity, transform}}))
      return std::nullopt;
  }
  implementation_ = std::move(next);
  state = candidate;
  if (orientation)
    *orientation = candidate_orientation;
  last_tick_ = tick;
  return output;
}
} // namespace nexora::animation::integration
