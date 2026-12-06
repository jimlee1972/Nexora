#include "QuantizedFieldTestData.h"
namespace quantized_native {
using namespace quantized_test;
// An explicit test host: socket/Connection ticking, packet routing, channel pumping and epoch
// barriers stay here. The stream never performs hidden I/O or owns a worker.
class Host final {
public:
  Host(Connection &c, bool server)
      : connection(c), channel(c), stream(channel, QuantizedSchema(), Options()),
        source_server(server) {
    cache.reserve(14);
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    Require(connection.State() == ConnectionState::Connected && channel.Advance(now),
            "live stream host clock/connection");
    Pump();
    if (pending_message) {
      if (!Message(*pending_message))
        return;
      pending_message.reset();
    }
    if (!Drain())
      return;
    if (pending_packet) {
      if (!Route(*pending_packet, now))
        return;
      pending_packet.reset();
    }
    for (unsigned n = 0; n < 64; ++n) {
      Packet p;
      if (!connection.Poll(p))
        break;
      if (!Route(p, now)) {
        pending_packet = std::move(p);
        break;
      }
      if (pending_message)
        break;
    }
    Progress(now);
    Pump();
    Progress(now);
  }
  bool Done() const { return phase == 2 && final_sent && peer_final; }
  bool Backpressure() const { return backpressure; }
  bool StaleObserved() const { return stale_received; }

private:
  static EntityViewStreamOptions Options() {
    EntityViewStreamOptions options;
    options.snapshots.maximum_receive_baselines = 1;
    return options;
  }
  void Pump() {
    const bool work = channel.QueuedMessages() != 0;
    const auto admitted = channel.PumpSends();
    Require(admitted <= 32, "bounded real stream fragment pump");
    backpressure = backpressure || (work && admitted < 32 && channel.QueuedMessages() != 0);
  }
  bool Message(const ReliableMessage &message) {
    const bool data = message.bytes.size() >= 4 && message.bytes[0] == std::byte{'N'} &&
                      message.bytes[1] == std::byte{'D'} && message.bytes[2] == std::byte{'P'} &&
                      message.bytes[3] == std::byte{'1'};
    unsigned index = 0;
    if (data) {
      DeltaPacket packet;
      Require(DecodeDeltaPacket(EntityViewSnapshotSchema(), message.bytes, packet) ==
                  DeltaWireError::None,
              "actual native stream framing");
      Require(packet.snapshot_id >= std::uint64_t(phase) * 1000,
              "native stream snapshot epoch namespace");
      index = static_cast<unsigned>(packet.snapshot_id - std::uint64_t(phase) * 1000);
      Require(index < (phase == 1 ? 12U : 2U) && packet.full_snapshot == ViewFull(index, phase),
              "actual forced/full/foreign/sparse native policy");
      const auto baseline =
          packet.full_snapshot
              ? 0
              : (phase == 1 && index == 2 ? 1000 : std::uint64_t(phase) * 1000 + index - 1);
      Require(packet.baseline_id == baseline, "native delta chooses actually ACKed baseline only");
      if (index == 1)
        Require(!packet.full_snapshot && packet.bytes.size() < 5000,
                "unchanged30KiB entity is absent from actual sparse NDP1 body");
    }
    const auto before = stream.ReceiveBytes();
    const auto result = stream.Consume(message);
    if (result == SnapshotConsumeResult::Backpressure)
      return false;
    if (result == SnapshotConsumeResult::SnapshotReady) {
      Require(data && !(phase == 1 && index == 2),
              "native publication only after complete valid baseline");
      const auto applied = stream.PumpViews();
      Require(applied == (phase == 1 && index == 10 ? EntityViewPumpResult::Rejected
                                                    : EntityViewPumpResult::Published),
              "owned explicit admission result");
      auto event = stream.TakeEvent();
      Require(event && event->epoch == phase && event->stage == EntityViewEventStage::Admission &&
                  event->snapshot_id == std::uint64_t(phase) * 1000 + index &&
                  event->view == QuantizedExpected(index, !source_server, phase),
              "owning complete event from real stream/receiver");
      for (const auto &record : event->view.entities)
        for (const auto &field : record.fields)
          if (field.id > 1) {
            std::int64_t reconstructed = 99;
            Require(DecodeQuantizedField(QuantizedSchema(), field, reconstructed) ==
                            QuantizedError::None &&
                        reconstructed == ReferenceDecoded(field),
                    "actual received quantized scalar reconstruction");
          }
      const auto &view = event->view;
      const auto &changes = event->changes;
      if (phase == 1 && index == 10) {
        Require(event->error == EntityViewError::StaleEntity &&
                    changes.error == EntityViewError::StaleEntity && stream.Current().id == 1009,
                "owned baseline ACK separate from rejected application generation");
      } else {
        Require(event->error == EntityViewError::None && changes.error == EntityViewError::None &&
                    stream.Current() == view,
                "owned complete application publication matches owning event");
        if (phase == 1 && index == 5)
          Require(changes.departed == std::vector<NetworkEntityID>{{1, 1}} &&
                      std::find(changes.spawned.begin(), changes.spawned.end(),
                                NetworkEntityID{1, 2}) != changes.spawned.end(),
                  "owned generation replacement lifecycle event");
        if (phase == 1 && index == 6)
          Require(changes.departed.size() == 2, "owned empty view departure event");
        if (phase == 1 && index == 7)
          Require(changes.spawned.size() == 2, "owned same-generation interest re-entry event");
      }
      last_peer = event->snapshot_id;
      ++decoded;
    } else if (result == SnapshotConsumeResult::BaselineMissing) {
      Require(data && phase == 1 && index == 2 && ++missing == 1 &&
                  (stream.PumpViews() == EntityViewPumpResult::Empty && !stream.TakeEvent()) &&
                  stream.ReceiveBytes() == before,
              "native baseline eviction requests full with no publication");
    } else {
      Require(!data && (result == SnapshotConsumeResult::Acknowledged ||
                        result == SnapshotConsumeResult::FullRequested ||
                        result == SnapshotConsumeResult::Ignored),
              "native typed ACK/full-request routing");
      if (result == SnapshotConsumeResult::FullRequested)
        ++requests;
      if (result == SnapshotConsumeResult::Ignored && phase == 1 &&
          message.bytes == Reply(false, 1010))
        ++late_acks;
    }
    return true;
  }
  bool Drain() {
    while (auto message = channel.TakeReady()) {
      if (!Message(*message)) {
        pending_message = std::move(*message);
        return false;
      }
    }
    return true;
  }
  bool Route(const Packet &p, std::uint64_t now) {
    if (p.channel == 9) {
      Require(p.semantics == ChannelSemantics::ReliableOrdered && p.payload.size() == 1,
              "stream host control channel");
      if (p.payload[0] == std::byte{1})
        peer_ready = true;
      else {
        Require(p.payload[0] == std::byte{2}, "stream host control kind");
        peer_final = true;
      }
      Progress(now);
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure)
      return false;
    if (result == MessageConsumeResult::StaleEpoch) {
      Require(phase == 2, "stale stream data only after coordinated reset");
      stale_received = true;
    } else
      Require(result == MessageConsumeResult::Accepted ||
                  result == MessageConsumeResult::Complete ||
                  result == MessageConsumeResult::Ignored,
              "native stream fragment route");
    Drain();
    return true;
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Submit(unsigned index) {
    const auto source = QuantizedSource(index, source_server, phase);
    const auto owners = Owners(source, index);
    const auto rules = Rules();
    const auto ack = stream.AcknowledgedBaseline();
    const auto old = std::find_if(cache.begin(), cache.end(),
                                  [&](const auto &value) { return value.view.id == ack; });
    Require(!ack || old != cache.end(), "actual ACK baseline retained by bounded host fixture");
    PeerEntityView candidate;
    Require(BuildPeerEntityView(QuantizedSchema(), source, owners, rules, Viewer(source_server),
                                ack, ack ? &*old : nullptr, candidate)
                        .error == PolicyError::None &&
                candidate.view == QuantizedExpected(index, source_server, phase),
            "actual viewer privacy/initial policies use actual ACK, never unconfirmed submission");
    const auto result = stream.Submit(candidate.view).status;
    Require(result == SnapshotSubmitResult::Accepted ||
                result == SnapshotSubmitResult::Backpressure,
            "policy view stream admission");
    if (result == SnapshotSubmitResult::Accepted) {
      Require(cache.size() < cache.capacity(), "bounded pre-reserved host policy cache");
      cache.push_back(std::move(candidate));
    }
    return result == SnapshotSubmitResult::Accepted;
  }
  void Progress(std::uint64_t now) {
    const auto base = std::uint64_t(phase) * 1000;
    if (phase == 2 && !stale_sent) {
      const auto bytes = Reply(false, 1000);
      const auto packet = Frame(1, 99, bytes.size(), 0, bytes);
      stale_sent = connection.Send(packet.channel, packet.semantics, packet.payload);
      if (!stale_sent)
        return;
    }
    if (!next) {
      if (Submit(0))
        next = 1;
      else
        return;
    }
    if (next == 1 && stream.AcknowledgedBaseline() == base && last_peer >= base) {
      if (!Submit(1))
        return;
      next = 2;
      if (phase == 1) {
        // Build both sparse packets before consuming any ACK. Three34KiB canonical snapshots
        // fit the shared TX128KiB budget; the one-entry receiver evicts baseline1000 after1001.
        Require(Submit(2), "bounded deterministic two-delta batch");
        next = 3;
      }
    }
    if (phase == 1 && next == 3 && stream.NeedsFullSnapshot() &&
        stream.AcknowledgedBaseline() == 1001 && last_peer >= 1001 && missing == 1) {
      if (Submit(3))
        next = 4;
    }
    if (phase == 1 && next >= 4 && next <= 9 && stream.AcknowledgedBaseline() == base + next - 1 &&
        last_peer >= base + next - 1) {
      if (Submit(next))
        ++next;
    }
    if (phase == 1 && next == 10 && stream.AcknowledgedBaseline() == 1009 && last_peer >= 1009) {
      if (!Submit(10))
        return;
      Require(stream.AbandonPending() && stream.AcknowledgedBaseline() == 1009 &&
                  stream.NeedsFullSnapshot(),
              "native explicit pending abandonment");
      Require(Submit(11), "bounded newer forced full after abandonment");
      next = 12;
    }
    if (phase == 1 && next == 12 && stream.AcknowledgedBaseline() == 1011 && last_peer == 1011 &&
        !channel.QueuedMessages()) {
      Require(decoded == 11 && missing == 1 && requests == 1 && late_acks == 1 &&
                  !stream.PendingSnapshots(),
              "native exact decoded/missing/request/late-ACK totals");
      if (!ready_sent)
        ready_sent = Control(1);
      if (ready_sent && peer_ready) {
        Require(channel.Reset(2) && stream.Reset(2) && channel.Advance(now),
                "native coordinated channel then stream epoch reset");
        cache.clear();
        phase = 2;
        next = 0;
        decoded = missing = requests = late_acks = 0;
        last_peer = 0;
      }
    }
    if (phase == 2 && next == 2 && stream.AcknowledgedBaseline() == 2001 && last_peer == 2001 &&
        !channel.QueuedMessages() && stale_sent && stale_received) {
      Require(decoded == 2 && !missing && !requests && !stream.PendingSnapshots(),
              "native fresh epoch independent retained baselines");
      if (!final_sent)
        final_sent = Control(2);
    }
  }
  Connection &connection;
  ReliableMessageChannel channel;
  EntityViewReplicationStream stream;
  std::vector<PeerEntityView> cache;
  bool source_server{};
  unsigned phase{1}, next{};
  std::uint64_t last_peer{};
  std::size_t decoded{}, missing{}, requests{}, late_acks{};
  bool ready_sent{}, peer_ready{}, stale_sent{}, stale_received{}, final_sent{}, peer_final{},
      backpressure{};
  std::optional<Packet> pending_packet;
  std::optional<ReliableMessage> pending_message;
};
} // namespace quantized_native

#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace quantized_test;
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
    p.identity = "entity-view-policy-peer";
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
using quantized_native::Host;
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
  Connection client(*client_transport, {1, "entity-view-policy-native"}, false),
      server(*server_transport, {1, "entity-view-policy-native"}, true);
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
      [&] { return left.Done() && right.Done(); }, "large duplex/native epoch barrier");
  Require(left.Backpressure() && right.Backpressure() && left.StaleObserved() &&
              right.StaleObserved() && wire_a->dropped && wire_b->dropped &&
              wire_a->maximum_wire <= 1200 && wire_b->maximum_wire <= 1200,
          "actual native loss/retry/backpressure/MTU/old-epoch refusal");
  std::cout
      << "NETWORK_QUANTIZED_FIELD_NATIVE udp=" << !secure << " dtls=" << secure
      << " actual_socket=1 duplex=1 acked_baseline=1 sparse=1 record_sparse=1 views=1 "
         "generations=1 app_ack_separate=1 owned=1 event=1 explicit_pump=1 known_only=1 "
         "owner_only=1 initial_only=1 acked_policy=1 quantized=1 scalar_decode=1 exact_int64=1 "
         "baseline_missing=1 "
         "full_request=1 recovery=1 abandon=1 late_ack=1 epoch2=1 backpressure=1 old_epoch=1 "
         "loss=1\n";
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
  Connection connection(*transport, {1, "entity-view-policy-native"}, server);
  if (!server)
    Require(connection.Connect(), "process Connection proposal");
  Until([&] { connection.Tick(Now()); },
        [&] { return connection.State() == ConnectionState::Connected; },
        "process mutual Connection session");
  Host host(connection, server);
  Until([&] { host.Step(Now()); }, [&] { return host.Done(); },
        "process large duplex/replication/epoch exchange");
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
