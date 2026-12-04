#pragma once
#include "Nexora/AI/AI.h"
#include <cmath>

namespace nexora::ai::detail {
inline bool ValidPolicyActions(std::span<const AIAction> actions) {
  const auto finite = [](Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  };
  for (const auto &action : actions) {
    const auto &intent = action.character;
    if (!finite(intent.desired_move_direction) || !finite(intent.desired_facing) ||
        !std::isfinite(intent.desired_speed) || intent.desired_speed < 0 ||
        intent.movement_mode > CharacterMovementMode::Disabled)
      return false;
  }
  return true;
}
} // namespace nexora::ai::detail
