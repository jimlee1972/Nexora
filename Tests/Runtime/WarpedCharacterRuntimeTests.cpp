#include "Nexora/AnimationIntegration/WarpedCharacterRuntime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, const char *message) {
  Require(std::abs(actual - expected) < 1e-5, message);
}
RootTranslationWarp Warp(bool loop = true, double yaw = 0, math::Vector3 start = {},
                         math::Vector3 target = {2, 0, 0}) {
  RootTranslationTrack track;
  const std::array keys{RootTranslationKey{0, {10, 0, 0}}, RootTranslationKey{1, {11, 0, 0}}};
  Require(track.Build(1, keys), "actual authored track");
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, loop, start, target, yaw), "actual frozen warp");
  return warp;
}
AnimationPoseStorage Poses() {
  std::vector<JointPose> values(4);
  values[0].translation = {5, 0, 0};
  values[1].translation = {0, 1, 0};
  values[2].translation = {100, 0, 0};
  values[3].translation = {0, 2, 0};
  AnimationPoseStorage storage;
  Require(storage.Build(2, values), "actual quantized TRS fixture");
  return storage;
}
std::vector<JointPose> Sample(const AnimationPoseStorage &storage, double time) {
  auto sample = storage.Sample(static_cast<float>(std::clamp(time, 0.0, 1.0)));
  Require(sample.has_value(), "actual compressed pose sampling");
  return *sample;
}
bool Bind(WarpedCharacterRuntime &player, const RootTranslationWarp &warp, double time = 0) {
  std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return player.Bind(77, parents, inverse, warp, time);
}
void Ground(PhysicsWorld &world) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "real ground");
}
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void HoldAndResume() {
  auto storage = Poses();
  auto source = Warp();
  WarpedCharacterRuntime player;
  Require(Bind(player, source), "bind owned character");
  source = Warp(true, 0, {}, {99, 0, 0}); // The bound copy stays independent.
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterState state;
  Require(!player.Tick(state, Sample(storage, .25), .25, world, controller, 1),
          "bootstrap is explicit and cannot discard a first displacement");
  const auto bootstrap = player.Tick(state, Sample(storage, 0), 0, world, controller, 1);
  Require(bootstrap && bootstrap->pose.root_motion.x == 0 && player.Time() == 0,
          "zero-time bootstrap without actor movement");
  auto first = player.Tick(state, Sample(storage, .25), .25, world, controller, 2);
  Require(first && first->pose.skinning_matrices.size() == 2, "actual CPU palette evaluation");
  Near(state.position.x, .40625, "independent quarter-window displacement");
  Require(state.position.y == 0 && state.ground == CharacterGroundState::OnGround,
          "supporting floor does not invent a horizontal step");
  Require(first->pose.joints[0].translation.x == 0, "visual root remains in place");
  const auto before = state.position;
  for (std::uint64_t tick = 3; tick <= 4; ++tick) {
    const auto held = player.Tick(state, Sample(storage, 1), 3, world, controller, tick, false,
                                  {1000, 1000, 1000});
    Require(held && held->streaming_pending && held->pose.root_motion.x == 0 &&
                held->pose.joints[1].translation.y == first->pose.joints[1].translation.y &&
                held->movement.ground == CharacterGroundState::StreamingPending &&
                held->movement.actual_motion == SimulationVector{} && state.position == before &&
                state.velocity == SimulationVector{} && player.Time() == .25,
            "streaming hold freezes pose, curve clock and all motion authority");
  }
  const auto resumed = player.Tick(state, Sample(storage, .5), .25, world, controller, 5);
  Require(resumed.has_value(), "ready resumes authored time");
  Near(state.position.x, 1, "no catch-up or retained external velocity after hold");
  const auto snapshot = state;
  Require(!player.Tick(state, Sample(storage, .75), .25, world, controller, 5) &&
              !player.Tick(state, Sample(storage, .75), .25, world, controller, 4) &&
              Same(snapshot, state) && player.Time() == .5,
          "same/backward tick cannot apply root motion twice");
  Require(player.Tick(state, Sample(storage, .5), 0, world, controller, 6).has_value(),
          "zero-time pause");
  Near(state.position.x, 1, "pause does not move actor");
  Require(player.Tick(state, Sample(storage, 1), .5, world, controller, 7).has_value(),
          "window end");
  Near(state.position.x, 2, "uncollided motor reaches frozen target");
  Require(state.position.y == 0 && state.ground_body == 1, "flat-ground target retains support");
  Require(player.Tick(state, Sample(storage, 1), .5, world, controller, 8).has_value(),
          "next loop");
  Near(state.position.x, 2.5, "completed correction is not repeated");
}
void CollisionAndReplay() {
  const auto storage = Poses();
  CharacterController controller;
  PhysicsWorld world;
  Ground(world);
  Require(world.AddBody({2, {.75, 0, -10}, {.8, 10, 10}, false, false, {}}), "real tall wall");
  CharacterState state;
  WarpedCharacterRuntime player;
  Require(Bind(player, Warp()), "bind collision owner");
  Require(player.Tick(state, Sample(storage, 0), 0, world, controller, 1).has_value(), "bootstrap");
  const auto blocked = player.Tick(state, Sample(storage, .25), .25, world, controller, 2);
  Require(blocked && blocked->movement.actual_motion.x == 0 && state.position.x == 0,
          "actual controller collision overrides authored target");
  Near(blocked->movement.motion_error.x, .40625, "collision error is reported");
  Require(player.Time() == .25 && world.RemoveBody(2), "collision consumes authored time");
  for (std::uint64_t tick = 3; tick <= 5; ++tick)
    Require(player.Tick(state, Sample(storage, player.Time() + .25), .25, world, controller, tick)
                .has_value(),
            "remaining authored intervals");
  Near(state.position.x, 2 - .40625, "wall error is never replayed as extra locomotion");

  const auto run = [&](double step, unsigned count) {
    WarpedCharacterRuntime replay;
    CharacterState actor;
    Require(Bind(replay, Warp()) &&
                replay.Tick(actor, Sample(storage, 0), 0, world, controller, 0).has_value(),
            "independent replay bootstrap");
    std::vector<std::array<double, 4>> trace;
    for (unsigned i = 1; i <= count; ++i) {
      const auto frame =
          replay.Tick(actor, Sample(storage, replay.Time() + step), step, world, controller, i);
      Require(frame.has_value(), "replay accepted");
      Require(actor.position.y == 0 && actor.ground == CharacterGroundState::OnGround,
              "continuous authored walking keeps actual flat-floor contact");
      trace.push_back(
          {replay.Time(), actor.position.x, actor.position.y, frame->pose.joints[1].translation.y});
    }
    return trace;
  };
  const auto fine = run(.1, 10);
  Require(fine == run(.1, 10), "fixed input replay is deterministic");
  Near(fine.back()[1], run(.25, 4).back()[1], "motor trajectory partitions the authored interval");
}
void TerrainAuthority() {
  const auto storage = Poses();
  PhysicsWorld world;
  Ground(world);
  Require(world.AddBody({2, {.5, 0, -5}, {3, .2, 5}, false, false, {}}), "real low step");
  CharacterState state;
  CharacterController controller;
  WarpedCharacterRuntime player;
  Require(Bind(player, Warp()) &&
              player.Tick(state, Sample(storage, 0), 0, world, controller, 1).has_value(),
          "terrain consumer bootstrap");
  const auto up = player.Tick(state, Sample(storage, .5), .5, world, controller, 2);
  Require(up && up->pose.root_motion.y == 0 && state.ground_body == 2,
          "actual bounded step resolves authored horizontal motion");
  Near(state.position.x, 1, "step retains requested horizontal travel");
  Near(state.position.y, .2, "ground snap resolves step height rather than frozen target Y");
  Near(up->movement.motion_error.y, -.2, "terrain correction is explicit movement error");
  const auto across = player.Tick(state, Sample(storage, 1), .5, world, controller, 3);
  Require(across && state.ground_body == 2, "second interval retains step contact");
  Near(state.position.x, 2, "authored window reaches planar endpoint on step");
  Near(state.position.y, .2, "supporting step top does not invent another upward step");
}
void SeekAndRefusal() {
  const auto storage = Poses();
  const auto warp = Warp(false, std::numbers::pi / 2, {10, 0, 20}, {10, 0, 18});
  WarpedCharacterRuntime player;
  Require(Bind(player, warp), "bind rotated frozen world endpoints");
  PhysicsWorld world;
  CharacterController controller;
  CharacterState state;
  state.position = {10, 0, 20};
  Require(player.Tick(state, Sample(storage, 0), 0, world, controller, 1).has_value(), "bootstrap");
  Require(player.Tick(state, Sample(storage, .5), .5, world, controller, 2).has_value(), "half");
  Near(state.position.x, 10, "fixed yaw preserves world X");
  Near(state.position.z, 19, "fixed yaw and correction applied once in world axes");
  Require(player.Tick(state, Sample(storage, 1), .5, world, controller, 3).has_value(), "endpoint");
  Near(state.position.z, 18, "world target reached through actual motor");
  const auto snapshot = state;
  Require(!player.Tick(state, Sample(storage, 1), .1, world, controller, 4) &&
              Same(state, snapshot) && player.Time() == 1 && player.LastTick() == 3,
          "nonlooping interval refusal is transactional");
  Require(!player.Seek(std::numeric_limits<double>::quiet_NaN()) && player.Time() == 1,
          "invalid seek preserves live binding");
  Require(player.Seek(.25) && !player.Tick(state, Sample(storage, .25), 0, world, controller, 3) &&
              !player.Tick(state, Sample(storage, .5), .25, world, controller, 4),
          "seek preserves accepted tick identity and requires fresh bootstrap");
  Require(player.Tick(state, Sample(storage, .25), 0, world, controller, 4).has_value() &&
              Same(state, snapshot),
          "seek never teleports or emits seek displacement");
  auto invalid = Sample(storage, .5);
  invalid[1].scale.x = 0;
  Require(!player.Tick(state, invalid, .25, world, controller, 5) && player.Time() == .25 &&
              player.LastTick() == 4 && Same(state, snapshot),
          "invalid pose cannot advance actor, curve or tick");
  Require(player.BeginTransition(Sample(storage, 1), {}, .25),
          "actual inertial consumer forwarding");
  Require(player.Tick(state, Sample(storage, .5), .25, world, controller, 5).has_value(),
          "same refused ID can be retried with valid data");
  Near(state.position.z, 18 - .59375, "seek resumes relative authored displacement");
  const auto after = state;
  Require(!Bind(player, RootTranslationWarp{}) && player.Time() == .5,
          "bad rebind preserves owner");
  Require(Bind(player, warp) && !player.Tick(state, Sample(storage, 0), 0, world, controller, 5) &&
              player.Tick(state, Sample(storage, 0), 0, world, controller, 6).has_value() &&
              Same(state, after),
          "valid rebind resets visual history without reopening an accepted tick");
}
void NumericMotorRejection() {
  PhysicsWorld empty;
  CharacterController controller;
  StandardCharacterMotor motor;
  CharacterState state;
  const auto zero = motor.TickRootMotion(state, {}, {}, 1, empty, controller);
  Require(zero && zero->actual_motion == SimulationVector{}, "valid idle is distinct from refusal");
  state.position.x = std::numeric_limits<double>::max();
  const auto snapshot = state;
  Require(!motor.TickRootMotion(state, {}, {std::numeric_limits<double>::max(), 0, 0}, 1, empty,
                                controller) &&
              Same(state, snapshot),
          "finite inputs whose resolved position overflows are rejected atomically");
  CharacterInput legacy;
  legacy.flags = CharacterRootMotionDriven;
  legacy.external_velocity.x = std::numeric_limits<double>::max();
  (void)motor.Tick(state, legacy, 1, empty, controller);
  Require(Same(state, snapshot), "legacy root-authority entry shares overflow safety");

  PhysicsWorld world;
  Ground(world);
  CharacterState grounded;
  grounded.position.y = .1;
  RootTranslationTrack stationary;
  const std::array keys{RootTranslationKey{0, {}}, RootTranslationKey{1, {}}};
  Require(stationary.Build(1, keys), "stationary authored curve");
  RootTranslationWarp stationary_warp;
  Require(stationary_warp.Bind(stationary, 0, 1, true, {0, .1F, 0}, {0, .1F, 0}, 0),
          "stationary world window");
  WarpedCharacterRuntime grounded_player;
  const auto storage = Poses();
  Require(
      Bind(grounded_player, stationary_warp) &&
          grounded_player.Tick(grounded, Sample(storage, 0), 0, world, controller, 1).has_value(),
      "grounding consumer bootstrap");
  const auto snapped =
      grounded_player.Tick(grounded, Sample(storage, .25), .25, world, controller, 2);
  Require(snapped && snapped->pose.root_motion.y == 0 && grounded.position.y == 0 &&
              grounded.ground == CharacterGroundState::OnGround && grounded.ground_body == 1,
          "actual ground query owns resolved placement over the frozen authored target");
  Near(snapped->movement.actual_motion.y, -.1,
       "ground snap is reported separately from root delta");
  Require(
      grounded_player.Tick(grounded, Sample(storage, .5), .25, world, controller, 3).has_value() &&
          grounded.position.y == 0 && grounded.velocity == SimulationVector{},
      "ground correction never feeds back as repeated authored movement");
  state = {};
  state.position.y = .1;
  WarpedCharacterRuntime player;
  Require(Bind(player, Warp()) &&
              player.Tick(state, Sample(storage, 0), 0, world, controller, 1).has_value(),
          "numeric consumer bootstrap");
  const auto before = state;
  Require(!player.Tick(state, Sample(storage, 0), 1e-310, world, controller, 2) &&
              Same(state, before) && player.Time() == 0 && player.LastTick() == 1,
          "motor numeric refusal cannot silently advance visual history or root clock");
  Require(player.Seek(1000000) &&
              player.Tick(state, Sample(storage, 0), 0, world, controller, 2).has_value() &&
              !player.Tick(state, Sample(storage, 0), 1e-20, world, controller, 3) &&
              player.Time() == 1000000 && player.LastTick() == 2,
          "positive ticks lost to clock precision are refused");
}
} // namespace
int main() {
  HoldAndResume();
  CollisionAndReplay();
  TerrainAuthority();
  SeekAndRefusal();
  NumericMotorRejection();
}
