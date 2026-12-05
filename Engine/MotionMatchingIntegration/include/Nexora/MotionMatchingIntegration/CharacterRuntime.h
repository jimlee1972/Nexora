#pragma once

#include "Nexora/MotionMatching/MotionMatching.h"
#include "Nexora/MotionMatchingIntegration/Api.h"
#include "Nexora/Runtime/GameplaySimulation.h"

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
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }
  [[nodiscard]] std::optional<std::uint64_t> CurrentClip() const noexcept;
  [[nodiscard]] double CurrentTime() const noexcept;

private:
  std::unique_ptr<MotionMatchingRuntime> playback_;
  runtime::StandardCharacterMotor motor_;
  std::optional<MotionMatchingFrame> visible_;
  std::optional<std::uint64_t> last_tick_;
  double maximum_step_seconds_{1};
};
} // namespace nexora::animation::integration
