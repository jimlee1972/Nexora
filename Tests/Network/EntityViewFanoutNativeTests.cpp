#include "EntityViewFanoutTestData.h"
#include "Nexora/Network/DatagramRouter.h"
#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace fanout_test;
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
    p.identity = "entity-view-fanout";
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
struct Link final {
  std::unique_ptr<INetTransport> transport;
  LossSocket *wire;
  Connection connection;
  ReliableMessageChannel channel;
  PeerEntityViewReplicationStream owner;
  bool server;
  unsigned slot;
  bool ready{}, released{}, finish{}, finished{}, ready_sent{}, finish_sent{};
  bool routed{}, probe{}, probe_sent{}, probe_ack{};
  std::vector<ReliableMessage> held;
  unsigned views{};
  std::optional<ReliableMessage> pending;
  std::optional<Packet> packet;
  bool queue_pressure{};
  Link(std::unique_ptr<INetTransport> t, LossSocket *w, bool s, unsigned i,
       bool shared_port = false)
      : transport(std::move(t)), wire(w),
        connection(*transport, {1, "entity-view-fanout-native"}, s), channel(connection),
        owner(channel, QuantizedSchema(), Rules(), s ? (i == 0 ? 7 : 8) : 99, FanoutPeerOptions()),
        server(s), slot(i), routed(shared_port) {
    held.reserve(2);
    if (!s)
      Require(connection.Connect(), "fanout client connection proposal");
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Message(const ReliableMessage &message) {
    if (!server && slot == 0 && !released) {
      Require(held.size() < 2, "bounded paused client source observations");
      held.push_back(message);
      return true;
    }
    FlushHeld();
    return ApplyMessage(message);
  }
  void FlushHeld() {
    if (!server && released && !held.empty()) {
      for (const auto &message : held)
        Require(ApplyMessage(message), "paused source application retry");
      held.clear();
    }
  }
  bool ApplyMessage(const ReliableMessage &message) {
    if (!server) {
      DeltaPacket decoded;
      Require(DecodeDeltaPacket(EntityViewSnapshotSchema(), message.bytes, decoded) ==
                  DeltaWireError::None,
              "actual fanout NDP1 packet");
      const auto index = static_cast<unsigned>(decoded.snapshot_id - 1000);
      Require(decoded.snapshot_id >= 1000 && index <= 2, "fanout source frame identity");
      if (index == 2)
        Require(!decoded.full_snapshot && decoded.baseline_id == (slot == 0 ? 1001U : 1000U) &&
                    decoded.bytes.size() < 5000,
                "actual ACK-selected sparse exclusion of unchanged30KiB record");
      else
        Require(decoded.full_snapshot && decoded.baseline_id == 0,
                "unconfirmed initial full source");
    }
    const auto result = owner.Consume(message);
    if (result == SnapshotConsumeResult::Backpressure)
      return false;
    if (server) {
      Require(result == SnapshotConsumeResult::Acknowledged, "actual source-cache remote ACK");
      return true;
    }
    Require(result == SnapshotConsumeResult::SnapshotReady &&
                owner.PumpViews() == EntityViewPumpResult::Published,
            "actual client decoder/application view");
    auto event = owner.TakeEvent();
    const unsigned index = slot == 0 ? views : (views == 0 ? 0 : 2);
    Require(event && event->view == FanoutExpected(index, slot) && owner.Current() == event->view,
            "independent complete private/initial/quantized fanout reference");
    for (const auto &record : event->view.entities)
      for (const auto &field : record.fields)
        if (field.id > 1) {
          std::int64_t value = 99;
          Require(DecodeQuantizedField(QuantizedSchema(), field, value) == QuantizedError::None &&
                      value == ReferenceDecoded(field),
                  "actual received quantized reconstruction");
        }
    ++views;
    Require(views <= (slot == 0 ? 3U : 2U), "each source delivered once per recipient");
    return true;
  }
  bool Route(const Packet &p) {
    if (p.channel == 9) {
      Require(p.payload.size() == 1 && p.semantics == ChannelSemantics::ReliableOrdered,
              "bounded fanout host control");
      const auto value = std::to_integer<unsigned>(p.payload[0]);
      if (server) {
        if (value == 1)
          ready = true;
        else if (value == 4)
          finished = true;
        else if (value == 6 && routed && slot == 1)
          probe_ack = true;
        else
          Require(false, "unexpected client control");
      } else if (value == 2) {
        Require(slot == 0, "only paused recipient releases");
        released = true;
      } else if (value == 3)
        finish = true;
      else if (value == 5 && routed && slot == 1) {
        Require(finish && finish_sent, "surviving route probe follows complete fanout");
        probe = true;
      } else
        Require(false, "unexpected server control");
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure)
      return false;
    Require(result == MessageConsumeResult::Accepted || result == MessageConsumeResult::Complete ||
                result == MessageConsumeResult::Ignored,
            "actual ordered fanout fragment routing");
    return true;
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    if (connection.State() != ConnectionState::Connected)
      return;
    wire->loss = true;
    Require(channel.Advance(now), "fanout channel monotonic caller clock");
    Require(owner.PolicySnapshots() ==
                    owner.PendingSnapshots() + (owner.AcknowledgedBaseline() ? 1U : 0U) &&
                owner.PolicyBytes() <= 262144,
            "actual bounded per-peer cache invariants");
    const bool queued = channel.QueuedMessages() != 0;
    const auto admitted = channel.PumpSends();
    queue_pressure = queue_pressure || (queued && admitted < 32 && channel.QueuedMessages() != 0);
    if (pending) {
      if (!Message(*pending))
        return;
      pending.reset();
    }
    if (packet) {
      if (!Route(*packet))
        return;
      packet.reset();
    }
    for (unsigned count = 0; count < 64; ++count) {
      Packet next;
      if (!connection.Poll(next))
        break;
      if (!Route(next)) {
        packet = std::move(next);
        break;
      }
    }
    // A release control can overtake fragments not yet queued by the sender's RMC.
    // Apply previously completed owning messages before taking any newly completed one.
    FlushHeld();
    while (auto next = channel.TakeReady()) {
      if (!Message(*next)) {
        pending = std::move(*next);
        return;
      }
    }
    if (!server && !ready_sent)
      ready_sent = Control(1);
    if (!server && finish && !finish_sent) {
      Require(views == (slot == 0 ? 3U : 2U) && owner.Current().id == 1002,
              "complete multi-recipient source progression");
      finish_sent = Control(4);
    }
    if (!server && probe && !probe_sent)
      probe_sent = Control(6);
    channel.PumpSends();
  }
  bool Done() const {
    return !server && finish && finish_sent && (!routed || slot == 0 || probe_sent);
  }
};
struct Server final {
  Link &first, &second;
  EntityViewFanout fanout;
  unsigned stage{};
  bool release_sent{}, other_progress{}, blocked_seen{}, retry_seen{};
  std::array<bool, 2> final_sent{};
  Server(Link &a, Link &b) : first(a), second(b) {}
  void Step() {
    if (stage == 0 && first.ready && second.ready) {
      const auto a = QuantizedSource(0, true), b = QuantizedSource(1, true);
      Require(first.owner.Submit(a, Owners(a, 0)).status == SnapshotSubmitResult::Accepted &&
                  first.owner.Submit(b, Owners(b, 1)).status == SnapshotSubmitResult::Accepted &&
                  second.owner.Submit(a, Owners(a, 0)).status == SnapshotSubmitResult::Accepted,
              "preseed two independent per-peer source histories");
      stage = 1;
    }
    if (stage == 1 && second.owner.AcknowledgedBaseline() == 1000) {
      Require(first.owner.AcknowledgedBaseline() == 0 && first.owner.PolicySnapshots() == 2,
              "paused peer has full unconfirmed source window");
      auto source = QuantizedSource(2, true);
      auto owners = Owners(source, 2);
      const std::array offers{EntityViewFanoutOffer{&first.owner, &source, owners},
                              EntityViewFanoutOffer{&second.owner, &source, owners}};
      Require(fanout.Begin(1, offers) == FanoutBeginResult::Accepted,
              "actual two-recipient fanout cycle");
      source.entities.clear();
      owners.clear();
      const auto blocked = Attempt(fanout);
      Require(blocked.viewer == 7 && blocked.result.status == SnapshotSubmitResult::Backpressure &&
                  blocked.retry && blocked.attempt == 1,
              "one full client rotates with no source admission");
      blocked_seen = true;
      const auto accepted = Attempt(fanout);
      Require(accepted.viewer == 8 && accepted.result.status == SnapshotSubmitResult::Accepted &&
                  !accepted.retry && fanout.Remaining() == 1,
              "second actual client progresses despite first pressure");
      stage = 2;
    }
    if (stage == 2 && second.owner.AcknowledgedBaseline() == 1002) {
      Require(first.owner.AcknowledgedBaseline() == 0,
              "other client finishes before blocked client release");
      other_progress = true;
      if (!release_sent)
        release_sent = first.Control(2);
      if (release_sent)
        stage = 3;
    }
    if (stage == 3 && first.owner.AcknowledgedBaseline() == 1001) {
      const auto retried = Attempt(fanout);
      Require(retried.viewer == 7 && retried.attempt == 2 && !retried.retry &&
                  retried.result.status == SnapshotSubmitResult::Accepted && !fanout.Remaining() &&
                  !fanout.SourceBytes(),
              "frozen source retries after actual ACK releases first client");
      retry_seen = true;
      stage = 4;
    }
    if (stage == 4 && first.owner.AcknowledgedBaseline() == 1002 &&
        second.owner.AcknowledgedBaseline() == 1002) {
      if (!final_sent[0])
        final_sent[0] = first.Control(3);
      if (!final_sent[1])
        final_sent[1] = second.Control(3);
    }
  }
  bool Done() const {
    return stage == 4 && final_sent[0] && final_sent[1] && first.finished && second.finished;
  }
  void Verify() const {
    Require(Done() && other_progress && blocked_seen && retry_seen && !fanout.Remaining() &&
                !fanout.SourceBytes() && first.owner.AcknowledgedView()->view.id == 1002 &&
                second.owner.AcknowledgedView()->view.id == 1002,
            "multi-peer fanout completed exact actual-ACK source lifetimes");
  }
};
std::array<std::byte, 32> RandomKey() {
  std::array<std::byte, 32> key{};
  std::random_device random;
  for (auto &byte : key)
    byte = static_cast<std::byte>(random() & 255U);
  return key;
}
std::array<std::byte, 32> ReadKey() {
  std::string text;
  Require(bool(std::cin >> text) && text.size() == 64, "private per-link key input");
  auto hex = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return unsigned(c - '0');
    if (c >= 'a' && c <= 'f')
      return unsigned(c - 'a' + 10);
    throw std::runtime_error("invalid private key");
  };
  std::array<std::byte, 32> result{};
  for (std::size_t i = 0; i < 32; ++i)
    result[i] = static_cast<std::byte>((hex(text[i * 2]) << 4) | hex(text[i * 2 + 1]));
  return result;
}
void Drain(Link &link) {
  const auto end = Now() + 250;
  while (Now() < end) {
    link.connection.Tick(Now());
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
}
std::unique_ptr<DatagramRouter> SharedRouter() {
  DatagramRouterOptions options;
  options.max_peers = 2;
  options.max_packets_per_peer = 8;
  options.max_queued_packets = 16;
  options.max_queued_bytes = 16 * 1200;
  options.max_datagrams_per_pump = 4;
  auto router = CreateDatagramRouter(Bound(), options);
  Require(router && router->IsOpen() && router->LocalEndpoint(), "one owned physical server port");
  return router;
}
void CheckRouter(const DatagramRouter &router) {
  const auto stats = router.Statistics();
  Require(stats.peers == 2 && stats.sent && stats.routed && stats.received >= stats.routed &&
              stats.queued_packets <= 16 && stats.queued_bytes <= 16 * 1200,
          "actual two-peer shared-port IO and bounded retained queues");
}
// Closing one admitted transport must not close the physical port or the other route.
// A fresh actual request/reply after that close proves more than a cached IsOpen observation.
void RetireFirst(DatagramRouter &router, Link &first, Link &second) {
  first.transport->Close();
  Require(router.IsOpen() && router.Statistics().peers == 1 && !first.wire->IsOpen() &&
              second.wire->IsOpen() && second.connection.State() == ConnectionState::Connected,
          "closing one child releases exactly its route");
}
void CloseParent(DatagramRouter &router, Link &second) {
  Require(second.probe_ack, "surviving peer completed new actual request/reply");
  router.Close();
  const auto stats = router.Statistics();
  Require(!router.IsOpen() && !second.wire->IsOpen() && stats.peers == 0 &&
              stats.queued_packets == 0 && stats.queued_bytes == 0,
          "parent closes remaining child and retires all owning queues");
}
void RouterProof() {
  std::cout << "FANOUT_ROUTER_OK port_count=1 peers2=1 explicit_pump=1 close_child=1 "
               "surviving_peer=1 parent_close=1 deferred_order=1\n";
}
void DeferredReceiveOrder() {
  auto transports = CreateLoopbackTransportPair();
  // This check drives only the explicit connections/channels and Message, never Link::Step.
  Link client(std::move(transports.client), nullptr, false, 0);
  Connection server(*transports.server, {1, "entity-view-fanout-native"}, true);
  Until(
      [&] {
        const auto now = Now();
        server.Tick(now);
        client.connection.Tick(now);
      },
      [&] {
        return server.State() == ConnectionState::Connected &&
               client.connection.State() == ConnectionState::Connected;
      },
      "deterministic deferred receive connection", 1000);
  ReliableMessageChannel channel(server);
  PeerEntityViewReplicationStream sender(channel, QuantizedSchema(), Rules(), 7,
                                         FanoutPeerOptions());
  auto receive = [&](unsigned index) {
    const auto source = QuantizedSource(index, true);
    Require(sender.Submit(source, Owners(source, index)).status == SnapshotSubmitResult::Accepted,
            "actual unconfirmed source for deferred ordering");
    std::optional<ReliableMessage> message;
    Until(
        [&] {
          const auto now = Now();
          server.Tick(now);
          client.connection.Tick(now);
          Require(channel.Advance(now) && client.channel.Advance(now), "deferred receive clocks");
          channel.PumpSends();
          Packet packet;
          while (client.connection.Poll(packet)) {
            const auto result = client.channel.Consume(packet);
            Require(result == MessageConsumeResult::Accepted ||
                        result == MessageConsumeResult::Complete ||
                        result == MessageConsumeResult::Ignored,
                    "actual deferred source fragments");
          }
          message = client.channel.TakeReady();
        },
        [&] { return bool(message); }, "actual owning deferred source", 1000);
    return std::move(*message);
  };
  auto first = receive(0), second = receive(1);
  Require(client.Message(first) && client.held.size() == 1 && client.views == 0,
          "first complete source paused without decode or ACK");
  client.released = true;
  Require(client.Message(second) && client.held.empty() && client.views == 2 &&
              client.owner.Current() == FanoutExpected(1, 0),
          "old completed source precedes newly ready source after release");
}
void Native(bool secure, bool routed) {
  DeferredReceiveOrder();
  std::array<std::unique_ptr<Link>, 2> sources, clients;
  auto router = routed ? SharedRouter() : nullptr;
  for (unsigned i = 0; i < 2; ++i) {
    auto client = std::make_unique<LossSocket>(Bound());
    const auto ce = *client->LocalEndpoint();
    auto child = routed ? router->OpenPeer(ce) : Bound();
    Require(bool(child), "explicit server socket admission");
    auto server = std::make_unique<LossSocket>(std::move(child));
    Require(server->IsOpen(), "explicit server route admitted");
    auto *sw = server.get(), *cw = client.get();
    const auto se = *server->LocalEndpoint();
    if (routed)
      Require(se == *router->LocalEndpoint(), "each server child uses the same physical endpoint");
    const auto key = RandomKey();
    sources[i] = std::make_unique<Link>(Transport(std::move(server), ce, secure, true, key), sw,
                                        true, i, routed);
    clients[i] = std::make_unique<Link>(Transport(std::move(client), se, secure, false, key), cw,
                                        false, i, routed);
  }
  Server server(*sources[0], *sources[1]);
  Until(
      [&] {
        const auto now = Now();
        if (router)
          router->Pump(now);
        for (auto &s : sources)
          s->Step(now);
        for (auto &c : clients)
          c->Step(now);
        server.Step();
      },
      [&] { return server.Done() && clients[0]->Done() && (routed || clients[1]->Done()); },
      "native two-client fair fanout completion", 15000);
  server.Verify();
  Require(sources[0]->queue_pressure && sources[1]->queue_pressure,
          "real native bounded queue pressure");
  for (const auto &link : sources)
    Require(link->wire->dropped && link->wire->maximum_wire <= 1200, "server actual loss/MTU");
  for (const auto &link : clients)
    Require(link->wire->dropped && link->wire->maximum_wire <= 1200, "client actual loss/MTU");
  if (router) {
    CheckRouter(*router);
    RetireFirst(*router, *sources[0], *sources[1]);
    bool sent = false;
    Until(
        [&] {
          const auto now = Now();
          router->Pump(now);
          sources[1]->Step(now);
          clients[1]->Step(now);
          if (!sent)
            sent = sources[1]->Control(5);
        },
        [&] { return sent && sources[1]->probe_ack && clients[1]->Done(); },
        "remaining routed peer progresses after other route closes", 5000);
    CloseParent(*router, *sources[1]);
    RouterProof();
  }
  std::cout << (routed ? "NETWORK_ENTITY_VIEW_FANOUT_ROUTED_NATIVE"
                       : "NETWORK_ENTITY_VIEW_FANOUT_NATIVE")
            << " udp=" << !secure << " dtls=" << secure
            << " actual_socket=1 viewers2=1 round_robin=1 blocked_other=1 frozen_source=1 "
               "actual_ack=1 private_initial=1 quantized=1 sparse=1 loss=1 backpressure=1 mtu=1";
  if (routed)
    std::cout << " port_count=1 peers2=1 explicit_pump=1 close_child=1 surviving_peer=1 "
                 "parent_close=1 deferred_order=1";
  std::cout << '\n';
}
int ServerProcess(bool secure, bool routed) {
  DeferredReceiveOrder();
  auto router = routed ? SharedRouter() : nullptr;
  std::array<std::unique_ptr<LossSocket>, 2> sockets;
  if (routed)
    std::cout << router->LocalEndpoint()->port << ' ' << router->LocalEndpoint()->port << std::endl;
  else {
    for (auto &socket : sockets)
      socket = std::make_unique<LossSocket>(Bound());
    std::cout << sockets[0]->LocalEndpoint()->port << ' ' << sockets[1]->LocalEndpoint()->port
              << std::endl;
  }
  unsigned first = 0, second = 0;
  Require(bool(std::cin >> first >> second) && first && first <= 65535 && second && second <= 65535,
          "two private peer endpoints");
  const std::array keys{ReadKey(), ReadKey()};
  const std::array<unsigned, 2> ports{first, second};
  std::array<std::unique_ptr<Link>, 2> links;
  for (unsigned i = 0; i < 2; ++i) {
    const SocketEndpoint peer{"127.0.0.1", static_cast<std::uint16_t>(ports[i])};
    if (routed) {
      auto child = router->OpenPeer(peer);
      Require(child && child->LocalEndpoint() == router->LocalEndpoint(),
              "two explicitly admitted peers share one server endpoint");
      sockets[i] = std::make_unique<LossSocket>(std::move(child));
    }
    auto *wire = sockets[i].get();
    links[i] = std::make_unique<Link>(Transport(std::move(sockets[i]), peer, secure, true, keys[i]),
                                      wire, true, i, routed);
  }
  Server server(*links[0], *links[1]);
  Until(
      [&] {
        const auto now = Now();
        if (router)
          router->Pump(now);
        links[0]->Step(now);
        links[1]->Step(now);
        server.Step();
      },
      [&] { return server.Done(); }, "three-process server fanout completion", 20000);
  server.Verify();
  Require(links[0]->queue_pressure && links[1]->queue_pressure,
          "three-process server queue pressure");
  for (const auto &link : links)
    Require(link->wire->dropped && link->wire->maximum_wire <= 1200, "process server loss/MTU");
  if (router) {
    CheckRouter(*router);
    RetireFirst(*router, *links[0], *links[1]);
    bool sent = false;
    Until(
        [&] {
          const auto now = Now();
          router->Pump(now);
          links[1]->Step(now);
          if (!sent)
            sent = links[1]->Control(5);
        },
        [&] { return sent && links[1]->probe_ack; },
        "process surviving peer request/reply after child close", 5000);
    CloseParent(*router, *links[1]);
    RouterProof();
  } else {
    Drain(*links[0]);
    Drain(*links[1]);
  }
  std::cout << "FANOUT_SERVER_OK fair_other=1 blocked=1 retry=1 complete=1\n";
  return 0;
}
int ClientProcess(unsigned slot, unsigned port, bool secure, bool routed) {
  Require(slot < 2 && port && port <= 65535, "client endpoint role");
  auto socket = std::make_unique<LossSocket>(Bound());
  auto *wire = socket.get();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  const auto key = ReadKey();
  Link client(Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(port)}, secure,
                        false, key),
              wire, false, slot, routed);
  Until([&] { client.Step(Now()); }, [&] { return client.Done(); },
        "three-process client fanout completion", 20000);
  Require(client.views == (slot == 0 ? 3U : 2U) && wire->dropped && wire->maximum_wire <= 1200,
          "process received exact views/loss/MTU");
  Drain(client);
  std::cout << "FANOUT_CLIENT_OK slot=" << slot << " views=" << client.views << "\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "udp";
    const bool secure = mode == "dtls" || (argc > 2 && std::string_view(argv[2]) == "dtls");
    const bool routed = std::string_view(argv[argc - 1]) == "--shared-port";
    if (secure && !DtlsBackendAvailable())
      return 77;
    if (mode == "--server")
      return ServerProcess(secure, routed);
    if (mode == "--client") {
      Require(argc == (routed ? 6 : 5), "client process arguments");
      return ClientProcess(static_cast<unsigned>(std::stoul(argv[3])),
                           static_cast<unsigned>(std::stoul(argv[4])), secure, routed);
    }
    Require(mode == "udp" || mode == "dtls", "native fanout mode");
    Native(secure, routed);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
