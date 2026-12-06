#pragma once
#include "Nexora/AnimationIntegration/AuthoredCharacterPlayer.h"
#include <variant>
namespace nexora::runtime {
class World;
}
namespace nexora::animation::integration {
struct CharacterAnimationTrigger final {
  bool pending{};
  friend bool operator==(const CharacterAnimationTrigger &,
                         const CharacterAnimationTrigger &) = default;
};
using CharacterAnimationValue = std::variant<bool, double, std::int64_t, CharacterAnimationTrigger>;
struct CharacterAnimationParameter final {
  std::uint64_t id{};
  CharacterAnimationValue initial{false};
};
enum class CharacterAnimationCompare : std::uint8_t {
  Less,
  LessEqual,
  Equal,
  NotEqual,
  GreaterEqual,
  Greater,
  Triggered
};
struct CharacterAnimationCondition final {
  std::uint64_t parameter{};
  CharacterAnimationCompare comparison{CharacterAnimationCompare::Equal};
  CharacterAnimationValue value{false};
};
struct CharacterAnimationState final {
  std::uint64_t id{}, clip{};
  double start_seconds{};
};
enum class CharacterAnimationTransitionScope : std::uint8_t { State, AnyState };
struct CharacterAnimationTransition final {
  std::uint64_t id{}, from{}, to{};
  std::int32_t priority{};
  std::vector<CharacterAnimationCondition> conditions;
  double blend_seconds{.15}, minimum_state_seconds{};
  bool require_completed{};
  CharacterAnimationTransitionScope scope{CharacterAnimationTransitionScope::State};
  // Unwrapped playback threshold opens once until this state exits. Nonloops clamp at1.
  std::optional<double> exit_normalized_time{};
  // Only applies to AnyState. Legacy local self transitions retain their existing semantics.
  bool allow_any_state_reentry{};
  // Both source/target must loop; AnyState requires every possible source state to loop.
  AuthoredClipSync synchronization{AuthoredClipSync::None};
};
struct CharacterAnimationProgram final {
  std::uint64_t initial_state{};
  std::vector<CharacterAnimationState> states;
  std::vector<CharacterAnimationParameter> parameters;
  std::vector<CharacterAnimationTransition> transitions;
};
struct CharacterAnimationStateFrame final {
  std::uint64_t state{};
  double state_seconds{};
  std::optional<std::uint64_t> transition;
  AuthoredCharacterFrame playback;
};
// One deterministic transition at a ready tick boundary. Numeric IDs/types are compiled at Bind;
// optional entry synchronization compares bounded marker names. No callbacks, graph interpreter,
// Editor object, jobs, I/O or GPU authority.
class NEXORA_ANIMATION_INTEGRATION_API AuthoredCharacterStateMachine final {
public:
  static constexpr std::size_t MaximumStates = 64;
  static constexpr std::size_t MaximumParameters = 64;
  static constexpr std::size_t MaximumTransitions = 256;
  static constexpr std::size_t MaximumConditions = 8;
  static constexpr double MaximumExitNormalizedTime = 1024;
  AuthoredCharacterStateMachine();
  ~AuthoredCharacterStateMachine();
  AuthoredCharacterStateMachine(const AuthoredCharacterStateMachine &) = delete;
  AuthoredCharacterStateMachine &operator=(const AuthoredCharacterStateMachine &) = delete;
  AuthoredCharacterStateMachine(AuthoredCharacterStateMachine &&) noexcept;
  AuthoredCharacterStateMachine &operator=(AuthoredCharacterStateMachine &&) noexcept;
  [[nodiscard]] std::unique_ptr<AuthoredCharacterStateMachine> Clone() const;
  bool Bind(std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
            std::span<const math::Matrix4> inverse_bind,
            std::span<const AuthoredCharacterClip> clips, const CharacterAnimationProgram &program,
            AuthoredCharacterConfig config = {}, math::Vector3 root_translation = {},
            std::span<const AuthoredCharacterLayer> layers = {});
  // Restores authored defaults/initial state, clears triggers/history, preserves generation/ticks.
  void Reset() noexcept;
  bool SetBool(std::uint64_t parameter, bool value) noexcept;
  bool SetFloat(std::uint64_t parameter, double value) noexcept;
  bool SetInteger(std::uint64_t parameter, std::int64_t value) noexcept;
  bool FireTrigger(std::uint64_t parameter) noexcept;
  bool ResetTrigger(std::uint64_t parameter) noexcept;
  [[nodiscard]] std::optional<bool> GetBool(std::uint64_t parameter) const noexcept;
  [[nodiscard]] std::optional<double> GetFloat(std::uint64_t parameter) const noexcept;
  [[nodiscard]] std::optional<std::int64_t> GetInteger(std::uint64_t parameter) const noexcept;
  [[nodiscard]] std::optional<bool> TriggerPending(std::uint64_t parameter) const noexcept;
  [[nodiscard]] std::optional<CharacterAnimationStateFrame>
  Tick(runtime::CharacterState &state, std::uint64_t tick, double seconds, double yaw,
       const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
       bool ground_ready = true, runtime::SimulationVector external_velocity = {},
       std::span<const AuthoredLayerCommand> layers = {});
  // Same typed decisions, with explicit host-owned orientation and oriented player authority.
  // State/triggers/actor/orientation publish together after the full playback tick succeeds.
  [[nodiscard]] std::optional<CharacterAnimationStateFrame>
  TickOriented(runtime::CharacterState &state, math::Quaternion &world_orientation,
               std::uint64_t tick, double seconds, double yaw, const runtime::PhysicsWorld &physics,
               const runtime::CharacterController &controller, bool ground_ready = true,
               runtime::SimulationVector external_velocity = {},
               std::span<const AuthoredLayerCommand> layers = {});
  // Oriented playback plus one root Entity transform as a caller-thread transaction.
  // Preserves destination scale; World publication is the final fallible gate.
  [[nodiscard]] std::optional<CharacterAnimationStateFrame>
  TickWorld(runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
            math::Quaternion &world_orientation, std::uint64_t tick, double seconds, double yaw,
            const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
            bool ground_ready = true, runtime::SimulationVector external_velocity = {},
            std::span<const AuthoredLayerCommand> layers = {});
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> CurrentState() const noexcept;
  [[nodiscard]] double StateSeconds() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept;

private:
  [[nodiscard]] std::optional<CharacterAnimationStateFrame>
  TickImpl(runtime::CharacterState &, math::Quaternion *, std::uint64_t tick, double seconds,
           double yaw, const runtime::PhysicsWorld &, const runtime::CharacterController &,
           bool ground_ready, runtime::SimulationVector external_velocity,
           std::span<const AuthoredLayerCommand>, runtime::World *world = nullptr,
           std::uint64_t root_entity = 0);
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::animation::integration
