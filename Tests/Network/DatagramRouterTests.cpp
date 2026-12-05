#include "Nexora/Network/DatagramRouter.h"
#include "Nexora/Network/DatagramTransport.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora::network;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
template <class Step, class Done> void Until(Step step, Done done, const char *message) {
  const auto start = Now();
  while (!done()) {
    Require(Now() - start < 8000, message);
    step();
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
}
struct Trace final {
  bool open{true}, ready{true}, block{}, close_on_poll{};
  std::optional<SocketEndpoint> local{SocketEndpoint{"127.0.0.1", 3000}};
  std::deque<SocketDatagram> incoming;
  std::vector<SocketDatagram> sent;
  std::size_t polls{}, advances{}, physical_closes{};
  std::uint64_t time{};
};
class Model final : public IDatagramSocket {
public:
  explicit Model(std::shared_ptr<Trace> trace) : t_(std::move(trace)) {}
  ~Model() override { Close(); }
  bool Bind(const SocketEndpoint &) override { return false; }
  bool SendTo(const SocketEndpoint &peer, std::span<const std::byte> bytes) override {
    if (!t_->open || t_->block)
      return false;
    t_->sent.push_back({peer, {bytes.begin(), bytes.end()}});
    return true;
  }
  bool Poll(SocketDatagram &packet) override {
    ++t_->polls;
    if (t_->close_on_poll) {
      Close();
      return false;
    }
    if (!t_->open || t_->incoming.empty())
      return false;
    packet = std::move(t_->incoming.front());
    t_->incoming.pop_front();
    return true;
  }
  void Close() override {
    if (t_->open)
      ++t_->physical_closes;
    t_->open = false;
  }
  bool IsOpen() const noexcept override { return t_->open; }
  bool IsReady() const noexcept override { return t_->open && t_->ready; }
  std::optional<SocketEndpoint> LocalEndpoint() const override {
    return t_->open ? t_->local : std::nullopt;
  }
  void Advance(std::uint64_t time) override {
    ++t_->advances;
    t_->time = time;
  }

private:
  std::shared_ptr<Trace> t_;
};
void Portable() {
  auto platform = CreateNativeSocketProvider(); // Own numeric-normalization platform lifetime.
  Require(platform != nullptr, "native platform initialization");
  const SocketEndpoint a{"127.0.0.1", 4001}, b{"127.0.0.1", 4002};
  auto trace = std::make_shared<Trace>();
  DatagramRouterOptions options;
  options.max_peers = 2;
  options.max_packets_per_peer = 2;
  options.max_queued_packets = 3;
  options.max_queued_bytes = 6;
  options.max_datagram_bytes = 4;
  options.max_datagrams_per_pump = 2;
  auto router = CreateDatagramRouter(std::make_unique<Model>(trace), options);
  Require(router && router->LocalEndpoint() == trace->local, "one owning bound port");
  for (const auto &peer : std::array<SocketEndpoint, 6>{{{"localhost", 4},
                                                         {"127.0.0.1", 0},
                                                         {"::1", 4},
                                                         {"0.0.0.0", 4},
                                                         {"::", 4},
                                                         {std::string(46, '1'), 4}}})
    Require(!router->OpenPeer(peer), "invalid peer admission");
  auto pa = router->OpenPeer(a), pb = router->OpenPeer(b);
  Require(pa && pb && !router->OpenPeer(a) && !router->OpenPeer({"127.0.0.1", 4003}),
          "duplicate/peer capacity");
  Require(pa->LocalEndpoint() == pb->LocalEndpoint() && !pa->Bind(a),
          "children share parent port and cannot rebind");
  pa->Advance(1000);
  pb->Advance(1000);
  Require(trace->advances == 0 && trace->polls == 0, "child advance never pumps physical socket");
  trace->incoming = {
      {{"127.0.0.1", 4999}, {}},         {{"localhost", 4}, {}}, {a, std::vector<std::byte>(5)},
      {a, {std::byte{1}, std::byte{2}}}, {b, {std::byte{3}}},    {b, {}}};
  Require(router->Pump(100) == 2 && trace->polls == 2 && router->Statistics().peers == 2,
          "unknown and invalid packets consume bounded pump budget without admission");
  auto stats = router->Statistics();
  Require(stats.unknown_peer_drops == 1 && stats.invalid_peer_drops == 1 && !stats.queued_packets,
          "unknown/invalid drop accounting");
  Require(router->Pump(90) == 2 && trace->time == 100 && router->Statistics().oversized_drops == 1,
          "monotonic time and oversized peer packet drop");
  Require(router->Pump(101) == 2 && router->Statistics().queued_packets == 3 &&
              router->Statistics().queued_bytes == 3,
          "global packet count includes empty datagrams");
  SocketDatagram received{{"unchanged", 7}, {std::byte{9}}};
  trace->incoming.push_back({a, {std::byte{4}}});
  Require(router->Pump(102) == 1 && router->Statistics().full_queue_drops == 1,
          "global packet capacity drops new input");
  Require(pa->Poll(received) && received.peer == a &&
              received.bytes == std::vector<std::byte>{std::byte{1}, std::byte{2}},
          "per-peer FIFO data ownership");
  trace->incoming.push_back({b, {}});
  Require(router->Pump(103) == 1 && router->Statistics().full_queue_drops == 2,
          "per-peer quota holds while global capacity exists");
  trace->incoming.push_back({a, std::vector<std::byte>(4, std::byte{4})});
  Require(router->Pump(104) == 1 && router->Statistics().queued_bytes == 5, "own queued bytes");
  Require(pb->Poll(received) && received.bytes == std::vector<std::byte>{std::byte{3}},
          "sibling FIFO isolation");
  trace->incoming.push_back({b, std::vector<std::byte>(3)});
  Require(router->Pump(105) == 1 && router->Statistics().full_queue_drops == 3 &&
              router->Statistics().queued_bytes == 4,
          "aggregate byte limit rejects oversized aggregate without changing old queues");
  Require(pa->Poll(received) && received.bytes.size() == 4, "byte quota releases on poll");
  trace->incoming.push_back({a, std::vector<std::byte>(4)});
  trace->incoming.push_back({b, std::vector<std::byte>(2)});
  Require(router->Pump(106) == 2 && router->Statistics().queued_bytes == 6 &&
              router->Statistics().queued_packets == 3,
          "exact byte and packet limits admitted");
  Require(router->RemovePeer(a) && !pa->IsOpen() && !pa->LocalEndpoint() && !pa->SendTo(a, {}) &&
              router->Statistics().queued_bytes == 2 && router->Statistics().queued_packets == 2,
          "remove releases only peer queues and invalidates old child");
  auto replacement = router->OpenPeer(a);
  Require(replacement != nullptr && !router->RemovePeer({"localhost", 1}),
          "re-admit endpoint explicitly");
  pa->Close();
  pa.reset();
  Require(router->Statistics().peers == 2 && replacement->IsOpen(),
          "old child cannot remove replacement");
  trace->incoming.push_back({a, {std::byte{8}}});
  Require(router->Pump(107) == 1 && replacement->Poll(received) &&
              received.bytes == std::vector<std::byte>{std::byte{8}},
          "new child receives new queued data");
  Require(!replacement->SendTo(b, {}) && !replacement->SendTo(a, std::vector<std::byte>(5)) &&
              trace->sent.empty(),
          "child cannot target sibling or exceed MTU");
  trace->block = true;
  Require(!replacement->SendTo(a, {}), "physical send backpressure propagated");
  trace->block = false;
  Require(replacement->SendTo(a, {}) && replacement->SendTo(a, std::vector<std::byte>(4)) &&
              trace->sent.size() == 2,
          "empty and exact maximum sends retain fixed peer");
  SocketDatagram reserved{a, {std::byte{42}}};
  reserved.bytes.reserve(4096);
  trace->incoming.push_back(std::move(reserved));
  Require(router->Pump(108) == 1 && replacement->Poll(received) &&
              received.bytes == std::vector<std::byte>{std::byte{42}} &&
              received.bytes.capacity() <= options.max_datagram_bytes,
          "queue ownership does not retain oversized provider reserve capacity");
  trace->ready = false;
  Require(!replacement->IsReady() && !replacement->SendTo(a, {}) && router->Pump(108) == 0,
          "physical readiness forwarded without reading");
  trace->ready = true;
  const auto previous = received;
  Require(!replacement->Poll(received) && received.peer == previous.peer &&
              received.bytes == previous.bytes,
          "empty poll leaves caller-owned result unchanged");
  router.reset();
  Require(!trace->open && trace->physical_closes == 1 && !replacement->IsOpen() && !pb->IsOpen() &&
              !pb->Poll(received) && received.bytes == previous.bytes,
          "parent destruction closes OS lifetime and all children, output remains owning");
  auto v6trace = std::make_shared<Trace>();
  v6trace->local = SocketEndpoint{"::1", 3000};
  router = CreateDatagramRouter(std::make_unique<Model>(v6trace));
  auto v6 = router->OpenPeer({"0:0:0:0:0:0:0:1", 4000});
  Require(v6 && !router->OpenPeer({"::1", 4000}) && !router->OpenPeer(a),
          "canonical IPv6 duplicate/family admission");
  Require(v6->SendTo({"::1", 4000}, {}) && v6trace->sent.back().peer.host == "::1",
          "canonical IPv6 send");
  v6trace->incoming.push_back({{"::1", 4000}, {std::byte{1}}});
  Require(router->Pump(1) == 1 && router->Statistics().queued_packets == 1,
          "queued prior to physical failure");
  v6trace->close_on_poll = true;
  Require(router->Pump(2) == 0 && !v6->IsOpen() && router->Statistics().queued_packets == 0 &&
              router->Statistics().peers == 0,
          "physical closure during pump releases every queue");
  auto Reject = [&](DatagramRouterOptions invalid) {
    auto t = std::make_shared<Trace>();
    // Function parameter destruction may wait until the caller's full expression ends.
    const auto rejected = CreateDatagramRouter(std::make_unique<Model>(t), invalid);
    Require(!rejected && !t->open && t->physical_closes == 1,
            "invalid options consume socket ownership without exposing half-state");
  };
  for (unsigned field = 0; field < 6; ++field)
    for (bool over : {false, true}) {
      DatagramRouterOptions invalid;
      switch (field) {
      case 0:
        invalid.max_peers = over ? 257 : 0;
        break;
      case 1:
        invalid.max_packets_per_peer = over ? 4097 : 0;
        break;
      case 2:
        invalid.max_queued_packets = over ? 16385 : 0;
        break;
      case 3:
        invalid.max_queued_bytes = over ? 16 * 1024 * 1024 + 1 : 0;
        break;
      case 4:
        invalid.max_datagram_bytes = over ? 65508 : 0;
        break;
      case 5:
        invalid.max_datagrams_per_pump = over ? 4097 : 0;
        break;
      }
      Reject(invalid);
    }
  for (unsigned field = 0; field < 4; ++field) {
    auto t = std::make_shared<Trace>();
    if (field == 0)
      t->open = false;
    if (field == 1)
      t->ready = false;
    if (field == 2)
      t->local.reset();
    if (field == 3)
      t->local->port = 0;
    Require(!CreateDatagramRouter(std::make_unique<Model>(t)), "invalid physical socket refuses");
  }
  Require(!CreateDatagramRouter({}), "null socket refuses");
  DatagramRouterOptions maximum{256, 4096, 16384, 16 * 1024 * 1024, 65507, 4096};
  auto maxtrace = std::make_shared<Trace>();
  auto maxrouter = CreateDatagramRouter(std::make_unique<Model>(maxtrace), maximum);
  Require(maxrouter != nullptr, "exact hard option boundaries accepted");
  std::vector<std::unique_ptr<IDatagramSocket>> children;
  for (unsigned i = 0; i < 256; ++i) {
    auto child = maxrouter->OpenPeer({"127.0.0.1", static_cast<std::uint16_t>(5000 + i)});
    Require(child != nullptr, "exact256 explicitly admitted peers");
    children.push_back(std::move(child));
  }
  Require(!maxrouter->OpenPeer({"127.0.0.1", 6000}) && maxrouter->Statistics().peers == 256 &&
              children[0]->SendTo({"127.0.0.1", 5000}, std::vector<std::byte>(65507)),
          "hard peer and native payload boundary");
  children.clear();
  Require(maxrouter->Statistics().peers == 0 && maxrouter->IsOpen(),
          "child destructors release admission capacity");
  std::cout << "DATAGRAM_ROUTER_MODEL admission=1 budgets=1 empty_quota=1 bytes=1 fifo=1 "
               "ownership=1 reuse=1 send=1 closure=1 ipv6=1\n";
}

std::unique_ptr<IDatagramSocket> Bound(const std::string &host) {
  auto provider = CreateNativeSocketProvider();
  Require(provider != nullptr, "native provider");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && socket->Bind({host, 0}) && socket->LocalEndpoint(),
          "actual ephemeral native bind");
  return socket;
}
DtlsPskOptions Key(unsigned index, bool server, const std::string &hex = {}) {
  DtlsPskOptions result;
  result.identity = "router-client-" + std::to_string(index);
  result.server = server;
  if (hex.empty()) {
    std::random_device entropy;
    for (auto &v : result.key)
      v = static_cast<std::byte>(entropy() & 255U);
  } else {
    Require(
        hex.size() == 64 &&
            std::all_of(hex.begin(), hex.end(),
                        [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }),
        "invalid process key encoding");
    for (std::size_t i = 0; i < result.key.size(); ++i)
      result.key[i] = static_cast<std::byte>(std::stoul(hex.substr(i * 2, 2), nullptr, 16));
  }
  return result;
}
std::vector<std::byte> Payload(unsigned index) {
  return std::vector<std::byte>(MaximumDatagramPacketPayload - ConnectionWireHeaderSize,
                                static_cast<std::byte>(17 + index));
}
void Native() {
  Require(DtlsBackendAvailable(), "actual authenticated backend required");
  unsigned groups = 0;
  for (const auto &host : std::array<std::string, 2>{"127.0.0.1", "::1"})
    for (bool secure : {false, true}) {
      auto socket = Bound(host);
      const auto local = *socket->LocalEndpoint();
      DatagramRouterOptions options;
      options.max_peers = 3;
      options.max_datagrams_per_pump = 2;
      auto router = CreateDatagramRouter(std::move(socket), options);
      Require(router != nullptr, "one actual native router socket");
      std::array<std::unique_ptr<INetTransport>, 3> clients, servers;
      std::array<std::unique_ptr<Connection>, 3> c, s;
      std::array<SocketEndpoint, 3> peers;
      for (unsigned i = 0; i < 3; ++i) {
        auto raw = Bound(host);
        peers[i] = *raw->LocalEndpoint();
        auto route = router->OpenPeer(peers[i]);
        Require(route && route->LocalEndpoint() == local,
                "three peers share exactly one server port");
        if (secure) {
          auto key = Key(i, false);
          raw = CreateDtlsDatagramSocket(std::move(raw), local, key);
          key.server = true;
          route = CreateDtlsDatagramSocket(std::move(route), peers[i], key);
          Require(raw && route, "independent actual DTLS contexts through routed peers");
        }
        clients[i] = CreateDatagramTransport(std::move(raw), local);
        servers[i] = CreateDatagramTransport(std::move(route), peers[i]);
        Require(clients[i] && servers[i], "actual client/server transport");
        c[i] =
            std::make_unique<Connection>(*clients[i], ProtocolIdentity{7, "router-build"}, false);
        s[i] = std::make_unique<Connection>(*servers[i], ProtocolIdentity{7, "router-build"}, true);
        Require(c[i]->Connect(), "three actual client admissions");
      }
      auto attacker = Bound(host);
      Require(attacker->SendTo(local, std::array{std::byte{99}}), "unknown peer native input");
      auto Step = [&] {
        const auto now = Now();
        for (auto &client : c)
          if (client)
            client->Tick(now);
        Require(router->Pump(now) <= 2, "actual receive budget per explicit root pump");
        for (auto &server : s)
          if (server)
            server->Tick(now);
        for (auto &client : c)
          if (client)
            client->Tick(now);
      };
      Until(
          Step,
          [&] {
            return std::all_of(
                       c.begin(), c.end(),
                       [](const auto &p) { return p->State() == ConnectionState::Connected; }) &&
                   std::all_of(
                       s.begin(), s.end(),
                       [](const auto &p) { return p->State() == ConnectionState::Connected; }) &&
                   router->Statistics().unknown_peer_drops > 0;
          },
          "native shared-port handshakes");
      std::array<unsigned, 3> echoes{};
      for (unsigned i = 0; i < 3; ++i)
        Require(c[i]->Send(static_cast<std::uint8_t>(3 + i), ChannelSemantics::ReliableOrdered,
                           Payload(i)),
                "three isolated maximum payloads");
      Until(
          [&] {
            Step();
            for (unsigned i = 0; i < 3; ++i) {
              Packet p;
              while (s[i]->Poll(p)) {
                Require(p.payload == Payload(i) && p.channel == static_cast<std::uint8_t>(3 + i),
                        "no cross-peer delivery/decryption");
                Require(s[i]->Send(p.channel, ChannelSemantics::ReliableOrdered, p.payload),
                        "per-peer echo");
              }
              while (c[i]->Poll(p)) {
                Require(p.payload == Payload(i) && p.channel == static_cast<std::uint8_t>(3 + i),
                        "actual echo remains isolated");
                ++echoes[i];
              }
            }
          },
          [&] { return echoes == std::array<unsigned, 3>{1, 1, 1}; },
          "three actual reliable echoes");
      s[0].reset();
      servers[0].reset();
      Require(router->IsOpen() && router->Statistics().peers == 2 && servers[1]->IsOpen() &&
                  servers[2]->IsOpen(),
              "closing one authenticated peer leaves siblings and native port alive");
      c[0].reset();
      clients[0].reset();
      for (unsigned i = 1; i < 3; ++i)
        Require(c[i]->Send(static_cast<std::uint8_t>(3 + i), ChannelSemantics::ReliableOrdered,
                           Payload(i)),
                "siblings continue after removal");
      std::array<bool, 3> continued{true, false, false};
      Until(
          [&] {
            Step();
            for (unsigned i = 1; i < 3; ++i) {
              Packet p;
              if (s[i]->Poll(p)) {
                Require(p.payload == Payload(i), "sibling continuation payload");
                continued[i] = true;
              }
            }
          },
          [&] { return std::all_of(continued.begin(), continued.end(), [](bool v) { return v; }); },
          "siblings retain live channel state");
      Require(router->Statistics().full_queue_drops == 0 &&
                  router->Statistics().oversized_drops == 0,
              "valid native corpus fits configured MTU and queue bounds");
      router->Close();
      for (unsigned i = 1; i < 3; ++i) {
        s[i]->Tick(Now());
        Require(!servers[i]->IsOpen() && s[i]->State() == ConnectionState::Disconnected,
                "parent closure propagates through DTLS/transport/Connection");
      }
      ++groups;
    }
  std::cout << "DATAGRAM_ROUTER_NATIVE groups=" << groups
            << " peers=12 udp=1 dtls=1 ipv6=1 one_port=1 unknown=1 sibling=1 parent_close=1\n";
}

