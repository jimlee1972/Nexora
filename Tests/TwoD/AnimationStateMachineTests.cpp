#include "Nexora/TwoD/AnimationStateMachine.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace nexora::twod;
namespace {
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
AnimationGraph Graph() {
  AnimationGraph graph;
  graph.id = {1, 2};
  graph.entry = 1;
  const Clip idle{{3, 4}, {5, 6}, true, {{1, .25, ""}, {2, .25, "idle"}}};
  const Clip attack{{7, 8}, {5, 6}, false, {{3, .25, "attack"}, {4, .25, "hit"}}};
  graph.states = {{1, idle, 1}, {2, attack, 1}};
  graph.parameters = {{1, AnimationParameterType::Trigger, false},
                      {2, AnimationParameterType::Float, 0.0},
                      {3, AnimationParameterType::Integer, std::int64_t(0)}};
  graph.transitions = {{1, 1, 2, 0, .5, false, {{1, AnimationComparison::Equal, true}}},
                       {2, 2, 1, 0, {}, true, {}}};
  return graph;
}
void Run() {
  auto graph = Graph();
  AnimationStateMachine machine;
  Check(ValidateAnimationGraph(graph) && machine.Bind(graph), "graph admission");
  const auto bytes = EncodeAnimationGraph(graph);
  auto decoded = DecodeAnimationGraph(bytes);
  Check(decoded && EncodeAnimationGraph(*decoded) == bytes, "graph wire");
  for (std::size_t size = 0; size < bytes.size(); ++size)
    Check(!DecodeAnimationGraph(std::span(bytes).first(size)), "truncated graph");
  auto trailing = bytes;
  trailing.push_back(std::byte{});
  Check(!DecodeAnimationGraph(trailing), "graph trailing data");
  Check(machine.Trigger(1) && !machine.Set(1, true) && !machine.Set(2, true) &&
            !machine.Set(3, 1.0) && !machine.Set(2, std::numeric_limits<double>::infinity()),
        "typed parameters");
  Check(machine.Advance(.125)->state == 1 && std::get<bool>(*machine.Get(1)),
        "pending exit trigger");
  auto update = machine.Advance(.375);
  Check(update && update->state == 2 && update->region == 4 && !std::get<bool>(*machine.Get(1)) &&
            update->transitions == std::vector<std::uint32_t>{1} &&
            update->events == std::vector<std::string>{"idle", "attack", "hit"},
        "exit split and events");
  const auto saved = machine.Save();
  AnimationStateMachine clone;
  Check(clone.Bind(graph) && clone.Restore(saved), "snapshot restore");
  Check(machine.Advance(.25)->state == 1 && clone.Advance(.25)->state == 1 &&
            clone.Save() == machine.Save(),
        "snapshot continuation");
  auto badSave = saved;
  badSave.push_back(std::byte{});
  const auto before = clone.Save();
  Check(!clone.Restore(badSave) && clone.Save() == before, "snapshot rollback");
  clone.Pause(true);
  const auto paused = clone.Save();
  Check(clone.Trigger(1) && clone.Advance(100)->transitions.empty(), "paused transition");
  clone.Pause(false);
  Check(!clone.Advance(-1) && !clone.Advance(std::numeric_limits<double>::infinity()),
        "invalid deltas");
  auto priority = graph;
  priority.transitions.push_back({9, 1, 2, 10, {}, false, {{1, AnimationComparison::Equal, true}}});
  Check(clone.Bind(priority) && clone.Trigger(1) &&
            clone.Advance(0)->transitions == std::vector<std::uint32_t>{9},
        "transition priority");
  priority.transitions.push_back({5, 1, 2, 10, {}, false, {{1, AnimationComparison::Equal, true}}});
  Check(clone.Bind(priority) && clone.Trigger(1) &&
            clone.Advance(0)->transitions == std::vector<std::uint32_t>{5},
        "priority deterministic tie");
  auto cyclic = graph;
  cyclic.transitions = {{1, 1, 2, 0, {}, false, {}}, {2, 2, 1, 0, {}, false, {}}};
  Check(clone.Bind(cyclic), "cyclic graph admission");
  const auto stable = clone.Save();
  Check(!clone.Advance(0) && clone.Save() == stable, "transition loop bounded rollback");
  auto invalid = graph;
  invalid.transitions[0].conditions[0].value = false;
  Check(!clone.Bind(invalid) && clone.Save() == stable, "invalid trigger comparison");
  Check(clone.Bind(graph) && clone.Advance(.125).has_value(), "rebind phase setup");
  auto reimport = graph;
  reimport.states[0].clip.frames[0].seconds = .5;
  reimport.states[0].clip.frames[1].seconds = .5;
  Check(clone.Set(2, 3.5) && clone.Trigger(1) && clone.Rebind(reimport) &&
            clone.Advance(.25)->state == 2 && std::get<double>(*clone.Get(2)) == 3.5,
        "live graph phase/parameters");
  Check(!clone.Restore(saved), "snapshot graph fingerprint mismatch");
  AnimationStateMachine whole, parts;
  Check(whole.Bind(graph) && parts.Bind(graph) && whole.Trigger(1) && parts.Trigger(1),
        "partition setup");
  auto all = whole.Advance(1.0);
  std::vector<std::string> events;
  for (unsigned i = 0; i < 8; ++i) {
    auto part = parts.Advance(.125);
    Check(bool(part), "partition advance");
    events.insert(events.end(), part->events.begin(), part->events.end());
  }
  Check(all && whole.Save() == parts.Save() && all->events == events,
        "partition invariant state/events");
  auto decimal = graph;
  decimal.transitions.clear();
  decimal.states[0].clip.frames[0].seconds = .1;
  decimal.states[0].clip.frames[1].seconds = .2;
  Check(whole.Bind(decimal) && parts.Bind(decimal), "decimal graph");
  all = whole.Advance(3.0);
  events.clear();
  for (unsigned i = 0; i < 300; ++i) {
    auto part = parts.Advance(.01);
    Check(bool(part), "decimal step");
    events.insert(events.end(), part->events.begin(), part->events.end());
  }
  Check(all && all->region == parts.Sample()->region && all->events == events,
        "decimal partitions duplicated or lost frame events");
  auto bounded = graph;
  bounded.transitions = {{1, 1, 2, 0, 30000.0, false, {}}};
  for (auto &state : bounded.states) {
    state.clip.loop = true;
    for (auto &frame : state.clip.frames)
      frame.event.clear();
  }
  Check(whole.Bind(bounded), "work budget graph");
  const auto beforeOverflow = whole.Save();
  Check(!whole.Advance(30000) && whole.Save() == beforeOverflow,
        "frame boundary budget reset at a state transition");
}
} // namespace
int main() {
  try {
    Run();
    std::cout
        << "PASS animation transitions, triggers, priorities, exit conditions and snapshots\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
