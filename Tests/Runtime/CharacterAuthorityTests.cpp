#include "Nexora/NetworkIntegration/CharacterPrediction.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

using namespace nexora::network;
using namespace nexora::network::integration;
using namespace nexora::runtime;
namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.crouched == b.crouched && a.ground_body == b.ground_body;
}
CharacterState Initial() {
  CharacterState state;
  state.ground = CharacterGroundState::OnGround;
  state.ground_body = 1;
  return state;
}
void Ground(PhysicsWorld &world, bool wall = false) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}}), "actual authority floor");
  if (wall)
    Require(world.AddBody({2, {1.2, 0, -100}, {1.5, 20, 100}}), "actual authority wall");
}
CharacterState Reference(CharacterState state, const CharacterCommand &command,
                         const PhysicsWorld &world, const CharacterController &controller,
                         bool ready, double seconds = .1) {
  if (ready)
    (void)controller.SetCrouched(state, (command.flags & CharacterCrouch) != 0, world);
  StandardCharacterMotor motor;
  (void)motor.Tick(state, {command.move_x, command.move_z, command.flags}, seconds, world,
                   controller, ready);
  return state;
}
std::vector<std::byte> Snapshot(const CharacterAuthorityRuntime &owner) {
  const auto correction = owner.Snapshot();
  return correction ? EncodeCharacterCorrection(*correction) : std::vector<std::byte>{};
}
void Model() {
  PhysicsWorld speculative, world;
  Ground(speculative);
  Ground(world, true);
  CharacterController controller;
  CharacterAuthorityRuntime owner;
  CharacterPredictionBuffer client;
  Require(owner.Bind(21, Initial(), 1, .1) && client.Bind(21, Initial(), 1, .1, 64) &&
              !owner.Snapshot(),
          "source-independent bound authority before initial publication");
  std::uint64_t tick = 1;
  auto initial = owner.Publish(tick, 1);
  Require(initial && initial->acknowledged_sequence == 0 &&
              client.Reconcile(*initial, world, controller, 1) &&
              !owner.Apply({21, 1, 1, 0, 0}, tick, world, controller, 1),
          "initial no-input correction consumes one host tick without simulation");
  const auto idle = owner.Publish(++tick, 2);
  Require(idle && idle->acknowledged_sequence == 0 && Same(idle->state, Initial()) &&
              client.Reconcile(*idle, world, controller, 2),
          "fresh idle correction may advance host collision revision without movement");
  std::vector<CharacterCommand> commands;
  commands.reserve(2048);
  std::size_t consumed = 0;
  auto reference = Initial();
  bool collision = false, jumping = false, held = false, crouched = false;
  auto accept = [&] {
    const auto command = commands[consumed];
    const bool ready = (consumed + 1) % 29 != 0;
    const std::uint64_t revision = consumed < 1000 ? 2 : 3;
    const auto before = Snapshot(owner);
    if (consumed % 31 == 0) {
      auto gap = command;
      ++gap.sequence;
      Require(!owner.Apply(gap, tick + 1, world, controller, revision, ready) &&
                  Snapshot(owner) == before,
              "gap refusal does not consume tick/sequence/revision before valid retry");
    }
    const auto frame = owner.Apply(command, ++tick, world, controller, revision, ready);
    reference = Reference(reference, command, world, controller, ready);
    Require(frame && Same(owner.State(), reference) && Same(frame->simulation.state, reference) &&
                Same(frame->correction.state, reference) &&
                frame->correction.acknowledged_sequence == command.sequence &&
                frame->correction.server_tick == tick && frame->correction.epoch == 21 &&
                frame->correction.collision_revision == revision,
            "owning authority frame agrees with independent raw motor and complete identities");
    collision |= frame->simulation.movement.motion_error.x > 0;
    jumping |= reference.ground == CharacterGroundState::InAir;
    held |= reference.ground == CharacterGroundState::StreamingPending;
    crouched |= reference.crouched;
    const auto committed = Snapshot(owner);
    Require(!owner.Apply(command, tick + 1, world, controller, revision, ready) &&
                Snapshot(owner) == committed,
            "repeated command cannot simulate twice even at a fresh host tick");
    ++consumed;
    if (consumed % 16 == 0 || consumed == 2048) {
      auto correction = DecodeCharacterCorrection(EncodeCharacterCorrection(frame->correction));
      Require(correction && client.Reconcile(*correction, world, controller, revision),
              "actual canonical correction enters existing prediction replay");
      auto expected = reference;
      for (const auto &pending : client.Pending())
        expected = Reference(expected, pending.command, world, controller, pending.ground_ready);
      Require(Same(client.State(), expected),
              "delayed pending replay matches raw motor including original streaming holds");
    }
  };
  for (std::size_t i = 1; i <= 2048; ++i) {
    const auto flags = (i % 71 == 0 ? std::uint32_t(CharacterJump) : 0U) |
                       (i % 11 < 4 ? std::uint32_t(CharacterCrouch) : 0U);
    const auto frame = client.Push(1, i % 32 < 16 ? .2 : -.2, flags, speculative, controller,
                                   client.CollisionRevision(), i % 13 != 0);
    Require(frame.has_value(), "bounded real speculative physics frame");
    auto command = DecodeCharacterCommand(EncodeCharacterCommand(frame->command));
    Require(command.has_value(), "canonical owning command packet");
    commands.push_back(*command);
    if (commands.size() - consumed > 8)
      accept();
  }
  while (consumed < commands.size())
    accept();
  Require(client.Pending().empty() && client.LastAcknowledged() == 2048 &&
              Same(client.State(), owner.State()) && collision && jumping && held && crouched,
          "2048 delayed frames converge after actual wall/jump/stance/readiness differences");
  const auto saved = *owner.Snapshot();
  const auto heartbeat = owner.Publish(++tick, 3);
  Require(heartbeat && heartbeat->acknowledged_sequence == 2048 &&
              Same(heartbeat->state, saved.state) &&
              client.Reconcile(*heartbeat, world, controller, 3) &&
              !client.Reconcile(saved, world, controller, 3),
          "fresh same-ack publication and rejection of delayed prior correction");
  Require(owner.Bind(22, Initial(), 1, .1) && Same(saved.state, client.State()) &&
              saved.epoch == 21 && !owner.Snapshot(),
          "correction owns state independently of new epoch and owner mutation");
  std::cout << "CHARACTER_AUTHORITY replay2048=1 raw_motor=1 collision=1 jump=1 stance=1 "
               "streaming=1 pending_replay=1 wire=1 initial_idle=1 same_ack=1 host_tick=1 "
               "duplicate_gap=1 ownership=1\n";
}
void Limits() {
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterAuthorityRuntime owner;
  const CharacterCommand first{4, 1, 1, 0, 0};
  Require(!owner.Apply(first, 1, world, controller, 1) && !owner.Publish(1, 1) &&
              !owner.Snapshot() && !owner.Bind(0, Initial(), 1) && !owner.Bind(4, Initial(), 0) &&
              !owner.Bind(4, Initial(), 1, 0) && !owner.Bind(4, Initial(), 1, 1.0001) &&
              !owner.Bind(4, Initial(), 1, std::numeric_limits<double>::quiet_NaN()),
          "unbound operations and invalid epoch/revision/step refuse");
  auto bad_state = Initial();
  bad_state.position.x = std::numeric_limits<double>::infinity();
  Require(!owner.Bind(4, bad_state, 1), "nonfinite initial state");
  bad_state = Initial();
  bad_state.ground = static_cast<CharacterGroundState>(99);
  Require(!owner.Bind(4, bad_state, 1) && owner.Bind(4, Initial(), 2, .1),
          "invalid enum then valid bind");
  const auto first_frame = owner.Apply(first, 10, world, controller, 2);
  Require(first_frame && std::abs(first_frame->correction.state.position.x - .5) < 1e-9,
          "actual fixed .1 second authority step");
  const auto state = owner.State();
  const auto snapshot = Snapshot(owner);
  const auto next = CharacterCommand{4, 2, 1, 0, 0};
  auto unchanged = [&] {
    Require(Same(owner.State(), state) && Snapshot(owner) == snapshot && owner.Epoch() == 4 &&
                owner.LastAccepted() == 1 && owner.LastServerTick() == 10 &&
                owner.CollisionRevision() == 2,
            "refusal preserves complete authority state and fences");
  };
  for (auto invalid : {CharacterCommand{3, 2, 1, 0, 0}, CharacterCommand{5, 2, 1, 0, 0},
                       CharacterCommand{4, 0, 1, 0, 0}, CharacterCommand{4, 1, 1, 0, 0},
                       CharacterCommand{4, 3, 1, 0, 0},
                       CharacterCommand{4, std::numeric_limits<InputSequence>::max(), 1, 0, 0},
                       CharacterCommand{4, 2, 2, 0, 0},
                       CharacterCommand{4, 2, 0, std::numeric_limits<double>::quiet_NaN(), 0},
                       CharacterCommand{4, 2, 1, 0, CharacterRootMotionDriven}}) {
    Require(!owner.Apply(invalid, 11, world, controller, 3), "malformed/session/sequence refusal");
    unchanged();
  }
  for (const auto tick : {std::uint64_t{0}, std::uint64_t{9}, std::uint64_t{10}}) {
    Require(!owner.Apply(next, tick, world, controller, 3) && !owner.Publish(tick, 3),
            "tick admission shared by simulation and idle publication");
    unchanged();
  }
  for (const auto revision : {std::uint64_t{0}, std::uint64_t{1}}) {
    Require(!owner.Apply(next, 11, world, controller, revision) && !owner.Publish(11, revision),
            "zero/old collision revisions cannot return");
    unchanged();
  }
  Require(!owner.Bind(4, Initial(), 1) && !owner.Bind(3, Initial(), 1) &&
              !owner.Bind(5, bad_state, 1),
          "failed rebind cannot erase valid session history");
  unchanged();
  auto copy = owner;
  const auto second = owner.Apply(next, 11, world, controller, 3);
  Require(second && second->correction.acknowledged_sequence == 2 &&
              owner.CollisionRevision() == 3 && std::abs(owner.State().position.x - 1) < 1e-9 &&
              Snapshot(copy) == snapshot && copy.Apply(next, 11, world, controller, 3).has_value(),
          "valid same-tick retry and independent value-copy state");
  Require(owner.Bind(5, Initial(), 1, 1e-6) && owner.LastAccepted() == 0 &&
              owner.LastServerTick() == 0 && !owner.Snapshot() &&
              !owner.Apply({4, 1, 0, 0, 0}, 1, world, controller, 1) &&
              owner.Apply({5, 1, 1, 0, 0}, 1, world, controller, 1).has_value(),
          "fresh epoch resets only explicitly and accepts lower fixed-step endpoint");
  {
    CharacterAuthorityRuntime failing;
    auto huge = Initial();
    huge.position.y = 1e9;
    huge.velocity.y = 1e6;
    Require(failing.Bind(1, huge, 1, 1) &&
                !failing.Apply({1, 1, 0, 0, 0}, 7, world, controller, 2) &&
                Same(failing.State(), huge) && failing.LastAccepted() == 0 &&
                failing.LastServerTick() == 0 && failing.CollisionRevision() == 1 &&
                !failing.Snapshot(),
            "actual numeric motor failure preserves epoch/ack/tick/revision and complete state");
    const auto retry = failing.Apply({1, 1, 0, 0, 0}, 7, world, controller, 2, false);
    Require(retry && retry->correction.acknowledged_sequence == 1 &&
                retry->correction.server_tick == 7 && retry->correction.collision_revision == 2 &&
                retry->correction.state.ground == CharacterGroundState::StreamingPending &&
                retry->correction.state.position == huge.position &&
                retry->correction.state.velocity == SimulationVector{},
            "host readiness hold recovers same refused tick/sequence with upper step endpoint");
  }
  const auto last = std::numeric_limits<std::uint64_t>::max();
  Require(owner.Bind(last, Initial(), last, 1) && owner.Publish(last, last).has_value() &&
              !owner.Publish(last, last) && !owner.Publish(1, last) &&
              !owner.Apply({last, 1, 0, 0, 0}, last, world, controller, last) &&
              !owner.Bind(last, Initial(), 1) && !owner.Bind(1, Initial(), 1) &&
              owner.Epoch() == last && owner.LastServerTick() == last,
          "final epoch/revision/tick never wrap or downgrade");
  std::cout << "CHARACTER_AUTHORITY_LIMITS unbound=1 configuration=1 epoch=1 contiguous=1 "
               "tick_fence=1 revision=1 malformed=1 fixed_step=1 motor_rollback=1 same_tick=1 "
               "holds=1 copy=1 max_identity=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "limits")
      Limits();
    else
      Model();
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
