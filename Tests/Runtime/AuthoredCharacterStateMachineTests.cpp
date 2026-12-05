#include "Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
using Op = CharacterAnimationCompare;
using Value = CharacterAnimationValue;
constexpr std::int64_t Exact = 9007199254740993LL;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-5 * (1 + std::abs(b)))
    throw std::runtime_error("state reference mismatch actual=" + std::to_string(a) +
                             " expected=" + std::to_string(b));
}
const std::array<std::int32_t, 2> Parents{-1, 0};
std::array<math::Matrix4, 2> Inverse() {
  std::array<math::Matrix4, 2> v{};
  v[1](1, 3) = -1;
  return v;
}
AuthoredCharacterClip Clip(std::uint64_t id, double duration, bool loop, float y, float speed) {
  AuthoredCharacterClip clip;
  clip.id = id;
  clip.duration = duration;
  clip.looping = loop;
  std::vector<JointPose> poses(4);
  poses[0].translation.x = 100;
  poses[2].translation.x = 200;
  poses[1].translation.y = y;
  poses[3].translation.y = y + 1;
  Require(clip.poses.Build(2, poses), "actual compressed state clip");
  RootTranslationTrack root;
  const std::array keys{RootTranslationKey{0, {100, 0, 0}},
                        RootTranslationKey{duration, {100 + speed * float(duration), 0, 0}}};
  Require(root.Build(duration, keys), "authored independent root curve");
  clip.root = root;
  return clip;
}
std::vector<AuthoredCharacterClip> Clips() {
  auto idle = Clip(1, 1, true, 1, 0), walk = Clip(2, 1, true, 2, 2), run = Clip(3, 1, true, 4, 5),
       jump = Clip(4, .5, false, 6, 1), attack = Clip(5, .5, false, 8, 3);
  ClipEventTrack events;
  const std::array walkKeys{ClipEventKey{0, 201, 1}, ClipEventKey{.25, 202, 2},
                            ClipEventKey{.75, 203, 3}};
  Require(events.Build(1, true, walkKeys), "walk state events");
  walk.events = events;
  const std::array runKeys{ClipEventKey{.5, 302, 3}};
  Require(events.Build(1, true, runKeys), "run state events");
  run.events = events;
  const std::array attackKeys{ClipEventKey{.125, 501, 1}, ClipEventKey{.5, 502, 2}};
  Require(events.Build(.5, false, attackKeys), "attack state events");
  attack.events = events;
  return {attack, jump, run, walk, idle};
}
CharacterAnimationCondition Test(std::uint64_t id, Op comparison, Value value) {
  return {id, comparison, std::move(value)};
}
CharacterAnimationCondition Trigger(std::uint64_t id = 102) {
  return Test(id, Op::Triggered, CharacterAnimationTrigger{});
}
CharacterAnimationTransition Edge(std::uint64_t id, std::uint64_t from, std::uint64_t to,
                                  std::int32_t priority,
                                  std::vector<CharacterAnimationCondition> conditions = {}) {
  return {id, from, to, priority, std::move(conditions), .15, 0, false};
}
CharacterAnimationProgram Program() {
  CharacterAnimationProgram p;
  p.initial_state = 10;
  p.states = {{50, 5, 0}, {40, 4, 0}, {30, 3, 0}, {20, 2, 0}, {10, 1, 0}, {60, 1, .5}};
  p.parameters = {{104, CharacterAnimationTrigger{}},
                  {103, std::int64_t{0}},
                  {102, CharacterAnimationTrigger{}},
                  {101, true},
                  {100, 0.0}};
  p.transitions = {Edge(1, 10, 20, 0, {Test(100, Op::Greater, 0.0)}),
                   Edge(2, 20, 30, 0, {Test(100, Op::GreaterEqual, 3.0)}),
                   Edge(3, 20, 10, 0, {Test(100, Op::LessEqual, 0.0)}),
                   Edge(4, 30, 20, 0, {Test(100, Op::Less, 3.0)})};
  for (std::uint64_t n = 0; n < 3; ++n) {
    const auto from = 10 * (n + 1);
    p.transitions.push_back(Edge(5 + n, from, 40, 10, {Test(101, Op::Equal, false)}));
    p.transitions.push_back(Edge(9 + n, from, 50, 100, {Trigger(), Test(103, Op::Equal, Exact)}));
  }
  auto landed = Edge(8, 40, 10, 0, {Test(101, Op::Equal, true)});
  landed.require_completed = true;
  p.transitions.push_back(landed);
  auto completed = Edge(12, 50, 10, 0);
  completed.require_completed = true;
  p.transitions.push_back(completed);
  return p;
}
bool Bind(AuthoredCharacterStateMachine &machine, const CharacterAnimationProgram &program,
          std::span<const AuthoredCharacterClip> clips, std::uint64_t generation = 1,
          AuthoredCharacterConfig config = {}) {
  return machine.Bind(generation, 77, Parents, Inverse(), clips, program, config);
}
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "actual state motor floor");
}
bool SameState(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void SamePlayback(const AuthoredCharacterFrame &a, const AuthoredCharacterFrame &b) {
  Require(a.tick == b.tick && a.clip == b.clip && a.clip_seconds == b.clip_seconds &&
              a.switched == b.switched && a.completed == b.completed &&
              a.streaming_pending == b.streaming_pending && a.events == b.events &&
              a.world_root_motion == b.world_root_motion,
          "independent player/clone frame");
  Require(a.pose.skinning_matrices == b.pose.skinning_matrices,
          "independent actual full TRS palette");
}
void SameFrame(const CharacterAnimationStateFrame &a, const CharacterAnimationStateFrame &b) {
  Require(a.state == b.state && a.state_seconds == b.state_seconds && a.transition == b.transition,
          "independent state decisions");
  SamePlayback(a.playback, b.playback);
}
void PriorityAndTypes() {
  auto p = Program();
  auto clips = Clips();
  p.transitions = {Edge(40, 10, 60, 500, {Trigger(104)}), Edge(39, 10, 50, 500, {Trigger()})};
  AuthoredCharacterStateMachine machine;
  Require(Bind(machine, p, clips), "typed state graph bind");
  Require(machine.SetFloat(100, 1) && machine.SetBool(101, false) &&
              machine.SetInteger(103, Exact) && machine.FireTrigger(102) &&
              machine.FireTrigger(104),
          "typed input setters");
  Require(!machine.SetBool(100, true) && !machine.SetFloat(103, 1) && !machine.SetInteger(102, 1) &&
              !machine.FireTrigger(101) && !machine.GetFloat(103) && !machine.GetBool(999),
          "wrong types/IDs cannot coerce");
  Require(!machine.SetFloat(100, std::numeric_limits<double>::quiet_NaN()) &&
              !machine.SetFloat(100, std::numeric_limits<double>::infinity()) &&
              machine.GetFloat(100) == 1,
          "nonfinite float retains old value");
  Require(machine.GetInteger(103) == Exact, "int64 retains bits beyond double precision");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  auto initial = machine.Tick(actor, 1, 0, 0, world, controller);
  Require(initial && initial->state == 10 && !initial->transition &&
              machine.TriggerPending(102) == true && machine.TriggerPending(104) == true,
          "bootstrap ignores transitions and preserves triggers");
  auto selected = machine.Tick(actor, 2, .125, 0, world, controller);
  Require(selected && selected->state == 50 && selected->transition == std::uint64_t{39} &&
              selected->playback.events.size() == 1 && selected->playback.events[0].id == 501,
          "priority tie chooses lowest ID and incoming events");
  Require(machine.TriggerPending(102) == false && machine.TriggerPending(104) == true,
          "only selected edge participating trigger consumes");
  Near(actor.position.x, .375);
  Require(machine.ResetTrigger(104) && machine.TriggerPending(104) == false &&
              !machine.ResetTrigger(100),
          "explicit trigger reset is typed");
  auto exact = Program();
  exact.transitions = {Edge(1, 10, 20, 0, {Test(103, Op::Equal, Exact), Trigger()})};
  AuthoredCharacterStateMachine integers;
  Require(Bind(integers, exact, clips) && integers.FireTrigger(102) &&
              integers.SetInteger(103, Exact - 1),
          "exact integer guard");
  CharacterState second;
  Require(integers.Tick(second, 1, 0, 0, world, controller).has_value(), "integer bootstrap");
  auto refused = integers.Tick(second, 2, .125, 0, world, controller);
  Require(refused && refused->state == 10 && integers.TriggerPending(102) == true,
          "adjacent >2^53 integers stay distinct");
  Require(integers.SetInteger(103, Exact), "integer threshold");
  auto accepted = integers.Tick(second, 3, .125, 0, world, controller);
  Require(accepted && accepted->state == 20 && integers.TriggerPending(102) == false,
          "exact integer triggers real playback");
  for (auto operation :
       {Op::Less, Op::LessEqual, Op::Equal, Op::NotEqual, Op::GreaterEqual, Op::Greater}) {
    for (bool integer : {false, true}) {
      const int match = operation == Op::Less       ? 0
                        : operation == Op::Greater  ? 2
                        : operation == Op::NotEqual ? 0
                                                    : 1;
      const int miss = operation == Op::Less || operation == Op::LessEqual ? 2
                       : operation == Op::NotEqual                         ? 1
                                                                           : 0;
      auto numeric = Program();
      numeric.parameters = {{7, integer ? Value{std::int64_t(miss)} : Value{double(miss)}}};
      numeric.transitions = {
          Edge(1, 10, 20, 0, {Test(7, operation, integer ? Value{std::int64_t{1}} : Value{1.0})})};
      AuthoredCharacterStateMachine comparisons;
      Require(Bind(comparisons, numeric, clips), "all six typed comparisons");
      CharacterState sample;
      Require(comparisons.Tick(sample, 0, 0, 0, world, controller).has_value(),
              "comparison bootstrap");
      auto no = comparisons.Tick(sample, 1, 0, 0, world, controller);
      Require(no && no->state == 10, "comparison negative case");
      Require(integer ? comparisons.SetInteger(7, match) : comparisons.SetFloat(7, match),
              "comparison input");
      auto yes = comparisons.Tick(sample, 2, 0, 0, world, controller);
      Require(yes && yes->state == 20, "comparison positive case");
    }
  }
  for (auto extreme :
       {std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()}) {
    auto numeric = Program();
    numeric.parameters = {{7, extreme}};
    numeric.transitions = {Edge(1, 10, 20, 0, {Test(7, Op::Equal, extreme)})};
    AuthoredCharacterStateMachine comparisons;
    Require(Bind(comparisons, numeric, clips) && comparisons.GetInteger(7) == extreme,
            "exact integer extremes");
    CharacterState sample;
    Require(comparisons.Tick(sample, 0, 0, 0, world, controller).has_value() &&
                comparisons.Tick(sample, 1, 0, 0, world, controller)->state == 20,
            "extreme integer comparison without subtraction");
  }
}
void GatesAndRestarts() {
  const auto clips = Clips();
  auto p = Program();
  p.transitions = {
      Edge(1, 10, 20, 0, {Test(100, Op::GreaterEqual, 1.0), Test(100, Op::Less, 2.0)})};
  p.transitions[0].minimum_state_seconds = .25;
  AuthoredCharacterStateMachine machine;
  Require(Bind(machine, p, clips) && machine.SetFloat(100, 1.5), "range AND and residency gate");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(machine.Tick(actor, 0, 0, 0, world, controller).has_value(), "gate bootstrap");
  for (std::uint64_t tick = 1; tick <= 2; ++tick) {
    auto frame = machine.Tick(actor, tick, .125, 0, world, controller);
    Require(frame && frame->state == 10 && !frame->transition,
            "minimum residence evaluates at beginning of ready tick");
  }
  auto ready = machine.Tick(actor, 3, 0, 0, world, controller);
  Require(ready && ready->state == 20 && ready->transition == std::uint64_t{1} &&
              ready->state_seconds == 0,
          "residence opens at next boundary");
  auto attack = Program();
  attack.initial_state = 50;
  attack.transitions = {Edge(12, 50, 10, 0)};
  attack.transitions[0].require_completed = true;
  AuthoredCharacterStateMachine completion;
  Require(Bind(completion, attack, clips), "nonloop completion gate");
  CharacterState fighting;
  Require(completion.Tick(fighting, 0, 0, 0, world, controller).has_value(), "attack bootstrap");
  auto terminal = completion.Tick(fighting, 1, .5, 0, world, controller);
  Require(terminal && terminal->state == 50 && terminal->playback.completed &&
              terminal->playback.events.size() == 2,
          "current clip reaches terminal before transition");
  auto leave = completion.Tick(fighting, 2, 0, 0, world, controller);
  Require(leave && leave->state == 10 && leave->transition == std::uint64_t{12} &&
              leave->playback.events.empty(),
          "completed gate selects next boundary without duplicate endpoint event");
  auto aliases = Program();
  aliases.transitions = {Edge(20, 10, 60, 0, {Trigger()}), Edge(21, 60, 60, 1, {Trigger(104)}),
                         Edge(22, 60, 10, 0)};
  AuthoredCharacterStateMachine sameClip;
  Require(Bind(sameClip, aliases, clips), "same-clip alias and self edge");
  CharacterState aliasActor;
  Require(sameClip.Tick(aliasActor, 0, 0, 0, world, controller).has_value() &&
              sameClip.FireTrigger(102),
          "alias bootstrap");
  auto enter = sameClip.Tick(aliasActor, 1, .125, 0, world, controller);
  Require(enter && enter->state == 60 && enter->playback.switched,
          "state entry restarts even same clip");
  Near(enter->playback.clip_seconds, .625);
  Require(sameClip.FireTrigger(104), "self edge trigger");
  auto repeat = sameClip.Tick(aliasActor, 2, .125, 0, world, controller);
  Require(repeat && repeat->transition == std::uint64_t{21} && repeat->playback.switched,
          "self edge is explicit reentry");
  Near(repeat->playback.clip_seconds, .625);
  auto cyclic = Program();
  cyclic.transitions = {Edge(20, 10, 60, 0), Edge(22, 60, 10, 0)};
  AuthoredCharacterStateMachine cycle;
  Require(Bind(cycle, cyclic, clips), "bounded unconditional cycle");
  CharacterState cyclicActor;
  Require(cycle.Tick(cyclicActor, 0, 0, 0, world, controller).has_value(), "cycle bootstrap");
  Require(cycle.Tick(cyclicActor, 1, 0, 0, world, controller)->state == 60 &&
              cycle.Tick(cyclicActor, 2, 0, 0, world, controller)->state == 10,
          "only one edge per ready tick, no quiescence loop");
}
void HoldsResetAndOwnership() {
  auto p = Program();
  auto clips = Clips();
  AuthoredCharacterStateMachine machine;
  Require(Bind(machine, p, clips) && machine.SetInteger(103, Exact) && machine.FireTrigger(102),
          "hold owner");
  auto clone = machine.Clone();
  p.states.clear();
  p.parameters.clear();
  p.transitions.clear();
  clips.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(machine.Tick(actor, 1, 0, 0, world, controller).has_value(), "hold bootstrap");
  auto held = machine.Tick(actor, 2, .5, 0, world, controller, false, {100, 0, 0});
  Require(held && held->state == 10 && !held->transition && held->playback.streaming_pending &&
              held->playback.events.empty() && machine.TriggerPending(102) == true,
          "hold freezes graph/clock and retains pending trigger");
  Require(actor.position == SimulationVector{} && actor.velocity == SimulationVector{} &&
              machine.StateSeconds() == 0,
          "hold cannot apply root or external motion");
  auto resumed = machine.Tick(actor, 3, 0, 0, world, controller);
  Require(resumed && resumed->transition == std::uint64_t{9} &&
              machine.TriggerPending(102) == false,
          "resume accepts one desired edge and consumes trigger");
  machine.Reset();
  Require(machine.CurrentState() == std::uint64_t{10} && machine.StateSeconds() == 0 &&
              machine.GetFloat(100) == 0 && machine.GetBool(101) == true &&
              machine.GetInteger(103) == 0 && machine.TriggerPending(102) == false &&
              machine.LastTick() == std::uint64_t{3},
          "reset restores typed defaults without reopening ticks");
  Require(!machine.Tick(actor, 4, .1, 0, world, controller) &&
              machine.Tick(actor, 4, 0, 0, world, controller).has_value(),
          "reset bootstrap");
  Require(!Bind(machine, Program(), Clips(), 1) && Bind(machine, Program(), Clips(), 2) &&
              machine.LastTick() == std::uint64_t{4},
          "rebind preserves ticks/generation monotonicity");
  Require(!machine.Tick(actor, 4, 0, 0, world, controller) &&
              machine.Tick(actor, 5, 0, 0, world, controller).has_value(),
          "rebind cannot replay actor tick");
  Require(clone->GetInteger(103) == Exact && clone->TriggerPending(102) == true &&
              clone->Generation() == 1,
          "clone shares only immutable source data");
  CharacterState clonedActor;
  Require(clone->Tick(clonedActor, 1, 0, 0, world, controller).has_value() &&
              clone->Tick(clonedActor, 2, .125, 0, world, controller)->state == 50,
          "clone remains usable after source destruction/original reset");
  AuthoredCharacterStateMachine moved = std::move(*clone);
  Require(clone->Generation() == 0 && !clone->CurrentState() &&
              moved.CurrentState() == std::uint64_t{50},
          "safe moved-from graph owner");
}
void Rollback() {
  auto clips = Clips();
  auto broken = Clip(6, 1, true, 1, 1);
  std::vector<JointPose> bad(2);
  bad[0].scale.x = std::numeric_limits<float>::max() / 2;
  bad[1].scale.x = 4;
  Require(broken.poses.Build(2, bad), "finite local palette-overflow clip");
  clips.push_back(broken);
  auto quota = Clip(7, 1, true, 2, 2);
  ClipEventTrack events;
  const std::array keys{ClipEventKey{.1, 1, 1}, ClipEventKey{.2, 2, 2}, ClipEventKey{.3, 3, 3}};
  Require(events.Build(1, true, keys), "quota event track");
  quota.events = events;
  clips.push_back(quota);
  auto p = Program();
  p.states.push_back({70, 6, 0});
  p.states.push_back({80, 7, 0});
  p.transitions = {Edge(1, 10, 20, 0, {Test(100, Op::Greater, 0.0)}),
                   Edge(70, 20, 70, 100, {Trigger(), Test(103, Op::Equal, std::int64_t{1})}),
                   Edge(80, 20, 80, 100, {Trigger(), Test(103, Op::Equal, std::int64_t{2})}),
                   Edge(50, 20, 50, 100, {Trigger(), Test(103, Op::Equal, std::int64_t{3})})};
  p.transitions[0].blend_seconds = .5;
  p.transitions[1].blend_seconds = 0;
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  for (std::int64_t mode : {1, 2, 3}) {
    AuthoredCharacterStateMachine machine;
    Require(Bind(machine, p, clips, 1, {1, 1}) && machine.SetFloat(100, 1),
            "transaction state owner");
    CharacterState actor;
    Require(machine.Tick(actor, 1, 0, 0, world, controller).has_value() &&
                machine.Tick(actor, 2, .05, 0, world, controller)->state == 20,
            "active inertial correction before failure");
    Require(machine.SetInteger(103, mode) && machine.FireTrigger(102), "pending selected trigger");
    auto reference = machine.Clone();
    const auto safe = actor;
    auto referenceActor = actor;
    if (mode == 3)
      actor.position.x = std::numeric_limits<double>::max();
    const auto before = actor;
    const auto frame =
        machine.Tick(actor, 3, mode == 2 ? .5 : .1, 0, world, controller, true,
                     mode == 3 ? SimulationVector{std::numeric_limits<double>::max(), 0, 0}
                               : SimulationVector{});
    Require(!frame && SameState(actor, before) && machine.CurrentState() == std::uint64_t{20} &&
                machine.LastTick() == std::uint64_t{2} && machine.TriggerPending(102) == true,
            "palette/quota/motor failure preserves graph/input trigger/actor/clock");
    Near(machine.StateSeconds(), .05);
    actor = safe;
    if (mode == 1)
      Require(machine.SetInteger(103, 0) && reference->SetInteger(103, 0),
              "host changes failed predicate before retry");
    const double step = mode == 2 ? .05 : .1;
    const auto retried = machine.Tick(actor, 3, step, 0, world, controller),
               expected = reference->Tick(referenceActor, 3, step, 0, world, controller);
    Require(retried && expected && SameState(actor, referenceActor),
            "same tick retries untouched staged history/motor/events");
    SameFrame(*retried, *expected);
    Require(machine.TriggerPending(102) == (mode == 1),
            "trigger consumes only accepted selected edge");
    Require(machine.FireTrigger(102) && !machine.Tick(actor, 3, .1, 0, world, controller) &&
                machine.TriggerPending(102) == true,
            "duplicate tick cannot consume another trigger");
  }
  auto wall = Program();
  AuthoredCharacterStateMachine collision;
  Require(Bind(collision, wall, Clips()) && collision.SetInteger(103, Exact), "wall state owner");
  CharacterState actor;
  Require(collision.Tick(actor, 1, 0, 0, world, controller).has_value() &&
              collision.FireTrigger(102) &&
              world.AddBody({2, {.8, 0, -10}, {1, 5, 10}, false, false, {}}),
          "actual transition wall");
  auto blocked = collision.Tick(actor, 2, .5, 0, world, controller);
  Require(blocked && blocked->state == 50 && actor.position.x == 0 &&
              blocked->playback.events.size() == 2 && collision.TriggerPending(102) == false,
          "accepted collision interval publishes state/events/consumption once");
  Near(blocked->playback.movement.motion_error.x, 1.5);
  Require(world.RemoveBody(2), "remove state wall");
  auto after = collision.Tick(actor, 3, .1, 0, world, controller);
  Require(after && after->state == 10 && after->playback.events.empty(),
          "completed attack moves to idle without replay");
  Near(actor.position.x, 0);
}
void Replay() {
  auto p = Program(), reordered = p;
  std::ranges::reverse(reordered.states);
  std::ranges::reverse(reordered.parameters);
  std::ranges::reverse(reordered.transitions);
  const auto clips = Clips();
  AuthoredCharacterStateMachine first, second;
  AuthoredCharacterPlayer explicitPlayer;
  Require(Bind(first, p, clips) && Bind(second, reordered, clips) &&
              explicitPlayer.Bind(1, 77, Parents, Inverse(), clips),
          "canonical state programs and independent explicit player");
  Require(first.SetInteger(103, Exact) && second.SetInteger(103, Exact),
          "replay integer condition");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState a, b, c;
  Require(first.Tick(a, 0, 0, 0, world, controller).has_value() &&
              second.Tick(b, 0, 0, 0, world, controller).has_value() &&
              explicitPlayer.Tick(c, {1, 0, 0}, 0, 0, 0, world, controller).has_value(),
          "three replay bootstraps");
  std::uint64_t state = 10;
  double phase = 0, elapsed = 0, x = 0, z = 0;
  bool pending = false, completed = false;
  constexpr double dt = 1.0 / 128;
  for (std::uint64_t tick = 1; tick <= 1024; ++tick) {
    const double speed = double((tick / 32) % 3 == 0 ? 0 : (tick / 32) % 3 == 1 ? 1 : 4);
    const bool grounded = tick % 101 != 0, ready = tick % 19 != 0;
    Require(first.SetFloat(100, speed) && second.SetFloat(100, speed) &&
                first.SetBool(101, grounded) && second.SetBool(101, grounded),
            "replay typed inputs");
    if (tick % 97 == 0) {
      Require(first.FireTrigger(102) && second.FireTrigger(102), "replay trigger input");
      pending = true;
    }
    std::optional<std::uint64_t> edge;
    std::uint64_t next = state;
    if (ready) {
      if (state == 50) {
        if (completed) {
          next = 10;
          edge = 12;
        }
      } else if (state == 40) {
        if (completed && grounded) {
          next = 10;
          edge = 8;
        }
      } else if (pending) {
        next = 50;
        edge = state == 10 ? 9 : state == 20 ? 10 : 11;
        pending = false;
      } else if (!grounded) {
        next = 40;
        edge = state == 10 ? 5 : state == 20 ? 6 : 7;
      } else if (state == 10 && speed > 0) {
        next = 20;
        edge = 1;
      } else if (state == 20 && speed >= 3) {
        next = 30;
        edge = 2;
      } else if (state == 20 && speed <= 0) {
        next = 10;
        edge = 3;
      } else if (state == 30 && speed < 3) {
        next = 20;
        edge = 4;
      }
    }
    if (edge) {
      state = next;
      phase = 0;
      elapsed = 0;
      completed = false;
    }
    const std::uint64_t clip = state / 10;
    const double yaw = double((tick / 128) % 4) * std::numbers::pi / 2;
    const AuthoredClipCommand command{clip, 0, edge ? .15 : 0.0, edge.has_value()};
    auto reference = explicitPlayer.Tick(c, command, tick, dt, yaw, world, controller, ready);
    auto left = first.Tick(a, tick, dt, yaw, world, controller, ready),
         right = second.Tick(b, tick, dt, yaw, world, controller, ready);
    Require(reference && left && right && SameState(a, b) && SameState(a, c),
            "actual state/player motor replay");
    SameFrame(*left, *right);
    SamePlayback(left->playback, *reference);
    std::vector<std::uint64_t> expectedEvents;
    if (ready) {
      const double duration = state >= 40 ? .5 : 1;
      const double end = state >= 40 ? std::min(duration, phase + dt) : phase + dt;
      const double rootSpeed = state == 10   ? 0
                               : state == 20 ? 2
                               : state == 30 ? 5
                               : state == 40 ? 1
                                             : 3;
      x += std::cos(yaw) * rootSpeed * (end - phase);
      z -= std::sin(yaw) * rootSpeed * (end - phase);
      elapsed += dt;
      if (state == 20)
        for (unsigned cycle = 0; cycle < 2; ++cycle)
          for (auto key :
               std::array<std::pair<double, std::uint64_t>, 3>{{{0, 201}, {.25, 202}, {.75, 203}}})
            if (key.first + cycle > phase && key.first + cycle <= end)
              expectedEvents.push_back(key.second);
      if (state == 30)
        for (unsigned cycle = 0; cycle < 2; ++cycle)
          if (.5 + cycle > phase && .5 + cycle <= end)
            expectedEvents.push_back(302);
      if (state == 50)
        for (auto key : std::array<std::pair<double, std::uint64_t>, 2>{{{.125, 501}, {.5, 502}}})
          if (key.first > phase && key.first <= end)
            expectedEvents.push_back(key.second);
      phase = state >= 40 ? end : (end >= 1 ? end - 1 : end);
      completed = state >= 40 && end == duration;
    }
    Require(left->state == state && left->transition == edge &&
                first.TriggerPending(102) == pending &&
                left->playback.events.size() == expectedEvents.size(),
            "independent fixed graph/event/trigger decision oracle");
    Near(left->state_seconds, elapsed);
    Near(left->playback.clip_seconds, phase);
    Near(a.position.x, x);
    Near(a.position.z, z);
    Near(a.position.y, 0);
    for (std::size_t i = 0; i < expectedEvents.size(); ++i)
      Require(left->playback.events[i].id == expectedEvents[i], "analytic event ordering");
  }
}
CharacterAnimationProgram Small() {
  CharacterAnimationProgram p;
  p.initial_state = 1;
  p.states = {{1, 1, 0}, {2, 2, 0}};
  p.parameters = {{1, false}, {2, 0.0}, {3, std::int64_t{0}}, {4, CharacterAnimationTrigger{}}};
  p.transitions = {Edge(1, 1, 2, 0, {Test(1, Op::Equal, false)})};
  return p;
}
void TransitionPolicy() {
  using Scope = CharacterAnimationTransitionScope;
  const auto clips = Clips();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  // A threshold is evaluated at the next ready boundary, including after a loop wrap.
  auto p = Small();
  p.states[0].start_seconds = .75;
  p.transitions[0].conditions = {Trigger(4)};
  p.transitions[0].exit_normalized_time = 1.25;
  p.transitions[0].minimum_state_seconds = .5;
  p.transitions[0].blend_seconds = 0;
  AuthoredCharacterStateMachine machine;
  CharacterState actor;
  Require(Bind(machine, p, clips) && machine.FireTrigger(4), "exit gate bind and pending trigger");
  auto frame = machine.Tick(actor, 0, 0, 0, world, controller);
  Require(frame && !frame->transition && machine.TriggerPending(4) == true,
          "bootstrap never evaluates exit edges");
  for (std::uint64_t tick = 1; tick <= 2; ++tick) {
    frame = machine.Tick(actor, tick, .25, 0, world, controller);
    Require(frame && frame->state == 1 && !frame->transition,
            "crossing tick cannot anticipate the exit boundary");
  }
  Near(frame->playback.clip_seconds, .25);
  auto held = machine.Tick(actor, 3, 1, 0, world, controller, false);
  Require(held && held->state == 1 && machine.TriggerPending(4) == true &&
              machine.StateSeconds() == .5,
          "hold freezes unwrapped exit progress and trigger");
  frame = machine.Tick(actor, 4, 0, 0, world, controller);
  Require(frame && frame->transition == std::uint64_t{1} && frame->state == 2 &&
              machine.TriggerPending(4) == false,
          "wrapped phase does not lose an already reached exit threshold");
  auto residencyProgram = p;
  residencyProgram.transitions[0].minimum_state_seconds = .75;
  AuthoredCharacterStateMachine residency;
  CharacterState residencyActor;
  Require(Bind(residency, residencyProgram, clips) && residency.FireTrigger(4) &&
              residency.Tick(residencyActor, 0, 0, 0, world, controller).has_value() &&
              residency.Tick(residencyActor, 1, .5, 0, world, controller)->state == 1,
          "independent residency gate setup");
  auto waiting = residency.Tick(residencyActor, 2, .25, 0, world, controller);
  Require(waiting && waiting->state == 1 && !waiting->transition &&
              residency.TriggerPending(4) == true,
          "reached normalized gate cannot bypass minimum residency");
  waiting = residency.Tick(residencyActor, 3, 0, 0, world, controller);
  Require(waiting && waiting->state == 2 && waiting->transition == std::uint64_t{1},
          "both residency and playback gates open at the prior boundary");
  // Both entry offset and nonloop clamp apply, including completed-source admission.
  p = Small();
  p.states[0] = {1, 4, .25};
  p.transitions[0].exit_normalized_time = 1;
  p.transitions[0].require_completed = true;
  Require(Bind(machine, p, clips, 2), "nonloop exit gate");
  Require(machine.Tick(actor, 5, 0, 0, world, controller).has_value(), "new-generation bootstrap");
  frame = machine.Tick(actor, 6, .5, 0, world, controller);
  Require(frame && frame->state == 1 && frame->playback.completed,
          "nonloop endpoint is sampled before exit");
  frame = machine.Tick(actor, 7, 0, 0, world, controller);
  Require(frame && frame->state == 2 && frame->transition == std::uint64_t{1},
          "completed nonloop normalized boundary");
  // A local edge can outrank a global one. At equal priority numeric edge ID decides.
  for (unsigned mode = 0; mode < 3; ++mode) {
    p = Small();
    p.states.push_back({3, 3, 0});
    auto global = Edge(mode == 1 ? 30 : 10, 0, 3, mode == 2 ? -10 : 0, {Trigger(4)});
    global.scope = Scope::AnyState;
    p.transitions = {Edge(20, 1, 2, 0), global};
    AuthoredCharacterStateMachine order;
    CharacterState orderActor;
    Require(Bind(order, p, clips) && order.FireTrigger(4) &&
                order.Tick(orderActor, 0, 0, 0, world, controller).has_value(),
            "global/local shared ordering");
    auto selected = order.Tick(orderActor, 1, 0, 0, world, controller);
    Require(selected && selected->state == (mode == 0 ? 3 : 2) &&
                order.TriggerPending(4) == (mode != 0),
            "priority/ID winner alone consumes its trigger");
    if (mode != 0) {
      selected = order.Tick(orderActor, 2, 0, 0, world, controller);
      Require(selected && selected->state == 3 && selected->transition == global.id,
              "global edge is eligible from another source state");
    }
  }
  for (bool reentry : {false, true}) {
    p = Small();
    auto global = Edge(1, 0, 1, 100, {Trigger(4)});
    global.scope = Scope::AnyState;
    global.allow_any_state_reentry = reentry;
    p.transitions = {global};
    AuthoredCharacterStateMachine self;
    CharacterState selfActor;
    Require(Bind(self, p, clips) && self.Tick(selfActor, 0, 0, 0, world, controller).has_value() &&
                self.FireTrigger(4),
            "explicit any-state self policy");
    auto selected = self.Tick(selfActor, 1, .25, 0, world, controller);
    Require(selected && selected->transition.has_value() == reentry &&
                self.TriggerPending(4) == !reentry,
            "self-ignore retains trigger, opt-in restarts once");
  }
  // Global >1-cycle gates cannot open on a completed nonloop, but are valid for other sources.
  p = Small();
  p.states[0] = {1, 4, 0};
  auto global = Edge(1, 0, 2, 0);
  global.scope = Scope::AnyState;
  global.exit_normalized_time = 2;
  p.transitions = {global};
  AuthoredCharacterStateMachine clamped;
  CharacterState clampedActor;
  Require(Bind(clamped, p, clips) &&
              clamped.Tick(clampedActor, 0, 0, 0, world, controller).has_value(),
          "dynamic any-state nonloop clamp");
  for (std::uint64_t tick = 1; tick <= 4; ++tick)
    Require(clamped.Tick(clampedActor, tick, 1, 0, world, controller)->state == 1,
            "nonloop residency cannot fabricate extra playback cycles");
  // Metadata rejection preserves the complete accepted generation/tick/trigger owner.
  p = Small();
  p.transitions[0].exit_normalized_time = 1024;
  AuthoredCharacterStateMachine limits;
  CharacterState limitActor;
  Require(Bind(limits, p, clips) && limits.FireTrigger(4) &&
              limits.Tick(limitActor, 0, 0, 0, world, controller).has_value(),
          "exact1024 normalized-cycle admission");
  auto shortClips = clips;
  *std::ranges::find(shortClips, std::uint64_t{1}, &AuthoredCharacterClip::id) =
      Clip(1, 1e-6, true, 1, 0);
  AuthoredCharacterStateMachine cycles;
  CharacterState cycleActor;
  Require(Bind(cycles, p, shortClips) &&
              cycles.Tick(cycleActor, 0, 0, 0, world, controller).has_value(),
          "exact1024 cycle execution bootstrap");
  auto reached = cycles.Tick(cycleActor, 1, 1024 * 1e-6, 0, world, controller);
  Require(reached && reached->state == 1 && !reached->transition,
          "one tick may cross1024 loops without an early transition");
  reached = cycles.Tick(cycleActor, 2, 0, 0, world, controller);
  Require(reached && reached->state == 2 && reached->transition == std::uint64_t{1},
          "all1024 crossed loops survive wrapped phase at next boundary");
  for (unsigned mode = 0; mode < 8; ++mode) {
    auto invalid = p;
    auto &edge = invalid.transitions[0];
    if (mode == 0)
      edge.exit_normalized_time = -1;
    if (mode == 1)
      edge.exit_normalized_time = 1024.0001;
    if (mode == 2)
      edge.exit_normalized_time = std::numeric_limits<double>::quiet_NaN();
    if (mode == 3)
      edge.exit_normalized_time = std::numeric_limits<double>::infinity();
    if (mode == 4)
      edge.scope = static_cast<Scope>(255);
    if (mode == 5)
      edge.scope = Scope::AnyState; // Nonzero from is ambiguous and rejected.
    if (mode == 6)
      edge.allow_any_state_reentry = true;
    if (mode == 7)
      invalid.states[0].clip = 4; // Local nonloop cannot reach1024 cycles.
    Require(!Bind(limits, invalid, clips, 2) && limits.Generation() == 1 &&
                limits.LastTick() == std::uint64_t{0} && limits.TriggerPending(4) == true,
            "invalid policy preserves live owner");
  }
  // A global trigger with a reached exit gate must survive a real event-quota refusal.
  p = Small();
  p.states.push_back({3, 5, 0});
  global = Edge(1, 0, 3, 0, {Trigger(4)});
  global.scope = Scope::AnyState;
  global.exit_normalized_time = .25;
  p.transitions = {global};
  AuthoredCharacterLayer layer;
  layer.duration = 1;
  layer.looping = true;
  layer.additive.id = 9;
  layer.additive.reference.resize(2);
  layer.additive.mask = {0, 1};
  std::vector<JointPose> overlay(2);
  overlay[1].translation.y = 1;
  Require(layer.additive.poses.Build(2, overlay), "actual global-policy overlay");
  AuthoredCharacterStateMachine rollback;
  CharacterState rollbackActor;
  const std::array active{AuthoredLayerCommand{9, .5, .5F}};
  Require(
      rollback.Bind(1, 77, Parents, Inverse(), clips, p, {1, 1}, {}, std::span(&layer, 1)) &&
          rollback.Tick(rollbackActor, 0, 0, 0, world, controller, true, {}, active).has_value() &&
          rollback.Tick(rollbackActor, 1, .25, 0, world, controller, true, {}, active)
              .has_value() &&
          rollback.FireTrigger(4),
      "global exit transaction with live layer clock");
  auto clone = rollback.Clone();
  auto cloneActor = rollbackActor;
  const auto before = rollbackActor;
  Require(!rollback.Tick(rollbackActor, 2, .5, 0, world, controller, true, {}, active) &&
              rollback.LastTick() == std::uint64_t{1} &&
              rollback.CurrentState() == std::uint64_t{1} && rollback.TriggerPending(4) == true &&
              SameState(before, rollbackActor),
          "real incoming event quota preserves global gate/trigger/layers/actor/tick");
  auto recovered = rollback.Tick(rollbackActor, 2, .125, 0, world, controller, true, {}, active);
  auto expected = clone->Tick(cloneActor, 2, .125, 0, world, controller, true, {}, active);
  Require(recovered && expected && recovered->state == 3 &&
              recovered->transition == std::uint64_t{1} && rollback.TriggerPending(4) == false &&
              SameState(rollbackActor, cloneActor),
          "same tick retries global gated transition once");
  SameFrame(*recovered, *expected);
  Require(recovered->playback.layers == expected->playback.layers,
          "global retry keeps independent layer clocks");
  Near(recovered->playback.layers[0].clip_seconds, .875);
  Near(rollbackActor.position.x, .375);
  // Independent scalar source-time, priority, global self-ignore and root oracle over1024 ticks.
  p = Small();
  p.states.push_back({3, 5, 0});
  global = Edge(1, 0, 3, 10, {Trigger(4)});
  global.scope = Scope::AnyState;
  global.exit_normalized_time = .5;
  auto leaveIdle = Edge(2, 1, 2, 0), leaveWalk = Edge(3, 2, 1, 0), leaveAttack = Edge(4, 3, 1, 0);
  leaveIdle.exit_normalized_time = 1.25;
  leaveWalk.exit_normalized_time = .75;
  leaveAttack.require_completed = true;
  p.transitions = {leaveWalk, leaveAttack, global, leaveIdle};
  for (auto &edge : p.transitions)
    edge.blend_seconds = 0;
  AuthoredCharacterStateMachine replay, reordered;
  Require(Bind(replay, p, clips), "global-policy replay");
  std::ranges::reverse(p.states);
  std::ranges::reverse(p.transitions);
  Require(Bind(reordered, p, clips), "reordered global-policy replay");
  CharacterState replayActor, reorderedActor;
  std::uint64_t state = 1;
  double elapsed = 0, clock = 0, position = 0;
  bool pending = false;
  for (std::uint64_t tick = 0; tick < 1024; ++tick) {
    if (tick % 37 == 0) {
      Require(replay.FireTrigger(4) && reordered.FireTrigger(4), "replay host trigger");
      pending = true;
    }
    const bool ready = tick == 0 || tick % 19 != 0;
    const double dt = tick == 0 || tick % 23 == 0 ? 0 : .125;
    std::optional<std::uint64_t> selected;
    if (ready && tick) {
      if (pending && state != 3 && elapsed >= .5) {
        selected = 1;
        state = 3;
        pending = false;
      } else if (state == 1 && elapsed >= 1.25) {
        selected = 2;
        state = 2;
      } else if (state == 2 && elapsed >= .75) {
        selected = 3;
        state = 1;
      } else if (state == 3 && clock == .5) {
        selected = 4;
        state = 1;
      }
    }
    if (selected)
      elapsed = clock = 0;
    if (ready) {
      const double end = state == 3 ? std::min(.5, clock + dt) : clock + dt;
      position += (state == 1 ? 0 : state == 2 ? 2 : 3) * (end - clock);
      clock = state == 3 ? end : std::fmod(end, 1);
      elapsed += dt;
    }
    auto actual = replay.Tick(replayActor, tick, dt, 0, world, controller, ready);
    auto second = reordered.Tick(reorderedActor, tick, dt, 0, world, controller, ready);
    Require(actual && second && actual->state == state && actual->transition == selected &&
                replay.TriggerPending(4) == pending && SameState(replayActor, reorderedActor),
            "independent1024 global/local/gate/trigger decisions");
    SameFrame(*actual, *second);
    Near(actual->state_seconds, elapsed);
    Near(actual->playback.clip_seconds, clock);
    Near(replayActor.position.x, position);
    Near(actual->playback.pose.joints[1].translation.y, state == 1   ? 1 + clock
                                                        : state == 2 ? 2 + clock
                                                                     : 8 + 2 * clock);
  }
  std::cout
      << "ANIMATION_TRANSITION_POLICY global=1 ordering=1 reentry=1 normalized=1 loop_wrap=1 "
         "nonloop_clamp=1 boundary_hold=1 metadata=1 rollback_layers=1 same_tick=1 replay1024=1\n";
}

void Limits() {
  const auto clips = Clips();
  auto base = Small();
  AuthoredCharacterStateMachine machine;
  Require(Bind(machine, base, clips) && machine.FireTrigger(4), "limits base");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(machine.Tick(actor, 7, 0, 0, world, controller).has_value(), "limits bootstrap");
  for (unsigned kind = 0; kind < 23; ++kind) {
    auto bad = base;
    switch (kind) {
    case 0:
      bad.states[0].id = 0;
      break;
    case 1:
      bad.states[1].id = 1;
      break;
    case 2:
      bad.initial_state = 99;
      break;
    case 3:
      bad.states[0].clip = 99;
      break;
    case 4:
      bad.states[0].start_seconds = 1;
      break;
    case 5:
      bad.parameters[0].id = 0;
      break;
    case 6:
      bad.parameters[1].id = 1;
      break;
    case 7:
      bad.parameters[1].initial = std::numeric_limits<double>::quiet_NaN();
      break;
    case 8:
      bad.parameters[3].initial = CharacterAnimationTrigger{true};
      break;
    case 9:
      bad.transitions[0].id = 0;
      break;
    case 10:
      bad.transitions.push_back(bad.transitions[0]);
      break;
    case 11:
      bad.transitions[0].from = 99;
      break;
    case 12:
      bad.transitions[0].to = 99;
      break;
    case 13:
      bad.transitions[0].blend_seconds = 61;
      break;
    case 14:
      bad.transitions[0].minimum_state_seconds = -1;
      break;
    case 15:
      bad.transitions[0].minimum_state_seconds = 86401;
      break;
    case 16:
      bad.transitions[0].require_completed = true;
      break;
    case 17:
      bad.transitions[0].conditions[0].parameter = 99;
      break;
    case 18:
      bad.transitions[0].conditions[0].comparison = Op(255);
      break;
    case 19:
      bad.transitions[0].conditions[0].value = 1.0;
      break;
    case 20:
      bad.transitions[0].conditions[0].comparison = Op::Less;
      break;
    case 21:
      bad.transitions[0].conditions = {Test(4, Op::Equal, CharacterAnimationTrigger{})};
      break;
    default:
      bad.transitions[0].conditions = {Test(4, Op::Triggered, CharacterAnimationTrigger{true})};
      break;
    }
    Require(!Bind(machine, bad, clips, 2) && machine.Generation() == 1 &&
                machine.CurrentState() == std::uint64_t{1} &&
                machine.LastTick() == std::uint64_t{7} && machine.TriggerPending(4) == true,
            "invalid program replacement preserves live graph/trigger/tick");
  }
  Require(!Bind(machine, base, {}, 2) && !machine.Bind(2, 0, Parents, Inverse(), clips, base),
          "catalog/skeleton failure preserves machine");
  auto capacity = Small();
  capacity.states.clear();
  capacity.parameters.clear();
  capacity.transitions.clear();
  for (std::uint64_t id = 1; id <= 64; ++id) {
    capacity.states.push_back({id, 1, 0});
    capacity.parameters.push_back({id, false});
  }
  for (std::uint64_t id = 1; id <= 256; ++id) {
    auto edge = Edge(id, 1, 2, std::int32_t(id % 5));
    for (std::uint64_t param = 1; param <= 8; ++param)
      edge.conditions.push_back(Test(param, Op::Equal, false));
    capacity.transitions.push_back(std::move(edge));
  }
  capacity.transitions[0].priority = std::numeric_limits<std::int32_t>::min();
  capacity.transitions[1].priority = std::numeric_limits<std::int32_t>::max();
  AuthoredCharacterStateMachine maximum;
  Require(Bind(maximum, capacity, clips),
          "exact64 states/64 typed params/256 transitions/eight conditions");
  CharacterState maxActor;
  Require(maximum.Tick(maxActor, 0, 0, 0, world, controller).has_value() &&
              maximum.Tick(maxActor, 1, 0, 0, world, controller)->transition == std::uint64_t{2},
          "extreme priority compares without negation overflow");
  for (unsigned kind = 0; kind < 4; ++kind) {
    auto bad = capacity;
    if (kind == 0)
      bad.states.push_back({65, 1, 0});
    if (kind == 1)
      bad.parameters.push_back({65, false});
    if (kind == 2)
      bad.transitions.push_back(Edge(257, 1, 2, 0));
    if (kind == 3)
      bad.transitions[0].conditions.push_back(Test(1, Op::Equal, false));
    Require(!Bind(maximum, bad, clips, 2), "one-past graph capacity refuses");
  }
  auto clone = machine.Clone();
  machine.Reset();
  Require(clone->TriggerPending(4) == true && clone->CurrentState() == std::uint64_t{1} &&
              clone->LastTick() == std::uint64_t{7},
          "clone mutable parameters/state independent");
  Require(machine.SetFloat(2, -0.0) && machine.GetFloat(2) == 0 &&
              !std::signbit(*machine.GetFloat(2)),
          "canonical signed-zero input");
  std::cout << "ANIMATION_STATE_LIMITS states64=1 params64=1 transitions256=1 conditions8=1 "
               "metadata=1 ownership=1 clone=1 generation=1 priorities=1 transactional=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "limits")
      Limits();
    else if (argc == 2 && std::string_view(argv[1]) == "policy")
      TransitionPolicy();
    else {
      PriorityAndTypes();
      GatesAndRestarts();
      HoldsResetAndOwnership();
      Rollback();
      Replay();
      std::cout
          << "ANIMATION_STATE typed=1 int64=1 priority=1 conditions=1 trigger_commit=1 boundary=1 "
             "reentry=1 hold_reset=1 actual_motor=1 rollback=1 same_tick=1 replay1024=1\n";
    }
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
