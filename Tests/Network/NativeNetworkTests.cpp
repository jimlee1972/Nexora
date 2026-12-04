#include "Nexora/Network/DatagramTransport.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora::network;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
template <class Step, class Done>
void Until(Step step, Done done, const char *message, std::uint64_t timeout = 5000) {
  const auto start = Now();
  while (!done()) {
    Require(Now() - start < timeout, message);
    step();
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
}
std::unique_ptr<IDatagramSocket> Bound(const char *host = "127.0.0.1") {
  auto provider = CreateNativeSocketProvider();
  Require(provider != nullptr, "native platform initialization");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && !socket->IsOpen() && !socket->LocalEndpoint(), "socket starts unbound");
  Require(socket->Bind({host, 0}), "numeric ephemeral bind");
  Require(socket->LocalEndpoint() && socket->LocalEndpoint()->port != 0,
          "bound endpoint discovery");
  return socket; // Native sockets retain platform lifetime independently of the factory.
}
DtlsPskOptions Key() {
  DtlsPskOptions options;
  options.identity = "test-peer";
  std::random_device entropy;
  for (auto &value : options.key)
    value = static_cast<std::byte>(entropy() & 255U);
  return options;
}
class FaultSocket final : public IDatagramSocket {
public:
  explicit FaultSocket(std::unique_ptr<IDatagramSocket> socket) : socket_(std::move(socket)) {}
  bool Bind(const SocketEndpoint &local) override { return socket_->Bind(local); }
  bool SendTo(const SocketEndpoint &peer, std::span<const std::byte> bytes) override {
    sent.push_back({peer, {bytes.begin(), bytes.end()}});
    ++calls;
    if (block_writes)
      return false;
    if (drop_all || (drop_first && calls == 1) || (drop_every != 0 && calls % drop_every == 0))
      return true;
    if (reorder && !held_) {
      held_ = sent.back();
      reorder = false;
      return true;
    }
    auto copy = sent.back();
    if (tamper_application && !copy.bytes.empty() && copy.bytes[0] == std::byte{23}) {
      copy.bytes.back() ^= std::byte{1};
      tamper_application = false;
    }
    const bool success = socket_->SendTo(peer, copy.bytes);
    if (held_) {
      Require(socket_->SendTo(held_->peer, held_->bytes), "release reordered datagram");
      held_.reset();
    }
    return success;
  }
  bool Poll(SocketDatagram &datagram) override { return socket_->Poll(datagram); }
  void Close() override { socket_->Close(); }
  bool IsOpen() const noexcept override { return socket_->IsOpen(); }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return socket_->LocalEndpoint(); }
  bool Raw(const SocketEndpoint &peer, std::span<const std::byte> bytes) {
    return socket_->SendTo(peer, bytes);
  }
  std::vector<SocketDatagram> sent;
  std::uint64_t calls{}, drop_every{};
  bool reorder{}, drop_all{}, tamper_application{}, drop_first{}, block_writes{};

