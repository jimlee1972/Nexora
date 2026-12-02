#pragma once
#include "Nexora/TwoD/Assets.h"
#include <map>
#include <memory>
#include <variant>

namespace nexora::twod {
enum class AnimationParameterType : std::uint32_t { Boolean, Integer, Float, Trigger };
using AnimationValue = std::variant<bool, std::int64_t, double>;
struct AnimationParameter final {
  std::uint32_t id{};
  AnimationParameterType type{};
  AnimationValue initial{false};
};
enum class AnimationComparison : std::uint32_t {
  Equal,
  NotEqual,
  Less,
  LessEqual,
  Greater,
  GreaterEqual
};
struct AnimationCondition final {
  std::uint32_t parameter{};
  AnimationComparison comparison{};
  AnimationValue value{false};
};
struct AnimationState final {
  std::uint32_t id{};
  Clip clip;
  double speed{1};
};
struct AnimationTransition final {
  std::uint32_t id{}, from{}, to{}; // from == 0 matches every state.
  std::int32_t priority{};
  // Absolute normalized progress since entering this state; absent means immediate.
  std::optional<double> exitTime{};
  bool requireFinished{};
  std::vector<AnimationCondition> conditions;
};
struct AnimationGraph final {
  AssetId id;
  std::uint32_t entry{};
  std::vector<AnimationState> states;
  std::vector<AnimationParameter> parameters;
  std::vector<AnimationTransition> transitions;
};
struct StateMachineUpdate final {
  std::uint32_t state{}, region{};
  std::optional<AssetId> source{};
  bool finished{};
  std::vector<std::uint32_t> transitions;
  std::vector<std::string> events;
};
[[nodiscard]] NEXORA_2D_API bool ValidateAnimationGraph(const AnimationGraph &) noexcept;
[[nodiscard]] NEXORA_2D_API Bytes EncodeAnimationGraph(const AnimationGraph &);
[[nodiscard]] NEXORA_2D_API std::optional<AnimationGraph>
    DecodeAnimationGraph(std::span<const std::byte>);
// Owning value state. One owner thread, no callbacks. Failed operations leave clocks, parameters,
// triggers and event delivery unchanged. At most 64 state transitions / 65536 frame events per
// tick.
class NEXORA_2D_API AnimationStateMachine final {
public:
  bool Bind(const AnimationGraph &);
  // Same graph/state IDs: preserve normalized phase and compatible parameter values without events.
  bool Rebind(const AnimationGraph &);
  bool Set(std::uint32_t parameter, AnimationValue);
  bool Trigger(std::uint32_t parameter);
  bool ResetTrigger(std::uint32_t parameter);
  [[nodiscard]] std::optional<AnimationValue> Get(std::uint32_t parameter) const;
  void Pause(bool value) noexcept { paused_ = value; }
  bool SetSpeed(double);
  [[nodiscard]] double Speed() const noexcept { return speed_; }
  [[nodiscard]] bool Paused() const noexcept { return paused_; }
  bool RebindClip(const Clip &);
  [[nodiscard]] std::optional<StateMachineUpdate> Advance(double seconds);
  [[nodiscard]] std::optional<StateMachineUpdate> Sample() const;
  [[nodiscard]] Bytes Save() const;
  bool Restore(std::span<const std::byte>);
  [[nodiscard]] const AnimationGraph &Graph() const noexcept {
    static const AnimationGraph empty;
    return graph_ ? *graph_ : empty;
  }

private:
  [[nodiscard]] const AnimationState *Current() const noexcept;
  [[nodiscard]] bool Matches(const AnimationTransition &) const;
  std::shared_ptr<const AnimationGraph> graph_;
  std::map<std::uint32_t, AnimationValue> parameters_;
  std::uint32_t state_{};
  double elapsed_{}, speed_{1};
  bool paused_{};
};
} // namespace nexora::twod
