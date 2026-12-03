#pragma once

#include "Nexora/Animation/RootTranslationTrack.h"

namespace nexora::animation {

// Optional stateless translation warp; owns its curve and a frozen world target/window.
// Does not move a character or bypass motor/collision authority.
class NEXORA_ANIMATION_API RootTranslationWarp final {
public:
  // Yaw is a fixed clip-to-world rotation around +Y in radians. The world positions are
  // expected at the two window endpoints; failure preserves the previous binding.
  bool Bind(const RootTranslationTrack &track, double window_begin, double window_end, bool looping,
            math::Vector3 world_start, math::Vector3 world_target, double yaw);
  [[nodiscard]] std::optional<math::Vector3> Displacement(double begin, double end) const;

private:
  [[nodiscard]] double Weight(double seconds) const noexcept;
  [[nodiscard]] std::array<double, 3> Rotate(math::Vector3 value) const noexcept;
  RootTranslationTrack track_;
  std::array<double, 3> correction_{};
  double begin_{}, end_{}, cosine_{1}, sine_{};
  bool looping_{}, bound_{};
};

} // namespace nexora::animation
