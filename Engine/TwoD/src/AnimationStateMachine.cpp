#include "Nexora/TwoD/AnimationStateMachine.h"
#include "Wire.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace nexora::twod {
namespace {
constexpr std::uint32_t graphMagic = 0x4741324e, snapshotMagic = 0x5341324e;
double Duration(const Clip &clip) {
  double result{};
  for (const auto &frame : clip.frames)
    result += frame.seconds;
  return result;
}
bool ValueValid(AnimationParameterType type, const AnimationValue &value) {
  switch (type) {
  case AnimationParameterType::Boolean:
  case AnimationParameterType::Trigger:
    return std::holds_alternative<bool>(value);
  case AnimationParameterType::Integer:
    return std::holds_alternative<std::int64_t>(value);
  case AnimationParameterType::Float:
    return std::holds_alternative<double>(value) && std::isfinite(std::get<double>(value));
  }
  return false;
}
void Value(detail::Writer &writer, const AnimationValue &value) {
  writer.U32(static_cast<std::uint32_t>(value.index()));
  if (const auto *boolean = std::get_if<bool>(&value))
    writer.U64(*boolean);
  else if (const auto *integer = std::get_if<std::int64_t>(&value))
    writer.U64(std::bit_cast<std::uint64_t>(*integer));
  else
    writer.Double(std::get<double>(value));
}
std::optional<AnimationValue> Value(detail::Reader &reader) {
  const auto type = reader.U32();
  const auto bits = reader.U64();
  if (type == 0 && bits <= 1)
    return bool(bits);
  if (type == 1)
    return std::bit_cast<std::int64_t>(bits);
  if (type == 2 && std::isfinite(std::bit_cast<double>(bits)))
    return std::bit_cast<double>(bits);
  return {};
}
std::uint64_t Fingerprint(const AnimationGraph &graph) {
  std::uint64_t result = 14695981039346656037ULL;
  for (auto byte : EncodeAnimationGraph(graph)) {
    result ^= std::to_integer<std::uint8_t>(byte);
    result *= 1099511628211ULL;
  }
  return result;
}
double MinimumFrame(const Clip &clip) {
  double result = clip.frames.front().seconds;
  for (const auto &frame : clip.frames)
    result = std::min(result, frame.seconds);
  return result;
}
double TimeTolerance(const Clip &clip, double time) {
  const double scale = std::max(time, Duration(clip));
  return std::max(MinimumFrame(clip) * 1e-12,
                  4 * (std::nextafter(scale, std::numeric_limits<double>::infinity()) - scale));
}
double CanonicalTime(const Clip &clip, double time) {
  const double duration = Duration(clip);
  const double base = clip.loop ? std::floor(time / duration) * duration : 0;
  const double tolerance = TimeTolerance(clip, time);
  double phase{};
  if (std::abs(time - base) <= tolerance)
    return base;
  for (const auto &frame : clip.frames) {
    phase += frame.seconds;
    const double boundary = base + phase;
    if (std::abs(time - boundary) <= tolerance)
      return boundary;
  }
  return time;
}
std::size_t Frame(const Clip &clip, double elapsed) {
  const auto duration = Duration(clip);
  if (!clip.loop && elapsed >= duration)
    return clip.frames.size() - 1;
  double phase = clip.loop ? std::fmod(elapsed, duration) : elapsed;
  for (std::size_t index = 0; index + 1 < clip.frames.size(); ++index) {
    const auto length = clip.frames[index].seconds;
    if (phase + length * 1e-12 < length)
      return index;
    phase = std::max(0.0, phase - length);
  }
  return clip.frames.size() - 1;
}
bool Events(const Clip &clip, double before, double after, std::vector<std::string> &output,
            std::size_t &visited) {
  if (after <= before)
    return true;
  const auto duration = Duration(clip);
  double cycle = clip.loop ? std::floor(before / duration) : 0;
  const auto cycles = clip.loop ? std::floor(after / duration) : 0;
  if (cycles - cycle > 65536)
    return false;
  for (; cycle <= cycles; ++cycle) {
    double phase{};
    for (std::size_t index = 0; index < clip.frames.size(); ++index) {
      phase += clip.frames[index].seconds;
      const double boundary = cycle * duration + phase;
      if (boundary <= before || boundary > after)
        continue;
      if (++visited > 65536)
        return false;
      if (index + 1 == clip.frames.size() && !clip.loop)
        continue;
      const auto &event = clip.frames[(index + 1) % clip.frames.size()].event;
      if (!event.empty()) {
        if (output.size() >= 65536)
          return false;
        output.push_back(event);
      }
    }
  }
  return true;
}
} // namespace
bool ValidateAnimationGraph(const AnimationGraph &graph) noexcept {
  if (!detail::ValidId(graph.id) || graph.states.empty() || graph.states.size() > 256 ||
      graph.parameters.size() > 128 || graph.transitions.size() > 1024)
    return false;
  try {
    std::set<std::uint32_t> states, transitions;
    std::map<std::uint32_t, const AnimationParameter *> parameters;
    std::size_t frames{}, bytes{};
    for (const auto &state : graph.states) {
      if (!state.id || !states.insert(state.id).second || !ValidateClip(state.clip) ||
          !std::isfinite(state.speed) || state.speed <= 0 || state.speed > 1000)
        return false;
      frames += state.clip.frames.size();
      for (const auto &frame : state.clip.frames)
        bytes += frame.event.size();
      if (frames > 65536 || bytes > 1024 * 1024)
        return false;
    }
    if (!states.contains(graph.entry))
      return false;
    for (const auto &parameter : graph.parameters)
      if (!parameter.id || !parameters.emplace(parameter.id, &parameter).second ||
          !ValueValid(parameter.type, parameter.initial) ||
          (parameter.type == AnimationParameterType::Trigger && std::get<bool>(parameter.initial)))
        return false;
    for (const auto &transition : graph.transitions) {
      if (!transition.id || !transitions.insert(transition.id).second ||
          (transition.from && !states.contains(transition.from)) ||
          !states.contains(transition.to) || transition.conditions.size() > 32 ||
          (transition.exitTime && (!std::isfinite(*transition.exitTime) ||
                                   *transition.exitTime < 0 || *transition.exitTime > 1000000)))
        return false;
      for (const auto &condition : transition.conditions) {
        const auto found = parameters.find(condition.parameter);
        if (found == parameters.end() || !ValueValid(found->second->type, condition.value) ||
            std::uint32_t(condition.comparison) > 5 ||
            ((found->second->type == AnimationParameterType::Boolean ||
              found->second->type == AnimationParameterType::Trigger) &&
             std::uint32_t(condition.comparison) > 1) ||
            (found->second->type == AnimationParameterType::Trigger &&
             (condition.comparison != AnimationComparison::Equal ||
              !std::get<bool>(condition.value))))
          return false;
      }
    }
    return true;
  } catch (...) {
    return false;
  }
}
Bytes EncodeAnimationGraph(const AnimationGraph &graph) {
  if (!ValidateAnimationGraph(graph))
    return {};
  detail::Writer w;
  w.U32(graphMagic);
  w.U32(1);
  w.Id(graph.id);
  w.U32(graph.entry);
  auto states = graph.states;
  auto parameters = graph.parameters;
  auto transitions = graph.transitions;
  const auto byId = [](const auto &a, const auto &b) { return a.id < b.id; };
  std::ranges::sort(states, byId);
  std::ranges::sort(parameters, byId);
  std::ranges::sort(transitions, byId);
  w.U32(static_cast<std::uint32_t>(states.size()));
  for (const auto &state : states) {
    w.U32(state.id);
    w.Double(state.speed);
    w.Data(EncodeClip(state.clip));
  }
  w.U32(static_cast<std::uint32_t>(parameters.size()));
  for (const auto &parameter : parameters) {
    w.U32(parameter.id);
    w.U32(std::uint32_t(parameter.type));
    Value(w, parameter.initial);
  }
  w.U32(static_cast<std::uint32_t>(transitions.size()));
  for (const auto &transition : transitions) {
    w.U32(transition.id);
    w.U32(transition.from);
    w.U32(transition.to);
    w.U32(std::bit_cast<std::uint32_t>(transition.priority));
    w.U32(transition.exitTime.has_value());
    if (transition.exitTime)
      w.Double(*transition.exitTime);
    w.U32(transition.requireFinished);
    w.U32(static_cast<std::uint32_t>(transition.conditions.size()));
    for (const auto &condition : transition.conditions) {
      w.U32(condition.parameter);
      w.U32(std::uint32_t(condition.comparison));
      Value(w, condition.value);
    }
  }
  return std::move(w.bytes);
}
std::optional<AnimationGraph> DecodeAnimationGraph(std::span<const std::byte> bytes) {
  if (bytes.size() > 8 * 1024 * 1024)
    return {};
  detail::Reader r(bytes);
  if (r.U32() != graphMagic || r.U32() != 1)
    return {};
  AnimationGraph graph;
  graph.id = r.Id();
  graph.entry = r.U32();
  auto count = r.U32();
  if (count > 256)
    return {};
  for (std::uint32_t i = 0; i < count; ++i) {
    AnimationState state;
    state.id = r.U32();
    state.speed = r.Double();
    auto clip = DecodeClip(r.Data(4 * 1024 * 1024));
    if (!clip)
      return {};
    state.clip = std::move(*clip);
    graph.states.push_back(std::move(state));
  }
  count = r.U32();
  if (count > 128)
    return {};
  for (std::uint32_t i = 0; i < count; ++i) {
    AnimationParameter parameter;
    parameter.id = r.U32();
    parameter.type = AnimationParameterType(r.U32());
    auto value = Value(r);
    if (!value)
      return {};
    parameter.initial = *value;
    graph.parameters.push_back(std::move(parameter));
  }
  count = r.U32();
  if (count > 1024)
    return {};
  for (std::uint32_t i = 0; i < count; ++i) {
    AnimationTransition transition;
    transition.id = r.U32();
    transition.from = r.U32();
    transition.to = r.U32();
    transition.priority = std::bit_cast<std::int32_t>(r.U32());
    auto flag = r.U32();
    if (flag > 1)
      return {};
    if (flag)
      transition.exitTime = r.Double();
    flag = r.U32();
    if (flag > 1)
      return {};
    transition.requireFinished = flag;
    const auto conditions = r.U32();
    if (conditions > 32)
      return {};
    for (std::uint32_t j = 0; j < conditions; ++j) {
      AnimationCondition condition;
      condition.parameter = r.U32();
      condition.comparison = AnimationComparison(r.U32());
      auto value = Value(r);
      if (!value)
        return {};
      condition.value = *value;
      transition.conditions.push_back(std::move(condition));
    }
    graph.transitions.push_back(std::move(transition));
  }
  if (!r.Done() || !ValidateAnimationGraph(graph))
    return {};
  return graph;
}
const AnimationState *AnimationStateMachine::Current() const noexcept {
  const auto found = std::ranges::find(Graph().states, state_, &AnimationState::id);
  return found == Graph().states.end() ? nullptr : &*found;
}
bool AnimationStateMachine::Bind(const AnimationGraph &graph) {
  if (!ValidateAnimationGraph(graph))
    return false;
  AnimationStateMachine candidate;
  candidate.graph_ = std::make_shared<const AnimationGraph>(graph);
  candidate.state_ = graph.entry;
  for (const auto &parameter : graph.parameters)
    candidate.parameters_.emplace(parameter.id, parameter.initial);
  *this = std::move(candidate);
  return true;
}
bool AnimationStateMachine::Rebind(const AnimationGraph &graph) {
  const auto *old = Current();
  if (!old || graph.id != Graph().id || !ValidateAnimationGraph(graph))
    return false;
  const auto replacement = std::ranges::find(graph.states, state_, &AnimationState::id);
  if (replacement == graph.states.end())
    return false;
  auto candidate = *this;
  candidate.elapsed_ = elapsed_ / Duration(old->clip) * Duration(replacement->clip);
  if (!std::isfinite(candidate.elapsed_))
    return false;
  if (!replacement->clip.loop)
    candidate.elapsed_ = std::min(candidate.elapsed_, Duration(replacement->clip));
  candidate.graph_ = std::make_shared<const AnimationGraph>(graph);
  candidate.parameters_.clear();
  for (const auto &parameter : graph.parameters) {
    const auto value = parameters_.find(parameter.id);
    const auto type = std::ranges::find(Graph().parameters, parameter.id, &AnimationParameter::id);
    candidate.parameters_.emplace(parameter.id, value != parameters_.end() &&
                                                        type != Graph().parameters.end() &&
                                                        type->type == parameter.type
                                                    ? value->second
                                                    : parameter.initial);
  }
  *this = std::move(candidate);
  return true;
}
bool AnimationStateMachine::RebindClip(const Clip &clip) {
  if (!ValidateClip(clip) || !Current())
    return false;
  auto graph = Graph();
  bool found{};
  for (auto &state : graph.states)
    if (state.clip.id == clip.id) {
      state.clip = clip;
      found = true;
    }
  return found && Rebind(graph);
}
bool AnimationStateMachine::Set(std::uint32_t id, AnimationValue value) {
  const auto parameter = std::ranges::find(Graph().parameters, id, &AnimationParameter::id);
  if (parameter == Graph().parameters.end() || parameter->type == AnimationParameterType::Trigger ||
      !ValueValid(parameter->type, value))
    return false;
  parameters_.at(id) = value;
  return true;
}
bool AnimationStateMachine::Trigger(std::uint32_t id) {
  const auto parameter = std::ranges::find(Graph().parameters, id, &AnimationParameter::id);
  if (parameter == Graph().parameters.end() || parameter->type != AnimationParameterType::Trigger)
    return false;
  parameters_.at(id) = true;
  return true;
}
bool AnimationStateMachine::ResetTrigger(std::uint32_t id) {
  const auto parameter = std::ranges::find(Graph().parameters, id, &AnimationParameter::id);
  if (parameter == Graph().parameters.end() || parameter->type != AnimationParameterType::Trigger)
    return false;
  parameters_.at(id) = false;
  return true;
}
std::optional<AnimationValue> AnimationStateMachine::Get(std::uint32_t id) const {
  const auto found = parameters_.find(id);
  return found == parameters_.end() ? std::nullopt : std::optional(found->second);
}
bool AnimationStateMachine::SetSpeed(double speed) {
  if (!std::isfinite(speed) || speed <= 0 || speed > 1000)
    return false;
  speed_ = speed;
  return true;
}
bool AnimationStateMachine::Matches(const AnimationTransition &transition) const {
  for (const auto &condition : transition.conditions) {
    const auto &value = parameters_.at(condition.parameter);
    const auto &expected = condition.value;
    bool accepted{};
    switch (condition.comparison) {
    case AnimationComparison::Equal:
      accepted = value == expected;
      break;
    case AnimationComparison::NotEqual:
      accepted = value != expected;
      break;
    case AnimationComparison::Less:
      accepted = value < expected;
      break;
    case AnimationComparison::LessEqual:
      accepted = value <= expected;
      break;
    case AnimationComparison::Greater:
      accepted = value > expected;
      break;
    case AnimationComparison::GreaterEqual:
      accepted = value >= expected;
      break;
    }
    if (!accepted)
      return false;
  }
  return true;
}
std::optional<StateMachineUpdate> AnimationStateMachine::Sample() const {
  const auto *state = Current();
  if (!state)
    return {};
  const auto &frame = state->clip.frames[Frame(state->clip, elapsed_)];
  return StateMachineUpdate{state_,       frame.region,
                            frame.source, !state->clip.loop && elapsed_ >= Duration(state->clip),
                            {},           {}};
}
std::optional<StateMachineUpdate> AnimationStateMachine::Advance(double seconds) {
  if (!Current() || !std::isfinite(seconds) || seconds < 0 || !std::isfinite(seconds * speed_))
    return {};
  if (paused_)
    return Sample();
  auto candidate = *this;
  StateMachineUpdate update;
  std::size_t visited{};
  double remaining = seconds * speed_;
  for (;;) {
    const auto &state = *candidate.Current();
    const double duration = Duration(state.clip);
    const AnimationTransition *winner{};
    double next = remaining;
    for (const auto &transition : candidate.Graph().transitions) {
      if ((transition.from && transition.from != candidate.state_) ||
          !candidate.Matches(transition))
        continue;
      double threshold = transition.exitTime.value_or(0) * duration;
      if (transition.requireFinished) {
        if (state.clip.loop)
          continue;
        threshold = std::max(threshold, duration);
      }
      if (!state.clip.loop && threshold > duration)
        continue;
      const double wait = (threshold - candidate.elapsed_) / state.speed;
      if (threshold - candidate.elapsed_ > TimeTolerance(state.clip, candidate.elapsed_)) {
        next = std::min(next, wait);
        continue;
      }
      if (!winner || transition.priority > winner->priority ||
          (transition.priority == winner->priority && transition.id < winner->id))
        winner = &transition;
    }
    if (winner) {
      if (update.transitions.size() >= 64)
        return {};
      for (const auto &condition : winner->conditions) {
        const auto parameter = std::ranges::find(candidate.Graph().parameters, condition.parameter,
                                                 &AnimationParameter::id);
        if (parameter->type == AnimationParameterType::Trigger)
          candidate.parameters_.at(parameter->id) = false;
      }
      candidate.state_ = winner->to;
      candidate.elapsed_ = 0;
      update.transitions.push_back(winner->id);
      const auto &event = candidate.Current()->clip.frames.front().event;
      if (!event.empty()) {
        if (update.events.size() >= 65536)
          return {};
        update.events.push_back(event);
      }
      continue;
    }
    if (remaining <= 0)
      break;
    const double after = CanonicalTime(state.clip, candidate.elapsed_ + next * state.speed);
    if (!std::isfinite(after) || after / duration > 1000000 ||
        TimeTolerance(state.clip, after) >= MinimumFrame(state.clip) / 8 ||
        !Events(state.clip, candidate.elapsed_, after, update.events, visited))
      return {};
    candidate.elapsed_ = state.clip.loop ? after : std::min(after, duration);
    remaining = std::max(0.0, remaining - next);
  }
  auto sample = *candidate.Sample();
  sample.transitions = std::move(update.transitions);
  sample.events = std::move(update.events);
  *this = std::move(candidate);
  return sample;
}
Bytes AnimationStateMachine::Save() const {
  if (!Current())
    return {};
  detail::Writer w;
  w.U32(snapshotMagic);
  w.U32(1);
  w.Id(Graph().id);
  w.U64(Fingerprint(Graph()));
  w.U32(state_);
  w.Double(elapsed_);
  w.Double(speed_);
  w.U32(paused_);
  w.U32(static_cast<std::uint32_t>(parameters_.size()));
  for (const auto &[id, value] : parameters_) {
    w.U32(id);
    Value(w, value);
  }
  return std::move(w.bytes);
}
bool AnimationStateMachine::Restore(std::span<const std::byte> bytes) {
  if (!Current())
    return false;
  detail::Reader r(bytes);
  if (r.U32() != snapshotMagic || r.U32() != 1 || r.Id() != Graph().id ||
      r.U64() != Fingerprint(Graph()))
    return false;
  auto candidate = *this;
  candidate.state_ = r.U32();
  candidate.elapsed_ = r.Double();
  candidate.speed_ = r.Double();
  const auto paused = r.U32();
  const auto count = r.U32();
  if (!candidate.Current() || paused > 1 || count != parameters_.size() ||
      !std::isfinite(candidate.elapsed_) || candidate.elapsed_ < 0 ||
      candidate.elapsed_ / Duration(candidate.Current()->clip) > 1000000 ||
      (!candidate.Current()->clip.loop &&
       candidate.elapsed_ > Duration(candidate.Current()->clip)) ||
      !candidate.SetSpeed(candidate.speed_))
    return false;
  candidate.paused_ = paused;
  std::set<std::uint32_t> seen;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto id = r.U32();
    const auto value = Value(r);
    const auto parameter = std::ranges::find(Graph().parameters, id, &AnimationParameter::id);
    if (!value || parameter == Graph().parameters.end() || !seen.insert(id).second ||
        !ValueValid(parameter->type, *value))
      return false;
    candidate.parameters_.at(id) = *value;
  }
  if (!r.Done())
    return false;
  *this = std::move(candidate);
  return true;
}
} // namespace nexora::twod
