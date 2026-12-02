#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/Animation/PoseGraph.h"
#include "Nexora/Runtime/GameplaySimulation.h"
#include "Nexora/Runtime/Presentation.h"

#include <array>
#include <cmath>
#include <stdexcept>

namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
nexora::animation::PoseGraphClip Clip(std::uint64_t id, double duration, float weight,
                                      float angle) {
  using namespace nexora::animation;
  std::vector<JointPose> poses(6);
  for (const auto i : {1U, 3U, 5U}) {
    poses[i].translation = {0, 1, 0};
    poses[i].rotation =
        nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, i == 3 ? -angle : angle);
    poses[i].scale = {1 + angle / 4, 1, 1};
  }
  const float speed = id == 1 ? 0 : id == 2 ? 1.0F : 2.0F;
  poses[2].translation.x = float(speed * duration / 2);
  poses[4].translation.x = float(speed * duration);
  AnimationPoseStorage storage;
  Require(storage.Build(2, poses), "compressed clip");
  return {
      {id, duration, 0, weight, {{"left", 0}, {"right", duration / 2}}}, std::move(storage), 77};
}
std::vector<std::array<double, 5>> RunCharacter() {
  using namespace nexora::animation;
  using namespace nexora::runtime;
  SynchronizedPoseGraph graph;
  const std::vector<PoseGraphClip> clips{Clip(1, 1, 1, 0), Clip(2, .75, 0, .4F),
                                         Clip(3, .5, 0, -.4F)};
  Require(graph.SetClips(clips), "Idle Walk Run graph");
  CharacterPoseRuntime animation;
  std::vector<nexora::math::Matrix4> inverse(2);
  inverse[1](1, 3) = -1;
  Require(animation.Bind(77, std::vector<std::int32_t>{-1, 0}, inverse), "character skeleton");
  PhysicsWorld physics;
  Require(physics.AddBody({1, {-1000, -1, -1000}, {1000, 0, 1000}, false, false, {}}), "ground");
  CharacterController controller;
  StandardCharacterMotor motor;
  CharacterState character;
  presentation::SkinningPalette palette;
  auto sample = graph.Update(0);
  Require(sample.has_value(), "initial graph sample");
  auto last = animation.Update(77, sample->joints, 0);
  Require(last.has_value(), "initial pose");
  auto previous_graph = graph;
  std::uint64_t active = 1;
  double expected_x = 0;
  std::vector<std::array<double, 5>> trace;
  for (int tick = 0; tick < 120; ++tick) {
    std::uint64_t next = active;
    if (tick == 10 || tick == 50)
      next = 2;
    if (tick == 20 || tick == 51)
      next = 3;
    if (tick == 40)
      next = 1;
    if (next != active) {
      for (std::uint64_t id = 1; id <= 3; ++id)
        Require(graph.SetWeight(id, id == next ? 1.0F : 0.0F) &&
                    previous_graph.SetWeight(id, id == next ? 1.0F : 0.0F),
                "state weights");
      sample = graph.Update(0);
      const auto previous_target = previous_graph.Update(0);
      Require(sample && previous_target &&
                  animation.BeginTransition(77, sample->joints, previous_target->joints, .25),
              "interrupt transition");
      const auto start = animation.Update(77, sample->joints, 0);
      Require(start && std::abs(start->joints[1].rotation.z - last->joints[1].rotation.z) < 1e-5,
              "visible pose survives state interruption");
      active = next;
    }
    if (tick == 70 || tick == 90) {
      if (tick == 70) {
        controller.Teleport(character, {10, 0, 0});
        expected_x = 10;
      }
      animation.ResetHistory();
      sample = graph.Update(0);
      Require(sample && animation.Update(77, sample->joints, 0), "teleport/reactivation bootstrap");
      Require(!animation.Active() && !animation.HasVelocityHistory(),
              "reset clears old actor history");
    }
    constexpr double seconds = 1.0 / 60;
    const float speed = active == 1 ? 0 : active == 2 ? 1.0F : 2.0F;
    previous_graph = graph;
    sample = graph.Update(seconds);
    Require(sample.has_value(), "synchronized compressed sampling");
    // Gameplay owns locomotion displacement. Pose correction never generates extra movement.
    const auto frame =
        animation.Update(77, sample->joints, seconds, {float(speed * seconds), 0, 0});
    Require(frame && frame->joints[0].translation.x == 0 &&
                palette.Upload(frame->skinning_matrices),
            "CPU palette consumes in-place complete TRS pose");
    CharacterInput input;
    input.flags = CharacterRootMotionDriven;
    input.root_motion = {frame->root_motion.x, frame->root_motion.y, frame->root_motion.z};
    const auto move = motor.Tick(character, input, seconds, physics, controller);
    expected_x += frame->root_motion.x;
    Require(std::abs(character.position.x - expected_x) < 1e-6,
            "root motion applied once by motor");
    Require(std::abs(move.requested_motion.x - frame->root_motion.x) < 1e-6,
            "no duplicated locomotion");
    Require(palette.MatrixCount() == 2 && std::isfinite(character.position.y),
            "finite character output");
    trace.push_back({character.position.x, character.position.y, frame->joints[1].rotation.z,
                     frame->joints[1].scale.x, frame->skinning_matrices[1][3]});
    last = frame;
  }
  return trace;
}
} // namespace
int main() {
  using namespace nexora::runtime;
  PhysicsWorld empty;
  CharacterController controller;
  StandardCharacterMotor motor;
  CharacterState state;
  CharacterInput authored;
  authored.flags = CharacterRootMotionDriven | CharacterJump;
  authored.move_x = 1; // Explicit root-motion authority ignores planar/jump commands.
  authored.root_motion = {.1, .2, .3};
  authored.external_velocity = {1, 2, 3};
  for (int tick = 0; tick < 10; ++tick) {
    const auto result = motor.Tick(state, authored, .1, empty, controller);
    Require(std::abs(result.requested_motion.x - .2) < 1e-12 &&
                std::abs(result.requested_motion.y - .4) < 1e-12 &&
                std::abs(result.requested_motion.z - .6) < 1e-12,
            "all-axis authored motion has no velocity feedback");
  }
  Require(std::abs(state.position.x - 2) < 1e-12 && std::abs(state.position.y - 4) < 1e-12 &&
              std::abs(state.position.z - 6) < 1e-12,
          "authored motion and external velocity applied once");
  authored = {};
  authored.flags = CharacterRootMotionDriven;
  const auto stopped = motor.Tick(state, authored, .1, empty, controller);
  Require(stopped.actual_motion == SimulationVector{} && state.velocity == SimulationVector{},
          "root-motion idle does not retain old motion");
  Require(RunCharacter() == RunCharacter(), "fixed input replay remains deterministic");
}
