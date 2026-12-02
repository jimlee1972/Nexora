#pragma once

#include "Nexora/Animation/InertialBlend.h"

namespace nexora::animation {

struct CharacterPoseFrame final {
  std::uint64_t skeleton{};
  std::vector<JointPose> joints;
  std::vector<std::array<float, 16>> skinning_matrices;
  // Explicit caller-authored world displacement; apply once through the character motor.
  math::Vector3 root_motion{};
};

// CPU character consumer; does not link Runtime, own a motor, or dispatch GPU work.
class NEXORA_ANIMATION_API CharacterPoseRuntime final {
public:
  bool Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, math::Vector3 root_translation = {});
  // Targets describe the same two sample times as the visible history. Empty previous_target
  // explicitly selects zero residual velocity. Interruptions always start at the visible pose.
  bool BeginTransition(std::uint64_t skeleton, std::span<const JointPose> target,
                       std::span<const JointPose> previous_target, double duration);
  [[nodiscard]] std::optional<CharacterPoseFrame> Update(std::uint64_t skeleton,
                                                         std::span<const JointPose> target,
                                                         double seconds,
                                                         math::Vector3 root_motion = {});
  // Teleport, seek, skeleton replacement or reactivation: drop correction/history and suppress
  // displacement on the first subsequent sample. Bind also performs this reset.
  void ResetHistory() noexcept;
  [[nodiscard]] bool Active() const noexcept { return blend_.Active(); }
  [[nodiscard]] bool HasVelocityHistory() const noexcept { return history_seconds_ > 0; }

private:
  [[nodiscard]] std::optional<std::vector<JointPose>>
  Prepare(std::span<const JointPose> poses) const;
  std::uint64_t skeleton_{};
  std::vector<std::int32_t> parents_;
  std::vector<math::Matrix4> inverse_bind_;
  math::Vector3 root_translation_{};
  InertialPoseBlend blend_;
  std::vector<JointPose> visible_, previous_visible_;
  double history_seconds_{};
};

} // namespace nexora::animation
