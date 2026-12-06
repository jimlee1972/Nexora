#include "Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h"
#include "Nexora/Runtime/Runtime.h"
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>
namespace nexora::animation::integration {
namespace {
bool UnitOrientation(math::Quaternion q) noexcept {
  return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w) &&
         std::abs(std::hypot(std::hypot(double(q.x), double(q.y)),
                             std::hypot(double(q.z), double(q.w))) -
                  1) <= 1e-5;
}
using Value = CharacterAnimationValue;
using Compare = CharacterAnimationCompare;
using Scope = CharacterAnimationTransitionScope;
struct Condition final {
  std::size_t parameter{};
  Compare comparison{};
  Value value;
};
struct Transition final {
  std::uint64_t id{};
  std::size_t from{}, to{};
  std::int32_t priority{};
  std::vector<Condition> conditions;
  double blend{}, minimum_seconds{};
  bool completed{};
  bool any{}, reentry{};
  std::optional<double> exit_normalized_time;
  AuthoredClipSync synchronization{AuthoredClipSync::None};
};
struct StateTiming final {
  double duration{};
  bool looping{};
};
struct Program final {
  std::size_t initial{};
  std::vector<CharacterAnimationState> states;
  std::vector<StateTiming> timing;
  std::vector<CharacterAnimationParameter> parameters;
  std::vector<Transition> transitions;
  std::optional<std::size_t> Parameter(std::uint64_t id) const noexcept {
    const auto found =
        std::ranges::lower_bound(parameters, id, {}, &CharacterAnimationParameter::id);
    return found == parameters.end() || found->id != id
               ? std::nullopt
               : std::optional{std::size_t(found - parameters.begin())};
  }
};
bool ExitReached(const Program &program, const Transition &edge, std::size_t state,
                 std::uint32_t cycles, double phase) {
  if (!edge.exit_normalized_time)
    return true;
  const auto &timing = program.timing[state];
  if (!timing.looping)
    return *edge.exit_normalized_time <= 1 && phase >= *edge.exit_normalized_time * timing.duration;
  const double whole = std::floor(*edge.exit_normalized_time);
  if (cycles != whole)
    return cycles > whole;
  // Compare the actual accepted playback phase, not a separately rounded elapsed-time sum.
  // Saturated cycle counts still distinguish every admitted exit threshold through1024 loops.
  return phase >= (*edge.exit_normalized_time - whole) * timing.duration;
}
bool Valid(Value &value) {
  if (value.valueless_by_exception())
    return false;
  if (auto number = std::get_if<double>(&value)) {
    if (!std::isfinite(*number))
      return false;
    if (*number == 0)
      *number = 0;
  }
  const auto *trigger = std::get_if<CharacterAnimationTrigger>(&value);
  return !trigger || !trigger->pending;
}
template <class T> bool CompareValue(T actual, T expected, Compare comparison) {
  switch (comparison) {
  case Compare::Less:
    return actual < expected;
  case Compare::LessEqual:
    return actual <= expected;
  case Compare::Equal:
    return actual == expected;
  case Compare::NotEqual:
    return actual != expected;
  case Compare::GreaterEqual:
    return actual >= expected;
  case Compare::Greater:
    return actual > expected;
  default:
    return false;
  }
}
bool Matches(const Condition &condition, const std::vector<Value> &values) {
  const auto &value = values[condition.parameter];
  if (const auto *trigger = std::get_if<CharacterAnimationTrigger>(&value))
    return trigger->pending;
  if (const auto *boolean = std::get_if<bool>(&value))
    return CompareValue(*boolean, std::get<bool>(condition.value), condition.comparison);
  if (const auto *number = std::get_if<double>(&value))
    return CompareValue(*number, std::get<double>(condition.value), condition.comparison);
  return CompareValue(std::get<std::int64_t>(value), std::get<std::int64_t>(condition.value),
                      condition.comparison);
}
template <class T>
std::optional<T> Get(const Program &program, const std::vector<Value> &values,
                     std::uint64_t id) noexcept {
  const auto index = program.Parameter(id);
  if (!index)
    return std::nullopt;
  const auto *value = std::get_if<T>(&values[*index]);
  return value ? std::optional{*value} : std::nullopt;
}
template <class T>
bool Set(const Program &program, std::vector<Value> &values, std::uint64_t id, T value) noexcept {
  const auto index = program.Parameter(id);
  if (!index)
    return false;
  auto *existing = std::get_if<T>(&values[*index]);
  if (!existing)
    return false;
  *existing = value;
  return true;
}
static_assert(std::is_nothrow_move_constructible_v<CharacterAnimationStateFrame>);
static_assert(std::is_nothrow_move_constructible_v<std::optional<CharacterAnimationStateFrame>>);
static_assert(std::is_nothrow_copy_assignable_v<Value>);
static_assert(std::is_nothrow_copy_assignable_v<runtime::CharacterState>);
static_assert(std::is_nothrow_copy_assignable_v<math::Quaternion>);
} // namespace
struct AuthoredCharacterStateMachine::Implementation final {
  std::shared_ptr<const Program> program;
  std::unique_ptr<AuthoredCharacterPlayer> player;
  std::vector<Value> values;
  std::size_t state{};
  double seconds{};
  std::uint32_t cycles{};
  bool visible{}, completed{};
  Implementation() = default;
  Implementation(const Implementation &other)
      : program(other.program), player(other.player->Clone()), values(other.values),
        state(other.state), seconds(other.seconds), cycles(other.cycles), visible(other.visible),
        completed(other.completed) {}
};
AuthoredCharacterStateMachine::AuthoredCharacterStateMachine() = default;
AuthoredCharacterStateMachine::~AuthoredCharacterStateMachine() = default;
AuthoredCharacterStateMachine::AuthoredCharacterStateMachine(
    AuthoredCharacterStateMachine &&) noexcept = default;
