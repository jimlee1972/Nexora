#include "Nexora/Runtime/GameplaySimulation.h"
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
using namespace nexora::runtime;
static void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
int main() {
  PhysicsWorld physics;
  Require(physics.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}),
          "ground rejected");
  Require(physics.AddBody({2, {2, 0, -1}, {3, 3, 1}, false, false, {}}), "wall rejected");
  const RaycastRequest rays[]{{{0, 2, 0}, {0, -1, 0}, 10}, {{0, 2, 0}, {1, 0, 0}, 1}};
  const auto hits = physics.RaycastBatch(rays);
  Require(hits[0] && hits[0]->body == 1 && !hits[1], "batch query failed");
  for (const auto reverse : {false, true}) {
    PhysicsWorld tied;
    const PhysicsBody lower{3, {-1, -1, -1}, {1, 1, 1}}, higher{9, {-1, -1, -1}, {1, 1, 1}};
    Require(tied.AddBody(reverse ? lower : higher) && tied.AddBody(reverse ? higher : lower),
            "tie fixture bodies failed");
    const auto nearest = tied.Raycast({{0, 0, 3}, {0, 0, -1}, 10});
    Require(nearest && nearest->body == 3 && nearest->distance == 2,
            "equal-distance nearest hit depends on unordered body admission");
  }

  CharacterState state{{0, 0.1, 0}, {}, CharacterGroundState::OnGround};
  CharacterController controller;
  StandardCharacterMotor motor;
  auto motion = motor.Tick(state, {1, 0, 0, {}, {}}, 0.1, physics, controller);
  Require(motion.requested_motion.x > 0 && motion.actual_motion.x > 0 &&
              motion.ground == CharacterGroundState::OnGround,
          "ground motor failed");
  state.position = {1.8, 0, 0};
  motion = motor.Tick(state, {1, 0, 0, {}, {}}, 0.1, physics, controller);
  Require(motion.actual_motion.x == 0 && motion.motion_error.x > 0,
          "wall did not separate requested and actual motion");
  controller.Teleport(state, {0, 4, 0});
  Require(state.ground == CharacterGroundState::Unsupported && state.velocity == SimulationVector{},
          "teleport contract failed");

  CharacterState walking{{-5, 0, 5}, {}, CharacterGroundState::OnGround};
  for (int tick = 0; tick < 20; ++tick) {
    const auto step = motor.Tick(walking, {1, 0, 0, {}, {}}, 0.05, physics, controller);
    Require(std::abs(step.actual_motion.x - 0.25) < 1e-9 &&
                std::abs(walking.velocity.x - 5) < 1e-9 && walking.position.y == 0,
            "resolved planar velocity accelerated subsequent walk input");
  }
  Require(std::abs(walking.position.x) < 1e-9,
          "constant walking speed did not reach expected distance");
  const auto turned = motor.Tick(walking, {0, -1, 0, {}, {}}, 0.05, physics, controller);
  Require(turned.actual_motion.x == 0 && std::abs(turned.actual_motion.z + 0.25) < 1e-9,
          "direction change retained previous planar velocity");
  const auto sprint =
      motor.Tick(walking, {1, 0, CharacterSprint, {}, {}}, 0.05, physics, controller);
  Require(std::abs(sprint.actual_motion.x - 0.4) < 1e-9 && sprint.actual_motion.z == 0,
          "sprint speed accumulated resolved planar motion");
  const auto stopped = motor.Tick(walking, {}, 0.1, physics, controller);
  Require(stopped.actual_motion == SimulationVector{} && walking.velocity == SimulationVector{},
          "released locomotion retained planar drift");
  for (int tick = 0; tick < 6; ++tick) {
    const auto pushed = motor.Tick(walking, {0, 0, 0, {}, {0, 0, 2}}, 0.1, physics, controller);
    Require(std::abs(pushed.actual_motion.z - 0.2) < 1e-9 &&
                std::abs(pushed.resolved_velocity.z - 2) < 1e-9,
            "current planar external velocity accumulated previous resolved velocity");
  }
  const auto released = motor.Tick(walking, {}, 0.1, physics, controller);
  Require(released.actual_motion == SimulationVector{} && walking.velocity == SimulationVector{},
          "removed planar external velocity retained drift");

  CharacterState grounded{{-5, 0, 0}, {}, CharacterGroundState::OnGround};
  for (int tick = 0; tick < 240; ++tick) {
    const auto stable = motor.Tick(grounded, {}, 1.0 / 60, physics, controller);
    Require(std::abs(grounded.position.y) < 1e-9 &&
                stable.ground == CharacterGroundState::OnGround && stable.ground_normal.y == 1,
            "gravity penetrated a stationary ground contact");
  }
  controller.Teleport(grounded, {-5, 10, 0});
  const auto landed = motor.Tick(grounded, {}, 1, physics, controller);
  Require(landed.ground == CharacterGroundState::OnGround && std::abs(grounded.position.y) < 1e-9,
          "a large downward step tunneled through the ground plane");

  CharacterState pending_state{{5, 0.1, 0}, {1, -2, 0}, CharacterGroundState::OnGround};
  auto pending_result =
      motor.Tick(pending_state, {1, 0, 0, {}, {}}, 0.1, physics, controller, false);
  Require(pending_state.ground == CharacterGroundState::StreamingPending &&
              pending_state.position == SimulationVector{5, 0.1, 0} &&
              pending_state.velocity == SimulationVector{} &&
              pending_result.actual_motion == SimulationVector{},
          "unready ground did not suspend locomotion");
  auto resumed_result = motor.Tick(pending_state, {1, 0, 0, {}, {}}, 0.1, physics, controller);
  Require(resumed_result.ground == CharacterGroundState::OnGround && pending_state.position.x > 5,
          "streaming-pending motor did not resume once ground became ready");

  CharacterState blocked_teleport{{9, 4, 0}, {0, -3, 0}, CharacterGroundState::OnGround};
  controller.Teleport(blocked_teleport, {0, 4, 0}, false, false);
  Require(blocked_teleport.ground == CharacterGroundState::StreamingPending &&
              blocked_teleport.position == SimulationVector{9, 4, 0},
          "teleport into an unready destination placed the character without collision");
  controller.Teleport(blocked_teleport, {0, 4, 0}, false, true);
  Require(blocked_teleport.ground == CharacterGroundState::Unsupported &&
              blocked_teleport.position == SimulationVector{0, 4, 0},
          "teleport did not complete once the destination became ready");

  NavigationWorld nav;
  Require(nav.LoadTile(1, {{10, 1, {0, 0, 0}, {20}}}) &&
              nav.LoadTile(2, {{20, 2, {4, 0, 0}, {30}}, {30, 2, {8, 0, 0}, {}}}),
          "nav tiles rejected");
  const auto path = nav.FindPath(10, 30);
  Require(path && path->points.size() == 3, "cross-tile path failed");
  const auto desired = nav.DesiredVelocity(*path, {0, 0, 0}, 3);
  Require(std::abs(desired.x - 3) < 1e-9, "nav desired velocity failed");
  Require(nav.UnloadTile(2) && !nav.FindPath(10, 30) &&
              nav.DesiredVelocity(*path, {0, 0, 0}, 3) == SimulationVector{},
          "stale nav reference survived unload");

  Blackboard blackboard({false, std::int64_t{0}, SimulationVector{}});
  Require(blackboard.Set(0, true) && !blackboard.Set(0, 1.0), "typed blackboard failed");
  BehaviorProgram tree({{BehaviorOp::Sequence, 1, 2, 0},
                        {BehaviorOp::BlackboardBool, 0, 0, 0},
                        {BehaviorOp::Succeed, 0, 0, 0}});
  const auto trace = tree.Tick(blackboard);
  Require(trace.succeeded && trace.visited == std::vector<std::uint32_t>({0, 1, 2}),
          "behavior trace failed");
  PerceptionSystem perception;
  perception.Publish({7, StimulusKind::Hearing, {2, 0, 0}, 1});
  perception.Publish({8, StimulusKind::Sight, {3, 0, 0}, 1});
  Require(perception.Query({0, 0, 0}, 10, 1).size() == 1, "perception budget failed");
  perception.Publish({9, StimulusKind::Sight, {std::numeric_limits<double>::quiet_NaN(), 0, 0}, 1});
  Require(perception.Query({0, 0, 0}, std::numeric_limits<double>::quiet_NaN(), 1).empty(),
          "invalid perception input was accepted");

  BehaviorProgram cycle({{BehaviorOp::Sequence, 1, 1, 0}, {BehaviorOp::Sequence, 0, 1, 0}});
  const auto cycle_trace = cycle.Tick(blackboard);
  Require(!cycle_trace.succeeded && cycle_trace.visited == std::vector<std::uint32_t>({0, 1}),
          "cyclic behavior program was not bounded");

  std::vector<RaycastRequest> baseline_requests(10000, RaycastRequest{{0, 2, 0}, {0, -1, 0}, 10});
  const auto begin = std::chrono::steady_clock::now();
  const auto baseline_hits = physics.RaycastBatch(baseline_requests);
  Require(baseline_hits.size() == baseline_requests.size() &&
              std::chrono::steady_clock::now() - begin < std::chrono::seconds(2),
          "physics batch performance baseline failed");
  return 0;
}
