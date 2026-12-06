#include "Nexora/Network/DatagramRouter.h"
#include "RpcFanoutTestData.h"
#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <thread>
using namespace rpc_fanout_test;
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
    p.identity = "rpc-fanout";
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
struct Receiver final {
  RpcDispatchStream &owner;
  bool server;
  unsigned slot;
  bool released;
  bool ownership_denied{};
  unsigned effects{};
  std::vector<ReliableMessage> held;
  std::optional<RpcCall> applying;
  std::vector<RpcCall> completed;
  Receiver(RpcDispatchStream &o, bool s, unsigned i)
      : owner(o), server(s), slot(i), released(s || i != 0) {
    held.reserve(2);
    completed.reserve(4);
  }
  bool Apply(const ReliableMessage &message) {
    if (!applying) {
      if (server && message.bytes.size() >= 4 && message.bytes[0] == std::byte{'N'} &&
          message.bytes[2] == std::byte{'E'}) {
        const auto before = State(owner);
        Require(owner.Consume(message) == RpcConsumeResult::OwnershipDenied &&
                    State(owner) == before,
                "trusted current owner admission required for survivor RPC");
        ownership_denied = true;
      }
      const auto result = owner.Consume(message, true);
      if (result == RpcConsumeResult::Backpressure)
        return false;
      if (result == RpcConsumeResult::Acknowledged ||
          result == RpcConsumeResult::IgnoredAcknowledgement)
        return true;
      Require(result == RpcConsumeResult::CallReady, "actual routed RPC call ready");
      Require(owner.Commit(1, server      ? 1
                              : slot == 0 ? completed.size() + 1
                                          : 101) == EntityEventCommitResult::InvalidState,
              "host Take precedes application commit");
      applying = owner.TakeCall();
      Require(bool(applying), "owning routed RPC Take");
      const auto id = server      ? std::uint64_t{1}
                      : slot == 0 ? static_cast<std::uint64_t>(completed.size() + 1)
                                  : std::uint64_t{101};
      const auto size = server                 ? std::size_t{17}
                        : slot == 0 && id == 2 ? std::size_t{0}
                                               : std::size_t{50000};
      Require((server ? slot == 1 && completed.empty() : completed.size() < (slot == 0 ? 3U : 1U)),
              "exact independent routed application count");
      auto reference = ReferenceCall(id, 1, size, !server);
      reference.target = {7 + slot, 1};
      Require(*applying == reference,
              "full independent routed registry-method-epoch-ID-target-parameter bytes");
      ActionCodec::Value typed;
      Require(Decode(owner, *applying, typed) == GeneratedCodecResult::None &&
                  Same(typed, Action(id, size, !server)),
              "actual generated routed typed arguments");
      ++effects;
    }
    const auto result = owner.Commit(applying->epoch, applying->id);
    if (result == EntityEventCommitResult::Backpressure)
      return false;
    Require(result == EntityEventCommitResult::Accepted,
            "explicit host commit/ACK retry without repeated effects");
    completed.push_back(std::move(*applying));
    applying.reset();
    return true;
  }
  bool Flush() {
    if (!released)
      return true;
    while (!held.empty()) {
      if (!Apply(held.front()))
        return false;
      held.erase(held.begin());
    }
    return true;
  }
  bool Message(const ReliableMessage &message) {
    if (!released) {
      Require(held.size() < 2, "bounded paused owning RPC messages");
      held.push_back(message);
      return true;
    }
    return Flush() && Apply(message);
  }
};
struct Link final {
  std::unique_ptr<INetTransport> transport;
  LossSocket *wire;
  Connection connection;
  ReliableMessageChannel channel;
  RpcDispatchStream owner;
  Receiver receiver;
  bool server;
  unsigned slot;
  bool ready{}, ready_sent{}, data_done{}, data_done_sent{}, finish{}, finish_sent{}, finish_ack{},
      finish_ack_sent{}, probe_requested{}, probe_sent{}, probe_done{}, probe_done_sent{}, final{},
      final_sent{}, final_ack{}, final_ack_sent{}, pressure{};
  std::optional<ReliableMessage> pending;
  std::optional<Packet> packet;
  Link(std::unique_ptr<INetTransport> t, LossSocket *w, bool s, unsigned i)
      : transport(std::move(t)), wire(w), connection(*transport, {1, "rpc-fanout-native"}, s),
        channel(connection),
        owner(channel, s ? RpcRole::Server : RpcRole::Client, Methods(), Options()),
        receiver(owner, s, i), server(s), slot(i) {
    if (!s)
      Require(connection.Connect(), "explicit routed client proposal");
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Route(const Packet &p) {
    if (p.channel == 9) {
      Require(p.payload.size() == 1 && p.semantics == ChannelSemantics::ReliableOrdered,
              "bounded independent RPC host control");
      const auto v = std::to_integer<unsigned>(p.payload[0]);
      if (server) {
        if (v == 1)
          ready = true;
        else if (v == 4)
          data_done = true;
        else if (v == 5)
          finish_ack = true;
        else if (v == 7)
          probe_done = true;
        else if (v == 10)
          final_ack = true;
        else
          throw std::runtime_error("unexpected server control");
      } else {
        if (v == 2)
          receiver.released = true;
        else if (v == 3)
          finish = true;
        else if (v == 6)
          probe_requested = true;
        else if (v == 8)
          final = true;
        else
          throw std::runtime_error("unexpected client control");
      }
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure)
      return false;
    Require(result == MessageConsumeResult::Accepted || result == MessageConsumeResult::Complete ||
                result == MessageConsumeResult::Ignored,
            "actual routed reliable fragments");
    return true;
  }
  bool Receive() {
    if (!receiver.Flush())
      return false;
    if (pending) {
      if (!receiver.Message(*pending))
        return false;
      pending.reset();
    }
    while (auto message = channel.TakeReady()) {
      if (!receiver.Message(*message)) {
        pending = std::move(*message);
        return false;
      }
    }
    return true;
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    if (connection.State() != ConnectionState::Connected)
      return;
    Require(channel.Advance(now), "explicit routed reliable clock");
    const auto queued = channel.QueuedMessages();
    const auto sent = channel.PumpSends();
    pressure = pressure || (queued && sent < 32 && channel.QueuedMessages());
    if (!Receive())
      return;
    if (packet) {
      if (!Route(*packet))
        return;
      packet.reset();
    }
    for (unsigned n = 0; n < 64; ++n) {
      Packet p;
      if (!connection.Poll(p))
        break;
      if (!Route(p)) {
        packet = std::move(p);
        break;
      }
    }
    if (!Receive())
      return;
    if (server)
      return;
    if (!ready_sent) {
      ready_sent = Control(1);
      if (ready_sent)
        wire->loss = true;
    }
    if (receiver.completed.size() == (slot == 0 ? 3U : 1U) && !data_done_sent)
      data_done_sent = Control(4);
    if (finish && !finish_ack_sent)
      finish_ack_sent = Control(5);
    if (probe_requested && !probe_sent) {
      auto source = Call(1, 1, 17, false, owner);
      source.target = {7 + slot, 1};
      const auto result = owner.Submit(source);
      Require(result == RpcSubmitResult::Accepted || result == RpcSubmitResult::Backpressure,
              "new actual surviving-peer RPC");
      probe_sent = result == RpcSubmitResult::Accepted;
    }
    if (probe_sent && owner.LastAcknowledged() == 1 && !owner.PendingCalls() && !probe_done_sent)
      probe_done_sent = Control(7);
    if (final && !final_ack_sent)
      final_ack_sent = Control(10);
  }
  bool Done() const { return slot == 0 ? finish_ack_sent : final_ack_sent; }
  void Verify() const {
    Require(receiver.completed.size() == (server      ? 1U
                                          : slot == 0 ? 3U
                                                      : 1U) &&
                !receiver.applying && receiver.effects == receiver.completed.size() &&
                receiver.held.empty() && !owner.PendingCalls() && wire->dropped &&
                wire->maximum_wire <= 1200 && (!server || receiver.ownership_denied),
            "actual typed routed completion/loss/queue pressure/MTU");
    if (server)
      Require(slot == 1, "only survivor receives independent client RPC");
    if (!server && slot == 1)
      Require(probe_sent && probe_done_sent && owner.LastAcknowledged() == 1,
              "actual surviving client remote application ACK");
  }
};
struct Server final {
  Link &first;
  Link &second;
  RpcFanout fanout{{2, 262144, 65535}};
  bool begun{}, blocked{}, other_accepted{}, first_accepted{}, release_sent{};
  std::uint32_t first_attempts{};
  Server(Link &a, Link &b) : first(a), second(b) {}
  void Step() {
    if (!begun) {
      if (!first.ready || !second.ready)
        return;
      first.wire->loss = second.wire->loss = true;
      const auto one = Call(1, 1, 50000, true, first.owner), two = Call(2, 1, 0, true, first.owner);
      Require(first.owner.Submit(one) == RpcSubmitResult::Accepted &&
                  first.owner.Submit(two) == RpcSubmitResult::Accepted,
              "two independent remote application obligations before fanout");
      auto frozen = Call(3, 1, 50000, true, first.owner),
           other = Call(101, 1, 50000, true, second.owner);
      other.target = {8, 1};
      const std::array offers{RpcFanoutOffer{&first.owner, 7, &frozen},
                              RpcFanoutOffer{&second.owner, 8, &other}};
      Require(fanout.Begin(1, offers) == RpcFanoutBeginResult::Accepted,
              "actual shared-port frozen RPC batch");
      frozen = {};
      other = {};
      begun = true;
    }
    if (fanout.Remaining()) {
      const auto event = Attempt(fanout);
      if (event.peer == 7) {
        Require(event.attempt == ++first_attempts && event.call_id == 3 &&
                    event.target == NetworkEntityID{7, 1} && event.registry == Registry,
                "independent first-peer attempt ledger");
        if (event.result == RpcSubmitResult::Backpressure) {
          Require(event.retry, "native finite budget not exhausted");
          blocked = true;
        } else {
          Require(event.result == RpcSubmitResult::Accepted && release_sent && other_accepted,
                  "frozen first source resumes after other peer complete/actual ACK");
          first_accepted = true;
        }
      } else {
        Require(event.peer == 8 && event.call_id == 101 && event.target == NetworkEntityID{8, 1} &&
                    event.attempt == 1 && event.result == RpcSubmitResult::Accepted && blocked &&
                    !first_accepted,
                "fair other-peer first admission");
        other_accepted = true;
      }
    }
    if (other_accepted && second.data_done && second.owner.LastAcknowledged() == 101 &&
        !release_sent) {
      Require(first.owner.PendingCalls() == 2 && !first.owner.LastAcknowledged() &&
                  !first.data_done,
              "other peer completes while first decode/ACK is paused");
      release_sent = first.Control(2);
    }
    if (begun && !fanout.Remaining() && first.data_done && second.data_done &&
        !first.owner.PendingCalls() && !second.owner.PendingCalls()) {
      if (!first.finish_sent)
        first.finish_sent = first.Control(3);
      if (!second.finish_sent)
        second.finish_sent = second.Control(3);
    }
  }
  bool FirstDone() const {
    return first_accepted && first.finish_ack && second.finish_ack && !fanout.Remaining() &&
           !fanout.SourceBytes() && !fanout.HasEvent();
  }
  void Verify() const {
    Require(FirstDone() && blocked && other_accepted && release_sent && first_attempts >= 2 &&
                first.owner.LastAcknowledged() == 3 && second.owner.LastAcknowledged() == 101,
            "fair independent exact-ACK fanout completion");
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
  Require(bool(std::cin >> text) && text.size() == 64, "private event PSK input");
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
std::unique_ptr<DatagramRouter> Router() {
  DatagramRouterOptions options;
  options.max_peers = 2;
  options.max_packets_per_peer = 8;
  options.max_queued_packets = 16;
  options.max_queued_bytes = 16 * 1200;
  options.max_datagrams_per_pump = 4;
  auto result = CreateDatagramRouter(Bound(), options);
  Require(result && result->LocalEndpoint(), "one physical routed server socket");
  return result;
}
void RetireFirst(DatagramRouter &router, Link &first, Link &second) {
  first.transport->Close();
  Require(router.IsOpen() && router.Statistics().peers == 1 && !first.wire->IsOpen() &&
              second.wire->IsOpen() && second.connection.State() == ConnectionState::Connected,
          "closing one RPC child retains the other physical route");
}
void CloseParent(DatagramRouter &router, Link &survivor) {
  Require(survivor.final_ack && survivor.probe_done && survivor.receiver.completed.size() == 1 &&
              survivor.receiver.ownership_denied,
          "fresh surviving-peer RPC fully handled and remotely confirmed");
  router.Close();
  const auto stats = router.Statistics();
  Require(!router.IsOpen() && !survivor.wire->IsOpen() && !stats.peers && !stats.queued_packets &&
              !stats.queued_bytes,
          "parent retires remaining child and owning queues");
}
void DeferredOrder() {
  Pair pair;
  Receiver receiver(pair.client, false, 0);
  const auto first = Call(1, 1, 50000, true, pair.server),
             second = Call(2, 1, 0, true, pair.server);
  Require(pair.server.Submit(first) == RpcSubmitResult::Accepted, "old deferred source");
  auto one = pair.Transfer(false);
  Require(pair.server.Submit(second) == RpcSubmitResult::Accepted, "new deferred source");
  auto two = pair.Transfer(false);
  Require(receiver.Message(one) && receiver.held.size() == 1 && receiver.completed.empty(),
          "paused earlier complete call");
  receiver.released = true;
  Require(receiver.Message(two) && receiver.completed.size() == 2 &&
              receiver.completed[0] == first && receiver.completed[1] == second &&
              receiver.held.empty(),
          "older completed RPC precedes newly ready RPC on release");
}
void Native(bool secure) {
  DeferredOrder();
  auto router = Router();
  std::array<std::unique_ptr<Link>, 2> sources, clients;
  for (unsigned i = 0; i < 2; ++i) {
    auto client = std::make_unique<LossSocket>(Bound());
    const auto ce = *client->LocalEndpoint();
    auto peer = router->OpenPeer(ce);
    Require(bool(peer), "explicit numeric RPC route admission");
    auto server = std::make_unique<LossSocket>(std::move(peer));
    auto *sw = server.get();
    auto *cw = client.get();
    const auto se = *server->LocalEndpoint();
    Require(se == *router->LocalEndpoint(), "same physical endpoint for both server peers");
    const auto key = RandomKey();
    sources[i] =
        std::make_unique<Link>(Transport(std::move(server), ce, secure, true, key), sw, true, i);
    clients[i] =
        std::make_unique<Link>(Transport(std::move(client), se, secure, false, key), cw, false, i);
  }
  Server server(*sources[0], *sources[1]);
  auto step = [&] {
    const auto now = Now();
    router->Pump(now);
    for (auto &link : sources)
      link->Step(now);
    for (auto &link : clients)
      link->Step(now);
    server.Step();
  };
  Until(step, [&] { return server.FirstDone(); }, "shared-port frozen fair RPC complete", 20000);
  server.Verify();
  Require(clients[0]->receiver.completed.size() == 3 && clients[1]->receiver.completed.size() == 1,
          "all independent full typed outbound calls");
  RetireFirst(*router, *sources[0], *sources[1]);
  bool requested = false;
  Until(
      [&] {
        const auto now = Now();
        router->Pump(now);
        sources[1]->Step(now);
        clients[1]->Step(now);
        if (!requested)
          requested = sources[1]->Control(6);
        if (sources[1]->probe_done && !sources[1]->final_sent)
          sources[1]->final_sent = sources[1]->Control(8);
      },
      [&] { return sources[1]->final_ack; }, "new surviving shared-port RPC", 10000);
  sources[1]->Verify();
  for (auto &client : clients)
    client->Verify();
  Require(sources[0]->wire->dropped && sources[0]->wire->maximum_wire <= 1200 &&
              sources[0]->pressure && sources[1]->pressure,
          "closed child actual wire observations and source queue pressure");
  const auto stats = router->Statistics();
  Require(stats.sent && stats.routed && stats.received >= stats.routed &&
              stats.queued_packets <= 16 && stats.queued_bytes <= 16 * 1200,
          "actual bounded shared routing");
  CloseParent(*router, *sources[1]);
  std::cout
      << "NETWORK_RPC_FANOUT_NATIVE udp=" << !secure << " dtls=" << secure
      << " actual_socket=1 shared_port=1 peers2=1 frozen_source=1 round_robin=1 blocked_other=1 "
         "actual_ack=1 full_parameters=1 typed_bindings=1 ownership_probe=1 loss=1 backpressure=1 "
         "mtu=1 close_child=1 surviving_rpc=1 parent_close=1 deferred_order=1\n";
}
int ProcessServer(bool secure) {
  DeferredOrder();
  auto router = Router();
  const auto port = router->LocalEndpoint()->port;
  std::cout << port << ' ' << port << std::endl;
  std::array<unsigned, 2> ports{};
  Require(bool(std::cin >> ports[0] >> ports[1]) && ports[0] && ports[0] <= 65535 && ports[1] &&
              ports[1] <= 65535 && ports[0] != ports[1],
          "two explicit independent private peer endpoints");
  std::array<std::unique_ptr<Link>, 2> sources;
  for (unsigned i = 0; i < 2; ++i) {
    const auto key = ReadKey();
    const SocketEndpoint endpoint{"127.0.0.1", static_cast<std::uint16_t>(ports[i])};
    auto child = router->OpenPeer(endpoint);
    Require(bool(child), "explicit process router admission");
    auto socket = std::make_unique<LossSocket>(std::move(child));
    auto *wire = socket.get();
    sources[i] = std::make_unique<Link>(Transport(std::move(socket), endpoint, secure, true, key),
                                        wire, true, i);
  }
  Server server(*sources[0], *sources[1]);
  Until(
      [&] {
        const auto now = Now();
        router->Pump(now);
        for (auto &link : sources)
          link->Step(now);
        server.Step();
      },
      [&] { return server.FirstDone(); }, "three-process routed RPC fanout", 20000);
  server.Verify();
  RetireFirst(*router, *sources[0], *sources[1]);
  bool requested = false;
  Until(
      [&] {
        const auto now = Now();
        router->Pump(now);
        sources[1]->Step(now);
        if (!requested)
          requested = sources[1]->Control(6);
        if (sources[1]->probe_done && !sources[1]->final_sent)
          sources[1]->final_sent = sources[1]->Control(8);
      },
      [&] { return sources[1]->final_ack; }, "process surviving route actual RPC", 10000);
  sources[1]->Verify();
  Require(sources[0]->wire->dropped && sources[0]->wire->maximum_wire <= 1200 &&
              sources[0]->pressure && sources[1]->pressure,
          "process closed child loss/MTU/source queue pressure");
  CloseParent(*router, *sources[1]);
  std::cout
      << "RPC_FANOUT_SERVER_OK frozen=1 fair_other=1 blocked=1 exact_ack=1 outbound4=1 inbound1=1 "
         "shared_port=1 close_child=1 surviving_rpc=1 parent_close=1 deferred_order=1\n";
  return 0;
}
int ProcessClient(unsigned slot, unsigned port, bool secure) {
  auto socket = std::make_unique<LossSocket>(Bound());
  auto *wire = socket.get();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  const auto key = ReadKey();
  Link client(Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(port)}, secure,
                        false, key),
              wire, false, slot);
  Until([&] { client.Step(Now()); }, [&] { return client.Done(); },
        "process routed typed RPC client", 30000);
  const auto end = Now() + 250;
  while (Now() < end) {
    client.Step(Now());
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  client.Verify();
  std::cout << "RPC_FANOUT_CLIENT_OK slot=" << slot << " calls=" << client.receiver.completed.size()
            << " probe=" << (slot == 1) << '\n';
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc >= 3 && std::string_view(argv[1]) == "--server")
      return ProcessServer(std::string_view(argv[2]) == "dtls");
    if (argc >= 5 && std::string_view(argv[1]) == "--client") {
      const auto slot = std::stoul(argv[3]), port = std::stoul(argv[4]);
      Require(slot < 2 && port && port <= 65535, "bounded client parameters");
      return ProcessClient(static_cast<unsigned>(slot), static_cast<unsigned>(port),
                           std::string_view(argv[2]) == "dtls");
    }
    Native(argc >= 2 && std::string_view(argv[1]) == "dtls");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
