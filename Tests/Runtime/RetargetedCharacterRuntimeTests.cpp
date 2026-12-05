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
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, double tolerance = 2e-6) {
  Require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance,
          "independent retarget reference mismatch");
}
RootTranslationWarp Warp(bool looping = false) {
  RootTranslationTrack track;
  const std::array keys{RootTranslationKey{0, {10, 0, 0}}, RootTranslationKey{1, {11, 0, 0}}};
  Require(track.Build(1, keys), "authored track");
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, looping, {}, {2, 0, 0}, 0), "source warp");
  return warp;
}
AnimationPoseStorage Poses() {
  std::array<JointPose, 4> frames{};
  frames[0].translation.x = 20;
  frames[1].translation.y = 1;
  frames[2].translation.x = 100;
  frames[3].translation.y = 2;
  AnimationPoseStorage storage;
  Require(storage.Build(2, frames), "real compressed pose");
  return storage;
}
std::vector<JointPose> Sample(const AnimationPoseStorage &storage, double time) {
  auto result = storage.Sample(time);
  Require(result.has_value(), "compressed sample");
  return *result;
}
bool Bind(WarpedCharacterRuntime &owner, const RootTranslationWarp &warp) {
  const std::array<std::int32_t, 2> parents{-1, 0};
  const std::array<math::Matrix4, 2> inverse{};
  return owner.Bind(77, parents, inverse, warp);
}
void Ground(PhysicsWorld &world) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "real floor");
}
void PolynomialAndVelocity() {
  RootTranslationTrack track;
  const std::array keys{RootTranslationKey{0, {}}, RootTranslationKey{1, {1, 2, -1}}};
  Require(track.Build(1, keys), "three-axis curve");
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, false, {10, 20, 30}, {12, 24, 28}, 0), "three-axis warp");
  const auto before = warp;
  const std::array<double, 3> anchor{10.40625, 20.8125, 29.59375}, target{13, 22, 31};
  Require(warp.Retarget(.25, anchor, target), "retarget from actual world anchor");
  const std::array<double, 3> base{1, 2, -1}, error{1.84375, -.3125, 2.15625},
      tangent{.84375, 1.6875, -.84375};
  for (unsigned step = 0; step <= 96; ++step) {
    const double u = double(step) / 96, time = .25 + .75 * u;
    const auto d = warp.Displacement(.25, time).value();
    const std::array<double, 3> actual{d.x, d.y, d.z};
    for (std::size_t i = 0; i < 3; ++i) {
      // Independent cubic coefficients: endpoint E, starting slope T, zero ending slope.
      const double cubic =
          (((tangent[i] - 2 * error[i]) * u + 3 * error[i] - 2 * tangent[i]) * u + tangent[i]) * u;
      Near(actual[i], base[i] * (time - .25) + cubic);
    }
  }
  const auto whole = warp.Displacement(.25, 1).value();
  Near(anchor[0] + whole.x, target[0]);
  Near(anchor[1] + whole.y, target[1]);
  Near(anchor[2] + whole.z, target[2]);
  const auto a = warp.Displacement(.25, .625).value(), b = warp.Displacement(.625, 1).value();
  Near(a.x + b.x, whole.x);
  Near(a.y + b.y, whole.y);
  Near(a.z + b.z, whole.z);
  constexpr double h = 1e-5;
  const auto old_velocity = before.Displacement(.25 - h, .25).value();
  const auto new_velocity = warp.Displacement(.25, .25 + h).value();
  Near(old_velocity.x / h, new_velocity.x / h, 3e-4);
  Near(old_velocity.y / h, new_velocity.y / h, 3e-4);
  Near(old_velocity.z / h, new_velocity.z / h, 3e-4);
  const auto endpoint = warp.Displacement(1 - h, 1).value();
  Near(endpoint.x / h, 1, 3e-4);
  Near(endpoint.y / h, 2, 3e-4);
  Near(endpoint.z / h, -1, 3e-4);
  Require(!warp.Displacement(0, .25), "retired intervals cannot be replayed");
  // Retarget at the same accepted instant copies the same tangent and replaces the target.
  Require(warp.Retarget(.25, anchor, target), "same-instant target update");
  Near(warp.Displacement(.25, .625)->x, a.x);
  const auto previous = warp;
  const std::array<double, 3> next_anchor{anchor[0] + a.x, anchor[1] + a.y, anchor[2] + a.z};
  Require(warp.Retarget(.625, next_anchor, {14, 23, 30}), "second interior retarget");
  const auto old_slope = previous.Displacement(.625 - h, .625).value();
  const auto new_slope = warp.Displacement(.625, .625 + h).value();
  Near(old_slope.x / h, new_slope.x / h, 1e-3);
  Near(old_slope.y / h, new_slope.y / h, 1e-3);
  Near(old_slope.z / h, new_slope.z / h, 1e-3);
  const auto finish = warp.Displacement(.625, 1).value();
  Near(next_anchor[0] + finish.x, 14);
  Near(next_anchor[1] + finish.y, 23);
  Near(next_anchor[2] + finish.z, 30);
}
void RejectionAndLoops() {
  RootTranslationWarp empty;
  Require(!empty.Retarget(0, {}, {}), "unbound retarget");
  auto warp = Warp();
  const auto old = warp.Displacement(.25, .75).value();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double infinity = std::numeric_limits<double>::infinity();
  for (const double time : {-1.0, 1.0, 2.0, nan, infinity})
    Require(!warp.Retarget(time, {}, {3, 0, 0}), "invalid/expired rebase time");
  Require(!warp.Retarget(.25, {nan, 0, 0}, {}) && !warp.Retarget(.25, {}, {0, infinity, 0}) &&
              !warp.Retarget(.25, {-std::numeric_limits<double>::max(), 0, 0},
                             {std::numeric_limits<double>::max(), 0, 0}) &&
              !warp.Retarget(.25, {}, {std::numeric_limits<double>::max(), 0, 0}),
          "finite anchors, finite coefficients and representable endpoint");
  Near(warp.Displacement(.25, .75)->x, old.x);
  Require(warp.Retarget(.5, {1e12 + .125, 0, 0}, {1e12 + 2.625, 0, 0}),
          "double world anchors never narrow to float absolute positions");
  Near(warp.Displacement(.5, 1)->x, 2.5);
  Require(!warp.Retarget(.25, {}, {}) && !warp.Retarget(1, {}, {}),
          "retarget history is monotonic and deadline does not extend");
  Near(warp.Displacement(.5, 1)->x, 2.5);

  RootTranslationTrack track;
  const std::array keys{RootTranslationKey{0, {}}, RootTranslationKey{1, {1, 0, 0}}};
  Require(track.Build(1, keys) && warp.Bind(track, .75, 1.25, true, {}, {2, 0, 0}, 0),
          "loop-crossing window");
  Require(warp.Retarget(1, {.999, 0, 0}, {3, 0, 0}), "rebase exactly on authored loop seam");
  Near(warp.Displacement(1, 1.25)->x, 2.001);
  Near(warp.Displacement(1.25, 1.5)->x, .25);
  const auto split = warp.Displacement(1, 1.125)->x + warp.Displacement(1.125, 1.5)->x;
  Near(split, warp.Displacement(1, 1.5)->x);
  auto copy = warp;
  Require(copy.Retarget(1.125, {2, 0, 0}, {4, 0, 0}), "copied independent rebase");
  Near(warp.Displacement(1, 1.25)->x, 2.001);
  auto moved = std::move(copy);
  Require(!copy.Retarget(1.125, {}, {}) && moved.Displacement(1.125, 1.25),
          "moved-from curve cannot resurrect binding");
  Require(warp.Bind(track, 0, 1, false, {}, {2, 0, 0}, 0) && warp.Displacement(0, .25),
          "fresh Bind restores retired sampling times and clears starting tangent");
  Near(warp.Displacement(0, .25)->x, .40625);
  Require(warp.Bind(track, 0, 1, true, {}, {0, 0, -2}, std::numbers::pi / 2) &&
              warp.Retarget(.5, {0, 0, -1}, {1, 0, -3}),
          "rebase retains original clip-to-world yaw");
  Near(warp.Displacement(.5, 1)->x, 1);
  Near(warp.Displacement(.5, 1)->z, -2);
  Near(warp.Displacement(1, 1.25)->x, 0);
  Near(warp.Displacement(1, 1.25)->z, -.25);
}
void MotorMovingTargetAndHold() {
  const auto poses = Poses();
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterState actor;
  WarpedCharacterRuntime owner;
  Require(!owner.Retarget(actor, {3, 0, 0}) && Bind(owner, Warp()) &&
              owner.Tick(actor, Sample(poses, 0), 0, world, controller, 1).has_value(),
          "actual motor bootstrap");
  Require(owner.Tick(actor, Sample(poses, .5), .5, world, controller, 2).has_value(), "half");
  Near(actor.position.x, 1);
  Require(owner.BeginTransition(Sample(poses, 1), {}, .5), "live inertial transition");
  auto visual_reference = owner;
  auto reference_actor = actor;
  Require(owner.Retarget(actor, {4, 0, 0}) && actor.position.x == 1 && owner.Time() == .5 &&
              owner.LastTick() == 2,
          "rebase never moves actor, consumes identity or resets live visual history");
  const auto quarter = owner.Tick(actor, Sample(poses, .75), .25, world, controller, 3);
  const auto reference =
      visual_reference.Tick(reference_actor, Sample(poses, .75), .25, world, controller, 3);
  Require(quarter && quarter->pose.joints[0].translation.x == 0 &&
              quarter->pose.skinning_matrices.size() == 2,
          "actual compressed-pose/palette/motor pipeline remains in place");
  Require(reference && quarter->pose.skinning_matrices == reference->pose.skinning_matrices,
          "retarget preserves the exact independent visible/inertial history");
  Near(actor.position.x, 2.59375);
  const auto held = owner.Tick(actor, Sample(poses, 1), 2, world, controller, 4, false);
  Require(held && held->streaming_pending && owner.Time() == .75 && actor.position.x == 2.59375,
          "hold freezes authoritative time and placement");
  Require(owner.Retarget(actor, {6, 0, 0}) && owner.Retarget(actor, {3.5, 0, 0}),
          "latest moving target replaces earlier demand while held");
  const auto held_again = owner.Tick(actor, Sample(poses, 1), 3, world, controller, 5, false);
  Require(held_again &&
              held_again->pose.joints[1].translation.y == quarter->pose.joints[1].translation.y &&
              actor.velocity == SimulationVector{} && owner.Time() == .75,
          "target updates cannot advance frozen visible history");
  auto bad = Sample(poses, 1);
  bad[1].scale.y = 0;
  Require(!owner.Tick(actor, bad, .25, world, controller, 6) && owner.Time() == .75 &&
              owner.LastTick() == 5 && actor.position.x == 2.59375,
          "invalid pose cannot partially consume a rebase");
  Require(owner.Tick(actor, Sample(poses, 1), .25, world, controller, 6).has_value(), "resume");
  Near(actor.position.x, 3.5);
  Require(!owner.Retarget(actor, {7, 0, 0}) && !owner.Seek(.5) && owner.Time() == 1 &&
              owner.LastTick() == 6 && actor.position.x == 3.5,
          "deadline/retired-seek refusal preserves live owner");
  Require(!owner.Tick(actor, Sample(poses, 1), 0, world, controller, 6), "no duplicate movement");
  Require(Bind(owner, Warp()) && owner.Seek(.25), "fresh source Bind restores old seeks");
  PhysicsWorld empty;
  CharacterState far_actor;
  far_actor.position.x = 1e12 + .125;
  WarpedCharacterRuntime far_owner;
  Require(Bind(far_owner, Warp()) &&
              far_owner.Tick(far_actor, Sample(poses, 0), 0, empty, controller, 1) &&
              far_owner.Retarget(far_actor, {1e12 + 2.625, 0, 0}) &&
              far_owner.Tick(far_actor, Sample(poses, 1), 1, empty, controller, 2),
          "actual Runtime retains double absolute actor/target placement");
  Near(far_actor.position.x, 1e12 + 2.625);
}
void CollisionRebaseAndReplay() {
  const auto poses = Poses();
  PhysicsWorld world;
  Ground(world);
  Require(world.AddBody({2, {.75, 0, -10}, {.8, 10, 10}, false, false, {}}), "real wall");
  CharacterController controller;
  CharacterState actor;
  WarpedCharacterRuntime owner;
  Require(Bind(owner, Warp()) && owner.Tick(actor, Sample(poses, 0), 0, world, controller, 0),
          "collision bootstrap");
  const auto blocked = owner.Tick(actor, Sample(poses, .25), .25, world, controller, 1);
  Require(blocked && blocked->movement.actual_motion.x == 0 && owner.Time() == .25,
          "real controller blocks authored displacement");
  Require(owner.Retarget(actor, {3, 0, 0}) && actor.position.x == 0 && world.RemoveBody(2),
          "explicit rebase from actual collision-limited placement");
  Require(owner.Tick(actor, Sample(poses, .5), .25, world, controller, 2).has_value(),
          "post-wall interval");
  Near(actor.position.x, 23.0 / 24, 3e-6);
  Require(owner.Tick(actor, Sample(poses, 1), .5, world, controller, 3).has_value(),
          "remaining interval");
  Near(actor.position.x, 3);
  Require(actor.position.y == 0 && actor.ground_body == 1,
          "collision/ground remains sole authority");
  // A retained wall still wins over a newly requested target; no teleport or automatic retry.
  Require(world.AddBody({2, {3.5, 0, -10}, {3.6, 10, 10}, false, false, {}}), "new wall");
  WarpedCharacterRuntime blocked_owner;
  CharacterState blocked_actor;
  Require(Bind(blocked_owner, Warp()) &&
              blocked_owner.Tick(blocked_actor, Sample(poses, 0), 0, world, controller, 0) &&
              blocked_owner.Retarget(blocked_actor, {5, 0, 0}),
          "target beyond wall");
  const auto result = blocked_owner.Tick(blocked_actor, Sample(poses, 1), 1, world, controller, 1);
  Require(result && blocked_actor.position.x < 3.5 && result->movement.motion_error.x > 0 &&
              blocked_owner.Time() == 1,
          "retarget never bypasses collision or extends deadline to replay errors");
  Require(world.RemoveBody(2), "clear replay world");
  const auto replay = [&](double step, unsigned count) {
    CharacterState state;
    WarpedCharacterRuntime player;
    Require(Bind(player, Warp()) && player.Tick(state, Sample(poses, 0), 0, world, controller, 0),
            "replay bootstrap");
    std::vector<std::array<double, 4>> trace;
    for (unsigned i = 1; i <= count; ++i) {
      const double t = player.Time();
      if (t == .25 || t == .5 || t == .75)
        Require(player.Retarget(state, {3, 0, t}), "copied moving-target command");
      const auto frame = player.Tick(state, Sample(poses, t + step), step, world, controller, i);
      Require(frame.has_value(), "replay native motor interval");
      trace.push_back(
          {player.Time(), state.position.x, state.position.z, frame->pose.joints[1].translation.y});
    }
    return trace;
  };
  const auto fine = replay(.125, 8), coarse = replay(.25, 4);
  Require(fine == replay(.125, 8), "same commands replay exactly");
  Near(fine.back()[1], coarse.back()[1]);
  Near(fine.back()[2], coarse.back()[2]);
  Near(fine.back()[1], 3);
  Near(fine.back()[2], .75);
}
} // namespace
int main() {
  PolynomialAndVelocity();
  RejectionAndLoops();
  MotorMovingTargetAndHold();
  CollisionRebaseAndReplay();
  std::cout
      << "RETARGETED_WARP polynomial=1 c1=1 moving_target=1 actual_collision=1 hold=1 replay=1\n";
}
