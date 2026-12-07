#pragma once

#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include "Nexora/MotionMatchingIntegration/Api.h"
#include "Nexora/Runtime/GameplaySimulation.h"

namespace nexora::runtime {
class World;
}
namespace nexora::animation::integration {
struct MotionMatchingCharacterFrame final {
  std::uint64_t tick{};
  MotionMatchingFrame animation;
  // Diagnostic only: already submitted once to the motor. The pose root stays in place.
  runtime::SimulationVector world_root_motion{};
  runtime::CharacterMoveResult movement;
  bool streaming_pending{};
};

// Caller-thread owner; borrows the same host actor and immutable physics/controller per Tick.
// No actor ownership, callbacks, I/O, jobs, GPU, event dispatch, gravity or automatic yaw policy.
class NEXORA_MOTION_MATCHING_INTEGRATION_API MotionMatchingCharacterRuntime final {
public:
  // Independent playback/history/motor/visible/tick snapshot; shares only immutable clip assets.
  [[nodiscard]] std::unique_ptr<MotionMatchingCharacterRuntime> Clone() const;
  bool Bind(std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
            PoseSearchSchema schema, std::span<const PoseSample> samples,
            MotionMatchingConfig config = {}, math::Vector3 root_translation = {});
  bool BindBaked(std::uint64_t generation, std::uint64_t skeleton,
                 std::span<const std::int32_t> parents, std::span<const math::Matrix4> inverse_bind,
                 std::span<const MotionMatchingClip> clips, const MotionFeatureBaker &features,
                 MotionMatchingConfig config = {}, math::Vector3 root_translation = {});
  // Drops playback/history/motor, never accepted tick identity; next ready Tick requires zero time.
  void Reset() noexcept;
  // Strictly increasing accepted ticks; all refusal/exception paths preserve actor and owner.
  // Hold requires an existing visible sample, ignores query, consumes tick and freezes playback.
  // yaw radians rotates clip X/Z to world axes; actual collision remains the movement authority.
  [[nodiscard]] std::optional<MotionMatchingCharacterFrame>
  Tick(runtime::CharacterState &state, const PoseQuery &query, std::uint64_t tick, double seconds,
       double yaw, const runtime::PhysicsWorld &physics,
       const runtime::CharacterController &controller, bool ground_ready = true,
       runtime::SimulationVector external_velocity = {});
  // Requires extract_root_rotation at Bind and a finite unit host orientation (norm within1e-5).
  // Selected incoming local-right delta applies once; visual root rotation is stripped before
  // history/palette work. Explicit yaw remains the independent translation/motor authority.
  // Actor/orientation/playback/history/tick publish together after all fallible preparation.
  [[nodiscard]] std::optional<MotionMatchingCharacterFrame>
  TickOriented(runtime::CharacterState &state, math::Quaternion &world_orientation,
               const PoseQuery &query, std::uint64_t tick, double seconds, double yaw,
               const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
               bool ground_ready = true, runtime::SimulationVector external_velocity = {});
  // Same oriented playback plus one parentless entity transform in a caller-thread transaction.
  // Retains destination scale; the existing strong World publication is the final fallible gate.
  // Host serializes World/actor/owner access and owns their association and lifetimes.
  [[nodiscard]] std::optional<MotionMatchingCharacterFrame>
  TickWorld(runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
            math::Quaternion &world_orientation, const PoseQuery &query, std::uint64_t tick,
            double seconds, double yaw, const runtime::PhysicsWorld &physics,
            const runtime::CharacterController &controller, bool ground_ready = true,
            runtime::SimulationVector external_velocity = {});
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }
  [[nodiscard]] std::optional<std::uint64_t> CurrentClip() const noexcept;
  [[nodiscard]] double CurrentTime() const noexcept;

private:
  [[nodiscard]] std::optional<MotionMatchingCharacterFrame>
  TickImpl(runtime::CharacterState &state, math::Quaternion *orientation, const PoseQuery &query,
           std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &physics,
           const runtime::CharacterController &controller, bool ground_ready,
           runtime::SimulationVector external_velocity, runtime::World *world = nullptr,
           std::uint64_t root_entity = 0);
  std::unique_ptr<MotionMatchingRuntime> playback_;
  runtime::StandardCharacterMotor motor_;
  std::optional<MotionMatchingFrame> visible_;
  std::optional<std::uint64_t> last_tick_;
  double maximum_step_seconds_{1};
};

