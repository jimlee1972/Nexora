#pragma once

#include "Nexora/Animation/RootRotationTrack.h"

namespace nexora::animation {
// Frozen, caller-sampled target orientation correction. No actor or visible-pose mutation.
class NEXORA_ANIMATION_API RootRotationWarp final {
public:
  RootRotationWarp() = default;
  RootRotationWarp(const RootRotationWarp &) = default;
  RootRotationWarp &operator=(const RootRotationWarp &) = default;
  RootRotationWarp(RootRotationWarp &&) noexcept = default;
  RootRotationWarp &operator=(RootRotationWarp &&) noexcept = default;
  // Own the track and a positive-length window in its admitted unwrapped clock domain. The world
  // orientations describe that window's endpoints; finite norm>1e-12, normalized in double.
  // Validate before copying. Invalid input/allocation failure preserves the entire old binding.
  bool Bind(const RootRotationTrack &, double window_begin, double window_end, bool looping,
            math::Quaternion world_start, math::Quaternion world_target);
  // Rebase the remaining window from actual world orientation to a copied target. No allocation,
  // actor mutation or immediate turn; preserve the original deadline/source. Reject before the
  // latest window start or at/after the deadline; successful calls retire earlier sample times.
  // C0 orientation continuity only: the new added correction velocity starts at zero. Host owns
  // angular velocity/speed policy and correspondence of world_start to seconds.
  bool Retarget(double seconds, math::Quaternion world_start,
                math::Quaternion world_target) noexcept;
  // Opt-in Lie-Hermite correction: retain its body angular velocity at seconds and use zero
  // correction velocity at the original deadline. No allocation/source copy; same clock/domain/
  // refusal rules as Retarget. Source-key velocity discontinuities and host speed policy remain.
  // Bind and ordinary Retarget discard the inherited tangent and retain their C0 behavior.
  bool RetargetContinuous(double seconds, math::Quaternion world_start,
                          math::Quaternion world_target) noexcept;
  // Local right-multiplied unit delta, equal valid times identity; inherits track clock bounds.
  // Bind/C0 correction uses smoothstep; continuous rebasing retains a Lie-Hermite start tangent.
  // All corrections reach zero added angular velocity at the deadline.
  // Intervals wholly before/after the window return the exact original track delta, without
  // replaying correction. Two source samples/at most40 binary-power steps; noexcept/no allocation.
  // Host owns current orientation, once-only apply, visible root stripping and collision policy.
  [[nodiscard]] std::optional<math::Quaternion> Delta(double begin, double end) const noexcept;
  [[nodiscard]] double WindowBegin() const noexcept { return track_.Duration() ? begin_ : 0; }
  [[nodiscard]] double WindowEnd() const noexcept { return track_.Duration() ? end_ : 0; }
  [[nodiscard]] double MinimumTime() const noexcept {
    return track_.Duration() ? minimum_time_ : 0;
  }
  // Source curve identity only; excludes window and target orientations, not a binding identity.
  [[nodiscard]] std::uint64_t SourceFingerprint() const noexcept { return track_.Fingerprint(); }

private:
  [[nodiscard]] std::optional<std::array<double, 4>> Path(double seconds) const noexcept;
  RootRotationTrack track_;
  std::array<double, 3> axis_{1, 0, 0};
  std::array<double, 3> tangent_{};
  double angle_{}, begin_{}, end_{}, minimum_time_{};
  bool looping_{};
};
} // namespace nexora::animation