AuthoredCharacterStateMachine &
AuthoredCharacterStateMachine::operator=(AuthoredCharacterStateMachine &&) noexcept = default;
std::unique_ptr<AuthoredCharacterStateMachine> AuthoredCharacterStateMachine::Clone() const {
  auto result = std::make_unique<AuthoredCharacterStateMachine>();
  if (implementation_)
    result->implementation_ = std::make_unique<Implementation>(*implementation_);
  return result;
}
bool AuthoredCharacterStateMachine::Bind(
    std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
    std::span<const math::Matrix4> inverse_bind, std::span<const AuthoredCharacterClip> clips,
    const CharacterAnimationProgram &input, AuthoredCharacterConfig config,
    math::Vector3 root_translation, std::span<const AuthoredCharacterLayer> layers) {
  if (!generation || generation <= Generation() || input.states.empty() ||
      input.states.size() > MaximumStates || input.parameters.size() > MaximumParameters ||
      input.transitions.size() > MaximumTransitions)
    return false;
  auto program = std::make_shared<Program>();
  program->states = input.states;
  program->parameters = input.parameters;
  std::ranges::sort(program->states, {}, &CharacterAnimationState::id);
  std::ranges::sort(program->parameters, {}, &CharacterAnimationParameter::id);
  if (std::ranges::adjacent_find(program->states, {}, &CharacterAnimationState::id) !=
          program->states.end() ||
      std::ranges::adjacent_find(program->parameters, {}, &CharacterAnimationParameter::id) !=
          program->parameters.end())
    return false;
  auto state_index = [&](std::uint64_t id) -> std::optional<std::size_t> {
    const auto found =
        std::ranges::lower_bound(program->states, id, {}, &CharacterAnimationState::id);
    return found == program->states.end() || found->id != id
               ? std::nullopt
               : std::optional{std::size_t(found - program->states.begin())};
  };
  const auto initial = state_index(input.initial_state);
  if (!initial)
    return false;
  program->initial = *initial;
  auto clip_for = [&](std::uint64_t id) {
    return std::ranges::find(clips, id, &AuthoredCharacterClip::id);
  };
  for (const auto &state : program->states) {
    const auto clip = clip_for(state.clip);
    if (!state.id || clip == clips.end() || !std::isfinite(state.start_seconds) ||
        state.start_seconds < 0 ||
        (clip->looping ? state.start_seconds >= clip->duration
                       : state.start_seconds > clip->duration))
      return false;
    program->timing.push_back({clip->duration, clip->looping});
  }
  for (auto &parameter : program->parameters)
    if (!parameter.id || !Valid(parameter.initial))
      return false;
  for (const auto &edge : input.transitions) {
    const auto from = state_index(edge.from), to = state_index(edge.to);
    const bool any = edge.scope == Scope::AnyState;
    if (!edge.id || !to || edge.scope > Scope::AnyState ||
        (any ? edge.from != 0 : !from || edge.allow_any_state_reentry) ||
        edge.conditions.size() > MaximumConditions || !std::isfinite(edge.blend_seconds) ||
        edge.blend_seconds < 0 || edge.blend_seconds > 60 ||
        !std::isfinite(edge.minimum_state_seconds) || edge.minimum_state_seconds < 0 ||
        edge.minimum_state_seconds > 86400 ||
        (!any && edge.require_completed && program->timing[*from].looping) ||
        (edge.exit_normalized_time &&
         (!std::isfinite(*edge.exit_normalized_time) || *edge.exit_normalized_time < 0 ||
          *edge.exit_normalized_time > MaximumExitNormalizedTime ||
          (!any && !program->timing[*from].looping && *edge.exit_normalized_time > 1))))
      return false;
    if (edge.synchronization > AuthoredClipSync::MarkersOrPhase ||
        (edge.synchronization != AuthoredClipSync::None &&
         (!program->timing[*to].looping ||
          (any ? std::ranges::any_of(program->timing, [](const auto &t) { return !t.looping; })
               : !program->timing[*from].looping))))
      return false;
    Transition transition{edge.id,
                          from.value_or(0),
                          *to,
                          edge.priority,
                          {},
                          edge.blend_seconds,
                          edge.minimum_state_seconds,
                          edge.require_completed,
                          any,
                          edge.allow_any_state_reentry,
                          edge.exit_normalized_time,
                          edge.synchronization};
    for (const auto &test : edge.conditions) {
      const auto parameter = program->Parameter(test.parameter);
      auto value = test.value;
      if (!parameter || test.comparison > Compare::Triggered || !Valid(value) ||
          value.index() != program->parameters[*parameter].initial.index())
        return false;
      const bool trigger = std::holds_alternative<CharacterAnimationTrigger>(value);
      if (trigger != (test.comparison == Compare::Triggered) ||
          (std::holds_alternative<bool>(value) && test.comparison != Compare::Equal &&
           test.comparison != Compare::NotEqual))
        return false;
      transition.conditions.push_back({*parameter, test.comparison, std::move(value)});
    }
    program->transitions.push_back(std::move(transition));
  }
  std::vector<std::uint64_t> ids;
  ids.reserve(program->transitions.size());
  for (const auto &edge : program->transitions)
    ids.push_back(edge.id);
  std::ranges::sort(ids);
  if (std::ranges::adjacent_find(ids) != ids.end())
    return false;
  std::ranges::sort(program->transitions, [](const auto &a, const auto &b) {
    return a.priority != b.priority ? a.priority > b.priority : a.id < b.id;
  });
  auto next = std::make_unique<Implementation>();
  next->player = implementation_ ? implementation_->player->Clone()
                                 : std::make_unique<AuthoredCharacterPlayer>();
  if (!next->player->Bind(generation, skeleton, parents, inverse_bind, clips, config,
                          root_translation, layers))
    return false;
  next->program = std::move(program);
  next->state = next->program->initial;
  for (const auto &parameter : next->program->parameters)
    next->values.push_back(parameter.initial);
  implementation_ = std::move(next);
  return true;
}
void AuthoredCharacterStateMachine::Reset() noexcept {
  if (!implementation_)
    return;
  auto &state = *implementation_;
  state.player->Reset();
  state.state = state.program->initial;
  state.seconds = 0;
  state.cycles = 0;
  state.visible = state.completed = false;
  for (std::size_t i = 0; i < state.values.size(); ++i)
    state.values[i] = state.program->parameters[i].initial;
}
bool AuthoredCharacterStateMachine::SetBool(std::uint64_t id, bool value) noexcept {
  return implementation_ && Set(*implementation_->program, implementation_->values, id, value);
}
bool AuthoredCharacterStateMachine::SetFloat(std::uint64_t id, double value) noexcept {
  return implementation_ && std::isfinite(value) &&
         Set(*implementation_->program, implementation_->values, id, value == 0 ? 0.0 : value);
}
bool AuthoredCharacterStateMachine::SetInteger(std::uint64_t id, std::int64_t value) noexcept {
  return implementation_ && Set(*implementation_->program, implementation_->values, id, value);
}
bool AuthoredCharacterStateMachine::FireTrigger(std::uint64_t id) noexcept {
  return implementation_ && Set(*implementation_->program, implementation_->values, id,
                                CharacterAnimationTrigger{true});
}
bool AuthoredCharacterStateMachine::ResetTrigger(std::uint64_t id) noexcept {
  return implementation_ &&
         Set(*implementation_->program, implementation_->values, id, CharacterAnimationTrigger{});
}
std::optional<bool> AuthoredCharacterStateMachine::GetBool(std::uint64_t id) const noexcept {
  return implementation_ ? Get<bool>(*implementation_->program, implementation_->values, id)
                         : std::nullopt;
}
std::optional<double> AuthoredCharacterStateMachine::GetFloat(std::uint64_t id) const noexcept {
  return implementation_ ? Get<double>(*implementation_->program, implementation_->values, id)
                         : std::nullopt;
}
std::optional<std::int64_t>
AuthoredCharacterStateMachine::GetInteger(std::uint64_t id) const noexcept {
  return implementation_ ? Get<std::int64_t>(*implementation_->program, implementation_->values, id)
                         : std::nullopt;
}
std::optional<bool> AuthoredCharacterStateMachine::TriggerPending(std::uint64_t id) const noexcept {
  const auto value = implementation_ ? Get<CharacterAnimationTrigger>(*implementation_->program,
                                                                      implementation_->values, id)
                                     : std::nullopt;
  return value ? std::optional{value->pending} : std::nullopt;
}
std::uint64_t AuthoredCharacterStateMachine::Generation() const noexcept {
  return implementation_ ? implementation_->player->Generation() : 0;
}
std::optional<std::uint64_t> AuthoredCharacterStateMachine::CurrentState() const noexcept {
  return implementation_
             ? std::optional{implementation_->program->states[implementation_->state].id}
             : std::nullopt;
}
double AuthoredCharacterStateMachine::StateSeconds() const noexcept {
  return implementation_ ? implementation_->seconds : 0;
}
std::optional<std::uint64_t> AuthoredCharacterStateMachine::LastTick() const noexcept {
  return implementation_ ? implementation_->player->LastTick() : std::nullopt;
}
std::optional<CharacterAnimationStateFrame> AuthoredCharacterStateMachine::Tick(
    runtime::CharacterState &state, std::uint64_t tick, double seconds, double yaw,
    const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
    bool ground_ready, runtime::SimulationVector external_velocity,
    std::span<const AuthoredLayerCommand> layers) {
  return TickImpl(state, nullptr, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity, layers);
}
std::optional<CharacterAnimationStateFrame> AuthoredCharacterStateMachine::TickOriented(
    runtime::CharacterState &state, math::Quaternion &orientation, std::uint64_t tick,
    double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity, std::span<const AuthoredLayerCommand> layers) {
  return TickImpl(state, &orientation, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity, layers);
}
std::optional<CharacterAnimationStateFrame> AuthoredCharacterStateMachine::TickWorld(
    runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
    math::Quaternion &orientation, std::uint64_t tick, double seconds, double yaw,
    const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
    bool ground_ready, runtime::SimulationVector external_velocity,
    std::span<const AuthoredLayerCommand> layers) {
  return TickImpl(state, &orientation, tick, seconds, yaw, physics, controller, ground_ready,
                  external_velocity, layers, &world, root_entity);
}
std::optional<CharacterAnimationStateFrame> AuthoredCharacterStateMachine::TickImpl(
    runtime::CharacterState &state, math::Quaternion *orientation, std::uint64_t tick,
    double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity, std::span<const AuthoredLayerCommand> layers,
    runtime::World *world, std::uint64_t root_entity) {
  if (!implementation_ || !std::isfinite(seconds) || seconds < 0 ||
      (orientation && !UnitOrientation(*orientation)))
    return std::nullopt;
  std::optional<runtime::Transform> world_pose;
  if (world) {
    const auto *entity = world->FindEntity(root_entity);
    if (!orientation || !root_entity || !entity || entity->parent ||
        !runtime::IsValidTransform(entity->transform))
      return std::nullopt;
    world_pose = entity->transform; // Copy before staging; retain no World vector borrow.
  }
  auto next = std::make_unique<Implementation>(*implementation_);
  const Transition *selected = nullptr;
  if (ground_ready && next->visible) {
    for (const auto &edge : next->program->transitions)
      if ((edge.any ? edge.reentry || edge.to != next->state : edge.from == next->state) &&
          next->seconds >= edge.minimum_seconds &&
          ExitReached(*next->program, edge, next->state, next->cycles,
                      next->player->CurrentTime()) &&
          (!edge.completed || next->completed) &&
          std::ranges::all_of(edge.conditions, [&](const auto &condition) {
            return Matches(condition, next->values);
          })) {
        selected = &edge;
        break;
      }
  }
  if (selected) {
    next->state = selected->to;
    next->seconds = 0;
    next->completed = false;
  }
  const double elapsed = ground_ready ? next->seconds + seconds : next->seconds;
  if (!std::isfinite(elapsed) || (ground_ready && seconds > 0 && elapsed <= next->seconds))
    return std::nullopt;
  const auto &target = next->program->states[next->state];
  const AuthoredClipCommand command{target.clip, target.start_seconds,
                                    selected ? selected->blend : 0.0, selected != nullptr,
                                    selected ? selected->synchronization : AuthoredClipSync::None};
  auto candidate = state;
  auto candidate_orientation = orientation ? *orientation : math::Quaternion{};
  const double previous_phase = next->player->CurrentTime();
  auto playback = orientation
                      ? next->player->TickOriented(candidate, candidate_orientation, command, tick,
                                                   seconds, yaw, physics, controller, ground_ready,
                                                   external_velocity, layers)
                      : next->player->Tick(candidate, command, tick, seconds, yaw, physics,
                                           controller, ground_ready, external_velocity, layers);
  if (!playback)
    return std::nullopt;
  if (playback->switched)
    next->cycles = 0;
  if (ground_ready && next->program->timing[next->state].looping) {
    const double begin = playback->switched ? (playback->synchronization
                                                   ? playback->synchronization->incoming_seconds
                                                   : target.start_seconds)
                                            : previous_phase;
    // Derive the Euclidean quotient from the same accepted end/remainder as the player.
    // Per-tick end is bounded by duration+1s, so rounding recovers the integer quotient;
    // the state counter saturates just beyond the largest configurable threshold.
    const double crossed = std::round((begin + seconds - playback->clip_seconds) /
                                      next->program->timing[next->state].duration);
    next->cycles = static_cast<std::uint32_t>(
        std::min(MaximumExitNormalizedTime + 1, static_cast<double>(next->cycles) + crossed));
  }
  if (selected)
    for (const auto &condition : selected->conditions)
      if (auto *trigger =
              std::get_if<CharacterAnimationTrigger>(&next->values[condition.parameter]))
        trigger->pending = false;
  next->seconds = elapsed;
  next->visible = true;
  next->completed = playback->completed;
  // Finish the optional's potentially throwing value constructor before World/graph publication.
  std::optional<CharacterAnimationStateFrame> output{CharacterAnimationStateFrame{
      target.id, elapsed, selected ? std::optional{selected->id} : std::nullopt,
      std::move(*playback)}};
  if (world) {
    auto transform = runtime::WithPosition(*world_pose, candidate.position.x, candidate.position.y,
                                           candidate.position.z);
    transform.qx = candidate_orientation.x;
    transform.qy = candidate_orientation.y;
    transform.qz = candidate_orientation.z;
    transform.qw = candidate_orientation.w;
    // LAST fallible gate. Existing World publication is strong on refusal/exception; afterward
    // only statically no-throw owner/actor/orientation publication and owning return remain.
    if (!world->SetTransforms(std::array{runtime::TransformWrite{root_entity, transform}}))
      return std::nullopt;
  }
  implementation_ = std::move(next);
  state = candidate;
  if (orientation)
    *orientation = candidate_orientation;
  return output;
}
} // namespace nexora::animation::integration