struct MotionMatchingTrajectoryQuery final {
  // Borrowed for this Tick only, in the bound layout's model-space future horizon order.
  std::span<const FeaturePoint> trajectory;
  std::uint64_t required_tags{}, forbidden_tags{};
};
struct MotionMatchingObservedCharacterFrame final {
  MotionMatchingCharacterFrame character;
  // Absent during holds. Otherwise owns features captured from the previous visible pose/seed.
  std::optional<MotionFeatureObservation> observation;
};

// Owns observation/playback/motor composition; borrows actor/physics/controller only during Tick.
class NEXORA_MOTION_MATCHING_INTEGRATION_API MotionMatchingObservedCharacterRuntime final {
public:
  MotionMatchingObservedCharacterRuntime();
  ~MotionMatchingObservedCharacterRuntime();
  MotionMatchingObservedCharacterRuntime(const MotionMatchingObservedCharacterRuntime &) = delete;
  MotionMatchingObservedCharacterRuntime &
  operator=(const MotionMatchingObservedCharacterRuntime &) = delete;
  MotionMatchingObservedCharacterRuntime(MotionMatchingObservedCharacterRuntime &&) = delete;
  MotionMatchingObservedCharacterRuntime &
  operator=(MotionMatchingObservedCharacterRuntime &&) = delete;
  [[nodiscard]] std::unique_ptr<MotionMatchingObservedCharacterRuntime> Clone() const;
  // Source-matched baked/loaded data. Seed is a copied initial query hint, not an applied pose.
  // Configured max step must be at most1s; ordinary asset/config/generation admission still
  // applies. extract_root_rotation must equal the loaded/baked layout's strip_root_rotation.
  bool Bind(std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
            const MotionFeatureBaker &features, std::span<const JointPose> observation_seed,
            MotionMatchingConfig config = {}, math::Vector3 root_translation = {});
  // Replace the query seed and reset both histories. Failure preserves the full live state.
  // Never changes the actor or rewinds accepted tick identity; bootstrap again at0s.
  bool Reset(std::span<const JointPose> observation_seed);
  // Accept0 or[1e-6,1]s within configured max step. First ready Tick after Bind/Reset requires0s.
  // All observation/playback/motor/actor/tick changes publish together after successful movement.
  // Holds ignore query and consume only owner ticks, preserving the previous visible pose interval.
  [[nodiscard]] std::optional<MotionMatchingObservedCharacterFrame>
  Tick(runtime::CharacterState &state, MotionMatchingTrajectoryQuery query, std::uint64_t tick,
       double seconds, double yaw, const runtime::PhysicsWorld &physics,
       const runtime::CharacterController &controller, bool ground_ready = true,
       runtime::SimulationVector external_velocity = {});
  // Requires a root-neutral feature layout paired with extract_root_rotation at Bind.
  // Uses the preceding visible pose/interval to observe the same neutral feature space as baking.
  // A finite unit host orientation is borrowed only during this call and published once.
  [[nodiscard]] std::optional<MotionMatchingObservedCharacterFrame>
  TickOriented(runtime::CharacterState &state, math::Quaternion &world_orientation,
               MotionMatchingTrajectoryQuery query, std::uint64_t tick, double seconds, double yaw,
               const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
               bool ground_ready = true, runtime::SimulationVector external_velocity = {});
  // Adds one parentless World root to the same observer/character/actor/q/tick transaction.
  // World publication follows all observer, visible-pose and owning optional preparation.
  [[nodiscard]] std::optional<MotionMatchingObservedCharacterFrame>
  TickWorld(runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
            math::Quaternion &world_orientation, MotionMatchingTrajectoryQuery query,
            std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &physics,
            const runtime::CharacterController &controller, bool ground_ready = true,
            runtime::SimulationVector external_velocity = {});
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }
  [[nodiscard]] std::optional<std::uint64_t> ObservationTick() const noexcept;
  [[nodiscard]] bool HasObservation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> CurrentClip() const noexcept;
  [[nodiscard]] double CurrentTime() const noexcept;

private:
  [[nodiscard]] std::optional<MotionMatchingObservedCharacterFrame>
  TickImpl(runtime::CharacterState &state, math::Quaternion *orientation,
           MotionMatchingTrajectoryQuery query, std::uint64_t tick, double seconds, double yaw,
           const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
           bool ground_ready, runtime::SimulationVector external_velocity,
           runtime::World *world = nullptr, std::uint64_t root_entity = 0);
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
  std::optional<std::uint64_t> last_tick_;
};
} // namespace nexora::animation::integration
