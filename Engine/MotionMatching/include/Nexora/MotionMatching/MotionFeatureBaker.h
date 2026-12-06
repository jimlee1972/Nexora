#pragma once
#include "Nexora/MotionMatching/MotionMatching.h"

namespace nexora::animation {
struct MotionFeatureLayout final {
  // Joint zero first; unique skeleton indices. Features use in-place global joint positions.
  std::vector<std::uint32_t> joints{0};
  // Strictly increasing future seconds. Root offsets clamp for nonloops and unwrap for loops.
  std::vector<float> trajectory_seconds{.2F, .4F, .6F};
  float derivative_seconds{1.F / 60};
  // Neutralize validated root rotation before hierarchical feature positions/velocities.
  // Explicit NXMF format2/flags1; default false retains exact legacy format1 output.
  bool strip_root_rotation{};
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
  // NXMF v1 (authored root) / v2 (neutral root) owns rig/source metadata and the canonical table.
  // No clip payloads. Legacy default v1 bytes remain unchanged; old readers reject v2.
  // Failed decode preserves all previous state/views. Loaded data reports zero bake work.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  Encode(MotionFeaturePacketLimits limits = {}) const;
  bool Load(std::span<const std::uint8_t> bytes, MotionFeaturePacketLimits limits = {});
  [[nodiscard]] bool IsLoaded() const noexcept;
  [[nodiscard]] bool MatchesSources(std::span<const std::int32_t> parents,
                                    std::span<const MotionMatchingClip> clips) const noexcept;
  // Selected joints in Layout order and the same axes at both times. Each root origin is removed
  // independently; trajectory points already describe root-relative offsets at Layout horizons.
  // Positions must already use the bound root basis; this raw point API cannot rotate a pose.
  // The host owns horizon/version semantics and actual observation cadence.
  [[nodiscard]] std::optional<std::vector<float>>
  ExtractQueryFeatures(std::span<const FeaturePoint> positions,
                       std::span<const FeaturePoint> previous_positions, float seconds,
                       std::span<const FeaturePoint> trajectory) const;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};

struct MotionFeatureObservation final {
  std::uint64_t generation{}, tick{};
  std::uint32_t schema_version{};
  std::vector<float> features;
  // Borrows this frame's features, not the observer; keep the frame alive through query use.
  [[nodiscard]] PoseQuery Query(std::uint64_t required_tags = 0,
                                std::uint64_t forbidden_tags = 0) const noexcept {
    return {schema_version, features, required_tags, forbidden_tags};
  }
};

// Caller-thread live pose query producer. No actor, clip payload, source table or observer
// borrowing.
class NEXORA_MOTION_MATCHING_API MotionFeatureObserver final {
public:
  MotionFeatureObserver();
  ~MotionFeatureObserver();
  MotionFeatureObserver(const MotionFeatureObserver &) = delete;
  MotionFeatureObserver &operator=(const MotionFeatureObserver &) = delete;
  MotionFeatureObserver(MotionFeatureObserver &&) = delete;
  MotionFeatureObserver &operator=(MotionFeatureObserver &&) = delete;
  // Independent owning history/tick snapshot for composition with fallible actor/motor work.
  [[nodiscard]] std::unique_ptr<MotionFeatureObserver> Clone() const;
  // Source-matched layout/rig/schema admission, strictly newer nonzero generation. Copies metadata.
  // Failure/exception preserves binding, observation history and accepted capture tick identity.
  bool Bind(std::uint64_t generation, std::span<const std::int32_t> parents,
            std::span<const MotionMatchingClip> clips, const MotionFeatureBaker &features);
  // Drop observation baseline, retaining binding and accepted tick fence. Bootstrap again at0s.
  void ResetHistory() noexcept;
  // First capture after Bind/Reset requires0s; later intervals are0 or[1e-6,1]s.
  // Zero-time capture emits zero velocity and replaces the baseline for the next positive interval.
  // Local poses share model axes; desired root-relative offsets correspond to Layout horizons.
  // A root-neutral layout validates the raw root quaternion before setting only its rotation to
  // identity for feature evaluation. Root translation/scale and every other component still
  // validate.
  [[nodiscard]] std::optional<MotionFeatureObservation>
  Observe(std::span<const JointPose> local_poses, std::span<const FeaturePoint> trajectory,
          std::uint64_t tick, double seconds);
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] const MotionFeatureLayout *Layout() const noexcept;
  [[nodiscard]] bool HasObservation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
  std::optional<std::uint64_t> last_tick_;
};
} // namespace nexora::animation
