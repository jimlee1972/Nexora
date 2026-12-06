#pragma once

#include "Nexora/Animation/Pose.h"
#include <array>

namespace nexora::animation {
struct RootRotationKey final {
  double seconds{};
  math::Quaternion rotation{};
};

// Owning authored root orientation; no actor mutation or visual-root stripping is implicit.
class NEXORA_ANIMATION_API RootRotationTrack final {
public:
  static constexpr std::size_t MaximumKeys = 4096;
  static constexpr double MaximumCycles = 1000000;
  RootRotationTrack() = default;
  RootRotationTrack(const RootRotationTrack &) = default;
  RootRotationTrack &operator=(const RootRotationTrack &);
  RootRotationTrack(RootRotationTrack &&) noexcept;
  RootRotationTrack &operator=(RootRotationTrack &&) noexcept;
  // Finite duration1e-6..86400;2..4096 strictly increasing keys at exactly zero and duration.
  // Finite rotations with norm>1e-12 are normalized/canonicalized. Refusal or allocation failure
  // preserves the old track. Adjacent keys interpolate on the shortest arc, not a spin count.
  bool Build(double duration, std::span<const RootRotationKey> keys);
  // Uniform decoded joint-zero endpoints from actual compressed frames. One frame is stationary.
  // Synchronous bind-time allocation/decoding, up to MaximumSamples; no pose-storage mutation.
  bool BuildFromPoseStorage(double duration, const AnimationPoseStorage &poses);
  // Local right-multiplied delta: next_orientation=current_orientation*delta. Removes authored
  // initial orientation and composes full cycles in order, including noncommuting rotations.
  // Nonnegative finite monotonic times; nonlooping <=duration, looping <=duration*MaximumCycles.
  // Equal valid times return identity. At most two searches and20 binary-power steps, no
  // allocation. Returns orientation only, without winding, angular velocity, world-axis conversion
  // or motor IO.
  [[nodiscard]] std::optional<math::Quaternion> Delta(double begin, double end,
                                                      bool looping) const noexcept;
  [[nodiscard]] double Duration() const noexcept { return duration_; }
  [[nodiscard]] std::size_t KeyCount() const noexcept { return keys_.size(); }
  // Canonical normalized-key v1 little-endian FNV identity; not signing or serialized NPS1.
  [[nodiscard]] std::uint64_t Fingerprint() const noexcept;

private:
  [[nodiscard]] std::array<double, 4> At(long double seconds) const noexcept;
  double duration_{};
  std::vector<RootRotationKey> keys_;
};
} // namespace nexora::animation
