#include "Nexora/AnimationIntegration/AuthoredCharacterPlayer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double a, double b, double tolerance = 2e-5) {
  if (!std::isfinite(a) || !std::isfinite(b) || std::abs(a - b) > tolerance * (1 + std::abs(b)))
    throw std::runtime_error("authored character reference mismatch: actual=" + std::to_string(a) +
                             " expected=" + std::to_string(b));
}
const std::array<std::int32_t, 2> Parents{-1, 0};
std::array<math::Matrix4, 2> Inverse() {
  std::array<math::Matrix4, 2> v{};
  v[1](1, 3) = -1;
  return v;
}
AuthoredCharacterClip Clip(std::uint64_t id, double duration, bool loop, float y0, float y1,
                           float speed) {
  AuthoredCharacterClip clip;
  clip.id = id;
  clip.duration = duration;
  clip.looping = loop;
  std::vector<JointPose> frames(4);
  frames[0].translation.x = 100;
  frames[2].translation.x = 200;
  frames[1].translation.y = y0;
  frames[3].translation.y = y1;
  Require(clip.poses.Build(2, frames), "actual compressed authored TRS");
  RootTranslationTrack root;
  const std::array keys{RootTranslationKey{0, {100, 0, 0}},
                        RootTranslationKey{duration, {100 + speed * float(duration), 0, 0}}};
  Require(root.Build(duration, keys), "actual nonzero-origin root curve");
  clip.root = root;
  return clip;
}
std::vector<AuthoredCharacterClip> Clips() {
  auto idle = Clip(1, 1, true, 1, 1, 0), walk = Clip(2, 1, true, 2, 3, 2),
       run = Clip(3, .5, false, 4, 6, 5);
  const std::array walkKeys{ClipEventKey{0, 10, 100}, ClipEventKey{.25, 11, 101},
                            ClipEventKey{.75, 12, 102}};
  ClipEventTrack events;
  Require(events.Build(1, true, walkKeys), "walk event track");
  walk.events = events;
  const std::array runKeys{ClipEventKey{.125, 21, 201}, ClipEventKey{.5, 22, 202}};
  Require(events.Build(.5, false, runKeys), "run event track");
  run.events = events;
  return {run, idle, walk}; // Canonical catalog ownership must not depend on source order.
}
bool Bind(AuthoredCharacterPlayer &player, std::span<const AuthoredCharacterClip> clips,
          std::uint64_t generation = 1, AuthoredCharacterConfig config = {}) {
  return player.Bind(generation, 77, Parents, Inverse(), clips, config);
}
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "actual supporting floor");
}
bool SameState(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void SameVisual(const CharacterPoseFrame &a, const CharacterPoseFrame &b) {
  Require(a.skeleton == b.skeleton && a.skinning_matrices == b.skinning_matrices &&
              a.joints.size() == b.joints.size(),
          "independent replay palette ownership");
  for (std::size_t j = 0; j < a.joints.size(); ++j) {
    const auto &x = a.joints[j];
    const auto &y = b.joints[j];
    const std::array left{x.translation.x, x.translation.y, x.translation.z, x.rotation.x,
                          x.rotation.y,    x.rotation.z,    x.rotation.w,    x.scale.x,
                          x.scale.y,       x.scale.z};
    const std::array right{y.translation.x, y.translation.y, y.translation.z, y.rotation.x,
                           y.rotation.y,    y.rotation.z,    y.rotation.w,    y.scale.x,
                           y.scale.y,       y.scale.z};
    Require(left == right, "independent clone full TRS history");
  }
}
void SameFrame(const AuthoredCharacterFrame &a, const AuthoredCharacterFrame &b) {
  Require(a.tick == b.tick && a.clip == b.clip && a.clip_seconds == b.clip_seconds &&
              a.events == b.events && a.switched == b.switched && a.completed == b.completed &&
              a.streaming_pending == b.streaming_pending,
          "independent replay/clone packet");
  Require(a.world_root_motion == b.world_root_motion, "independent root interval replay");
  SameVisual(a.pose, b.pose);
}
void Transitions() {
  auto clips = Clips();
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "bind canonical catalog");
  clips.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(!player.Tick(actor, {1}, 10, .1, 0, world, controller),
          "bootstrap cannot discard a root interval");
  auto initial = player.Tick(actor, {1}, 10, 0, 0, world, controller);
  Require(initial && initial->switched && initial->events.empty(), "zero-time owned bootstrap");
  auto walk = player.Tick(actor, {2, 0, .5}, 11, .25, 0, world, controller);
  Require(walk && walk->switched && walk->events.size() == 1 && walk->events[0].id == 11,
          "incoming-only quarter event");
  Near(walk->pose.joints[1].translation.y, 1.75);
  Near(walk->pose.skinning_matrices[1][7], .75);
  Near(actor.position.x, .5);
  Require(walk->pose.joints[0].translation.x == 0 && walk->pose.root_motion.x == 0,
          "in-place root and separate already-applied authority");
  auto interrupt = player.Tick(actor, {3, 0, .25}, 12, 0, 0, world, controller);
  Require(interrupt && interrupt->switched && interrupt->events.empty(),
          "zero-time incoming clip interruption");
  Near(interrupt->pose.joints[1].translation.y, 1.75);
  Near(actor.position.x, .5);
  auto run = player.Tick(actor, {3, 0, .25}, 13, .125, 0, world, controller);
  Require(run && run->events.size() == 1 && run->events[0].id == 21,
          "incoming event after interruption");
  // Independent quintic: A(.5)=.5, B(.5)=.15625; residual=-2.25, velocity=3, duration=.25.
  Near(run->pose.joints[1].translation.y, 4.5 - 2.25 * .5 + 3 * .25 * .15625);
  Near(actor.position.x, 1.125);
  auto again = player.Tick(actor, {2, .5, .2}, 14, 0, 0, world, controller);
  Require(again.has_value(), "repeated visible interruption");
  Near(again->pose.joints[1].translation.y, run->pose.joints[1].translation.y);
  auto done = player.Tick(actor, {2, .5, .2}, 15, .4, 0, world, controller);
  Require(done && done->events.size() == 1 && done->events[0].id == 12,
          "only selected accepted interval emits");
  Near(done->pose.joints[1].translation.y, 2.9);
  Near(actor.position.x, 1.925);
  auto seam = player.Tick(actor, {2}, 16, .2, 0, world, controller);
  Require(seam && seam->events.size() == 1 && seam->events[0].id == 10, "one loop seam event");
  Near(player.CurrentTime(), .1);
  Near(actor.position.x, 2.325);
  auto restarted = player.Tick(actor, {2, .4, 0, true}, 17, .2, 0, world, controller);
  Require(restarted && restarted->switched && restarted->events.empty(),
          "explicit restart uses new interval without old events");
  Near(restarted->pose.joints[1].translation.y, 2.6);
  Near(actor.position.x, 2.725);
  auto end = player.Tick(actor, {3, .4, 0}, 18, .5, 0, world, controller);
  Require(end && end->completed && end->events.size() == 1 && end->events[0].id == 22,
          "nonloop terminal event exactly once");
  Near(actor.position.x, 3.225);
  auto stopped = player.Tick(actor, {3}, 19, .5, 0, world, controller);
  Require(stopped && stopped->completed && stopped->events.empty() && !stopped->switched,
          "completed clip keeps terminal pose");
  Near(actor.position.x, 3.225);
  Near(walk->pose.joints[1].translation.y, 1.75);
  Require(walk->events[0].id == 11, "old output owns pose and events");
  auto full = Clip(5, 1, true, 2, 2, 0);
  full.root.reset();
  std::vector<JointPose> poses(2);
  poses[0].translation.x = 90;
  poses[1].translation.y = 2;
  poses[1].rotation = {0, 0, float(std::sqrt(.5)), float(std::sqrt(.5))};
  poses[1].scale = {2, 3, 4};
  Require(full.poses.Build(2, poses), "full TRS clip");
  AuthoredCharacterPlayer trs;
  Require(Bind(trs, std::span(&full, 1)), "full TRS catalog");
  auto sample = trs.Tick(actor, {5}, 20, 0, 0, world, controller);
  Require(sample && sample->events.empty(), "optional root and events absent");
  const auto &m = sample->pose.skinning_matrices[1];
  Near(m[0], 0);
  Near(m[1], -3);
  Near(m[4], 2);
  Near(m[5], 0);
  Near(m[10], 4);
  Near(m[3], 3);
  Near(m[7], 2);
}
void HoldsAndSeek() {
  auto clips = Clips();
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "hold catalog");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(player.Tick(actor, {2}, 1, 0, 0, world, controller).has_value(), "hold bootstrap");
  auto before = player.Tick(actor, {2}, 2, .125, 0, world, controller);
  Require(before.has_value(), "prehold active frame");
  auto reference = player.Clone();
  auto referenceActor = actor;
  auto hold = player.Tick(actor, {3}, 3, .75, 0, world, controller, false, {100, 0, 0});
  Require(hold && hold->streaming_pending && !hold->switched && hold->clip == 2 &&
              hold->events.empty(),
          "hold ignores unqueued requested switch and events");
  Require(actor.velocity == SimulationVector{} &&
              actor.ground == CharacterGroundState::StreamingPending,
          "actual streaming hold clears velocity");
  SameVisual(hold->pose, before->pose);
  Near(player.CurrentTime(), .125);
  Near(actor.position.x, .25);
  auto resumed = player.Tick(actor, {2}, 4, .125, 0, world, controller),
       expected = reference->Tick(referenceActor, {2}, 4, .125, 0, world, controller);
  Require(resumed && expected && SameState(actor, referenceActor),
          "resume has no catchup interval");
  SameFrame(*resumed, *expected);
  auto zeroHold = player.Tick(actor, {3}, 5, 0, 0, world, controller, false);
  Require(zeroHold && zeroHold->clip == 2 && zeroHold->events.empty(),
          "zero-time hold without state selection");
  Require(!player.Tick(actor, {999}, 6, 0, 0, world, controller, false),
          "invalid command refuses even while held");
  Require(player.Seek(.9) && player.LastTick() == std::uint64_t{5} && !player.Seek(1),
          "seek retains accepted tick and validates loop interval");
  Require(!player.Tick(actor, {2}, 6, .1, 0, world, controller),
          "seek requires explicit zero-time bootstrap");
  auto seek = player.Tick(actor, {2}, 6, 0, 0, world, controller);
  Require(seek && seek->events.empty() && seek->world_root_motion == SimulationVector{},
          "seek never publishes skipped events/root");
  Near(player.CurrentTime(), .9);
  auto seam = player.Tick(actor, {2}, 7, .2, 0, world, controller);
  Require(seam && seam->events.size() == 1 && seam->events[0].id == 10,
          "resumed seek interval only");
  actor.position = {10, 0, 20};
  player.Reset();
  Require(player.Generation() == 1 && player.LastTick() == std::uint64_t{7} &&
              !player.CurrentClip(),
          "reset retains catalog and tick identity");
  Require(!player.Tick(actor, {3}, 8, .1, 0, world, controller), "reactivation bootstrap");
  Require(player.Tick(actor, {3}, 8, 0, 0, world, controller).has_value(),
          "reactivation zero-time");
  Near(actor.position.x, 10);
  Near(actor.position.z, 20);
  Require(!Bind(player, clips, 1) && Bind(player, clips, 2) &&
              player.LastTick() == std::uint64_t{8},
          "monotonic catalog generation and tick identity");
  Require(!player.Tick(actor, {1}, 8, 0, 0, world, controller) &&
              player.Tick(actor, {1}, 9, 0, 0, world, controller).has_value(),
          "rebind cannot reopen accepted ticks");
}
void CollisionAndYaw() {
  const auto clips = Clips();
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "yaw owner");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(player.Tick(actor, {2}, 1, 0, 0, world, controller).has_value(), "yaw bootstrap");
  const auto turned =
      player.Tick(actor, {2}, 2, .5, std::numbers::pi / 2, world, controller, true, {.2, 0, .3});
  Require(turned.has_value(), "actual yaw and external motor movement");
  Near(turned->world_root_motion.x, 0);
  Near(turned->world_root_motion.z, -1);
  Near(actor.position.x, .1);
  Near(actor.position.z, -.85);
  player.Reset();
  actor = {};
  Require(player.Tick(actor, {2}, 3, 0, 0, world, controller).has_value(), "collision bootstrap");
  Require(world.AddBody({2, {.8, 0, -1}, {1, 3, 1}, false, false, {}}), "actual blocking wall");
  auto hit = player.Tick(actor, {2}, 4, .5, 0, world, controller);
  Require(hit && actor.position.x == 0 && hit->movement.actual_motion.x == 0,
          "existing controller blocks the full horizontal request at a tall wall");
  Near(hit->movement.motion_error.x, 1);
  Near(hit->world_root_motion.x, 1);
  Near(player.CurrentTime(), .5);
  const auto limited = actor.position.x;
  Require(world.RemoveBody(2), "remove actual blocker");
  auto clear = player.Tick(actor, {2}, 5, .125, 0, world, controller);
  Require(clear.has_value(), "postwall accepted frame");
  Near(actor.position.x - limited, .25);
}
void Failures() {
  auto clips = Clips();
  auto broken = Clip(4, 1, true, 1, 1, 1);
  std::vector<JointPose> invalid(2);
  invalid[0].scale.x = std::numeric_limits<float>::max() / 2;
  invalid[1].scale.x = 4;
  Require(broken.poses.Build(2, invalid), "finite local TRS whose hierarchy overflows");
  clips.push_back(broken);
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "transaction catalog");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(player.Tick(actor, {1}, 1, 0, 0, world, controller).has_value() &&
              player.Tick(actor, {2, 0, .5}, 2, .1, 0, world, controller).has_value(),
          "live correction before failures");
  auto reference = player.Clone();
  auto expectedActor = actor;
  const auto oldActor = actor;
  Require(!player.Tick(actor, {4, 0, 0}, 3, .1, 0, world, controller) &&
              SameState(actor, oldActor) && player.LastTick() == std::uint64_t{2} &&
              player.CurrentClip() == std::uint64_t{2},
          "palette failure preserves actor/selection/history/tick");
  auto recovered = player.Tick(actor, {2}, 3, .1, 0, world, controller),
       expected = reference->Tick(expectedActor, {2}, 3, .1, 0, world, controller);
  Require(recovered && expected && SameState(actor, expectedActor),
          "same tick can retry after palette failure");
  SameFrame(*recovered, *expected);
  reference = player.Clone();
  expectedActor = actor;
  actor.position.x = std::numeric_limits<double>::max();
  const auto badActor = actor;
  Require(!player.Tick(actor, {2}, 4, .1, 0, world, controller, true,
                       {std::numeric_limits<double>::max(), 0, 0}) &&
              SameState(actor, badActor) && player.LastTick() == std::uint64_t{3},
          "motor overflow preserves live animation and input actor");
  actor = expectedActor;
  recovered = player.Tick(actor, {2}, 4, .1, 0, world, controller);
  expected = reference->Tick(expectedActor, {2}, 4, .1, 0, world, controller);
  Require(recovered && expected && SameState(actor, expectedActor),
          "same-tick motor retry retains correction");
  SameFrame(*recovered, *expected);
  const auto snapshot = actor;
  for (unsigned invalidCase = 0; invalidCase < 7; ++invalidCase) {
    AuthoredClipCommand command{2};
    double seconds = .1, yaw = 0;
    if (invalidCase == 0)
      seconds = -1;
    if (invalidCase == 1)
      seconds = 1.01;
    if (invalidCase == 2)
      yaw = std::numeric_limits<double>::quiet_NaN();
    if (invalidCase == 3)
      command.clip = 999;
    if (invalidCase == 4)
      command.start_seconds = 1;
    if (invalidCase == 5)
      command.transition_seconds = 61;
    if (invalidCase == 6)
      command.transition_seconds = std::numeric_limits<double>::infinity();
    Require(!player.Tick(actor, command, 5, seconds, yaw, world, controller) &&
                SameState(actor, snapshot) && player.LastTick() == std::uint64_t{4},
            "input refusal is transactional");
  }
  Require(!player.Tick(actor, {2}, 4, .1, 0, world, controller),
          "duplicate tick cannot move twice");
  AuthoredCharacterPlayer quota;
  Require(Bind(quota, Clips(), 1, {1, 1}), "bounded event quota");
  CharacterState quotaActor;
  Require(quota.Tick(quotaActor, {2}, 1, 0, 0, world, controller).has_value(), "quota bootstrap");
  Require(!quota.Tick(quotaActor, {2}, 2, 1, 0, world, controller) && quota.CurrentTime() == 0 &&
              quota.LastTick() == std::uint64_t{1} && quotaActor.position == SimulationVector{},
          "quota rejects without truncation or clock/root publication");
  const auto retry = quota.Tick(quotaActor, {2}, 2, .25, 0, world, controller);
  Require(retry && retry->events.size() == 1 && retry->events[0].id == 11,
          "quota same-tick smaller interval retry");
  Near(quotaActor.position.x, .5);
  auto longClip = Clip(8, 86400, true, 1, 1, 0);
  AuthoredCharacterPlayer precise;
  Require(Bind(precise, std::span(&longClip, 1)), "large finite clock");
  CharacterState precisionActor;
  Require(precise.Tick(precisionActor, {8, 86399}, 1, 0, 0, world, controller).has_value(),
          "late-phase bootstrap");
  Require(!precise.Tick(precisionActor, {8}, 2, std::numeric_limits<double>::denorm_min(), 0, world,
                        controller) &&
              precise.LastTick() == std::uint64_t{1},
          "lost positive clock increment refuses");
}
void Replay() {
  const auto clips = Clips();
  AuthoredCharacterPlayer first, second;
  Require(Bind(first, clips) && Bind(second, clips), "two independent replay catalogs");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState a, b;
  Require(first.Tick(a, {1}, 0, 0, 0, world, controller).has_value() &&
              second.Tick(b, {1}, 0, 0, 0, world, controller).has_value(),
          "two replay bootstraps");
  std::uint64_t selected = 1;
  double phase = 0, x = 0, z = 0;
  constexpr double seconds = 1.0 / 128;
  for (std::uint64_t tick = 1; tick <= 1024; ++tick) {
    const auto wanted = 1 + (tick / 37) % 3;
    const bool hold = tick % 17 == 0;
    const bool restart = tick % 113 == 0;
    const double yaw = double((tick / 128) % 4) * std::numbers::pi / 2;
    const AuthoredClipCommand command{wanted, 0, .15, restart};
    const auto left = first.Tick(a, command, tick, seconds, yaw, world, controller, !hold),
               right = second.Tick(b, command, tick, seconds, yaw, world, controller, !hold);
    Require(left && right && SameState(a, b), "actual motor replay accepted");
    SameFrame(*left, *right);
    std::vector<std::uint64_t> events;
    if (!hold) {
      if (selected != wanted || restart) {
        selected = wanted;
        phase = 0;
      }
      const double duration = selected == 3 ? .5 : 1;
      const double end = selected == 3 ? std::min(duration, phase + seconds) : phase + seconds;
      const double advance = end - phase, speed = selected == 1 ? 0 : selected == 2 ? 2 : 5;
      x += std::cos(yaw) * speed * advance;
      z -= std::sin(yaw) * speed * advance;
      if (selected == 2) {
        for (unsigned cycle = 0; cycle < 2; ++cycle)
          for (auto key :
               std::array<std::pair<double, std::uint64_t>, 3>{{{0, 10}, {.25, 11}, {.75, 12}}})
            if (key.first + cycle > phase && key.first + cycle <= end)
              events.push_back(key.second);
      }
      if (selected == 3) {
        for (auto key : std::array<std::pair<double, std::uint64_t>, 2>{{{.125, 21}, {.5, 22}}})
          if (key.first > phase && key.first <= end)
            events.push_back(key.second);
      }
      phase = selected == 3 ? end : (end >= 1 ? end - 1 : end);
    }
    Near(a.position.x, x);
    Near(a.position.z, z);
    Near(a.position.y, 0);
    Near(left->clip_seconds, phase);
    Require(left->clip == selected && left->events.size() == events.size(),
            "analytic selected clock/event replay");
    for (std::size_t i = 0; i < events.size(); ++i)
      Require(left->events[i].id == events[i], "analytic event key order");
    Require(left->pose.root_motion.x == 0 && left->pose.root_motion.y == 0 &&
                left->pose.root_motion.z == 0,
            "replay root is never handed out as unapplied pose authority");
    for (const auto &matrix : left->pose.skinning_matrices)
      for (float value : matrix)
        Require(std::isfinite(value), "finite actual replay palette");
  }
}
void Limits() {
  auto clips = Clips();
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "limits catalog");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(player.Tick(actor, {2}, 9, 0, 0, world, controller).has_value(), "limits visible state");
  for (unsigned kind = 0; kind < 10; ++kind) {
    auto bad = clips;
    if (kind == 0)
      bad[0].id = 0;
    if (kind == 1)
      bad[0].id = bad[1].id;
    if (kind == 2)
      bad[0].duration = 0;
    if (kind == 3)
      bad[0].duration = 86401;
    if (kind == 4)
      bad[0].duration = std::numeric_limits<double>::quiet_NaN();
    if (kind == 5)
      bad[0].poses = {};
    if (kind == 6)
      bad[0].root = clips[2].root;
    if (kind == 7)
      bad[0].events = clips[2].events;
    if (kind == 8) {
      RootTranslationTrack moved;
      bad[0].root = moved;
    }
    if (kind == 9) {
      ClipEventTrack moved;
      bad[0].events = moved;
    }
    Require(!Bind(player, bad, 2) && player.Generation() == 1 &&
                player.LastTick() == std::uint64_t{9} && player.CurrentClip() == std::uint64_t{2},
            "invalid replacement retains live state");
  }
  Require(!player.Bind(2, 0, Parents, Inverse(), clips) && !Bind(player, {}, 2),
          "skeleton/empty replacement");
  for (auto config : std::array{AuthoredCharacterConfig{0, 1}, AuthoredCharacterConfig{1.01, 1},
                                AuthoredCharacterConfig{1, 0}, AuthoredCharacterConfig{1, 4097}})
    Require(!Bind(player, clips, 2, config), "configuration bounds");
  auto clone = player.Clone();
  clips.clear();
  player.Reset();
  const auto owned = clone->Tick(actor, {2}, 10, .25, 0, world, controller);
  Require(owned && owned->events.size() == 1 && owned->events[0].id == 11,
          "clone retains immutable clips/root/events independently");
  AuthoredCharacterPlayer moved = std::move(*clone);
  Require(!clone->CurrentClip() && clone->Generation() == 0 &&
              moved.CurrentClip() == std::uint64_t{2},
          "move transfers playback and leaves safe unbound owner");
  auto many = Clips();
  const auto small = many[1];
  many.assign(64, small);
  for (std::size_t i = 0; i < many.size(); ++i)
    many[i].id = i + 1;
  AuthoredCharacterPlayer cap;
  Require(Bind(cap, many), "exact64 clip limit");
  auto extra = small;
  extra.id = 65;
  many.push_back(extra);
  Require(!Bind(cap, many, 2), "clip65 refuses");
  const unsigned joints = 512, frames = 1024;
  std::vector<JointPose> sample(std::size_t(joints) * frames);
  AuthoredCharacterClip large;
  large.id = 1;
  large.duration = 1;
  large.looping = true;
  Require(large.poses.Build(joints, sample), "actual compressed half-million sample clip");
  std::vector<AuthoredCharacterClip> aggregate{large, large};
  aggregate[1].id = 2;
  std::vector<std::int32_t> parents(joints, 0);
  parents[0] = -1;
  std::vector<math::Matrix4> inverse(joints);
  AuthoredCharacterPlayer budget;
  Require(budget.Bind(1, 77, parents, inverse, aggregate),
          "exact1048576 stored sample and512 joint budget");
  auto one = large;
  one.id = 3;
  Require(one.poses.Build(joints, std::span(sample.data(), joints)), "small excess sample");
  aggregate.push_back(one);
  Require(!budget.Bind(2, 77, parents, inverse, aggregate), "aggregate sample overflow refuses");
  std::vector<ClipEventKey> keys(4096);
  for (std::size_t i = 0; i < keys.size(); ++i)
    keys[i] = {double(i) / 4096, i + 1, i + 1};
  ClipEventTrack events;
  Require(events.Build(1, true, keys), "full event track");
  auto eventClip = small;
  eventClip.events = events;
  std::vector<AuthoredCharacterClip> eventBudget(16, eventClip);
  for (std::size_t i = 0; i < eventBudget.size(); ++i)
    eventBudget[i].id = i + 1;
  AuthoredCharacterPlayer bounded;
  Require(Bind(bounded, eventBudget), "exact65536 event-key budget");
  const std::array oneKey{ClipEventKey{.5, 1, 1}};
  Require(events.Build(1, true, oneKey), "one excess key");
  eventClip.id = 17;
  eventClip.events = events;
  eventBudget.push_back(eventClip);
  Require(!Bind(bounded, eventBudget, 2), "event key65537 refuses");
  std::cout << "AUTHORED_CHARACTER_LIMITS clips64=1 joints512=1 samples1048576=1 event_keys65536=1 "
               "metadata=1 ownership=1 clone=1 move=1 generation=1 transactional=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "limits")
      Limits();
    else {
      Transitions();
      HoldsAndSeek();
      CollisionAndYaw();
      Failures();
      Replay();
      std::cout << "AUTHORED_CHARACTER compressed=1 quintic=1 interruption=1 actual_motor=1 "
                   "root_once=1 events=1 streaming_hold=1 seek_reset=1 rollback=1 same_tick=1 "
                   "replay1024=1 full_trs=1\n";
    }
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
