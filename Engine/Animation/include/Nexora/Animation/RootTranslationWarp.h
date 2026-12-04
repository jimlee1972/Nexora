#pragma once

#include "Nexora/Animation/RootTranslationTrack.h"

namespace nexora::animation {

// Optional interval-sampled translation warp; owns its curve and explicit target/window.
// Does not move a character or bypass motor/collision authority.
class NEXORA_ANIMATION_API RootTranslationWarp final {
public:
  // Yaw is a fixed clip-to-world rotation around +Y in radians. The world positions are
  // expected at the two window endpoints; failure preserves the previous binding.
  bool Bind(const RootTranslationTrack &track, double window_begin, double window_end, bool looping,
            math::Vector3 world_start, math::Vector3 world_target, double yaw);
  // Explicitly rebase the remaining window from actual world position to a new target. Preserves
  // requested correction velocity and the original deadline/yaw; never moves a character. Double
  // anchors avoid narrowing world placement. Rejects before the latest window start or at/after
  // its deadline. Successful retargeting retires earlier sampling/seek times; Bind restores them.
  bool Retarget(double seconds, std::array<double, 3> world_start,
                std::array<double, 3> world_target);
  [[nodiscard]] std::optional<math::Vector3> Displacement(double begin, double end) const;

private:
  [[nodiscard]] std::array<double, 2> Weights(double seconds) const noexcept;
  [[nodiscard]] std::array<double, 3> Rotate(math::Vector3 value) const noexcept;
  RootTranslationTrack track_;
  std::array<double, 3> correction_{}, tangent_{};
  double begin_{}, end_{}, minimum_time_{}, cosine_{1}, sine_{};
  bool looping_{}, bound_{};
};

} // namespace nexora::animation
