#pragma once
#include "MessageChannelTestData.h"
#include "Nexora/NetworkIntegration/CharacterReplicationSession.h"
#include <bit>
#include <limits>
namespace character_session_test {
using namespace message_test;
using namespace nexora::network::integration;
using namespace nexora::runtime;
using Result = CharacterSessionResult;
inline CharacterState Initial() {
  CharacterState state;
  state.ground = CharacterGroundState::OnGround;
  state.ground_body = 1;
  return state;
}
inline void Ground(PhysicsWorld &world, bool wall = false) {
  Require(world.AddBody({1, {-1000000, -1, -1000000}, {1000000, 0, 1000000}}), "session floor");
  if (wall)
    Require(world.AddBody({2, {1.2, 0, -1000000}, {1.5, 20, 1000000}}), "session wall");
}
// Independent raw motor/controller oracle; never calls the bridge's simulation helper.
inline CharacterState Reference(CharacterState state, const CharacterCommand &command,
                                const PhysicsWorld &world, const CharacterController &controller,
                                bool ready, double seconds = .1) {
  if (ready)
    (void)controller.SetCrouched(state, (command.flags & CharacterCrouch) != 0, world);
  StandardCharacterMotor motor;
  (void)motor.Tick(state, {command.move_x, command.move_z, command.flags}, seconds, world,
                   controller, ready);
  return state;
}
inline std::array<std::uint64_t, 9> Bits(const CharacterState &s) {
  return {std::bit_cast<std::uint64_t>(s.position.x),
          std::bit_cast<std::uint64_t>(s.position.y),
          std::bit_cast<std::uint64_t>(s.position.z),
          std::bit_cast<std::uint64_t>(s.velocity.x),
          std::bit_cast<std::uint64_t>(s.velocity.y),
          std::bit_cast<std::uint64_t>(s.velocity.z),
          static_cast<std::uint64_t>(s.ground),
          s.crouched ? 1ULL : 0ULL,
          s.ground_body};
}
inline bool Same(const CharacterState &a, const CharacterState &b) { return Bits(a) == Bits(b); }
inline CharacterCommand Command(std::uint64_t epoch, InputSequence seq) {
  return {epoch, seq, 1, seq % 32 < 16 ? .2 : -.2,
          (seq % 37 == 0 ? std::uint32_t(CharacterJump) : 0U) |
              (seq % 23 < 8 ? std::uint32_t(CharacterCrouch) : 0U) |
              (seq % 11 == 0 ? std::uint32_t(CharacterSprint) : 0U)};
}
inline MessageChannelOptions ChannelOptions(std::size_t slots = 8) {
  MessageChannelOptions o;
  o.maximum_message_bytes = 96;
  o.maximum_queued_bytes = slots * 96;
  o.maximum_queued_messages = slots;
  return o;
}
struct Pair final {
  TransportPair transports = CreateLoopbackTransportPair();
  Connection client_connection{*transports.client, {1, "character-session"}, false},
      server_connection{*transports.server, {1, "character-session"}, true};
  ReliableMessageChannel a, b;
  CharacterReplicationSession client, server;
  PhysicsWorld speculative, world;
  CharacterController controller;
  std::uint64_t time{};
  explicit Pair(std::size_t slots = 8, CharacterSessionOptions options = {16, .1},
                std::uint64_t epoch = 2, CharacterState initial = Initial(),
                std::uint64_t revision = 1)
      : a(client_connection, 1, ChannelOptions(slots)),
        b(server_connection, 1, ChannelOptions(slots)),
        client(a, CharacterSessionRole::Client, options),
        server(b, CharacterSessionRole::Server, options) {
    Require(client_connection.Connect(), "actual character session handshake");
    for (unsigned n = 0; n < 10 && (client_connection.State() != ConnectionState::Connected ||
                                    server_connection.State() != ConnectionState::Connected);
         ++n)
      Tick();
    Require(client_connection.State() == ConnectionState::Connected &&
                server_connection.State() == ConnectionState::Connected,
            "connected session pair");
    Ground(speculative);
    Ground(world, true);
    Require(client.Bind(epoch, initial, revision) && server.Bind(epoch, initial, revision),
            "strict coordinated session/channel bind");
  }
  void Tick() {
    client_connection.Tick(time);
    server_connection.Tick(time++);
  }
  ReliableMessage Transfer(bool forward = true) {
    auto &from = forward ? a : b;
    auto &to = forward ? b : a;
    auto &connection = forward ? server_connection : client_connection;
    if (auto ready = to.TakeReady())
      return std::move(*ready);
    for (unsigned n = 0; n < 1000; ++n) {
      Require(a.Advance(time) && b.Advance(time), "explicit session clocks");
      from.PumpSends();
      Tick();
      Packet packet;
      while (connection.Poll(packet)) {
        const auto r = to.Consume(packet);
        Require(r == MessageConsumeResult::Accepted || r == MessageConsumeResult::Complete ||
                    r == MessageConsumeResult::Ignored,
                "real session fragment route");
      }
      if (auto ready = to.TakeReady())
        return std::move(*ready);
    }
    throw std::runtime_error("session transfer deadline");
  }
  Result Submit(InputSequence sequence, bool ready = true) {
    const auto c = Command(client.Epoch(), sequence);
    return client.Submit(c.move_x, c.move_z, c.flags, speculative, controller,
                         client.CollisionRevision(), ready);
  }
};
inline auto ChannelState(const ReliableMessageChannel &c) {
  return std::array<std::uint64_t, 7>{c.Epoch(),          c.QueuedMessages(), c.QueuedBytes(),
                                      c.ReadyMessages(),  c.BufferedBytes(),  c.HasAssembly(),
                                      c.ExpiredMessages()};
}
inline std::vector<std::byte> OwnerState(const CharacterReplicationSession &s) {
  auto out = EncodeCharacterCorrection(
      {std::max<std::uint64_t>(1, s.Epoch()), std::max<std::uint64_t>(1, s.LastServerTick()),
       s.LastAcknowledged(), std::max<std::uint64_t>(1, s.CollisionRevision()), s.State()});
  auto integer = [&](std::uint64_t value) {
    for (unsigned n = 0; n < 8; ++n)
      out.push_back(static_cast<std::byte>((value >> (8 * n)) & 255U));
  };
  integer(static_cast<unsigned>(s.Role()));
  integer(s.Epoch());
  integer(s.LastServerTick());
  integer(s.LastInputSequence());
  integer(s.LastAcknowledged());
  integer(s.CollisionRevision());
  integer(s.HasEvent());
  integer(s.HasPendingWork());
  integer(s.PendingInputs().size());
  for (const auto &pending : s.PendingInputs()) {
    const auto wire = EncodeCharacterCommand(pending.command);
    out.insert(out.end(), wire.begin(), wire.end());
    integer(pending.ground_ready);
  }
  if (const auto snapshot = s.AuthoritySnapshot()) {
    const auto wire = EncodeCharacterCorrection(*snapshot);
    out.insert(out.end(), wire.begin(), wire.end());
  }
  return out;
}
inline CharacterSessionEvent Take(CharacterReplicationSession &s, CharacterSessionEventKind kind) {
  const auto event = s.TakeEvent();
  Require(event && event->kind == kind && event->epoch == s.Epoch() &&
              Same(event->state, s.State()) && !s.TakeEvent(),
          "owning exactly-once typed session observation");
  return *event;
}
} // namespace character_session_test
