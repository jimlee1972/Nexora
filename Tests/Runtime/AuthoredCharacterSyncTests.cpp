#include "Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, double tolerance = 3e-5) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance * (1 + std::abs(expected)))
    throw std::runtime_error("sync reference actual=" + std::to_string(actual) +
                             " expected=" + std::to_string(expected));
}
const std::array<std::int32_t, 2> Parents{-1, 0};
const std::array<math::Matrix4, 2> Inverse{};
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "actual floor");
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
AuthoredCharacterClip Clip(std::uint64_t id, double duration, std::vector<SyncMarker> markers) {
  AuthoredCharacterClip c;
  c.id = id;
  c.duration = duration;
  c.looping = true;
  c.sync_markers = std::move(markers);
  std::vector<JointPose> poses(4);
  poses[0].translation.x = 100;
  poses[2].translation.x = 200;
  poses[1].translation.y = float(id) / 10;
  poses[3].translation.y = float(id) / 10 + 1;
  Require(c.poses.Build(2, poses), "real compressed sync source");
  RootTranslationTrack root;
  const std::array keys{RootTranslationKey{0, {100, 0, 0}},
                        RootTranslationKey{duration / 2, {100 + float(duration / 2), 0, 0}},
                        RootTranslationKey{duration, {100 + float(2 * duration), 0, 0}}};
  Require(root.Build(duration, keys), "nonuniform actual root curve");
  c.root = root;
  ClipEventTrack events;
  const std::array eventKeys{ClipEventKey{0, id * 100, 0},
                             ClipEventKey{duration / 4, id * 100 + 1, 1},
                             ClipEventKey{duration * .75, id * 100 + 2, 2}};
  Require(events.Build(duration, true, eventKeys), "actual events");
  c.events = events;
  return c;
}
std::vector<AuthoredCharacterClip> Clips() {
  return {Clip(20, 1, {{"A", 0}, {"B", .5}}), Clip(10, 2, {{"B", .2}, {"A", 1.4}}),
          Clip(30, 3, {{"X", 0}, {"Y", 1.5}})};
}
bool Bind(AuthoredCharacterPlayer &p, std::span<const AuthoredCharacterClip> c,
          std::uint64_t generation = 1) {
  return p.Bind(generation, 77, Parents, Inverse, c);
}
double Duration(std::uint64_t id) { return id == 20 ? 1 : id == 10 ? 2 : 3; }
// Independent analytic map for the two nonuniform cyclic intervals, and normalized fallback.
double Map(std::uint64_t from, double time, std::uint64_t to, AuthoredClipSync mode) {
  if (from == to)
    return time;
  if (mode == AuthoredClipSync::MarkersOrPhase && from == 20 && to == 10) {
    const double at = time < .5 ? 1.4 + 1.6 * time : .2 + 2.4 * (time - .5);
    return at >= 2 ? at - 2 : at;
  }
  if (mode == AuthoredClipSync::MarkersOrPhase && from == 10 && to == 20)
    return time >= 1.4 ? (time - 1.4) * .625
           : time < .2 ? (time + .6) * .625
                       : .5 + (time - .2) * (5.0 / 12);
  return time / Duration(from) * Duration(to);
}
double Integral(double t, double duration) {
  const double cycles = std::floor(t / duration), phase = t - cycles * duration;
  return cycles * 2 * duration +
         (phase <= duration / 2 ? phase : duration / 2 + 3 * (phase - duration / 2));
}
void Events(const AuthoredCharacterFrame &f, double begin, double end, double duration) {
  std::size_t index = 0;
  for (unsigned cycle = 0; cycle <= 2; ++cycle) {
    const std::array offsets{0.0, duration / 4, duration * .75};
    for (std::size_t k = 0; k < offsets.size(); ++k) {
      const auto at = cycle * duration + offsets[k];
      if (at <= begin || at > end)
        continue;
      Require(index < f.events.size(), "all incoming-only event occurrences");
      const auto &event = f.events[index++];
      Require(event.id == f.clip * 100 + k && event.payload == k && event.cycle == cycle,
              "independent event identity and cycle");
      Near(event.elapsed_seconds, at - begin);
    }
  }
  Require(index == f.events.size(), "no retroactive skipped-root/entry events");
}
void Clocks() {
  auto clips = Clips();
  AuthoredCharacterPlayer p;
  Require(Bind(p, clips), "bind owned markers");
  clips.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(p.Tick(actor, {20, .25, 0}, 1, 0, 0, world, controller).has_value(),
          "bootstrap actual outgoing phase");
  auto f = p.Tick(actor, {10, .1, 0, false, AuthoredClipSync::MarkersOrPhase}, 2, .1, 0, world,
                  controller);
  Require(f && f->synchronization && f->synchronization->marker_synced,
          "real SyncGroup cyclic entry");
  Near(f->synchronization->incoming_seconds, 1.8);
  Near(f->clip_seconds, 1.9);
  Near(f->pose.joints[1].translation.y, 1.95);
  Near(f->pose.skinning_matrices[1][7], 1.95);
  Near(actor.position.x, .3);
  Require(f->events.empty() && f->pose.root_motion.x == 0, "mapped root once, no skipped events");
  auto next = p.Tick(actor, {10, .1, 0, false, AuthoredClipSync::MarkersOrPhase}, 3, .2, 0, world,
                     controller);
  Require(next && !next->synchronization, "no continuous clock remapping");
  Near(next->clip_seconds, .1);
  Near(actor.position.x, .7);
  Events(*next, 1.9, 2.1, 2);
  auto same = p.Tick(actor, {10, 1.7, 0, true, AuthoredClipSync::NormalizedPhase}, 4, 0, 0, world,
                     controller);
  Require(same && same->synchronization && !same->synchronization->marker_synced,
          "same clip restart maps its current phase");
  Near(same->clip_seconds, .1);
  auto cut = p.Tick(actor, {20, .8, 0}, 5, 0, 0, world, controller);
  Require(cut && !cut->synchronization, "legacy explicit start retained by default");
  Near(cut->clip_seconds, .8);
  auto before = cut->pose.skinning_matrices;
  auto blend = p.Tick(actor, {10, 0, .2, false, AuthoredClipSync::MarkersOrPhase}, 6, 0, 0, world,
                      controller);
  Require(blend && blend->synchronization,
          "visible inertial history starts at same mapped pose boundary");
  for (std::size_t joint = 0; joint < before.size(); ++joint)
    for (std::size_t entry = 0; entry < before[joint].size(); ++entry)
      Near(blend->pose.skinning_matrices[joint][entry], before[joint][entry]);
  auto completed = p.Tick(actor, {10}, 7, .2, 0, world, controller);
  Require(completed.has_value(), "mapped incoming history completes");
  Near(completed->pose.joints[1].translation.y, 1 + completed->clip_seconds / 2);
  auto clone = p.Clone();
  auto cloneActor = actor;
  auto a = p.Tick(actor, {30, 0, 0, false, AuthoredClipSync::MarkersOrPhase}, 8, .1, 0, world,
                  controller);
  auto b = clone->Tick(cloneActor, {30, 0, 0, false, AuthoredClipSync::MarkersOrPhase}, 8, .1, 0,
                       world, controller);
  Require(a && b && a->synchronization == b->synchronization && SameActor(actor, cloneActor) &&
              !a->synchronization->marker_synced,
          "owning clone and normalized fallback");
  auto triple = Clips();
  triple.push_back(Clip(40, 1, {{"A", 0}, {"B", .25}, {"C", .75}}));
  triple.push_back(Clip(50, 2, {{"B", .1}, {"C", .9}, {"A", 1.5}}));
  triple.push_back(Clip(60, 2, {{"A", 0}, {"C", .5}, {"B", 1.2}}));
  for (auto target : {50ULL, 60ULL}) {
    AuthoredCharacterPlayer cyclic;
    Require(Bind(cyclic, triple), "three-marker catalog");
    CharacterState s;
    Require(cyclic.Tick(s, {40, .5, 0}, 1, 0, 0, world, controller).has_value(),
            "triple outgoing clock");
    auto mapped = cyclic.Tick(s, {target, 0, 0, false, AuthoredClipSync::MarkersOrPhase}, 2, 0, 0,
                              world, controller);
    Require(mapped && mapped->synchronization &&
                mapped->synchronization->marker_synced == (target == 50),
            "cyclic order versus incompatible order");
    Near(mapped->clip_seconds, target == 50 ? .5 : 1);
  }
  // Continuous actual character replay against independent piecewise clocks/root/event oracles.
  AuthoredCharacterPlayer replay;
  Require(Bind(replay, Clips()), "replay catalog");
  CharacterState s;
  Require(replay.Tick(s, {20, .25, 0}, 0, 0, .3, world, controller).has_value(),
          "replay bootstrap");
  std::uint64_t clip = 20;
  double time = .25, position = 0;
  for (std::uint64_t tick = 1; tick <= 2048; ++tick) {
    const std::array<std::uint64_t, 3> choices{10, 30, 20};
    const auto target = tick % 11 == 0 ? choices[(tick / 11) % 3] : clip;
    const bool restart = tick % 37 == 0, hold = tick % 53 == 0;
    const auto mode =
        tick % 2 ? AuthoredClipSync::MarkersOrPhase : AuthoredClipSync::NormalizedPhase;
    const double dt = double(1 + tick % 7) / 64, oldTime = time;
    const auto oldClip = clip;
    auto frame =
        replay.Tick(s, {target, .125, 0, restart, mode}, tick, dt, .3, world, controller, !hold);
    Require(frame.has_value(), "actual long sync character replay");
    if (hold) {
      Require(frame->streaming_pending && !frame->synchronization && frame->events.empty(),
              "hold does not queue sync entries");
      Near(frame->clip_seconds, time);
      continue;
    }
    const bool entry = target != clip || restart;
    if (entry)
      time = Map(clip, time, target, mode);
    const double begin = time, end = time + dt, d = Duration(target);
    const auto root = Integral(end, d) - Integral(begin, d);
    position += root;
    time = std::fmod(end, d);
    clip = target;
    Require(frame->synchronization.has_value() == entry && frame->switched == entry,
            "only actual accepted entries map clocks");
    if (entry) {
      Near(frame->synchronization->outgoing_seconds, oldTime);
      Near(frame->synchronization->incoming_seconds, begin);
      const bool markers = mode == AuthoredClipSync::MarkersOrPhase &&
                           (oldClip == clip || (oldClip != 30 && clip != 30));
      Require(frame->synchronization->marker_synced == markers,
              "explicit marker fallback identity");
    }
    Near(frame->clip_seconds, time);
    Near(frame->world_root_motion.x, std::cos(.3) * root);
    Near(frame->world_root_motion.z, -std::sin(.3) * root);
    Near(s.position.x, std::cos(.3) * position, 1e-4);
    Near(s.position.z, -std::sin(.3) * position, 1e-4);
    Near(frame->pose.joints[1].translation.y, double(clip) / 10 + time / d);
    Near(frame->pose.skinning_matrices[1][7], double(clip) / 10 + time / d);
    Events(*frame, begin, end, d);
  }
  Require(replay.Seek(.1), "seek current synced clip");
  Require(!replay.Tick(s, {clip, 0, 0, true, AuthoredClipSync::MarkersOrPhase}, 2049, 0, 0, world,
                       controller),
          "seek clears synchronization source history");
  Require(replay.Tick(s, {clip}, 2049, 0, 0, world, controller).has_value(),
          "same-tick ordinary rebootstrap");
  replay.Reset();
  Require(!replay.CurrentClip() && replay.LastTick() == 2049,
          "reset does not reopen tick identity");
  std::cout
      << "AUTHORED_SYNC_CLOCK markers=1 cyclic=1 fallback=1 normalized=1 same_clip=1 default_off=1 "
         "root_events=1 actual_pose=1 history=1 ownership=1 clone=1 hold_seek=1 replay2048=1\n";
}
void Limits() {
  auto clips = Clips();
  AuthoredCharacterPlayer p;
  Require(Bind(p, clips), "live limits owner");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState s;
  Require(p.Tick(s, {20, .25}, 1, 0, 0, world, controller).has_value(),
          "live clock for atomic refusal");
  for (unsigned which = 0; which < 12; ++which) {
    auto bad = clips;
    auto &c = bad[0];
    if (which == 0)
      c.sync_markers.resize(1);
    if (which == 1)
      c.sync_markers.resize(257);
    if (which == 2)
      c.sync_markers[1].name = "A";
    if (which == 3)
      c.sync_markers[0].name.clear();
    if (which == 4)
      c.sync_markers[0].name.assign(65, 'x');
    if (which == 5)
      c.sync_markers[0].time = -1;
    if (which == 6)
      c.sync_markers[1].time = 1;
    if (which == 7)
      c.sync_markers[1].time = 0;
    if (which == 8)
      c.sync_markers[0].time = std::numeric_limits<double>::quiet_NaN();
    if (which == 9)
      c.sync_markers[1].time = std::numeric_limits<double>::infinity();
    if (which == 10)
      std::ranges::reverse(c.sync_markers);
    if (which == 11)
      c.looping = false;
    Require(!Bind(p, bad, 2) && p.Generation() == 1 && p.LastTick() == 1 && p.CurrentTime() == .25,
            "invalid marker bind preserves live catalog/history");
  }
  for (unsigned which = 0; which < 3; ++which) {
    auto input = AuthoredClipCommand{10, 0, 0, false, AuthoredClipSync::MarkersOrPhase};
    if (which == 0)
      input.synchronization = static_cast<AuthoredClipSync>(255);
    if (which == 1)
      input.start_seconds = std::numeric_limits<double>::quiet_NaN();
    if (which == 2)
      input.start_seconds = 2;
    const auto old = s;
    Require(!p.Tick(s, input, 2, .1, 0, world, controller) && p.LastTick() == 1 &&
                SameActor(s, old),
            "sync command validation is transactional");
  }
  auto maximum = Clips();
  maximum.resize(1);
  maximum[0].sync_markers.clear();
  for (unsigned i = 0; i < 256; ++i) {
    auto digits = std::to_string(1000 + i);
    maximum[0].sync_markers.push_back({std::string(60, 'x') + digits, double(i) / 256});
  }
  auto source = maximum.front();
  for (std::uint64_t id = 2; id <= 64; ++id) {
    auto c = source;
    c.id = 100 + id;
    maximum.push_back(std::move(c));
  }
  Require(Bind(p, maximum, 2), "full64 clips/256 markers/64 name bytes");
  maximum.push_back(source);
  Require(!Bind(p, maximum, 3), "65 clips refuse before marker copying");
  auto nonloop = Clips();
  nonloop[0].looping = false;
  nonloop[0].sync_markers.clear();
  nonloop[0].events.reset();
  AuthoredCharacterPlayer mixed;
  Require(Bind(mixed, nonloop), "nonloop with no markers retains legacy admission");
  CharacterState other;
  Require(mixed.Tick(other, {20}, 1, 0, 0, world, controller).has_value() &&
              !mixed.Tick(other, {10, 0, 0, false, AuthoredClipSync::NormalizedPhase}, 2, 0, 0,
                          world, controller),
          "nonloop outgoing refuses explicit sync");
  Require(mixed.Tick(other, {10}, 2, 0, 0, world, controller).has_value() &&
              !mixed.Tick(other, {20, 0, 0, false, AuthoredClipSync::MarkersOrPhase}, 3, 0, 0,
                          world, controller),
          "nonloop incoming refuses explicit sync");
  CharacterAnimationProgram graph{1, {{1, 20}, {2, 10}}, {}, {{1, 1, 2, 0, {}}}};
  graph.transitions[0].synchronization = AuthoredClipSync::MarkersOrPhase;
  AuthoredCharacterStateMachine machine;
  Require(!machine.Bind(1, 77, Parents, Inverse, nonloop, graph),
          "compile rejects nonloop sync source");
  graph.transitions[0].from = 2;
  graph.transitions[0].to = 1;
  Require(!machine.Bind(1, 77, Parents, Inverse, nonloop, graph),
          "compile rejects nonloop sync target");
  graph.transitions[0].from = 0;
  graph.transitions[0].to = 2;
  graph.transitions[0].scope = CharacterAnimationTransitionScope::AnyState;
  Require(!machine.Bind(1, 77, Parents, Inverse, nonloop, graph),
          "AnyState validates all potential sources");
  graph.transitions[0].synchronization = static_cast<AuthoredClipSync>(255);
  Require(!machine.Bind(1, 77, Parents, Inverse, Clips(), graph),
          "compile rejects unknown sync enum");
  std::cout << "AUTHORED_SYNC_LIMITS markers256=1 bytes64=1 clips64=1 metadata=1 commands=1 "
               "nonloop=1 any_state=1 transactional=1\n";
}
void StateMotor() {
  auto clips = Clips();
  CharacterAnimationProgram graph{
      1,
      {{1, 20, .25}, {2, 10, 0}, {3, 30, 0}},
      {{99, CharacterAnimationTrigger{}}},
      {{1, 1, 2, 0, {{99, CharacterAnimationCompare::Triggered, CharacterAnimationTrigger{}}}, .2},
       {2, 2, 3, 0, {}}}};
  graph.transitions[0].synchronization = AuthoredClipSync::MarkersOrPhase;
  graph.transitions[1].exit_normalized_time = 1;
  graph.transitions[1].synchronization = AuthoredClipSync::NormalizedPhase;
  graph.transitions[1].blend_seconds = 0;
  AuthoredCharacterLayer layer;
  layer.duration = 1;
  layer.looping = true;
  layer.additive.id = 9;
  layer.additive.reference.resize(2);
  layer.additive.mask = {0, 1};
  std::vector<JointPose> overlays(2);
  overlays[1].translation.y = .25;
  Require(layer.additive.poses.Build(2, overlays), "real masked layer");
  auto bad = layer;
  bad.additive.id = 10;
  bad.additive.mask.clear();
  overlays[0].scale.x = std::numeric_limits<float>::max() / 2;
  overlays[1].scale.x = 4;
  Require(bad.additive.poses.Build(2, overlays), "real finite overflowing palette layer");
  const std::array layers{layer, bad};
  const std::array commands{AuthoredLayerCommand{9, .2, 1}};
  AuthoredCharacterStateMachine machine;
  Require(machine.Bind(1, 77, Parents, Inverse, clips, graph, {1, 1}, {}, layers),
          "compile typed synced states");
  clips.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(machine.Tick(actor, 1, 0, 0, world, controller, true, {}, commands).has_value() &&
              machine.FireTrigger(99),
          "real typed source and trigger");
  auto clone = machine.Clone();
  auto cloneActor = actor;
  const auto old = actor;
  const std::array invalid{AuthoredLayerCommand{10, 0, 1}};
  // Past the .2s inertial blend, the full finite local scales overflow the global palette.
  Require(!machine.Tick(actor, 2, .25, 0, world, controller, true, {}, invalid) &&
              machine.TriggerPending(99) == true && machine.LastTick() == 1 &&
              SameActor(actor, old),
          "palette failure preserves pending synchronized entry");
  Require(!machine.Tick(actor, 2, 1, 0, world, controller, true, {}, commands) &&
              machine.CurrentState() == 1 && machine.TriggerPending(99) == true,
          "mapped event interval quota failure rolls back state and trigger");
  actor.position.x = std::numeric_limits<double>::max();
  const auto overflow = actor;
  Require(!machine.Tick(actor, 2, .1, 0, world, controller, true,
                        {std::numeric_limits<double>::max(), 0, 0}, commands) &&
              SameActor(actor, overflow) && machine.LastTick() == 1,
          "real motor overflow preserves mapped start/history");
  actor = old;
  auto accepted = machine.Tick(actor, 2, .1, 0, world, controller, true, {}, commands);
  auto expected = clone->Tick(cloneActor, 2, .1, 0, world, controller, true, {}, commands);
  Require(accepted && expected && accepted->state == 2 && machine.TriggerPending(99) == false &&
              SameActor(actor, cloneActor) &&
              accepted->playback.synchronization == expected->playback.synchronization &&
              accepted->playback.pose.skinning_matrices ==
                  expected->playback.pose.skinning_matrices,
          "same-tick full state/layer/history/motor transaction matches untouched clone");
  Near(accepted->playback.synchronization->incoming_seconds, 1.8);
  Near(accepted->playback.layers[0].clip_seconds, .3);
  const auto holdTime = accepted->playback.clip_seconds;
  auto held = machine.Tick(actor, 3, .9, 0, world, controller, false, {}, commands);
  Require(held && held->state == 2 && !held->playback.synchronization &&
              held->playback.streaming_pending,
          "hold freezes effective entry and exit threshold");
  Near(held->playback.clip_seconds, holdTime);
  Near(held->state_seconds, .1);
  auto beforeExit = machine.Tick(actor, 4, .1, 0, world, controller, true, {}, commands);
  Require(beforeExit && beforeExit->state == 2 && !beforeExit->transition,
          "exit observes prior accepted boundary");
  auto exited = machine.Tick(actor, 5, 0, 0, world, controller, true, {}, commands);
  Require(exited && exited->state == 3 && exited->transition == 2 &&
              exited->playback.synchronization && !exited->playback.synchronization->marker_synced,
          "normalized exit uses actual synchronized1.8 entry instead of authored0");
  Near(exited->playback.clip_seconds, 0);
  const auto x = actor.position.x;
  Require(world.AddBody({2, {x + .4, 0, -10}, {x + .8, 100, 10}, false, false, {}}), "real wall");
  auto blocked = machine.Tick(actor, 6, .25, 0, world, controller, true, {}, commands);
  Require(blocked.has_value(), "collision accepts incoming time/root/events");
  Near(actor.position.x, x);
  Require(world.RemoveBody(2), "remove wall");
  auto resumed = machine.Tick(actor, 7, .125, 0, world, controller, true, {}, commands);
  Require(resumed && !machine.Tick(actor, 7, .125, 0, world, controller),
          "duplicate cannot replay synchronized root");
  Near(actor.position.x - x, .125);
  graph.transitions[0].scope = CharacterAnimationTransitionScope::AnyState;
  graph.transitions[0].from = 0;
  graph.transitions[0].allow_any_state_reentry = true;
  graph.transitions[0].priority = 1;
  Require(machine.Bind(2, 77, Parents, Inverse, Clips(), graph), "all-loop AnyState sync program");
  Require(machine.Tick(actor, 8, 0, 0, world, controller).has_value() && machine.FireTrigger(99),
          "fresh generation bootstrap");
  auto any = machine.Tick(actor, 9, 0, 0, world, controller);
  Require(any && any->state == 2 && any->playback.synchronization,
          "AnyState forwards selected policy");
  Require(machine.FireTrigger(99), "same clip explicit reentry trigger");
  auto reentry = machine.Tick(actor, 10, 0, 0, world, controller);
  Require(reentry && reentry->transition == 1 && reentry->playback.synchronization &&
              reentry->playback.synchronization->outgoing_clip == 10,
          "AnyState same-clip reentry preserves phase");
  machine.Reset();
  Require(machine.LastTick() == 10 && machine.CurrentState() == 1,
          "reset retains tick and restores initial state");
  std::cout << "AUTHORED_SYNC_STATE actual_state=1 actual_motor=1 root_once=1 triggers=1 layers=1 "
               "quota=1 palette=1 numeric=1 same_tick=1 effective_exit=1 hold=1 wall=1 no_replay=1 "
               "any_reentry=1 reset=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "clocks";
    if (mode == "clocks")
      Clocks();
    else if (mode == "limits")
      Limits();
    else if (mode == "state")
      StateMotor();
    else
      Require(false, "unknown sync test mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
