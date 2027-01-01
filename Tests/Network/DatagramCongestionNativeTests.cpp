#include "DatagramPacingWitness.h"
#include "Nexora/Network/DatagramCongestion.h"
#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace stream_test;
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
std::unique_ptr<IAdaptiveDatagramTransport> Transport(std::unique_ptr<IDatagramSocket> socket,
                                                      SocketEndpoint peer, bool secure, bool server,
                                                      std::array<std::byte, 32> key,
                                                      pacing_native::Witness &witness) {
  if (secure) {
    DtlsPskOptions p;
    p.server = server;
    p.identity = "adaptive-snapshot-peer";
    p.key = key;
    socket = CreateDtlsDatagramSocket(std::move(socket), peer, p);
    Require(bool(socket), "actual authenticated DTLS wrapper");
  }
  socket = std::make_unique<pacing_native::Socket>(std::move(socket), witness);
  DatagramTransportOptions options;
  options.data_bytes_per_second = pacing_native::Rate;
  options.burst_data_bytes = pacing_native::Burst;
  options.max_queued_packets = 8;
  options.max_received_packets = 4;
  options.retransmit_milliseconds = 20;
  options.max_send_attempts = 100;
  DatagramCongestionOptions control{1, 4, 4, 10, 100};
  auto result = CreateAdaptiveDatagramTransport(std::move(socket), peer, options, control);
  Require(bool(result), "bounded actual native transport");
  return result;
}
using stream_native::Host;
void CheckControl(const IAdaptiveDatagramTransport &transport, bool loss) {
  const auto s = transport.CongestionState();
  Require(s.enabled && s.window_packets >= 1 && s.window_packets <= 4 &&
              s.peak_window_packets >= 2 && s.peak_window_packets <= 4 &&
              s.peak_in_flight_packets >= 1 && s.peak_in_flight_packets <= 4 &&
              s.in_flight_packets <= 4 && s.rto_milliseconds >= 10 && s.rto_milliseconds <= 100 &&
              s.acknowledged_packets > 32 && s.rtt_samples > 0 &&
              s.rtt_samples <= s.acknowledged_packets && s.srtt_eighth_milliseconds <= 800 &&
              s.rttvar_eighth_milliseconds <= 800 && s.timeout_events == s.retransmitted_packets,
          "actual bounded ACK-driven flight and fixed-point RTT feedback");
  if (loss)
    Require(s.retransmitted_packets > 0 && s.rtt_samples < s.acknowledged_packets,
            "actual native loss triggers oldest retry and Karn sample exclusion");
}
void Native(bool secure) {
  auto a = std::make_unique<LossSocket>(Bound()), b = std::make_unique<LossSocket>(Bound());
  auto *wire_a = a.get();
  auto *wire_b = b.get();
  const auto peer_a = *a->LocalEndpoint(), peer_b = *b->LocalEndpoint();
  std::array<std::byte, 32> key{};
  std::random_device random;
  for (auto &value : key)
    value = static_cast<std::byte>(random() & 255U);
  pacing_native::Witness left_witness, right_witness;
  auto client_transport = Transport(std::move(a), peer_b, secure, false, key, left_witness);
  auto server_transport = Transport(std::move(b), peer_a, secure, true, key, right_witness);
  Connection client(*client_transport, {1, "adaptive-snapshot-native"}, false),
      server(*server_transport, {1, "adaptive-snapshot-native"}, true);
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
  CheckControl(*client_transport, true);
  CheckControl(*server_transport, true);
  left_witness.Check();
  right_witness.Check();
  std::cout << "NETWORK_DATAGRAM_CONGESTION_NATIVE udp=" << !secure << " dtls=" << secure
            << " actual_socket=1 duplex=1 acked_baseline=1 sparse=1 foreign=1 baseline_missing=1 "
               "full_request=1 recovery=1 abandon=1 late_ack=1 epoch2=1 backpressure=1 old_epoch=1 "
               "loss=1 karn=1 window4=1 rtt=1 oldest=1 data_rate=1 burst2048=1 interval_oracle=1\n";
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
  pacing_native::Witness witness;
  auto transport = Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(port)},
                             secure, server, key, witness);
  Connection connection(*transport, {1, "adaptive-snapshot-native"}, server);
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
  CheckControl(*transport, false);
  witness.Check();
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
