#include "CharacterSessionTestData.h"
#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace character_session_test;
namespace {
std::unique_ptr<IDatagramSocket> Bound() {
  auto provider = CreateNativeSocketProvider();
  Require(bool(provider), "native provider");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && socket->Bind({"127.0.0.1", 0}) && socket->LocalEndpoint(),
          "native ephemeral socket");
  return socket;
}
class LossSocket final : public IDatagramSocket {
public:
  explicit LossSocket(std::unique_ptr<IDatagramSocket> p) : socket(std::move(p)) {}
  bool Bind(const SocketEndpoint &p) override { return socket->Bind(p); }
  bool SendTo(const SocketEndpoint &p, std::span<const std::byte> b) override {
    maximum_wire = std::max(maximum_wire, b.size());
    if (loss && ++calls % 11 == 0) {
      ++dropped;
      return true;
    }
    return socket->SendTo(p, b);
  }
  bool Poll(SocketDatagram &p) override { return socket->Poll(p); }
  void Close() override { socket->Close(); }
  bool IsOpen() const noexcept override { return socket->IsOpen(); }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return socket->LocalEndpoint(); }
  bool loss{};
  std::size_t calls{}, dropped{}, maximum_wire{};

private:
  std::unique_ptr<IDatagramSocket> socket;
};
std::unique_ptr<INetTransport> Transport(std::unique_ptr<IDatagramSocket> socket,
                                         SocketEndpoint peer, bool secure, bool server,
                                         std::array<std::byte, 32> key) {
  if (secure) {
    DtlsPskOptions p;
    p.server = server;
    p.identity = "character-session";
    p.key = key;
    socket = CreateDtlsDatagramSocket(std::move(socket), peer, p);
    Require(bool(socket), "actual authenticated DTLS wrapper");
  }
  DatagramTransportOptions options;
  options.max_queued_packets = 2;
  options.max_received_packets = 4;
  options.retransmit_milliseconds = 5;
  options.max_send_attempts = 100;
  auto result = CreateDatagramTransport(std::move(socket), peer, options);
  Require(bool(result), "bounded actual native transport");
  return result;
}
struct Host final {
  static constexpr unsigned Commands = 64;
  std::unique_ptr<INetTransport> transport;
  LossSocket *wire;
  Connection connection;
  ReliableMessageChannel channel;
  CharacterReplicationSession session;
  PhysicsWorld speculative, world;
  CharacterController controller;
  CharacterState authority = Initial();
  bool server;
  unsigned phase{}, sent{};
  bool heartbeat{}, done_sent{}, peer_done{}, epoch_ready_sent{}, peer_epoch_ready{}, pressure{};
  bool collision{}, jump{}, stance{}, streaming{};
  std::optional<Packet> packet;
  std::optional<ReliableMessage> pending, old_data;
  std::optional<CharacterCorrection> correcting;
  std::optional<CharacterSessionEvent> held;
  std::array<std::uint64_t, 9> held_bits{};
  Host(std::unique_ptr<INetTransport> t, LossSocket *w, bool s)
      : transport(std::move(t)), wire(w),
        connection(*transport, {1, "character-session-native"}, s),
        channel(connection, 1, ChannelOptions(2)),
        session(channel, s ? CharacterSessionRole::Server : CharacterSessionRole::Client, {16, .1}),
        server(s) {
    Ground(speculative);
    Ground(world, true);
    Require(session.Bind(2, Initial(), 1), "native session bind owns channel reset");
    if (!s)
      Require(connection.Connect(), "session client proposal");
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Route(const Packet &p) {
    if (p.channel == 9) {
      Require(p.payload.size() == 1, "bounded native session control");
      const auto value = std::to_integer<unsigned>(p.payload[0]);
      if (value == 3 && phase == 0)
        peer_done = true;
      else if (value == 4)
        peer_epoch_ready = true;
      else if (value == 5 && phase == 1)
        peer_done = true;
      else
        Require(false, "native session control identity");
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure) {
      pressure = true;
      return false;
    }
    Require(result == MessageConsumeResult::Accepted || result == MessageConsumeResult::Complete ||
                result == MessageConsumeResult::Ignored ||
                result == MessageConsumeResult::StaleEpoch,
            "native session reliable fragment routing");
    return true;
  }
  void Remember(const CharacterSessionEvent &event) {
    if (!held) {
      held = event;
      held_bits = Bits(event.state);
    }
  }
  bool Message(const ReliableMessage &m) {
    const auto result = session.Consume(m);
    if (result == Result::Backpressure) {
      pressure = true;
      return false;
    }
    if (phase == 1 && m.epoch == 2) {
      Require(result == Result::EpochMismatch, "late previous-epoch complete message");
      return true;
    }
    Require(result == Result::Accepted, "typed actual session complete message");
    if (!old_data)
      old_data = m;
    if (!server) {
      correcting = DecodeCharacterCorrection(m.bytes);
      Require(correcting && correcting->epoch == session.Epoch() &&
                  correcting->collision_revision == phase + 1 &&
                  correcting->acknowledged_sequence <= sent,
              "complete native authority correction identity");
    }
    return true;
  }
  void Apply() {
    if (!session.HasPendingWork())
      return;
    if (server) {
      const auto next = session.LastInputSequence() + 1;
      const auto result = session.ApplyCommand(session.LastServerTick() + 1, world, controller,
                                               phase + 1, next % 29 != 0);
      if (result == Result::Backpressure) {
        pressure = true;
        return;
      }
      Require(result == Result::Accepted, "native authority admitted correction");
      const auto event = Take(session, CharacterSessionEventKind::AuthorityApplied);
      const auto expected_command = Command(phase + 2, next);
      Require(EncodeCharacterCommand(event.command) == EncodeCharacterCommand(expected_command),
              "independent native command identities/axes/flags");
      authority = Reference(authority, expected_command, world, controller, next % 29 != 0);
      Require(Same(event.state, authority) && Same(event.correction.state, authority) &&
                  event.correction.acknowledged_sequence == next &&
                  event.correction.server_tick == next + 1,
              "raw authority motor exact complete state");
      collision |= event.movement->motion_error.x > 0;
      jump |= event.state.ground == CharacterGroundState::InAir;
      stance |= event.state.crouched;
      streaming |= event.state.ground == CharacterGroundState::StreamingPending;
      Remember(event);
    } else {
      Require(correcting.has_value(), "pending correction ownership");
      auto expected = correcting->state;
      for (auto seq = correcting->acknowledged_sequence + 1; seq <= sent; ++seq)
        expected =
            Reference(expected, Command(session.Epoch(), seq), world, controller, seq % 17 != 0);
      const auto result = session.ApplyCorrection(world, controller, phase + 1);
      Require(result == Result::Accepted && Same(session.State(), expected) &&
                  session.PendingInputs().size() == sent - correcting->acknowledged_sequence,
              "native replay against independent host command history");
      const auto event = Take(session, CharacterSessionEventKind::CorrectionApplied);
      Require(EncodeCharacterCorrection(event.correction) == EncodeCharacterCorrection(*correcting),
              "received owning correction is complete");
      Remember(event);
      correcting.reset();
    }
  }
  void Produce() {
    if (server) {
      if (!heartbeat) {
        const auto result = session.Publish(1, phase + 1);
        Require(result == Result::Accepted, "native initial heartbeat");
        const auto event = Take(session, CharacterSessionEventKind::Heartbeat);
        Require(event.correction.acknowledged_sequence == 0 && Same(event.state, Initial()),
                "heartbeat has no implicit movement");
        heartbeat = true;
      }
      return;
    }
    while (sent < Commands) {
      const auto c = Command(session.Epoch(), sent + 1);
      const auto expected =
          Reference(session.State(), c, speculative, controller, c.sequence % 17 != 0);
      const auto result = session.Submit(c.move_x, c.move_z, c.flags, speculative, controller,
                                         session.CollisionRevision(), c.sequence % 17 != 0);
      if (result == Result::Backpressure) {
        pressure = true;
        break;
      }
      Require(result == Result::Accepted && Same(session.State(), expected),
              "native speculative step matches independent raw motor");
      const auto event = Take(session, CharacterSessionEventKind::Predicted);
      Require(event.command.sequence == ++sent, "native contiguous input");
    }
  }
  bool AppliedAll() const {
    return !session.HasPendingWork() && !session.HasEvent() && !pending &&
           !channel.QueuedMessages() &&
           (server ? session.LastInputSequence() == Commands
                   : session.LastAcknowledged() == Commands && session.PendingInputs().empty());
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    if (connection.State() != ConnectionState::Connected)
      return;
    wire->loss = true;
    Require(channel.Advance(now), "explicit native session channel clock");
    channel.PumpSends();
    // Poll host controls before retrying complete application work to avoid reset-barrier deadlock.
    if (packet && Route(*packet))
      packet.reset();
    if (!packet) {
      for (unsigned n = 0; n < 64; ++n) {
        Packet p;
        if (!connection.Poll(p))
          break;
        if (!Route(p)) {
          packet = std::move(p);
          break;
        }
      }
    }
    if (phase == 1 && !epoch_ready_sent)
      epoch_ready_sent = Control(4);
    if (phase == 0 || (epoch_ready_sent && peer_epoch_ready))
      Produce();
    Apply();
    if (pending && Message(*pending)) {
      pending.reset();
      Apply();
    }
    if (!pending) {
      while (auto m = channel.TakeReady()) {
        if (!Message(*m)) {
          pending = std::move(*m);
          break;
        }
        Apply();
      }
    }
    channel.PumpSends();
    if (AppliedAll() && !done_sent)
      done_sent = Control(phase == 0 ? 3 : 5);
  }
  bool PhaseDone() const { return done_sent && peer_done; }
  void NextEpoch() {
    Require(phase == 0 && PhaseDone() && old_data && held && session.Bind(3, Initial(), 2),
            "coordinated native epoch bind");
    Require(session.Consume(*old_data) == Result::EpochMismatch,
            "owning old complete message rejected after reset");
    auto relabeled = *old_data;
    relabeled.epoch = 3;
    Require(session.Consume(relabeled) == Result::EpochMismatch,
            "outer relabel cannot bypass inner epoch");
    phase = 1;
    sent = 0;
    heartbeat = false;
    done_sent = peer_done = false;
    authority = Initial();
    // A peer-ready control may already have arrived; preserve it across this local transition.
  }
  void Verify() const {
    Require(phase == 1 && PhaseDone() && AppliedAll() && held && held->epoch == 2 &&
                Bits(held->state) == held_bits && pressure && wire->dropped &&
                wire->maximum_wire <= 1200,
            "two native session epochs, owning lifetime, actual pressure/loss/MTU");
    if (server)
      Require(collision && jump && stance && streaming && Same(authority, session.State()),
              "native actual wall/jump/crouch/streaming CPU physics");
  }
};
std::array<std::byte, 32> RandomKey() {
  std::array<std::byte, 32> k{};
  std::random_device r;
  for (auto &b : k)
    b = static_cast<std::byte>(r() & 255U);
  return k;
}
std::array<std::byte, 32> ReadKey() {
  std::string text;
  Require(bool(std::cin >> text) && text.size() == 64, "private session PSK input");
  auto hex = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return unsigned(c - '0');
    if (c >= 'a' && c <= 'f')
      return unsigned(c - 'a' + 10);
    throw std::runtime_error("invalid private key");
  };
  std::array<std::byte, 32> k{};
  for (std::size_t i = 0; i < 32; ++i)
    k[i] = static_cast<std::byte>((hex(text[2 * i]) << 4) | hex(text[2 * i + 1]));
  return k;
}
void Drain(Host &h) {
  const auto until = Now() + 250;
  while (Now() < until) {
    h.connection.Tick(Now());
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
}
void Native(bool secure) {
  auto a = std::make_unique<LossSocket>(Bound()), b = std::make_unique<LossSocket>(Bound());
  auto *aw = a.get();
  auto *bw = b.get();
  const auto ae = *a->LocalEndpoint(), be = *b->LocalEndpoint();
  const auto key = RandomKey();
  Host server(Transport(std::move(a), be, secure, true, key), aw, true),
      client(Transport(std::move(b), ae, secure, false, key), bw, false);
  Until(
      [&] {
        const auto now = Now();
        server.Step(now);
        client.Step(now);
      },
      [&] { return server.PhaseDone() && client.PhaseDone(); }, "native character first epoch",
      15000);
  server.NextEpoch();
  client.NextEpoch();
  Until(
      [&] {
        const auto now = Now();
        server.Step(now);
        client.Step(now);
      },
      [&] { return server.PhaseDone() && client.PhaseDone(); }, "native character second epoch",
      15000);
  server.Verify();
  client.Verify();
  std::cout
      << "CHARACTER_SESSION_NATIVE udp=" << !secure << " dtls=" << secure
      << " actual_socket=1 commands128=1 actual_session=1 raw_motor=1 pending_replay=1 heartbeat=1 "
         "epoch2=1 inner_epoch=1 owning=1 loss=1 backpressure=1 mtu=1\n";
}
int Process(bool server, unsigned remote, bool secure) {
  auto socket = std::make_unique<LossSocket>(Bound());
  auto *wire = socket.get();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  if (server)
    Require(bool(std::cin >> remote) && remote && remote <= 65535, "private remote endpoint");
  const auto key = ReadKey();
  Host h(Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(remote)}, secure,
                   server, key),
         wire, server);
  Until([&] { h.Step(Now()); }, [&] { return h.PhaseDone(); }, "process character first epoch",
        15000);
  h.NextEpoch();
  Until([&] { h.Step(Now()); }, [&] { return h.PhaseDone(); }, "process character second epoch",
        15000);
  h.Verify();
  Drain(h);
  std::cout << "CHARACTER_SESSION_PEER_OK server=" << server << " commands=128 epochs=2\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "udp";
    const bool secure = mode == "dtls" || (argc > 2 && std::string_view(argv[2]) == "dtls");
    if (secure && !DtlsBackendAvailable())
      return 77;
    if (mode == "--server")
      return Process(true, 0, secure);
    if (mode == "--client") {
      Require(argc == 4, "session client arguments");
      return Process(false, static_cast<unsigned>(std::stoul(argv[3])), secure);
    }
    Require(mode == "udp" || mode == "dtls", "native session mode");
    Native(secure);
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
