#pragma once
#include "Nexora/MotionMatching/MotionMatching.h"

namespace nexora::animation {
struct MotionFeatureLayout final {
  // Joint zero first; unique skeleton indices. Features use in-place global joint positions.
  std::vector<std::uint32_t> joints{0};
  // Strictly increasing future seconds. Root offsets clamp for nonloops and unwrap for loops.
  std::vector<float> trajectory_seconds{.2F, .4F, .6F};
  float derivative_seconds{1.F / 60};
};
struct MotionFeatureBakeLimits final {
  std::size_t maximum_samples{PoseDatabase::MaximumSamples};
  // Two complete pose/global-joint evaluations per output sample; excludes Bind/DB overhead.
  std::size_t maximum_joint_evaluations{2097152};
};
struct MotionFeaturePacketLimits final {
  std::size_t maximum_bytes{67108864};
  std::size_t maximum_samples{PoseDatabase::MaximumSamples};
};

// Allocating caller-thread CPU preparation. Owns output and copied rig/source metadata, no
// borrowing.
class NEXORA_MOTION_MATCHING_API MotionFeatureBaker final {
public:
  static constexpr std::size_t MaximumClips = 32;
  static constexpr std::size_t MaximumJoints = 32;
  static constexpr std::size_t MaximumHorizons = 16;
  static constexpr std::size_t MaximumJointEvaluations = 8388608;
  static constexpr std::size_t MaximumPacketBytes = 67108864;
  MotionFeatureBaker();
  ~MotionFeatureBaker();
  MotionFeatureBaker(const MotionFeatureBaker &) = delete;
  MotionFeatureBaker &operator=(const MotionFeatureBaker &) = delete;
  MotionFeatureBaker(MotionFeatureBaker &&) noexcept;
  MotionFeatureBaker &operator=(MotionFeatureBaker &&) noexcept;
  // Default empty tags means zero; otherwise one tag mask per input clip in the same order.
  // Failure/exception preserves previous layout/schema/samples and their borrowed views.
  bool Build(std::span<const std::int32_t> parents, std::span<const MotionMatchingClip> clips,
             MotionFeatureLayout layout, PoseSearchSchema schema,
             std::span<const std::uint64_t> clip_tags = {}, MotionFeatureBakeLimits limits = {});
  [[nodiscard]] std::span<const PoseSample> Samples() const noexcept;
  [[nodiscard]] const PoseSearchSchema *Schema() const noexcept;
  [[nodiscard]] const MotionFeatureLayout *Layout() const noexcept;
  [[nodiscard]] std::uint64_t Fingerprint() const noexcept;
  [[nodiscard]] std::size_t JointEvaluations() const noexcept;
  // NXMF1 owns rig/source compatibility metadata and the canonical table; no clip payloads.
  // Failed decode preserves all previous state/views. Loaded data reports zero bake work.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  Encode(MotionFeaturePacketLimits limits = {}) const;
  bool Load(std::span<const std::uint8_t> bytes, MotionFeaturePacketLimits limits = {});
  [[nodiscard]] bool IsLoaded() const noexcept;
  [[nodiscard]] bool MatchesSources(std::span<const std::int32_t> parents,
                                    std::span<const MotionMatchingClip> clips) const noexcept;
  // Selected joints in Layout order and the same axes at both times. Each root origin is removed
  // independently; trajectory points already describe root-relative offsets at Layout horizons.
  // The host owns orientation, horizon/version semantics and actual observation cadence.
  [[nodiscard]] std::optional<std::vector<float>>
  ExtractQueryFeatures(std::span<const FeaturePoint> positions,
                       std::span<const FeaturePoint> previous_positions, float seconds,
                       std::span<const FeaturePoint> trajectory) const;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::animation