private:
  std::unique_ptr<IDatagramSocket> socket_;
  std::optional<SocketDatagram> held_;
};
void NativeSockets() {
  auto a = Bound(), b = Bound();
  const auto peer = *b->LocalEndpoint();
  Require(!a->Bind({"127.0.0.1", 0}), "duplicate bind rejected");
  Require(!a->SendTo({"localhost", peer.port}, {}), "no implicit DNS");
  const std::vector<std::byte> payload{std::byte{0}, std::byte{7}, std::byte{255}};
  Require(a->SendTo(peer, payload), "native send");
  SocketDatagram received;
  Until([&] { (void)b->Poll(received); }, [&] { return received.bytes == payload; },
        "native receive");
  Require(received.peer == *a->LocalEndpoint(), "source endpoint");
  Require(a->SendTo(peer, {}), "zero-length datagram");
  bool empty = false;
  Until(
      [&] {
        SocketDatagram d;
        empty = b->Poll(d) && d.bytes.empty();
      },
      [&] { return empty; }, "zero-length receive");
  auto third = CreateNativeSocketProvider()->CreateDatagramSocket();
  Require(!third->Bind(peer) && !third->IsOpen(), "bind collision fails without half-open socket");
  Require(!a->SendTo(peer, std::vector<std::byte>(65508)), "oversized send rejected");
  a->Close();
  a->Close();
  Require(!a->IsOpen() && !a->LocalEndpoint() && a->Bind({"127.0.0.1", 0}), "close and rebind");
}
int NativeIpv6() {
  auto v6 = CreateNativeSocketProvider()->CreateDatagramSocket();
  if (!v6->Bind({"::1", 0}))
    return 77;
  auto other = Bound("::1");
  const auto peer_v6 = *v6->LocalEndpoint(), peer_other = *other->LocalEndpoint();
  const std::vector<std::byte> payload{std::byte{19}};
  Require(other->SendTo(peer_v6, payload), "IPv6 send");
  SocketDatagram packet;
  Until([&] { (void)v6->Poll(packet); }, [&] { return packet.bytes == payload; }, "IPv6 receive");
  auto client = CreateDatagramTransport(std::move(other), {"0:0:0:0:0:0:0:1", peer_v6.port});
  auto server = CreateDatagramTransport(std::move(v6), peer_other);
  Require(client && server && client->Send({0, ChannelSemantics::ReliableOrdered, 1, payload}),
          "canonical IPv6 peer normalization");
  Packet received;
  Until(
      [&] {
        client->Advance(Now());
        server->Advance(Now());
      },
      [&] { return server->Poll(received); }, "IPv6 reliable transport");
  Require(received.payload == payload, "IPv6 reliable payload");
  return 0;
}

