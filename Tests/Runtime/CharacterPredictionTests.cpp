#include "Nexora/Network/DatagramTransport.h"
#include "Nexora/NetworkIntegration/CharacterPrediction.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>
#include <thread>

using namespace nexora::network;
using namespace nexora::network::integration;
using namespace nexora::runtime;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b, const char *message) { Require(std::abs(a - b) < 1e-8, message); }
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.crouched == b.crouched && a.ground_body == b.ground_body;
}
CharacterState Initial() {
  CharacterState s;
  s.ground = CharacterGroundState::OnGround;
  s.ground_body = 1;
  return s;
}
void Ground(PhysicsWorld &w, bool wall = false) {
  Require(w.AddBody({1, {-100, -1, -100}, {100, 0, 100}}), "actual floor");
  if (wall)
    Require(w.AddBody({2, {1.2, 0, -2}, {1.5, 3, 2}}), "actual tall wall");
}
void CorrectionAndBounds() {
  PhysicsWorld client_world, authority;
  Ground(client_world);
  Ground(authority, true);
  CharacterController controller;
  CharacterPredictionBuffer p;
  Require(p.Bind(4, Initial(), 1, 0.1, 3), "bind prediction");
  auto one = p.Push(1, 0, 0, client_world, controller, 1),
       two = p.Push(1, 0, 0, client_world, controller, 1),
       three = p.Push(1, 0, 0, client_world, controller, 1);
  Require(one && two && three, "predict owning commands");
  Near(one->state.position.x, 0.5, "actual motor first displacement");
  Near(p.State().position.x, 1.5, "three fixed-speed speculative steps");
  auto before = p.State();
  Require(!p.Push(0, 0, 0, client_world, controller, 1) && Same(before, p.State()),
          "bounded queue refuses without consuming sequence");
  auto a = SimulateCharacterCommand(Initial(), one->command, 0.1, authority, controller);
  Require(a.has_value(), "authoritative first command");
  auto b = SimulateCharacterCommand(a->state, two->command, 0.1, authority, controller);
  Require(b && b->movement.motion_error.x > 0, "real server wall resolution");
  CharacterCorrection correction{4, 20, 2, 2, b->state};
  Require(!p.Reconcile(correction, authority, controller, 1) && Same(before, p.State()) &&
              p.Pending().size() == 3,
          "collision revision must match supplied snapshot");
  Require(p.Reconcile(correction, authority, controller, 2),
          "reconcile with pending replay against current authority collision");
  auto expected = SimulateCharacterCommand(b->state, three->command, 0.1, authority, controller);
  Require(expected && Same(p.State(), expected->state) && p.Pending().size() == 1 &&
              p.Pending()[0].command.sequence == 3,
          "replay only pending command");
  Near(p.State().position.x, 0.5, "collision authority replaces speculative movement");
  before = p.State();
  Require(!p.Reconcile(correction, authority, controller, 2) && Same(before, p.State()),
          "duplicate server tick rejected");
  auto bad = correction;
  bad.server_tick = 21;
  bad.epoch = 3;
  Require(!p.Reconcile(bad, authority, controller, 2), "old application epoch refused");
  bad = correction;
  bad.server_tick = 21;
  bad.acknowledged_sequence = 4;
  Require(!p.Reconcile(bad, authority, controller, 2), "future ack refused");
  bad.acknowledged_sequence = 1;
  Require(!p.Reconcile(bad, authority, controller, 2), "backward ack refused");
  bad = correction;
  bad.server_tick = 19;
  Require(!p.Reconcile(bad, authority, controller, 2), "out-of-order correction refused");
  bad = correction;
  bad.server_tick = 21;
  bad.state.position.x = std::numeric_limits<double>::quiet_NaN();
  Require(!p.Reconcile(bad, authority, controller, 2) && Same(before, p.State()),
          "nonfinite correction transactional");
  bad = correction;
  bad.server_tick = 21;
  bad.state.position.x = 1e9;
  bad.state.velocity.x = 1e6;
  Require(!p.Reconcile(bad, client_world, controller, 2) && Same(before, p.State()) &&
              p.LastServerTick() == 20 && p.Pending().size() == 1,
          "failed numeric replay preserves correction identity and queue");
  Require(!p.Push(1, 0, 0, authority, controller, 1),
          "local prediction requires current collision revision");
  Require(!p.Push(2, 0, 0, authority, controller, 2) &&
              !p.Push(0, 0, CharacterRootMotionDriven, authority, controller, 2),
          "unbounded axes and authored authority not network inputs");
  auto four = p.Push(0, 0, 0, authority, controller, 2);
  Require(four && four->command.sequence == 4, "refusals do not consume input identity");
  correction.server_tick = 21; // newer authority may correct state without a new ack
  Require(p.Reconcile(correction, authority, controller, 2) && p.LastAcknowledged() == 2,
          "new authoritative tick may retain ack");
  Require(!p.Bind(4, Initial(), 1) && !p.Bind(3, Initial(), 1),
          "same/old epoch cannot reset sequence history");
  Require(p.Bind(5, Initial(), 1, 0.1, 2) && p.Pending().empty() && p.LastServerTick() == 0,
          "explicit newer session reset");
  Require(!p.Reconcile(correction, authority, controller, 2),
          "old epoch correction cannot enter new session");
  auto first = p.Push(0, 0, 0, authority, controller, 1);
  Require(first && first->command.sequence == 1, "new session sequence starts one");
}
void JumpAndStreaming() {
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterPredictionBuffer p;
  Require(p.Bind(1, Initial(), 1, 0.1), "jump binding");
  auto first = p.Push(0, 0, CharacterJump, world, controller, 1),
       second = p.Push(0, 0, 0, world, controller, 1);
  Require(first && second && first->state.ground == CharacterGroundState::InAir,
          "actual jumping physics");
  Near(first->state.position.y, 0.6, "jump speed");
  Near(second->state.position.y, 1.1019, "gravity from authoritative velocity");
  auto expected = p.State();
  Require(p.Reconcile({1, 1, 1, 1, first->state}, world, controller, 1) &&
              Same(p.State(), expected),
          "jump replay carries vertical velocity");
  Require(p.Bind(2, Initial(), 1, 0.1), "hold binding");
  auto held = p.Push(1, 0, CharacterJump | CharacterCrouch, world, controller, 1, false);
  Require(held && held->state.ground == CharacterGroundState::StreamingPending &&
              held->state.position == SimulationVector{} &&
              held->state.velocity == SimulationVector{} && !held->state.crouched,
          "streaming holds all motor and stance work");
  auto resumed = p.Push(1, 0, 0, world, controller, 1);
  Require(resumed.has_value(), "resume");
  Near(resumed->state.position.x, 0.5, "no held-command catch-up");
  auto final = p.State();
  Require(p.Reconcile({2, 1, 0, 1, Initial()}, world, controller, 1) && Same(p.State(), final),
          "replayed original hold stays a hold even after readiness");
  Require(p.Reconcile({2, 2, 0, 1, Initial()}, world, controller, 1, false) &&
              p.State().position == SimulationVector{} &&
              p.State().ground == CharacterGroundState::StreamingPending,
          "current collision unready holds all pending replay");
  CharacterPredictionBuffer bad;
  Require(!bad.Push(0, 0, 0, world, controller, 1) && !bad.Bind(0, Initial(), 1) &&
              !bad.Bind(1, Initial(), 0) && !bad.Bind(1, Initial(), 1, 0) &&
              !bad.Bind(1, Initial(), 1, 0.1, 1025),
          "unbound and invalid configuration refused");
  CharacterState enormous = Initial();
  enormous.position.y = 1e9;
  enormous.velocity.y = 1e6;
  Require(!SimulateCharacterCommand(enormous, {1, 1, 1, 0, 0}, 1, world, controller),
          "out-of-budget simulated velocity refused");
}
void Wire() {
  CharacterCommand c{0x0807060504030201, 9, 0.25, -0.5, CharacterSprint};
  auto bytes = EncodeCharacterCommand(c);
  Require(bytes.size() == 42 && bytes[0] == std::byte{'N'} && bytes[1] == std::byte{'P'} &&
              bytes[2] == std::byte{'C'} && bytes[3] == std::byte{'1'} &&
              bytes[4] == std::byte{1} && bytes[6] == std::byte{1} && bytes[13] == std::byte{8},
          "canonical command magic/version/LE epoch");
  auto command = DecodeCharacterCommand(bytes);
  Require(command && *command == c, "command roundtrip");
  for (std::size_t i = 0; i < bytes.size(); ++i)
    Require(!DecodeCharacterCommand(std::span(bytes).first(i)), "command truncation");
  auto malformed = bytes;
  malformed.push_back(std::byte{});
  Require(!DecodeCharacterCommand(malformed), "command trailing bytes");
  malformed = bytes;
  malformed[4] = std::byte{2};
  Require(!DecodeCharacterCommand(malformed), "unknown command version");
  malformed = bytes;
  malformed[41] = std::byte{128};
  Require(!DecodeCharacterCommand(malformed), "unknown command flags");
  c.move_x = std::numeric_limits<double>::infinity();
  Require(EncodeCharacterCommand(c).empty(), "nonfinite command");
  c = {1, std::numeric_limits<InputSequence>::max(), 0, 0, 0};
  Require(EncodeCharacterCommand(c).empty(), "terminal sequence cannot wrap");
  CharacterCorrection correction{7, 11, 9, 3, Initial()};
  correction.state.position = {-1, 2, 3};
  correction.state.velocity = {4, 5, 6};
  correction.state.crouched = true;
  bytes = EncodeCharacterCorrection(correction);
  auto decoded = DecodeCharacterCorrection(bytes);
  Require(bytes.size() == 96 && decoded && decoded->epoch == 7 && decoded->server_tick == 11 &&
              decoded->acknowledged_sequence == 9 && decoded->collision_revision == 3 &&
              Same(decoded->state, correction.state),
          "correction roundtrip");
  Require(EncodeCharacterCorrection(*decoded) == bytes, "correction canonical re-encoding");
  for (std::size_t i = 0; i < bytes.size(); ++i)
    Require(!DecodeCharacterCorrection(std::span(bytes).first(i)), "correction truncation");
  malformed = bytes;
  malformed[86] = std::byte{255};
  Require(!DecodeCharacterCorrection(malformed), "invalid ground enum");
  malformed = bytes;
  malformed[87] = std::byte{2};
  Require(!DecodeCharacterCorrection(malformed), "noncanonical boolean");
  malformed = bytes;
  malformed.push_back(std::byte{});
  Require(!DecodeCharacterCorrection(malformed), "correction trailing bytes");
  malformed = bytes;
  malformed[0] ^= std::byte{1};
  Require(!DecodeCharacterCorrection(malformed), "wrong correction magic");
  correction.state.ground = static_cast<CharacterGroundState>(99);
  Require(EncodeCharacterCorrection(correction).empty(), "invalid correction enum");
}
std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
void Native(bool secure) {
  Require(!secure || DtlsBackendAvailable(), "required DTLS backend available");
  auto provider = CreateNativeSocketProvider();
  Require(provider != nullptr, "actual native socket provider");
  auto a = provider->CreateDatagramSocket(), b = provider->CreateDatagramSocket();
  Require(a && b && a->Bind({"127.0.0.1", 0}) && b->Bind({"127.0.0.1", 0}),
          "actual ephemeral UDP sockets");
  auto pa = *a->LocalEndpoint(), pb = *b->LocalEndpoint();
  if (secure) {
    DtlsPskOptions options;
    options.identity = "physics-prediction-test";
    std::random_device entropy;
    for (auto &value : options.key)
      value = static_cast<std::byte>(entropy() & 255U);
    a = CreateDtlsDatagramSocket(std::move(a), pb, options);
    options.server = true;
    b = CreateDtlsDatagramSocket(std::move(b), pa, options);
    Require(a && b, "actual DTLS wrappers");
  }
  auto ct = CreateDatagramTransport(std::move(a), pb),
       st = CreateDatagramTransport(std::move(b), pa);
  Require(ct && st, "actual native datagram transports");
  Connection client(*ct, {1, "character-prediction-v1"}, false),
      server(*st, {1, "character-prediction-v1"}, true);
  auto pump = [&] {
    auto now = Now();
    client.Tick(now);
    server.Tick(now);
    client.Tick(now);
  };
  auto until = [&](auto done, const char *message) {
    auto start = Now();
    while (!done()) {
      Require(Now() - start < 10000, message);
      pump();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  };
  bool connected = false;
  until(
      [&] {
        if (!connected)
          connected = client.Connect();
        return client.State() == ConnectionState::Connected &&
               server.State() == ConnectionState::Connected;
      },
      "native connection handshake");
  PhysicsWorld speculative, authority;
  Ground(speculative);
  Ground(authority, true);
  CharacterController controller;
  CharacterPredictionBuffer p;
  Require(p.Bind(13, Initial(), 1, 0.1), "native client prediction");
  for (int i = 0; i < 6; ++i) {
    auto frame = p.Push(1, 0, 0, speculative, controller, 1);
    Require(frame.has_value(), "native speculative frame");
    auto wire = EncodeCharacterCommand(frame->command);
    Require(client.Send(3, ChannelSemantics::ReliableOrdered, wire),
            "send actual character command");
  }
  Near(p.State().position.x, 3, "six fixed-speed steps predict ahead of delayed authority");
  CharacterAuthorityRuntime owner;
  Require(owner.Bind(13, Initial(), 2, .1), "native owning character authority");
  std::uint64_t authority_tick = 0;
  auto receive = [&](std::uint64_t target) {
    until(
        [&] {
          Packet packet;
          if (owner.LastAccepted() < target && server.Poll(packet)) {
            auto command = DecodeCharacterCommand(packet.payload);
            Require(command.has_value(), "server decodes canonical application command");
            const auto result = owner.Apply(*command, ++authority_tick, authority, controller, 2);
            Require(result && result->correction.acknowledged_sequence == command->sequence,
                    "owning authority admits and simulates actual native command");
          }
          return owner.LastAccepted() == target;
        },
        "receive actual native commands");
  };
  receive(3);
  auto correct = [&] {
    const auto publication = owner.Publish(++authority_tick, 2);
    Require(publication.has_value(), "fresh owning authority publication");
    auto wire = EncodeCharacterCorrection(*publication);
    Require(server.Send(4, ChannelSemantics::ReliableOrdered, wire),
            "send authoritative collision state");
    bool applied = false;
    until(
        [&] {
          Packet packet;
          if (client.Poll(packet)) {
            auto correction = DecodeCharacterCorrection(packet.payload);
            Require(correction && p.Reconcile(*correction, authority, controller, 2),
                    "apply native correction and pending motor replay");
            applied = true;
          }
          return applied;
        },
        "receive native correction");
  };
  correct();
  Require(p.Pending().size() == 3 && Same(p.State(), owner.State()),
          "native correction replays unacknowledged movement against server wall");
  receive(6);
  correct();
  Require(p.Pending().empty() && Same(p.State(), owner.State()) && p.LastAcknowledged() == 6,
          "native full acknowledgement converges");
  for (const auto sequence : {InputSequence{1}, InputSequence{8}})
    Require(client.Send(3, ChannelSemantics::ReliableOrdered,
                        EncodeCharacterCommand({13, sequence, 1, 0, 0})),
            "send real application duplicate and sequence gap");
  const auto before = EncodeCharacterCorrection(*owner.Snapshot());
  unsigned refused = 0;
  until(
      [&] {
        Packet packet;
        if (server.Poll(packet)) {
          const auto command = DecodeCharacterCommand(packet.payload);
          Require(command && !owner.Apply(*command, authority_tick + 1, authority, controller, 2) &&
                      EncodeCharacterCorrection(*owner.Snapshot()) == before,
                  "real native application replay/gap cannot consume authority tick or state");
          ++refused;
        }
        return refused == 2;
      },
      "receive native duplicate/gap packets");
  const auto seventh = p.Push(0, 0, 0, authority, controller, 2);
  Require(seventh && seventh->command.sequence == 7 &&
              client.Send(3, ChannelSemantics::ReliableOrdered,
                          EncodeCharacterCommand(seventh->command)),
          "contiguous command after native refusal");
  receive(7);
  correct();
  Require(p.Pending().empty() && Same(p.State(), owner.State()) && owner.LastAccepted() == 7,
          "real transport authority recovers without a skipped command or extra simulation");
  std::cout << "CHARACTER_AUTHORITY_NATIVE udp=" << (secure ? 0 : 1) << " dtls=" << (secure ? 1 : 0)
            << " contiguous=1 duplicate=1 gap=1 atomic=1 same_tick=1 correction=1 convergence=1\n";
  client.Disconnect();
  server.Disconnect();
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc > 1)
      Native(std::string_view(argv[1]) == "dtls");
    else {
      CorrectionAndBounds();
      JumpAndStreaming();
      Wire();
    }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
