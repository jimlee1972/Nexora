#include "ReplicatedCaptureTestData.h"
#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace replicated_capture_test;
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
    p.identity = "replicated-capture-peer";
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
// Reference host routes the shared Connection explicitly and coordinates application epoch2.
// Ready controls are ordered after all admitted fragments; reset occurs inside packet routing,
// before any subsequent epoch2 data can be consumed. No automatic routing exists in the channel.
class Host final {
public:
  Host(Connection &c, bool server)
      : connection(c), channel(c), receiver(1), interpolation(receiver), source_server(server) {
    if (server)
      Prime(receiver);
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    Require(connection.State() == ConnectionState::Connected, "native connection remains live");
    Require(channel.Advance(now), "monotonic host clock");
    if (pending) {
      if (!Route(*pending, now))
        return;
      pending.reset();
    }
    for (unsigned n = 0; n < 64; ++n) {
      Packet p;
      if (!connection.Poll(p))
        break;
      if (!Route(p, now)) {
        pending = std::move(p);
        break;
      }
    }
    Barrier(now);
    if (phase == 2 && !stale_sent) {
      const std::array old{std::byte{42}};
      auto p = Frame(1, 99, old.size(), 0, old);
      stale_sent = connection.Send(p.channel, p.semantics, p.payload);
    }
    if (phase == 1 || stale_sent) {
      while (queued < (phase == 1 ? 10U : 2U)) {
        auto input = CapturedPayload(static_cast<unsigned>(queued), source_server, phase);
        if (!channel.Queue(input))
          break;
        ++queued;
        input.clear();
      }
    }
    const bool work = channel.QueuedMessages() != 0;
    const auto admitted = channel.PumpSends();
    Require(admitted <= 32, "bounded native admission pump");
    backpressure = backpressure || (work && admitted < 32 && channel.QueuedMessages() != 0);
    Barrier(now);
  }
  bool Done() const { return phase == 2 && final_sent && peer_final; }
  bool Backpressure() const { return backpressure; }
  bool StaleObserved() const { return stale_received; }

private:
  bool Route(const Packet &p, std::uint64_t now) {
    if (p.channel == 9) {
      Require(p.semantics == ChannelSemantics::ReliableOrdered && p.payload.size() == 1,
              "independent host control channel");
      if (p.payload[0] == std::byte{1})
        peer_ready = true;
      else {
        Require(p.payload[0] == std::byte{2}, "valid host barrier");
        peer_final = true;
      }
      Barrier(now);
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure)
      return false;
    if (result == MessageConsumeResult::StaleEpoch) {
      Require(phase == 2, "old epoch injection only after coordinated reset");
      stale_received = true;
    } else
      Require(result == MessageConsumeResult::Accepted ||
                  result == MessageConsumeResult::Complete ||
                  result == MessageConsumeResult::Ignored,
              "valid native fragment routing");
    while (auto message = channel.TakeReady()) {
      const auto before = receiver.Current().id;
      CheckWorld(receiver, *message, static_cast<unsigned>(received), !source_server, phase);
      if (receiver.Current().id != before) {
        Require(interpolation.Capture(receiver.Current().id * 10) == Error::None,
                "explicit actual World pose capture");
        CheckLatest(receiver, interpolation);
        if (phase == 1 && received == 9)
          CheckMidpoint(receiver, interpolation, !source_server);
      } else {
        Require(interpolation.Capture(receiver.Current().id * 10) == Error::StaleFrame,
                "refused authority update cannot fabricate a new presentation capture");
        CheckLatest(receiver, interpolation);
      }
      ++received;
    }
    Barrier(now);
    return true;
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  void Barrier(std::uint64_t now) {
    if (phase == 1 && received == 10 && queued == 10 && !channel.QueuedMessages()) {
      if (!ready_sent)
        ready_sent = Control(1);
      if (ready_sent && peer_ready) {
        Require(receiver.ResetEpoch(2) && interpolation.ResetEpoch(2) && channel.Reset(2) &&
                    channel.Advance(now),
                "coordinated fresh application epoch");
        phase = 2;
        queued = received = 0;
      }
    }
    if (phase == 2 && received == 2 && queued == 2 && !channel.QueuedMessages() && stale_sent &&
        stale_received)
      if (!final_sent)
        final_sent = Control(2);
  }
  Connection &connection;
  ReliableMessageChannel channel;
  ReplicatedTransformWorld receiver;
  ReplicatedTransformInterpolation interpolation;
  bool source_server{};
  unsigned phase{1};
  std::size_t queued{}, received{};
  bool ready_sent{}, peer_ready{}, stale_sent{}, stale_received{}, final_sent{}, peer_final{},
      backpressure{};
  std::optional<Packet> pending;
};
void Native(bool secure) {
  auto a = std::make_unique<LossSocket>(Bound()), b = std::make_unique<LossSocket>(Bound());
  auto *wire_a = a.get();
  auto *wire_b = b.get();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  std::array<std::byte, 32> key{};
  std::random_device random;
  for (auto &value : key)
    value = static_cast<std::byte>(random() & 255U);
  auto client_transport = Transport(std::move(a), peer_b, secure, false, key);
  auto server_transport = Transport(std::move(b), peer_a, secure, true, key);
  Connection client(*client_transport, {1, "replicated-capture-native"}, false),
      server(*server_transport, {1, "replicated-capture-native"}, true);
  Require(client.Connect(), "native Connection handshake");
  Until(
      [&] {
        client.Tick(Now());
        server.Tick(Now());
      },
      [&] {
        return client.State() == ConnectionState::Connected &&
               server.State() == ConnectionState::Connected;
      },
      "native mutual session handshake");
  wire_a->loss = wire_b->loss = true;
  Host left(client, false), right(server, true);
  Until(
      [&] {
        left.Step(Now());
        right.Step(Now());
      },
      [&] { return left.Done() && right.Done(); }, "large duplex/native epoch barrier",
      secure ? 20000 : 10000);
  Require(left.Backpressure() && right.Backpressure() && left.StaleObserved() &&
              right.StaleObserved() && wire_a->dropped && wire_b->dropped &&
              wire_a->maximum_wire <= 1200 && wire_b->maximum_wire <= 1200,
          "actual native loss/retry/backpressure/MTU/old-epoch refusal");
  std::cout << "NETWORK_REPLICATED_CAPTURE_NATIVE udp=" << !secure << " dtls=" << secure
            << " actual_socket=1 duplex=1 actual_world=1 capture=1 latest_lifetime=1 midpoint=1 "
               "no_authority_write=1 source_world=1 server_map=1 scoped_capture=1 local_ids=1 "
               "transforms=1 typed_retry=1 "
               "foreign=1 generation=1 stale_frame=1 "
               "stale_entity=1 reentry=1 empty=1 backpressure=1 epoch2=1 "
               "old_epoch=1 loss=1\n";
}
int Peer(bool server, bool secure) {
  if (secure && !DtlsBackendAvailable())
    return 77;
  auto socket = Bound();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  unsigned port = 0;
  std::string secret;
  Require(bool(std::cin >> port >> secret) && port && port <= 65535 && secret.size() == 64,
          "private peer configuration");
  std::array<std::byte, 32> key{};
  auto hex = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return unsigned(c - '0');
    if (c >= 'a' && c <= 'f')
      return unsigned(c - 'a' + 10);
    throw std::runtime_error("invalid private key configuration");
  };
  for (std::size_t i = 0; i < key.size(); ++i)
    key[i] = static_cast<std::byte>((hex(secret[2 * i]) << 4U) | hex(secret[2 * i + 1]));
  auto transport = Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(port)},
                             secure, server, key);
  Connection connection(*transport, {1, "replicated-capture-native"}, server);
  if (!server)
    Require(connection.Connect(), "process Connection proposal");
  Until([&] { connection.Tick(Now()); },
        [&] { return connection.State() == ConnectionState::Connected; },
        "process mutual Connection session");
  Host host(connection, server);
  Until([&] { host.Step(Now()); }, [&] { return host.Done(); },
        "process large duplex/replication/epoch exchange", secure ? 20000 : 10000);
  Require(host.Backpressure() && host.StaleObserved(), "process bounded admission and stale epoch");
  // Give the already-admitted final control time to leave its bounded native queue before close.
  const auto end = Now() + 250;
  while (Now() < end) {
    connection.Tick(Now());
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  std::cout << "OK\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 4 && std::string_view(argv[1]) == "--peer")
      return Peer(std::string_view(argv[2]) == "server", std::string_view(argv[3]) == "dtls");
    const bool secure = argc > 1 && std::string_view(argv[1]) == "dtls";
    if (secure && !DtlsBackendAvailable())
      return 77;
    Native(secure);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
