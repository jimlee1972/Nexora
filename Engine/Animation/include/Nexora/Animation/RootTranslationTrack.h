#pragma once

#include "Nexora/Animation/Pose.h"

#include <array>
#include <cstddef>

namespace nexora::animation {

struct RootTranslationKey final {
  double seconds{};
  math::Vector3 translation{};
};

// Caller-owned authored clip-space translation, independent of visual pose blending.
class NEXORA_ANIMATION_API RootTranslationTrack final {
public:
  static constexpr std::size_t MaximumKeys = 4096;
  static constexpr double MaximumCycles = 1000000;
  // Require keys at exactly zero and duration, strictly ordered. Failure preserves the track.
  bool Build(double duration, std::span<const RootTranslationKey> keys);
  // Extract joint-zero translation from uniform compressed frames, including both endpoints.
  // A single frame produces a stationary two-key track. Failure preserves the old track.
  // Bind-time CPU work may allocate/decode all admitted samples; this does not mutate the poses.
  bool BuildFromPoseStorage(double duration, const AnimationPoseStorage &poses);
  // Nonnegative, monotonic unwrapped times. Looping permits up to MaximumCycles;
  // nonlooping requires both endpoints inside the clip. Equal endpoints yield zero.
  // Output is displacement, not absolute position; caller owns orientation/motor authority.
  [[nodiscard]] std::optional<math::Vector3> Displacement(double begin, double end,
                                                          bool looping) const;
  [[nodiscard]] double Duration() const noexcept { return keys_.empty() ? 0 : duration_; }
  [[nodiscard]] std::size_t KeyCount() const noexcept { return keys_.size(); }
  // Canonical v1 little-endian FNV-1a identity of duration/keys; source compatibility, not signing.
  [[nodiscard]] std::uint64_t Fingerprint() const noexcept;

private:
  [[nodiscard]] std::array<long double, 3> At(long double seconds) const;
  double duration_{};
  std::vector<RootTranslationKey> keys_;
};

} // namespace nexora::animation
