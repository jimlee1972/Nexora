#pragma once
#include "Nexora/Animation/AdditivePose.h"
#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/Animation/ClipEvents.h"
#include "Nexora/Animation/RootRotationTrack.h"
#include "Nexora/Animation/RootTranslationTrack.h"
#include "Nexora/Animation/SyncGroup.h"
#include "Nexora/AnimationIntegration/Api.h"
#include "Nexora/Runtime/GameplaySimulation.h"
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace nexora::animation::integration {
enum class AuthoredRootSource : std::uint8_t { SeparateTrack, CompressedPoseTranslation };
enum class AuthoredRootRotationSource : std::uint8_t {
  None,
  SeparateTrack,
  CompressedPoseRotation
};
struct AuthoredCharacterClip final {
  std::uint64_t id{};
  double duration{};
  bool looping{};
  AnimationPoseStorage poses;
  std::optional<RootTranslationTrack> root;
  std::optional<ClipEventTrack> events;
  // Default missing separate track stays in place. Compressed extraction requires root=nullopt;
  // the immutable catalog derives its own joint-zero translation track during successful Bind.
  AuthoredRootSource root_source{AuthoredRootSource::SeparateTrack};
  // Optional looping entry markers, copied at Bind. Empty layouts use normalized fallback.
  std::vector<SyncMarker> sync_markers{};
  // None requires no track; SeparateTrack requires an exact-duration owned track.
  // CompressedPoseRotation requires no input track and derives joint-zero keys at Bind.
  std::optional<RootRotationTrack> root_rotation{};
  AuthoredRootRotationSource rotation_source{AuthoredRootRotationSource::None};
};
enum class AuthoredClipSync : std::uint8_t { None, NormalizedPhase, MarkersOrPhase };
struct AuthoredClipCommand final {
  std::uint64_t clip{};
  // Used only on a clip switch or explicit restart. Repeated same-clip commands keep the clock.
  double start_seconds{};
  double transition_seconds{.15};
  bool restart{};
  // On switch/restart only: map the current accepted looping phase into the incoming loop.
  // Requires a bootstrapped looping current clip; validated start_seconds remains a fallback
  // authoring input but is overridden for this entry. No continuous clock/rate synchronization.
  AuthoredClipSync synchronization{AuthoredClipSync::None};
};
struct AuthoredCharacterLayer final {
  AdditivePoseLayer additive;
  double duration{};
  bool looping{};
};
struct AuthoredLayerCommand final {
  std::uint64_t layer{};
  double start_seconds{};
  float weight{1};
  bool restart{};
};
struct AuthoredLayerFrame final {
  std::uint64_t layer{};
  double clip_seconds{};
  float weight{};
  bool completed{};
  friend bool operator==(const AuthoredLayerFrame &, const AuthoredLayerFrame &) = default;
};
struct AuthoredCharacterConfig final {
  double maximum_step_seconds{1};
  std::size_t maximum_events{256};
};
struct AuthoredSyncEntry final {
  std::uint64_t outgoing_clip{};
  double outgoing_seconds{}, incoming_seconds{};
  bool marker_synced{};
  friend bool operator==(const AuthoredSyncEntry &, const AuthoredSyncEntry &) = default;
};
struct AuthoredCharacterFrame final {
  std::uint64_t tick{}, clip{};
  double clip_seconds{};
  CharacterPoseFrame pose;
  // Already applied once through the real motor. pose.root_motion always stays zero.
  runtime::SimulationVector world_root_motion{};
  runtime::CharacterMoveResult movement;
  std::vector<ClipEventOccurrence> events;
  bool switched{}, completed{}, streaming_pending{};
  // Active layers in authored composition order. No layer root/event authority.
  std::vector<AuthoredLayerFrame> layers;
  // Only an accepted explicitly synchronized entry emits this owning diagnostic.
  std::optional<AuthoredSyncEntry> synchronization{};
  // Local-right interval rotation already applied by TickOriented; identity on legacy/hold/zero.
  math::Quaternion root_rotation{};
};

// Explicit gameplay-selected CPU clip owner. Caller-thread only; actor/physics stay host-owned.
// No automatic state conditions, event dispatch callbacks, jobs, I/O, GPU or cooked asset ABI.
class NEXORA_ANIMATION_INTEGRATION_API AuthoredCharacterPlayer final {
public:
  static constexpr std::size_t MaximumClips = 64;
  static constexpr std::size_t MaximumLayers = AdditivePoseMixer::MaximumLayers;
  static constexpr std::size_t MaximumSamples = AnimationPoseStorage::MaximumSamples;
  static constexpr std::size_t MaximumEventKeys = 65536;
  static constexpr std::size_t MaximumSyncMarkers = SyncGroup::MaxMarkers;
  static constexpr std::size_t MaximumSyncMarkerBytes = 64;
  AuthoredCharacterPlayer();
  ~AuthoredCharacterPlayer();
  AuthoredCharacterPlayer(const AuthoredCharacterPlayer &) = delete;
  AuthoredCharacterPlayer &operator=(const AuthoredCharacterPlayer &) = delete;
  AuthoredCharacterPlayer(AuthoredCharacterPlayer &&) noexcept;
  AuthoredCharacterPlayer &operator=(AuthoredCharacterPlayer &&) noexcept;
  // Immutable owned catalog shared by clones; mutable pose/history/clock/motor copied
  // independently.
  [[nodiscard]] std::unique_ptr<AuthoredCharacterPlayer> Clone() const;
  bool Bind(std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind,
            std::span<const AuthoredCharacterClip> clips, AuthoredCharacterConfig config = {},
            math::Vector3 root_translation = {},
            std::span<const AuthoredCharacterLayer> layers = {});
  // Both retain generation and last accepted tick; the next ready Tick must bootstrap at zero time.
  void Reset() noexcept;
  bool Seek(double clip_seconds);
  [[nodiscard]] std::optional<AuthoredCharacterFrame>
  Tick(runtime::CharacterState &state, const AuthoredClipCommand &command, std::uint64_t tick,
       double seconds, double yaw, const runtime::PhysicsWorld &physics,
       const runtime::CharacterController &controller, bool ground_ready = true,
       runtime::SimulationVector external_velocity = {},
       std::span<const AuthoredLayerCommand> layers = {});
  // Explicit rotation authority; strips local root rotation to identity before visual history.
  // Host orientation must be unit. Translation still uses explicit yaw, independently of rotation.
  // Playback style cannot change after bootstrap without Seek/Reset/Bind and a new zero sample.
  [[nodiscard]] std::optional<AuthoredCharacterFrame>
  TickOriented(runtime::CharacterState &state, math::Quaternion &world_orientation,
               const AuthoredClipCommand &command, std::uint64_t tick, double seconds, double yaw,
               const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
               bool ground_ready = true, runtime::SimulationVector external_velocity = {},
               std::span<const AuthoredLayerCommand> layers = {});
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> CurrentClip() const noexcept;
  [[nodiscard]] double CurrentTime() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept;

private:
  [[nodiscard]] std::optional<AuthoredCharacterFrame>
  TickImpl(runtime::CharacterState &, math::Quaternion *, const AuthoredClipCommand &,
           std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &,
           const runtime::CharacterController &, bool ground_ready,
           runtime::SimulationVector external_velocity, std::span<const AuthoredLayerCommand>);
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::animation::integration
