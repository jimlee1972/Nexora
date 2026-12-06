#pragma once
#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/Animation/ClipEvents.h"
#include "Nexora/Animation/RootRotationTrack.h"
#include "Nexora/Animation/RootTranslationTrack.h"
#include "Nexora/MotionMatching/Api.h"
#include "Nexora/PoseSearch/PoseSearch.h"
#include <memory>

namespace nexora::animation {
class MotionFeatureBaker;
struct MotionMatchingClip final {
  std::uint64_t id{};
  AnimationPoseStorage poses;
  RootTranslationTrack root_translation;
  bool looping{true};
  std::optional<ClipEventTrack> events;
};
struct MotionMatchingConfig final {
  double search_interval_seconds{1.0 / 30.0};
  double minimum_hold_seconds{0.15};
  double minimum_cost_improvement{0.05};
  double continuation_window_seconds{0.1};
  double transition_seconds{0.15};
  double maximum_step_seconds{1};
  std::size_t maximum_events_per_update{256};
  // Explicitly extract selected incoming root rotation from copied compressed poses.
  // Use UpdateOriented/TickOriented; the legacy translation-only entry points refuse this mode.
  bool extract_root_rotation{};
};
struct MotionMatchingFrame final {
  std::uint64_t tick{}, generation{}, database_fingerprint{}, clip{};
  double clip_time{}, feature_sample_time{}, squared_distance{};
  bool searched{}, switched{};
  CharacterPoseFrame pose;
  // Independent clip-space delta. Convert axes/yaw and apply once through gameplay's motor.
  // The pose's root_motion is always zero; pose sampling/selection never moves an actor.
  math::Vector3 clip_displacement{};
  // Authored interval data only; host gameplay owns dispatch and consumption identity.
  std::vector<ClipEventOccurrence> events;
  // Selected clip-local right delta; visual root rotation is identity in oriented mode.
  // The pure runtime returns metadata only; an oriented character consumer applies it once.
  math::Quaternion root_rotation{};
};
// Single-caller synchronous owner; optional composition above Foundation-only Animation/PoseSearch.
class NEXORA_MOTION_MATCHING_API MotionMatchingRuntime final {
public:
  MotionMatchingRuntime();
  ~MotionMatchingRuntime();
  MotionMatchingRuntime(const MotionMatchingRuntime &) = delete;
  MotionMatchingRuntime &operator=(const MotionMatchingRuntime &) = delete;
  // Independent playback/history/tick snapshot sharing only immutable bound assets.
  // Allocation failure leaves the original unchanged; no actor or external storage is borrowed.
  [[nodiscard]] std::unique_ptr<MotionMatchingRuntime> Clone() const;
  // Copies all assets. Strictly newer nonzero generation; failure preserves live playback.
  bool Bind(std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
            PoseSearchSchema schema, std::span<const PoseSample> samples,
            MotionMatchingConfig config = {}, math::Vector3 root_translation = {});
  // Admit an owned baked/loaded table only with matching rig, pose bytes and root curves.
  bool BindBaked(std::uint64_t generation, std::uint64_t skeleton,
                 std::span<const std::int32_t> parents, std::span<const math::Matrix4> inverse_bind,
                 std::span<const MotionMatchingClip> clips, const MotionFeatureBaker &features,
                 MotionMatchingConfig config = {}, math::Vector3 root_translation = {});
  // First sample after Bind/Reset requires seconds==0. Accepted ticks strictly increase,
  // including across Reset/Bind; failure never consumes a tick or advances playback/history.
  [[nodiscard]] std::optional<MotionMatchingFrame> Update(const PoseQuery &query,
                                                          std::uint64_t tick, double seconds);
  [[nodiscard]] std::optional<MotionMatchingFrame>
  UpdateOriented(const PoseQuery &query, std::uint64_t tick, double seconds);
  [[nodiscard]] bool RootRotationEnabled() const noexcept;
  void Reset() noexcept;
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> CurrentClip() const noexcept;
  [[nodiscard]] double CurrentTime() const noexcept;

private:
  [[nodiscard]] std::optional<MotionMatchingFrame>
  UpdateImpl(const PoseQuery &query, std::uint64_t tick, double seconds, bool oriented);
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::animation
