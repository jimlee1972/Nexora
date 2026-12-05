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
void Near(double actual, double expected, double tolerance = 3e-4) {
  if (!std::isfinite(actual) || !std::isfinite(expected) ||
      std::abs(actual - expected) > tolerance * (1 + std::abs(expected)))
    throw std::runtime_error("layer reference mismatch: actual=" + std::to_string(actual) +
                             " expected=" + std::to_string(expected));
}
const std::array<std::int32_t, 2> Parents{-1, 0};
std::array<math::Matrix4, 2> Inverse() {
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return inverse;
}
AuthoredCharacterClip Clip(std::uint64_t id = 1, float height = 1, float speed = 2) {
  AuthoredCharacterClip clip;
  clip.id = id;
  clip.duration = 1;
  clip.looping = true;
  std::vector<JointPose> poses(4);
  poses[0].translation.x = poses[2].translation.x = 100;
  poses[1].translation.y = poses[3].translation.y = height;
  Require(clip.poses.Build(2, poses), "actual compressed base");
  RootTranslationTrack root;
  const std::array keys{RootTranslationKey{0, {100, 0, 0}},
                        RootTranslationKey{1, {100 + speed, 0, 0}}};
  Require(root.Build(1, keys), "actual base root curve");
  clip.root = root;
  ClipEventTrack events;
  const std::array eventKeys{ClipEventKey{.25, 1, 9}, ClipEventKey{.75, 2, 10}};
  Require(events.Build(1, true, eventKeys), "actual base event track");
  clip.events = events;
  return clip;
}
AuthoredCharacterLayer Layer(std::uint64_t id, double duration, bool loop, float dy) {
  AuthoredCharacterLayer layer;
  layer.duration = duration;
  layer.looping = loop;
  layer.additive.id = id;
  layer.additive.reference.resize(2);
  layer.additive.reference[1].translation.y = 1;
  layer.additive.mask = {0, 1};
  std::vector<JointPose> poses(4);
  poses[0].translation.x = poses[2].translation.x = 10000;
  poses[1].translation.y = 1;
  poses[3].translation.y = 1 + dy;
  Require(layer.additive.poses.Build(2, poses), "actual compressed masked layer");
  return layer;
}
std::vector<AuthoredCharacterLayer> Layers() {
  return {Layer(9, 2, true, 2), Layer(17, 1, false, 4)};
}
bool Bind(AuthoredCharacterPlayer &player, std::span<const AuthoredCharacterLayer> layers,
          std::uint64_t generation = 1, AuthoredCharacterConfig config = {}) {
  const std::array clips{Clip(), Clip(2, 4, 3)};
  return player.Bind(generation, 77, Parents, Inverse(), clips, config, {}, layers);
}
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "actual floor");
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void SameFrame(const AuthoredCharacterFrame &a, const AuthoredCharacterFrame &b) {
  Require(a.tick == b.tick && a.clip == b.clip && a.clip_seconds == b.clip_seconds &&
              a.events == b.events && a.switched == b.switched && a.completed == b.completed &&
              a.streaming_pending == b.streaming_pending && a.layers == b.layers &&
              a.world_root_motion == b.world_root_motion &&
              a.pose.skinning_matrices == b.pose.skinning_matrices,
          "clone owns independent complete playback and layer output");
}
void Height(const AuthoredCharacterFrame &frame, double height) {
  Near(frame.pose.joints[1].translation.y, height);
  Near(frame.pose.skinning_matrices[1][7], height - 1);
  const auto zero = [](math::Vector3 value) {
    return value.x == 0 && value.y == 0 && value.z == 0;
  };
  Require(zero(frame.pose.joints[0].translation) && zero(frame.pose.root_motion),
          "masked visual root cannot become second movement authority");
}
void ClocksAndHistory() {
  AuthoredCharacterPlayer player;
  auto layers = Layers();
  Require(Bind(player, layers), "owned layer catalog");
  layers.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  std::array commands{AuthoredLayerCommand{17, .25, .5F}, AuthoredLayerCommand{9, .5, 1}};
  auto frame = player.Tick(actor, {1}, 1, 0, 0, world, controller, true, {}, commands);
  Require(frame && frame->layers.size() == 2 && frame->layers[0].layer == 9 &&
              frame->layers[1].layer == 17,
          "authored order independent of command order and source release");
  Height(*frame, 2);
  frame = player.Tick(actor, {1}, 2, .25, 0, world, controller, true, {}, commands);
  Require(frame && frame->events.size() == 1 && frame->events[0].id == 1,
          "base interval remains sole event authority");
  Height(*frame, 2.75);
  Near(actor.position.x, .5);
  Near(frame->layers[0].clip_seconds, .75);
  Near(frame->layers[1].clip_seconds, .5);
  auto reference = player.Clone();
  auto referenceActor = actor;
  auto discarded = commands;
  discarded[0] = {17, .9, 1, true};
  auto held = player.Tick(actor, {2}, 3, .75, 0, world, controller, false, {100, 0, 0}, discarded);
  Require(held && held->streaming_pending && held->layers == frame->layers &&
              held->events.empty() && actor.velocity == SimulationVector{},
          "hold freezes active clocks/weights and ignores unqueued restart");
  auto resumed = player.Tick(actor, {1}, 4, .25, 0, world, controller, true, {}, commands);
  auto expected =
      reference->Tick(referenceActor, {1}, 4, .25, 0, world, controller, true, {}, commands);
  Require(resumed && expected && SameActor(actor, referenceActor), "no layer or root catchup");
  SameFrame(*resumed, *expected);
  Height(*resumed, 3.5);
  // Visible velocity is3 units/s. Incoming layered target at the switch is6.5;
  // its backward .25s sample is5.75, so residual velocity is0 and offset is-3.
  auto switched = player.Tick(actor, {2, 0, .5}, 5, .25, 0, world, controller, true, {}, commands);
  Require(switched && switched->switched, "base transition retains independent layer clocks");
  Height(*switched, 5.75); // target7.25 + (-3)*quinticA(.5)
  Near(actor.position.x, 1.75);
  // Interrupt at zero time after the nonloop layer completes. Its incoming prehistory is
  // still sampled before its terminal, independently of the base clock reset.
  auto interrupted = player.Tick(actor, {1, 0, .5}, 6, 0, 0, world, controller, true, {}, commands);
  Require(interrupted && interrupted->layers[1].completed && interrupted->events.empty(),
          "nonloop completion and zero-time transition retain owning layers");
  Height(*interrupted, 5.75);
  frame = player.Tick(actor, {1}, 7, .5, 0, world, controller, true, {}, commands);
  Require(frame && frame->layers[1].completed, "terminal layer retains sample while base advances");
  Height(*frame, 4.75);
  commands[1].restart = true;
  commands[1].start_seconds = 1.9;
  frame = player.Tick(actor, {1}, 8, .25, 0, world, controller, true, {}, commands);
  Require(frame.has_value(), "explicit layer restart crosses its own loop seam");
  Near(frame->layers[0].clip_seconds, .15);
  Height(*frame, 3.15);
  commands[1].restart = false;
  frame = player.Tick(actor, {1}, 9, 0, 0, world, controller);
  Require(frame && frame->layers.empty(), "omitted commands deactivate layers");
  Height(*frame, 1);
  frame = player.Tick(actor, {1}, 10, 0, 0, world, controller, true, {}, commands);
  Require(frame.has_value(), "reactivation begins at requested start");
  Near(frame->layers[0].clip_seconds, 1.9);
  Require(player.Seek(.5) && player.LastTick() == std::uint64_t{10},
          "seek clears layer activity and retains ticks");
  frame = player.Tick(actor, {1}, 11, 0, 0, world, controller);
  Require(frame && frame->layers.empty(), "seek bootstrap has no hidden layer replay");
  player.Reset();
  frame = player.Tick(actor, {1}, 12, 0, 0, world, controller, true, {}, commands);
  Require(frame && frame->layers.size() == 2, "reset accepts explicit fresh layers");
  auto clone = player.Clone();
  auto moved = std::move(player);
  Require(!player.Generation() && moved.LastTick() == std::uint64_t{12},
          "moved owner is safely unbound");
  auto cloneActor = actor;
  auto left = moved.Tick(actor, {1}, 13, .1, 0, world, controller, true, {}, commands);
  auto right = clone->Tick(cloneActor, {1}, 13, .1, 0, world, controller, true, {}, commands);
  Require(left && right && SameActor(actor, cloneActor), "clone survives owner move");
  SameFrame(*left, *right);
}
void RotationOrder() {
  auto z = Layer(9, 1, true, 0), x = Layer(17, 1, true, 0);
  std::vector<JointPose> poses(2);
  poses[1].translation.y = 1;
  const float q = float(std::sqrt(.5));
  poses[1].rotation = {0, 0, q, q};
  poses[1].scale.x = 4;
  Require(z.additive.poses.Build(2, poses), "constant Z rotation/nonuniform scale overlay");
  poses[1].rotation = {q, 0, 0, q};
  poses[1].scale = {1, 9, 1};
  Require(x.additive.poses.Build(2, poses), "constant X rotation/scale overlay");
  AuthoredCharacterPlayer player;
  const std::array layers{z, x};
  Require(Bind(player, layers), "authored Z then X composition");
  PhysicsWorld world;
  CharacterController controller;
  CharacterState actor;
  const std::array commands{AuthoredLayerCommand{17, 0, 1}, AuthoredLayerCommand{9, 0, 1}};
  auto frame = player.Tick(actor, {1}, 1, 0, 0, world, controller, true, {}, commands);
  Require(frame.has_value(), "actual hierarchy/palette after noncommuting rotation layers");
  // Rx(90)*Rz(90)*diag(4,9,1), then inverse child bind translation(0,-1,0).
  const std::array<double, 16> matrix{0, -9, 0, 9, 0, 0, -1, 1, 4, 0, 0, 0, 0, 0, 0, 1};
  for (std::size_t i = 0; i < matrix.size(); ++i)
    Near(frame->pose.skinning_matrices[1][i], matrix[i]);
  const std::array reversed{x, z};
  AuthoredCharacterPlayer other;
  Require(Bind(other, reversed), "reversed authored composition");
  frame = other.Tick(actor, {1}, 2, 0, 0, world, controller, true, {}, commands);
  Require(frame.has_value(), "reversed actual palette");
  Near(frame->pose.skinning_matrices[1][4], 4);
  Near(frame->pose.skinning_matrices[1][9], 9);
}
void FailureAndState() {
  auto layers = Layers();
  auto bad = Layer(99, 1, true, 0);
  bad.additive.mask.clear();
  std::vector<JointPose> poses(2);
  poses[0].scale.x = std::numeric_limits<float>::max() / 2;
  poses[1].scale.x = 4;
  Require(bad.additive.poses.Build(2, poses), "finite overlay overflowing actual hierarchy");
  layers.push_back(bad);
  const std::array clips{Clip(), Clip(2, 4, 3)};
  CharacterAnimationProgram program{
      1,
      {{1, 1}, {2, 2}},
      {{10, CharacterAnimationTrigger{}}},
      {{11,
        1,
        2,
        0,
        {{10, CharacterAnimationCompare::Triggered, CharacterAnimationTrigger{}}},
        .5}}};
  AuthoredCharacterStateMachine machine;
  Require(machine.Bind(1, 77, Parents, Inverse(), clips, program, {1, 1}, {}, layers),
          "typed state layer forwarding and bounded events");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  std::array commands{AuthoredLayerCommand{9, .5, 1}};
  Require(machine.Tick(actor, 1, 0, 0, world, controller, true, {}, commands).has_value() &&
              machine.Tick(actor, 2, .125, 0, world, controller, true, {}, commands).has_value() &&
              machine.FireTrigger(10),
          "live visible history and pending transition");
  auto clone = machine.Clone();
  auto cloneActor = actor;
  const auto oldActor = actor;
  const std::array invalid{AuthoredLayerCommand{99, 0, 1}};
  Require(!machine.Tick(actor, 3, .5, 0, world, controller, true, {}, invalid) &&
              machine.CurrentState() == std::uint64_t{1} && machine.TriggerPending(10) == true &&
              machine.LastTick() == std::uint64_t{2} && SameActor(actor, oldActor),
          "layer palette refusal preserves selected trigger/state/history/actor/tick");
  // The selected transition resets the base to0. A full second would emit two events,
  // exceeding quota1. A .25s retry is valid and must retain the trigger and old layer clock.
  Require(!machine.Tick(actor, 3, 1, 0, world, controller, true, {}, commands) &&
              machine.TriggerPending(10) == true && SameActor(actor, oldActor),
          "event quota failure cannot commit layer clocks or transition");
  actor.position.x = std::numeric_limits<double>::max();
  const auto overflowActor = actor;
  Require(!machine.Tick(actor, 3, .25, 0, world, controller, true,
                        {std::numeric_limits<double>::max(), 0, 0}, commands) &&
              SameActor(actor, overflowActor) && machine.LastTick() == std::uint64_t{2},
          "motor overflow cannot commit staged layers");
  actor = oldActor;
  auto recovered = machine.Tick(actor, 3, .25, 0, world, controller, true, {}, commands);
  auto expected = clone->Tick(cloneActor, 3, .25, 0, world, controller, true, {}, commands);
  Require(recovered && expected && recovered->state == 2 && machine.TriggerPending(10) == false &&
              SameActor(actor, cloneActor),
          "same tick retries full layered state transition");
  SameFrame(recovered->playback, expected->playback);
  Near(recovered->playback.layers[0].clip_seconds, .875);
  Require(
      world.AddBody(
          {2, {actor.position.x + .4, 0, -10}, {actor.position.x + .8, 100, 10}, false, false, {}}),
      "actual tall wall");
  const auto oldX = actor.position.x;
  auto blocked = machine.Tick(actor, 4, .25, 0, world, controller, true, {}, commands);
  Require(blocked.has_value(), "collision accepts visual layer and base events");
  Near(actor.position.x, oldX);
  Near(blocked->playback.world_root_motion.x, .75);
  Require(world.RemoveBody(2), "remove wall");
  auto after = machine.Tick(actor, 5, .125, 0, world, controller, true, {}, commands);
  Require(after.has_value(), "unblocked layered frame");
  Near(actor.position.x - oldX, .375);
  Require(!machine.Tick(actor, 5, .125, 0, world, controller, true, {}, commands),
          "duplicate tick cannot reapply layered root");
}
void Replay() {
  AuthoredCharacterPlayer player;
  Require(Bind(player, Layers()), "replay catalog");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  // Independent scalar clocks and analytic local translations/palettes/root/events.
  std::array<double, 2> clocks{};
  std::array<bool, 2> active{};
  double base = 0, position = 0;
  std::uint64_t previousClip = 0;
  std::optional<AuthoredCharacterFrame> last;
  for (std::uint64_t tick = 0; tick < 1024; ++tick) {
    const bool held = tick && tick % 19 == 0;
    const double dt = tick == 0 || tick % 31 == 0 ? 0 : .03125;
    const std::uint64_t clip = (tick / 127) % 2 ? 2 : 1;
    std::vector<AuthoredLayerCommand> commands;
    if (tick % 13 != 0)
      commands.push_back({9, .375, float(tick % 5) / 4, tick % 29 == 0});
    if (tick % 17 != 0)
      commands.push_back({17, .125, float(tick % 3) / 2, tick % 41 == 0});
    if (tick % 2)
      std::ranges::reverse(commands);
    auto frame =
        player.Tick(actor, {clip, 0, 0}, tick, dt, 0, world, controller, !held, {}, commands);
    Require(frame.has_value(), "actual layered replay never skips");
    if (held) {
      Require(last && frame->layers == last->layers && frame->events.empty(), "replay held packet");
      Near(actor.position.x, position);
      continue;
    }
    if (clip != previousClip)
      base = 0;
    double height = clip == 1 ? 1 : 4;
    std::vector<AuthoredLayerFrame> expectedLayers;
    for (std::size_t i = 0; i < 2; ++i) {
      const std::uint64_t id = i == 0 ? 9 : 17;
      const auto found = std::ranges::find(commands, id, &AuthoredLayerCommand::layer);
      if (found == commands.end()) {
        active[i] = false;
        clocks[i] = 0;
        continue;
      }
      if (!active[i] || found->restart)
        clocks[i] = found->start_seconds;
      active[i] = true;
      clocks[i] = i == 0 ? std::fmod(clocks[i] + dt, 2) : std::min(1.0, clocks[i] + dt);
      height += (i == 0 ? clocks[i] : 4 * clocks[i]) * found->weight;
      expectedLayers.push_back({id, clocks[i], found->weight, i == 1 && clocks[i] == 1});
    }
    Require(frame->layers == expectedLayers,
            "1024 independent layer activation/weight/clock oracle");
    Height(*frame, height);
    const double speed = clip == 1 ? 2 : 3;
    position += speed * dt;
    Near(actor.position.x, position, 1e-10);
    Near(frame->world_root_motion.x, speed * dt, 1e-10);
    std::vector<std::uint64_t> events;
    for (int cycle = 0; cycle < 2; ++cycle)
      for (const auto &[time, id] : std::array{std::pair{.25, 1U}, std::pair{.75, 2U}})
        if (base < time + cycle && time + cycle <= base + dt)
          events.push_back(id);
    Require(frame->events.size() == events.size(), "independent incoming-only event count");
    for (std::size_t i = 0; i < events.size(); ++i)
      Require(frame->events[i].id == events[i], "independent incoming-only event identity");
    base = std::fmod(base + dt, 1);
    Near(frame->clip_seconds, base, 1e-10);
    previousClip = clip;
    last = std::move(frame);
  }
}
void Limits() {
  auto source = Layers();
  AuthoredCharacterPlayer player;
  Require(Bind(player, source), "limits original catalog");
  for (int kind = 0; kind < 15; ++kind) {
    auto bad = source;
    if (kind == 0)
      bad[0].additive.id = 0;
    if (kind == 1)
      bad[1].additive.id = bad[0].additive.id;
    if (kind == 2)
      bad[0].duration = 0;
    if (kind == 3)
      bad[0].duration = 86401;
    if (kind == 4)
      bad[0].duration = std::numeric_limits<double>::quiet_NaN();
    if (kind == 5)
      bad[0].additive.poses = {};
    if (kind == 6)
      bad[0].additive.reference.clear();
    if (kind == 7)
      bad[0].additive.mask = {1};
    if (kind == 8)
      bad[0].additive.mask[0] = -1;
    if (kind == 9)
      bad[0].additive.mask[0] = 1.01F;
    if (kind == 10)
      bad[0].additive.mask[0] = std::numeric_limits<float>::infinity();
    if (kind == 11)
      bad[0].additive.reference[0].scale.x = 0;
    if (kind == 12)
      bad[0].additive.reference[0].rotation = {0, 0, 0, 0};
    if (kind == 13)
      bad[0].additive.reference[0].translation.x = std::numeric_limits<float>::infinity();
    if (kind == 14) {
      std::vector<JointPose> pose(1);
      Require(bad[0].additive.poses.Build(1, pose), "wrong joint fixture");
    }
    Require(!Bind(player, bad, 2) && player.Generation() == 1,
            "invalid layer bind preserves owner");
  }
  PhysicsWorld world;
  CharacterController controller;
  CharacterState actor;
  std::array commands{AuthoredLayerCommand{9, 0, .5F}};
  Require(player.Tick(actor, {1}, 1, 0, 0, world, controller, true, {}, commands).has_value(),
          "limits bootstrap");
  for (int kind = 0; kind < 8; ++kind) {
    auto bad = commands;
    if (kind == 0)
      bad[0].layer = 999;
    if (kind == 1)
      bad[0].start_seconds = -1;
    if (kind == 2)
      bad[0].start_seconds = 2;
    if (kind == 3)
      bad[0].start_seconds = std::numeric_limits<double>::infinity();
    if (kind == 4)
      bad[0].weight = -1;
    if (kind == 5)
      bad[0].weight = 1.01F;
    if (kind == 6)
      bad[0].weight = std::numeric_limits<float>::quiet_NaN();
    if (kind == 7)
      bad[0].weight = std::numeric_limits<float>::infinity();
    const auto snapshot = actor;
    Require(!player.Tick(actor, {1}, 2, 0, 0, world, controller, false, {}, bad) &&
                !player.Tick(actor, {1}, 2, 0, 0, world, controller, true, {}, bad) &&
                player.LastTick() == std::uint64_t{1} && SameActor(actor, snapshot),
            "invalid active and held layer commands preserve tick and actor");
  }
  const std::array duplicate{commands[0], commands[0]};
  Require(!player.Tick(actor, {1}, 2, 0, 0, world, controller, true, {}, duplicate),
          "duplicate layer input refuses");
  std::vector<AuthoredCharacterLayer> many(16, source[0]);
  std::vector<AuthoredLayerCommand> all;
  for (std::size_t i = 0; i < many.size(); ++i) {
    many[i].additive.id = i + 1;
    all.push_back({i + 1, 0, 1});
  }
  AuthoredCharacterPlayer cap;
  Require(Bind(cap, many), "exact16 bound layers");
  auto frame = cap.Tick(actor, {1}, 0, 0, 0, world, controller, true, {}, all);
  Require(frame && frame->layers.size() == 16, "exact16 active clock/output capacity");
  many.push_back(source[1]);
  Require(!Bind(cap, many, 2), "layer17 refuses");
  all.push_back({17, 0, 0});
  Require(!cap.Tick(actor, {1}, 1, 0, 0, world, controller, true, {}, all), "command17 refuses");
  // Shared base+layer budget:512*(1024+1024)==1,048,576 compressed samples.
  std::vector<JointPose> poses(512U * 1024U);
  auto base = Clip();
  auto layer = source[0];
  Require(base.poses.Build(512, poses) && layer.additive.poses.Build(512, poses),
          "actual compressed half-million base and overlay each");
  layer.additive.reference.resize(512);
  layer.additive.mask.clear();
  std::vector<std::int32_t> parents(512, 0);
  parents[0] = -1;
  std::vector<math::Matrix4> inverse(512);
  AuthoredCharacterPlayer budget;
  Require(budget.Bind(1, 77, parents, inverse, std::span(&base, 1), {}, {}, std::span(&layer, 1)),
          "exact512 joints/shared1048576 sample budget");
  auto extra = layer;
  extra.additive.id = 100;
  Require(extra.additive.poses.Build(512, std::span(poses).first(512)), "one extra frame");
  const std::array excess{layer, extra};
  Require(!budget.Bind(2, 77, parents, inverse, std::span(&base, 1), {}, {}, excess) &&
              budget.Generation() == 1,
          "aggregate base+layer excess preserves generation");
  auto longLayer = Layer(9, 86400, true, 1);
  AuthoredCharacterPlayer precision;
  Require(Bind(precision, std::span(&longLayer, 1)), "large finite layer clock");
  commands[0] = {9, 86399, 0};
  Require(precision.Tick(actor, {1}, 0, 0, 0, world, controller, true, {}, commands).has_value(),
          "zero weight still owns its clock");
  Require(!precision.Tick(actor, {1}, 1, std::numeric_limits<double>::denorm_min(), 0, world,
                          controller, true, {}, commands) &&
              precision.LastTick() == std::uint64_t{0},
          "lost positive layer increment refuses without consuming tick");
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "limits") {
      Limits();
      std::cout << "AUTHORED_LAYERS_LIMITS layers16=1 joints512=1 samples1048576=1 metadata=1 "
                   "commands=1 precision=1 transactional=1\n";
    } else {
      ClocksAndHistory();
      RotationOrder();
      FailureAndState();
      Replay();
      std::cout << "AUTHORED_LAYERS clocks=1 masks=1 composition=1 full_trs=1 history_interrupt=1 "
                   "hold_seek_reset=1 state_triggers=1 actual_motor=1 root_events_once=1 "
                   "rollback=1 same_tick=1 clone_move=1 replay1024=1\n";
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