int ProcessHost(bool secure) {
  auto raw = Bound("127.0.0.1");
  const auto local = *raw->LocalEndpoint();
  std::cout << local.port << std::endl;
  auto router = CreateDatagramRouter(std::move(raw));
  std::array<std::unique_ptr<INetTransport>, 3> transports;
  std::array<std::unique_ptr<Connection>, 3> connections;
  std::array<bool, 3> connected{}, sent{}, complete{};
  for (unsigned i = 0; i < 3; ++i) {
    unsigned port{};
    std::string hex;
    Require(bool(std::cin >> port >> hex) && port > 0 && port <= 65535,
            "invalid process endpoint input");
    SocketEndpoint peer{"127.0.0.1", static_cast<std::uint16_t>(port)};
    auto socket = router->OpenPeer(peer);
    Require(socket && socket->LocalEndpoint() == local, "process shared server port");
    if (secure)
      socket = CreateDtlsDatagramSocket(std::move(socket), peer, Key(i, true, hex));
    Require(socket != nullptr, "process peer socket");
    transports[i] = CreateDatagramTransport(std::move(socket), peer);
    Require(transports[i] != nullptr, "process peer transport");
    connections[i] =
        std::make_unique<Connection>(*transports[i], ProtocolIdentity{7, "router-build"}, true);
  }
  Until(
      [&] {
        const auto now = Now();
        router->Pump(now);
        for (unsigned i = 0; i < 3; ++i) {
          auto &connection = *connections[i];
          connection.Tick(now);
          connected[i] = connected[i] || connection.State() == ConnectionState::Connected;
          Packet packet;
          while (connection.Poll(packet)) {
            Require(packet.payload == Payload(i) &&
                        packet.channel == static_cast<std::uint8_t>(3 + i),
                    "process routing isolation");
            Require(
                connection.Send(packet.channel, ChannelSemantics::ReliableOrdered, packet.payload),
                "process echo admission");
            sent[i] = true;
          }
          if (connected[i] && sent[i] && connection.State() == ConnectionState::Disconnected)
            complete[i] = true;
        }
      },
      [&] { return std::all_of(complete.begin(), complete.end(), [](bool v) { return v; }); },
      "three independent process handshakes/echo/disconnects");
  std::cout << "ROUTER_PROCESS_HOST peers=3 one_port=1 secure=" << secure << "\nOK" << std::endl;
  return 0;
}
int ProcessClient(unsigned index, bool secure) {
  Require(index < 3, "invalid client index");
  auto socket = Bound("127.0.0.1");
  std::cout << socket->LocalEndpoint()->port << std::endl;
  unsigned port{};
  std::string hex;
  Require(bool(std::cin >> port >> hex) && port > 0 && port <= 65535, "invalid process host input");
  SocketEndpoint peer{"127.0.0.1", static_cast<std::uint16_t>(port)};
  if (secure)
    socket = CreateDtlsDatagramSocket(std::move(socket), peer, Key(index, false, hex));
  Require(socket != nullptr, "process client socket");
  auto transport = CreateDatagramTransport(std::move(socket), peer);
  Require(transport != nullptr, "process client transport");
  Connection connection(*transport, {7, "router-build"}, false);
  Require(connection.Connect(), "process connect");
  bool sent = false, complete = false;
  Until(
      [&] {
        connection.Tick(Now());
        if (!sent && connection.State() == ConnectionState::Connected) {
          Require(connection.Send(static_cast<std::uint8_t>(3 + index),
                                  ChannelSemantics::ReliableOrdered, Payload(index)),
                  "process send");
          sent = true;
        }
        Packet packet;
        while (connection.Poll(packet)) {
          Require(packet.payload == Payload(index) &&
                      packet.channel == static_cast<std::uint8_t>(3 + index),
                  "process maximum echo");
          connection.Disconnect();
          connection.Tick(Now());
          complete = true;
        }
      },
      [&] { return complete; }, "process isolated echo");
  std::cout << "OK" << std::endl;
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string mode = argc > 1 ? argv[1] : "--model";
    const bool process = mode == "--host" || mode == "--client";
    const bool secure = process && argc > 2 && std::string_view(argv[2]) == "dtls";
    if ((mode == "--native" || secure) && !DtlsBackendAvailable())
      return 77;
    if (mode == "--native")
      Native();
    else if (mode == "--host" && argc == 3)
      return ProcessHost(secure);
    else if (mode == "--client" && argc == 4)
      return ProcessClient(static_cast<unsigned>(std::stoul(argv[3])), secure);
    else if (mode == "--model")
      Portable();
    else
      throw std::runtime_error("invalid router test mode");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