void ReliableLossAndBounds() {
  auto a = Bound(), b = Bound();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  auto fault = std::make_unique<FaultSocket>(std::move(a));
  auto *wire = fault.get();
  wire->reorder = true;
  wire->drop_every = 3;
  DatagramTransportOptions options;
  options.retransmit_milliseconds = 5;
  options.max_received_packets = 2;
  options.max_send_attempts = 100;
  auto client = CreateDatagramTransport(std::move(fault), peer_b, options);
  auto server = CreateDatagramTransport(std::move(b), peer_a, options);
  Require(client && server, "UDP transports");
  for (std::uint64_t sequence = 1; sequence <= 6; ++sequence)
    Require(client->Send({3, ChannelSemantics::ReliableOrdered, sequence, {std::byte{9}}}),
            "queue reliable");
  std::vector<std::uint64_t> sequences;
  Until(
      [&] {
        client->Advance(Now());
        server->Advance(Now());
        Packet packet;
        while (server->Poll(packet))
          sequences.push_back(packet.sequence);
      },
      [&] { return sequences.size() == 6; }, "reliable gap recovery");
  Require(sequences == std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6},
          "ordered exact-once delivery under loss/reordering");
  Require(wire->calls > 6, "loss exercised retransmission");
  Require(!client->Send({0, ChannelSemantics::Unreliable, 0,
                         std::vector<std::byte>(MaximumDatagramPacketPayload + 1)}),
          "packet payload bound");
  // Loss/reordering is verified above. Close is best effort, so its positive-delivery check
  // must not depend on the timing-sensitive modulo of the preceding retransmissions.
  wire->drop_every = 0;
  client->Close();
  Until([&] { server->Advance(Now()); }, [&] { return !server->IsOpen(); }, "close notice");
  auto c = Bound();
  auto drop = std::make_unique<FaultSocket>(std::move(c));
  drop->drop_all = true;
  options.max_queued_packets = 1;
  options.max_send_attempts = 2;
  auto failed = CreateDatagramTransport(std::move(drop), peer_b, options);
  Require(failed->Send({0, ChannelSemantics::ReliableOrdered, 1, {}}), "queue timeout packet");
  Require(!failed->Send({0, ChannelSemantics::ReliableOrdered, 2, {}}), "send queue backpressure");
  Connection connection(*failed, {1, "build"}, true);
  Until([&] { connection.Tick(Now()); }, [&] { return !failed->IsOpen(); },
        "bounded retry exhaustion");
  Require(connection.State() == ConnectionState::Disconnected,
          "closed transport resets connection");
}
void ConnectionBackpressure() {
  auto a = Bound(), b = Bound();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  auto blocked = std::make_unique<FaultSocket>(std::move(b));
  auto *wire = blocked.get();
  wire->block_writes = true;
  DatagramTransportOptions options;
  options.max_queued_packets = 1;
  options.retransmit_milliseconds = 5;
  auto client = CreateDatagramTransport(std::move(a), peer_b, options);
  auto server = CreateDatagramTransport(std::move(blocked), peer_a, options);
  Connection c(*client, {4, "bound-build"}, false), s(*server, {4, "bound-build"}, true);
  Require(client->Send({0, ChannelSemantics::Unreliable, 0, {}}), "fill client queue");
  Require(!c.Connect() && c.State() == ConnectionState::Disconnected,
          "failed admission preserves disconnected state");
  client->Advance(Now());
  Require(server->Send({0, ChannelSemantics::ReliableOrdered, 0, {}}), "fill server reply queue");
  Require(c.Connect(), "retry client handshake admission");
  Until(
      [&] {
        c.Tick(Now());
        s.Tick(Now());
      },
      [&] { return s.State() == ConnectionState::Connecting; },
      "server receives handshake while backpressured");
  Require(c.State() == ConnectionState::Connecting,
          "challenge remains pending before confirmation");
  wire->block_writes = false;
  Until(
      [&] {
        c.Tick(Now());
        s.Tick(Now());
      },
      [&] { return c.State() == ConnectionState::Connected; },
      "deferred accept reply eventually delivered");
  c.Disconnect();
  Until(
      [&] {
        c.Tick(Now());
        s.Tick(Now());
      },
      [&] { return s.State() == ConnectionState::Disconnected; }, "native disconnect");
  bool reconnecting = false;
  Until(
      [&] {
        c.Tick(Now());
        s.Tick(Now());
        reconnecting = c.Connect();
      },
      [&] { return reconnecting; }, "retry reconnect after disconnect ACK");
  Until(
      [&] {
        c.Tick(Now());
        s.Tick(Now());
      },
      [&] { return c.State() == ConnectionState::Connected; }, "native reconnect");
}
void NativeProtocolRejection() {
  for (const bool build_mismatch : {false, true}) {
    auto a = Bound(), b = Bound();
    const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
    auto client = CreateDatagramTransport(std::move(a), peer_b);
    auto server = CreateDatagramTransport(std::move(b), peer_a);
    Connection c(*client, {1, "client-build"}, false);
    Connection s(*server,
                 {build_mismatch ? 1U : 2U, build_mismatch ? "server-build" : "client-build"},
                 true);
    Require(c.Connect(), "mismatch handshake queued");
    Until(
        [&] {
          c.Tick(Now());
          s.Tick(Now());
        },
        [&] { return c.State() == ConnectionState::Rejected; }, "native protocol/build rejection");
    Require(c.Rejection() ==
                (build_mismatch ? RejectReason::BuildMismatch : RejectReason::ProtocolMismatch),
            "native mismatch reason preserved");
  }
}
void IdleLiveness() {
  auto a = Bound(), b = Bound();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  DatagramTransportOptions options;
  options.heartbeat_milliseconds = 5;
  options.peer_timeout_milliseconds = 25;
  auto observed_a = std::make_unique<FaultSocket>(std::move(a));
  auto observed_b = std::make_unique<FaultSocket>(std::move(b));
  auto *wire_a = observed_a.get();
  auto *wire_b = observed_b.get();
  auto client = CreateDatagramTransport(std::move(observed_a), peer_b, options);
  auto server = CreateDatagramTransport(std::move(observed_b), peer_a, options);
  for (std::uint64_t tick = 0; tick < 100; ++tick) {
    client->Advance(tick);
    server->Advance(tick);
    Require(client->IsOpen() && server->IsOpen(), "idle peers exchange bounded heartbeat traffic");
    // Native UDP delivery is asynchronous. Give the kernel a scheduling turn before
    // advancing another simulated millisecond; keep the original heartbeat deadlines.
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  auto Controls = [](const FaultSocket &wire, unsigned kind) {
    return std::count_if(wire.sent.begin(), wire.sent.end(), [&](const auto &packet) {
      Require(packet.bytes.size() == 28 && packet.bytes[0] == std::byte{'N'} &&
                  packet.bytes[1] == std::byte{'X'} && packet.bytes[2] == std::byte{'D'} &&
                  packet.bytes[3] == std::byte{1} &&
                  (packet.bytes[4] == std::byte{4} || packet.bytes[4] == std::byte{5}),
              "idle native traffic contains only bounded ping/pong controls");
      return packet.bytes[4] == static_cast<std::byte>(kind);
    });
  };
  const auto ping_a = Controls(*wire_a, 4), pong_a = Controls(*wire_a, 5);
  const auto ping_b = Controls(*wire_b, 4), pong_b = Controls(*wire_b, 5);
  Require(ping_a > 0 && ping_a <= 19 && ping_b > 0 && ping_b <= 19 && pong_a > 0 && pong_a <= 19 &&
              pong_b > 0 && pong_b <= 19,
          "both native peers exchange positive bounded heartbeat and pong traffic");
  Packet idle;
  Require(!client->Poll(idle) && !server->Poll(idle),
          "heartbeat controls never become application packets");
  auto silent_socket = Bound();
  auto isolated = CreateDatagramTransport(Bound(), *silent_socket->LocalEndpoint(), options);
  for (std::uint64_t tick = 0; tick < 30; ++tick) {
    isolated->Advance(tick);
    if (tick == 24)
      Require(isolated->IsOpen(), "silent peer remains open before exact timeout");
    if (tick == 25)
      Require(!isolated->IsOpen(), "silent peer closes at exact timeout");
  }
  Require(!isolated->IsOpen(), "silent peer expires without application traffic");
  auto closing_socket = Bound(), receiving_socket = Bound();
  const auto closing_peer = *closing_socket->LocalEndpoint();
  const auto receiving_peer = *receiving_socket->LocalEndpoint();
  auto lost_close = std::make_unique<FaultSocket>(std::move(closing_socket));
  auto *close_wire = lost_close.get();
  close_wire->drop_all = true;
  auto closing = CreateDatagramTransport(std::move(lost_close), receiving_peer, options);
  auto receiving = CreateDatagramTransport(std::move(receiving_socket), closing_peer, options);
  receiving->Advance(0);
  closing->Close();
  Require(close_wire->calls == 1, "close notice loss explicitly injected");
  receiving->Advance(24);
  Require(receiving->IsOpen(), "lost best-effort close preserves peer until timeout");
  receiving->Advance(25);
  Require(!receiving->IsOpen(), "lost best-effort close is reclaimed at peer timeout");
  std::cout << "NATIVE_UDP_IDLE heartbeat_ms=5 timeout_ms=25 ticks=100 pace_ms=1 ping_a=" << ping_a
            << " pong_a=" << pong_a << " ping_b=" << ping_b << " pong_b=" << pong_b
            << " silent24=1 silent25=1 lostclose24=1 lostclose25=1 application_packets=0\n";
}
// Diagnostic replay of the old unpaced fixture. Its synthetic clock can run ahead of native
// kernel delivery; observed closure is reported, never counted as a successful native test.
void UnpacedIdleProbe() {
  std::cout << "{\"attempts\":50,\"samples\":[";
  for (unsigned attempt = 0; attempt < 50; ++attempt) {
    auto a = Bound(), b = Bound();
    const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
    DatagramTransportOptions options;
    options.heartbeat_milliseconds = 5;
    options.peer_timeout_milliseconds = 25;
    auto client = CreateDatagramTransport(std::move(a), peer_b, options);
    auto server = CreateDatagramTransport(std::move(b), peer_a, options);
    const auto start = std::chrono::steady_clock::now();
    unsigned ticks = 0;
    for (; ticks < 100; ++ticks) {
      client->Advance(ticks);
      server->Advance(ticks);
      if (!client->IsOpen() || !server->IsOpen())
        break;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
    if (attempt)
      std::cout << ',';
    std::cout << "{\"ticks\":" << ticks << ",\"elapsed_us\":" << elapsed
              << ",\"closed\":" << (ticks < 100 ? "true" : "false") << '}';
  }
  std::cout << "]}\n";
}
void MalformedAndPeerIsolation() {
  auto a = Bound(), b = Bound(), attacker = Bound();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  auto capture = std::make_unique<FaultSocket>(std::move(a));
  auto *wire = capture.get();
  auto client = CreateDatagramTransport(std::move(capture), peer_b);
  auto server = CreateDatagramTransport(std::move(b), peer_a);
  Require(client->Send({1, ChannelSemantics::Unreliable, 5, {std::byte{42}}}), "plain probe");
  client->Advance(Now());
  Require(!wire->sent.empty(), "captured wire frame");
  const auto frame = wire->sent.front().bytes;
  Packet packet;
  Until([&] { server->Advance(Now()); }, [&] { return server->Poll(packet); },
        "plain probe received");
  Require(attacker->SendTo(peer_b, frame), "inject from wrong peer");
  for (const auto index : {0U, 3U, 4U, 6U, 7U, 8U, 24U}) {
    auto bad = frame;
    bad[index] = std::byte{255};
    Require(wire->Raw(peer_b, bad), "malformed frame injection");
  }
  auto trailing = frame;
  trailing.push_back(std::byte{0});
  Require(wire->Raw(peer_b, trailing) && wire->Raw(peer_b, std::span(frame).first(27)),
          "trailing and truncated frames");
  for (int i = 0; i < 10; ++i)
    server->Advance(Now());
  Require(!server->Poll(packet), "malformed and wrong-peer packets never publish");
}
void DtlsSecurity() {
  auto a = Bound(), b = Bound();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  auto capture = std::make_unique<FaultSocket>(std::move(a));
  auto *wire = capture.get();
  wire->drop_first = true;
  auto options = Key();
  auto client = CreateDtlsDatagramSocket(std::move(capture), peer_b, options);
  options.server = true;
  auto server = CreateDtlsDatagramSocket(std::move(b), peer_a, options);
  Require(client && server && !client->IsReady() && !server->IsReady(),
          "DTLS starts unauthenticated");
  Until(
      [&] {
        client->Advance(Now());
        server->Advance(Now());
      },
      [&] { return client->IsReady() && server->IsReady(); }, "mutual PSK handshake");
  const std::string text = "application-payload-not-visible-on-the-wire";
  const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
  wire->tamper_application = true;
  Require(client->SendTo(peer_b, bytes), "queue protected application record");
  client->Advance(Now());
  server->Advance(Now());
  SocketDatagram received;
  Require(!server->Poll(received), "tampered ciphertext rejected");
  const auto found = std::find_if(wire->sent.rbegin(), wire->sent.rend(), [](const auto &d) {
    return !d.bytes.empty() && d.bytes[0] == std::byte{23};
  });
  Require(found != wire->sent.rend(), "protected record captured");
  const auto encrypted = found->bytes;
  Require(std::search(encrypted.begin(), encrypted.end(), bytes.begin(), bytes.end()) ==
              encrypted.end(),
          "payload encrypted on wire");
  Require(wire->Raw(peer_b, encrypted), "deliver original authenticated record");
  Until([&] { server->Advance(Now()); }, [&] { return server->Poll(received); },
        "authenticated record accepted");
  Require(received.bytes == std::vector<std::byte>(bytes.begin(), bytes.end()),
          "decrypted payload");
  Require(wire->Raw(peer_b, encrypted), "replay encrypted record");
  server->Advance(Now());
  Require(!server->Poll(received), "DTLS replay rejected");
  const std::vector<std::byte> maximum(1024, std::byte{91});
  Require(client->SendTo(peer_b, maximum) && !client->SendTo(peer_b, std::vector<std::byte>(1025)),
          "DTLS application bound");
  Until(
      [&] {
        client->Advance(Now());
        server->Advance(Now());
      },
      [&] { return server->Poll(received); }, "maximum protected record");
  Require(received.bytes == maximum, "no protected record truncation");
  client->Close();
  Until(
      [&] {
        server->Advance(Now());
        (void)server->Poll(received);
      },
      [&] { return !server->IsOpen(); }, "DTLS close notification");
  a = Bound();
  b = Bound();
  const auto wrong_a = *a->LocalEndpoint(), wrong_b = *b->LocalEndpoint();
  options = Key();
  options.handshake_timeout_milliseconds = 100;
  client = CreateDtlsDatagramSocket(std::move(a), wrong_b, options);
  options.server = true;
  options.key[0] ^= std::byte{1};
  server = CreateDtlsDatagramSocket(std::move(b), wrong_a, options);
  Require(client && server, "wrong-key pair construction");
  Until(
      [&] {
        client->Advance(Now());
        server->Advance(Now());
        Require(!client->IsReady() && !server->IsReady(), "wrong key never authenticates");
      },
      [&] { return !client->IsOpen() && !server->IsOpen(); }, "wrong-key rejection/timeout");
}
int Peer(bool server_role, bool secure) {
  if (secure && !DtlsBackendAvailable())
    return 77;
  auto socket = Bound();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  unsigned port{};
  std::string key;
  if (!(std::cin >> port >> key) || port == 0 || port > 65535)
    return 2;
  SocketEndpoint peer{"127.0.0.1", static_cast<std::uint16_t>(port)};
  if (secure) {
    if (key.size() != 64)
      return 2;
    DtlsPskOptions options;
    options.server = server_role;
    options.identity = "cross-process-peer";
    for (std::size_t i = 0; i < options.key.size(); ++i)
      options.key[i] = static_cast<std::byte>(std::stoul(key.substr(i * 2, 2), nullptr, 16));
    socket = CreateDtlsDatagramSocket(std::move(socket), peer, options);
  }
  auto transport = CreateDatagramTransport(std::move(socket), peer);
  Require(transport != nullptr, "cross-process transport");
  Connection connection(*transport, {7, "cross-process-build"}, server_role);
  if (!server_role)
    Require(connection.Connect(), "cross-process connect");
  bool sent = false, complete = false, connected = false;
  Until(
      [&] {
        connection.Tick(Now());
        connected = connected || connection.State() == ConnectionState::Connected;
        if (!server_role && !sent && connection.State() == ConnectionState::Connected) {
          Require(connection.Send(3, ChannelSemantics::ReliableOrdered,
                                  std::vector<std::byte>(MaximumDatagramPacketPayload -
                                                             ConnectionWireHeaderSize,
                                                         std::byte{17})),
                  "send ping");
          sent = true;
        }
        Packet packet;
        while (connection.Poll(packet)) {
          Require(packet.payload == std::vector<std::byte>(MaximumDatagramPacketPayload -
                                                               ConnectionWireHeaderSize,
                                                           std::byte{17}) &&
                      packet.channel == 3,
                  "cross-process payload");
          if (server_role) {
            Require(connection.Send(3, ChannelSemantics::ReliableOrdered, packet.payload),
                    "send pong");
            sent = true;
          } else {
            connection.Disconnect();
            connection.Tick(Now());
            complete = true;
          }
        }
        if (server_role && connected && sent && connection.State() == ConnectionState::Disconnected)
          complete = true;
      },
      [&] { return complete; }, "cross-process handshake/application/disconnect", 8000);
  std::cout << "OK" << std::endl;
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string mode = argc > 1 ? argv[1] : "--udp-unit";
    if (mode == "--peer" && argc == 4)
      return Peer(std::string(argv[2]) == "server", std::string(argv[3]) == "dtls");
    if (mode == "--ipv6-unit")
      return NativeIpv6();
    if (mode == "--idle-unpaced-probe") {
      UnpacedIdleProbe();
      return 0;
    }
    if (mode == "--dtls-unit") {
      if (!DtlsBackendAvailable()) {
        auto a = Bound(), b = Bound();
        Require(!CreateDtlsDatagramSocket(std::move(a), *b->LocalEndpoint(), Key()),
                "unavailable DTLS backend never falls back to plaintext");
        return 77;
      }
      DtlsSecurity();
    } else {
      NativeSockets();
      ConnectionBackpressure();
      IdleLiveness();
      NativeProtocolRejection();
      ReliableLossAndBounds();
      MalformedAndPeerIsolation();
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
