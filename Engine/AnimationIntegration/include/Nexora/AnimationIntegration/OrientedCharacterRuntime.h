#pragma once

#include "Nexora/Animation/RootRotationWarp.h"
#include "Nexora/AnimationIntegration/WarpedCharacterRuntime.h"

namespace nexora::animation::integration {
struct OrientedCharacterFrame final {
  WarpedCharacterFrame character;
  math::Quaternion world_rotation{};
  // Already right-multiplied into the host orientation; metadata only, never apply it again.
  math::Quaternion root_rotation{};
};

// Optional caller-thread composition of actual motor/pose history and frozen root rotation.
// CharacterState/orientation remain host-owned; the Y-up collision capsule is not rotated.
class NEXORA_ANIMATION_INTEGRATION_API OrientedCharacterRuntime final {
public:
  OrientedCharacterRuntime() = default;
  OrientedCharacterRuntime(const OrientedCharacterRuntime &) = default;
  OrientedCharacterRuntime &operator=(const OrientedCharacterRuntime &);
  OrientedCharacterRuntime(OrientedCharacterRuntime &&) noexcept;
  OrientedCharacterRuntime &operator=(OrientedCharacterRuntime &&) noexcept;
  // Copy both warps/skeleton before publication; preserve old binding on refusal/exception and
  // the accepted tick fence across Bind. Reference local root rotation is normalized/canonical.
  // Curves/poses/skeleton/world anchors and units must correspond by host assertion.
  bool Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, const RootTranslationWarp &translation,
            const RootRotationWarp &rotation, double clip_seconds = 0,
            math::Vector3 root_translation = {}, math::Quaternion root_rotation = {});
  // Neither Seek nor Bind moves the actor or realigns world orientation. Bootstrap at zero time;
  // the host owns teleport/seek placement and correspondence to the frozen world anchors.
  bool Seek(double clip_seconds);
  bool RetargetTranslation(const runtime::CharacterState &, runtime::SimulationVector world_target);
  // Explicitly replace the rotation target at Time(), using the host's actual unit orientation.
  // Preserves deadline, tick/pose/translation/actor state; earlier seeks are retired. No allocation
  // or immediate orientation mutation. Added angular correction restarts from zero velocity.
  bool RetargetRotation(math::Quaternion world_orientation, math::Quaternion world_target) noexcept;
  // Opt-in correction angular-velocity continuity; the same unit-current/ownership/clock rules.
  bool RetargetRotationContinuous(math::Quaternion world_orientation,
                                  math::Quaternion world_target) noexcept;
  // Update both target windows in one caller-thread transaction, preserving requested correction
  // derivatives. Each original deadline remains; a common deadline is a host binding assertion.
  // Copies bounded source data, never pose/motor history. Allocation exceptions propagate before
  // publication; refusal/exception preserves both bindings and host actor/orientation/history/tick.
  bool RetargetTransform(const runtime::CharacterState &, math::Quaternion world_orientation,
                         runtime::SimulationVector world_target,
                         math::Quaternion world_target_rotation);
  bool BeginTransition(std::span<const JointPose> target,
                       std::span<const JointPose> previous_target, double duration);
  // Unit finite world orientation (norm within1e-5). Stage rotation/stripped target before the
  // existing Tick's final fallible gate; after success only no-throw moves/scalar publication.
  // Refusal/exception preserves actor, orientation, owner/history/clock/tick. Positive ready ticks
  // apply root delta once; holds/zero-time ticks preserve orientation exactly and return identity.
  // Streaming holds consume a tick but freeze pose/clip time, with no catch-up rotation.
  [[nodiscard]] std::optional<OrientedCharacterFrame>
  Tick(runtime::CharacterState &, math::Quaternion &world_orientation,
       std::span<const JointPose> target, double seconds, const runtime::PhysicsWorld &,
       const runtime::CharacterController &, std::uint64_t tick, bool ground_ready = true,
       runtime::SimulationVector external_velocity = {});
  [[nodiscard]] double Time() const noexcept { return owner_.Time(); }
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return owner_.LastTick(); }

private:
  WarpedCharacterRuntime owner_;
  RootRotationWarp rotation_;
  math::Quaternion root_reference_{};
};
} // namespace nexora::animation::integration
