#include "Nexora/Animation/AdditivePose.h"
#include "Nexora/AnimationIntegration/WarpedCharacterRuntime.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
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
void Near(double a, double b, double tolerance = 2e-4) {
  Require(std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance * (1 + std::abs(b)),
          "additive actual character reference mismatch");
}
std::vector<JointPose> Base() {
  std::vector<JointPose> pose(2);
  pose[0].translation.x = 50;
  pose[1].translation.y = 1;
  return pose;
}
std::vector<JointPose> Analytic(float weight) {
  auto pose = Base();
  const double half = std::numbers::pi * double(weight) / 4;
  pose[1].translation.y = 1 + 2 * weight;
  pose[1].rotation = {0, 0, float(std::sin(half)), float(std::cos(half))};
  pose[1].scale.x = float(std::pow(4, double(weight)));
  return pose;
}
AdditivePoseMixer Mixer() {
  AdditivePoseLayer layer;
  layer.id = 9;
  layer.reference.resize(2);
  layer.reference[1].translation.y = 1;
  layer.mask = {0, 1};
  auto sample = Base();
  sample[0].translation = {1000, 2000, 3000};
  sample[0].scale = {10, 10, 10};
  sample[1].translation.y = 3;
  sample[1].rotation = {0, 0, float(std::sqrt(.5)), float(std::sqrt(.5))};
  sample[1].scale.x = 4;
  Require(layer.poses.Build(2, sample), "actual compressed overlay clip");
  AdditivePoseMixer mixer;
  Require(mixer.Bind(77, std::span(&layer, 1)), "owned masked overlay");
  return mixer;
}
std::vector<JointPose> Mixed(const AdditivePoseMixer &mixer, float weight) {
  const std::array input{AdditivePoseSample{9, 0, weight}};
  auto result = mixer.Evaluate(77, Base(), input);
  Require(result.has_value(), "actual overlay evaluation");
  return std::move(*result);
}
RootTranslationWarp Warp() {
  RootTranslationTrack track;
  const std::array keys{RootTranslationKey{0, {}}, RootTranslationKey{1, {1, 0, 0}}};
  Require(track.Build(1, keys), "root track");
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, true, {}, {2, 0, 0}, 0), "one independent root-motion authority");
  return warp;
}
const std::array<std::int32_t, 2> Parents{-1, 0};
std::array<math::Matrix4, 2> Inverse() {
  std::array<math::Matrix4, 2> result{};
  result[1](1, 3) = -1;
  return result;
}
bool Bind(WarpedCharacterRuntime &owner) { return owner.Bind(77, Parents, Inverse(), Warp()); }
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}),
          "real supporting floor");
}
bool SameState(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void SameVisual(const CharacterPoseFrame &a, const CharacterPoseFrame &b) {
  Require(a.skeleton == b.skeleton && a.joints.size() == b.joints.size() &&
              a.skinning_matrices.size() == b.skinning_matrices.size(),
          "owning visual dimensions");
  for (std::size_t j = 0; j < a.joints.size(); ++j) {
    Near(a.joints[j].translation.x, b.joints[j].translation.x);
    Near(a.joints[j].translation.y, b.joints[j].translation.y);
    Near(a.joints[j].translation.z, b.joints[j].translation.z);
    for (std::size_t k = 0; k < 16; ++k)
      Near(a.skinning_matrices[j][k], b.skinning_matrices[j][k]);
  }
}
bool Zero(math::Vector3 v) { return v.x == 0 && v.y == 0 && v.z == 0; }
void Palette(const CharacterPoseFrame &frame, float weight) {
  Require(frame.joints.size() == 2 && frame.skinning_matrices.size() == 2 &&
              Zero(frame.joints[0].translation),
          "masked additive root stays in place");
  const double angle = std::numbers::pi * weight / 2, c = std::cos(angle), s = std::sin(angle),
               x = std::pow(4, weight), y = 1 + 2 * weight;
  const std::array<double, 16> expected{c * x, -s, 0, s, s * x, c, 0, y - c,
                                        0,     0,  1, 0, 0,     0, 0, 1};
  for (std::size_t i = 0; i < 16; ++i)
    Near(frame.skinning_matrices[1][i], expected[i]);
}
double RootAt(double time) { return time + (time >= 1 ? 1 : time * time * (3 - 2 * time)); }
void PaletteRootAndReplay() {
  const auto mixer = Mixer();
  WarpedCharacterRuntime owner;
  CharacterState actor;
  CharacterController controller;
  PhysicsWorld world;
  Floor(world);
  Require(Bind(owner), "actual character owner");
  const auto boot = owner.Tick(actor, Mixed(mixer, .5F), 0, world, controller, 0);
  Require(boot.has_value(), "explicit bootstrap");
  Palette(boot->pose, .5F);
  for (std::uint64_t tick = 1; tick <= 360; ++tick) {
    const auto result = owner.Tick(actor, Mixed(mixer, .5F), .01, world, controller, tick);
    Require(result && !result->streaming_pending && result->pose.root_motion.x >= 0,
            "actual motor advances");
    Palette(result->pose, .5F);
    Near(actor.position.x, RootAt(owner.Time()), 3e-5);
    Require(actor.position.y == 0 && actor.ground_body == 1,
            "real floor remains sole placement authority");
  }
  const auto snapshot = actor;
  Require(!owner.Tick(actor, Mixed(mixer, .5F), .01, world, controller, 360) &&
              SameState(actor, snapshot),
          "duplicate tick cannot apply additive/root output twice");
}
void InertialInterruptionAndHold() {
  const auto mixer = Mixer();
  WarpedCharacterRuntime owner;
  CharacterPoseRuntime reference;
  CharacterState actor;
  CharacterController controller;
  PhysicsWorld world;
  Floor(world);
  Require(Bind(owner) && reference.Bind(77, Parents, Inverse()), "independent actual CPU consumer");
  auto current = owner.Tick(actor, Mixed(mixer, 0), 0, world, controller, 0);
  auto expected = reference.Update(77, Analytic(0), 0);
  Require(current && expected, "history bootstrap");
  SameVisual(current->pose, *expected);
  current = owner.Tick(actor, Mixed(mixer, .25F), .25, world, controller, 1);
  expected = reference.Update(77, Analytic(.25F), .25);
  Require(current && expected, "positive visible history");
  SameVisual(current->pose, *expected);
  const auto target = Mixed(mixer, 1);
  Require(owner.BeginTransition(target, target, .5) &&
              reference.BeginTransition(77, Analytic(1), Analytic(1), .5),
          "residual velocity uses matching layered target history");
  current = owner.Tick(actor, target, .125, world, controller, 2);
  expected = reference.Update(77, Analytic(1), .125);
  Require(current && expected, "live layered correction");
  SameVisual(current->pose, *expected);
  const auto visible = current->pose;
  const auto next = Mixed(mixer, 0);
  Require(owner.BeginTransition(next, next, .3) &&
              reference.BeginTransition(77, Analytic(0), Analytic(0), .3),
          "interrupt active correction from visible pose");
  const auto position = actor.position;
  current = owner.Tick(actor, next, 0, world, controller, 3);
  expected = reference.Update(77, Analytic(0), 0);
  Require(current && expected && actor.position == position,
          "zero-time interruption does not move actor");
  SameVisual(current->pose, visible);
  SameVisual(current->pose, *expected);
  const auto frozen = current->pose;
  const auto time = owner.Time();
  for (std::uint64_t tick = 4; tick <= 6; ++tick) {
    const auto held =
        owner.Tick(actor, Mixed(mixer, 1), 10, world, controller, tick, false, {1000, 1000, 1000});
    Require(held && held->streaming_pending && owner.Time() == time && actor.position == position &&
                actor.velocity == SimulationVector{} && Zero(held->pose.root_motion),
            "streaming hold freezes layered pose/root/history");
    SameVisual(held->pose, frozen);
  }
  current = owner.Tick(actor, next, .125, world, controller, 7);
  expected = reference.Update(77, Analytic(0), .125);
  Require(current && expected, "resume without catch-up");
  SameVisual(current->pose, *expected);
  Near(actor.position.x, RootAt(owner.Time()));
  Require(owner.Seek(owner.Time()) && !owner.Tick(actor, target, .1, world, controller, 8),
          "seek resets layered history and requires bootstrap");
  current = owner.Tick(actor, target, 0, world, controller, 8);
  Require(current.has_value(), "same refused tick bootstraps");
  Palette(current->pose, 1);
}
void CollisionAndRollback() {
  const auto mixer = Mixer();
  WarpedCharacterRuntime owner;
  CharacterState actor;
  CharacterController controller;
  PhysicsWorld world;
  Floor(world);
  Require(world.AddBody({2, {.75, 0, -10}, {.8, 10, 10}, false, false, {}}) && Bind(owner) &&
              owner.Tick(actor, Mixed(mixer, .5F), 0, world, controller, 0),
          "real wall fixture");
  const auto blocked = owner.Tick(actor, Mixed(mixer, .5F), .25, world, controller, 1);
  Require(blocked && blocked->movement.actual_motion.x == 0 && actor.position.x == 0,
          "collision wins over authored and additive root channels");
  Palette(blocked->pose, .5F);
  Require(world.RemoveBody(2), "remove wall");
  const auto resumed = owner.Tick(actor, Mixed(mixer, .5F), .75, world, controller, 2);
  Require(resumed.has_value(), "remaining trajectory");
  Near(actor.position.x, 2 - RootAt(.25));
  const auto changed = Mixed(mixer, 1);
  Require(owner.BeginTransition(changed, changed, .5),
          "palette rejection must preserve a live inertial correction");
  auto reference = owner;
  auto reference_actor = actor;
  auto oversized = Base();
  oversized[0].scale = {1e30F, 1e30F, 1e30F};
  oversized[1].scale = {1e20F, 1e20F, 1e20F};
  const std::array input{AdditivePoseSample{9, 0, .5F}};
  const auto mixed = mixer.Evaluate(77, oversized, input);
  Require(mixed.has_value(), "finite local overlay can still exceed hierarchy matrix bounds");
  const auto snapshot = actor;
  const auto before = owner.Time();
  Require(!owner.Tick(actor, *mixed, .25, world, controller, 3) && SameState(actor, snapshot) &&
              owner.Time() == before && owner.LastTick() == 2,
          "palette overflow cannot advance pose/motor/tick");
  const auto retry = owner.Tick(actor, changed, .25, world, controller, 3);
  const auto untouched = reference.Tick(reference_actor, changed, .25, world, controller, 3);
  Require(retry && untouched && SameState(actor, reference_actor),
          "same-tick retry equals untouched character");
  SameVisual(retry->pose, untouched->pose);
  PhysicsWorld empty;
  WarpedCharacterRuntime motor;
  CharacterState far;
  far.position.x = (std::numeric_limits<double>::max)();
  Require(Bind(motor) && motor.Tick(far, Mixed(mixer, .5F), 0, empty, controller, 0),
          "finite far actor bootstrap");
  Require(motor.BeginTransition(Mixed(mixer, 1), Mixed(mixer, 1), 2),
          "motor refusal must preserve a live layered correction");
  const auto far_snapshot = far;
  auto motor_reference = motor;
  auto far_reference = far;
  Require(!motor.Tick(far, Mixed(mixer, 1), 1, empty, controller, 1, true,
                      {(std::numeric_limits<double>::max)(), 0, 0}) &&
              SameState(far, far_snapshot) && motor.Time() == 0 && motor.LastTick() == 0,
          "motor overflow preserves layered visual and root state");
  far.position.x = 0;
  far_reference.position.x = 0;
  const auto safe = motor.Tick(far, Mixed(mixer, 1), 1, empty, controller, 1);
  const auto safe_reference =
      motor_reference.Tick(far_reference, Mixed(mixer, 1), 1, empty, controller, 1);
  Require(safe && safe_reference && SameState(far, far_reference),
          "motor refusal retains same-tick retry");
  SameVisual(safe->pose, safe_reference->pose);
}
} // namespace
int main() {
  try {
    PaletteRootAndReplay();
    InertialInterruptionAndHold();
    CollisionAndRollback();
    std::cout << "ADDITIVE_CHARACTER palette=1 actual_motor=1 root_once=1 inertia_interrupt=1 "
                 "streaming_hold=1 rollback=1 same_tick=1 replay360=1\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
