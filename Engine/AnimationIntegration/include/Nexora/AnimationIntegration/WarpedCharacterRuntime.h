#pragma once

#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/Animation/RootTranslationWarp.h"
#include "Nexora/AnimationIntegration/Api.h"
#include "Nexora/Runtime/GameplaySimulation.h"

namespace nexora::animation::integration {

struct WarpedCharacterFrame final {
  std::uint64_t tick{};
  double clip_seconds{};
  // root_motion has already been applied by this owner; movement is the resolved authority.
  CharacterPoseFrame pose;
  runtime::CharacterMoveResult movement;
  bool streaming_pending{};
};

// Optional caller-thread owner of a frozen warp, visual history and one root-authority motor.
// CharacterState and immutable physics/controller remain host-owned. No I/O, jobs or callbacks.
class NEXORA_ANIMATION_INTEGRATION_API WarpedCharacterRuntime final {
public:
  bool Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, const RootTranslationWarp &warp,
            double clip_seconds = 0, math::Vector3 root_translation = {});
  // Resets visible history; next accepted Tick must bootstrap at zero seconds. Neither Seek nor
  // Bind resets the accepted tick identity. Teleport remains the caller/controller's decision.
  bool Seek(double clip_seconds);
  // Explicit moving-target/collision rebase from the actual actor position at Time(). Does not
  // consume a tick, reset visible history or move the actor; its original deadline remains fixed.
  // The host supplies the same actor used by Tick. Earlier seeks require a fresh source Bind.
  bool Retarget(const runtime::CharacterState &state, runtime::SimulationVector world_target);
  bool BeginTransition(std::span<const JointPose> target,
                       std::span<const JointPose> previous_target, double duration);
  // Strictly increasing accepted tick IDs. Validation/motor refusal preserves all owned state and
  // CharacterState. A streaming hold consumes the tick but freezes clip time/visible history.
  [[nodiscard]] std::optional<WarpedCharacterFrame>
  Tick(runtime::CharacterState &state, std::span<const JointPose> target, double seconds,
       const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
       std::uint64_t tick, bool ground_ready = true,
       runtime::SimulationVector external_velocity = {});
  [[nodiscard]] double Time() const noexcept { return time_; }
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }

private:
  std::uint64_t skeleton_{};
  double time_{};
  RootTranslationWarp warp_;
  CharacterPoseRuntime pose_;
  runtime::StandardCharacterMotor motor_;
  std::optional<CharacterPoseFrame> visible_;
  std::optional<std::uint64_t> last_tick_;
};
} // namespace nexora::animation::integration
