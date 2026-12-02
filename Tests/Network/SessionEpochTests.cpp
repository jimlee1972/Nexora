#include "Nexora/Network/DatagramTransport.h"

#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora::network;
namespace {
constexpr unsigned Hello = 1, Accept = 2, Reject = 3, Disconnect = 4, User = 5, Challenge = 6,
                   Confirm = 7;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::span<const std::byte> Bytes(std::string_view text) {
  return std::as_bytes(std::span(text.data(), text.size()));
}
class Tap final : public INetTransport {
public:
  explicit Tap(std::unique_ptr<INetTransport> transport) : transport_(std::move(transport)) {}
  bool Send(Packet packet) override {
    const auto kind = packet.payload.empty() ? 0U : std::to_integer<unsigned>(packet.payload[0]);
    if (kind < drops.size() && drops[kind] > 0) {
      --drops[kind];
      sent.push_back(packet);
      return true;
    }
    if (hold_users && kind == User) {
      held.push_back(packet);
      sent.push_back(packet);
      return true;
    }
    if (!transport_->Send(packet))
      return false;
    sent.push_back(std::move(packet));
    return true;
  }
  bool Poll(Packet &packet) override {
    if (!transport_->Poll(packet))
      return false;
    ++polled;
    return true;
  }
  void Advance(std::uint64_t time) override { transport_->Advance(time); }
  void Close() override { transport_->Close(); }
  bool IsOpen() const noexcept override { return transport_->IsOpen(); }
  void Replay(const Packet &packet) { Require(transport_->Send(packet), "replay admission"); }
  void Release() {
    for (const auto &packet : held)
      Replay(packet);
    held.clear();
  }
  Packet Last(unsigned kind) const {
    const auto at = std::find_if(sent.rbegin(), sent.rend(), [&](const auto &packet) {
      return !packet.payload.empty() && std::to_integer<unsigned>(packet.payload[0]) == kind;
    });
    Require(at != sent.rend(), "captured handshake stage");
    return *at;
  }
  std::vector<Packet> sent, held;
  std::array<unsigned, 8> drops{};
  std::size_t polled{};
  bool hold_users{};

private:
  std::unique_ptr<INetTransport> transport_;
};
TransportPair Pair(std::string_view backend) {
  if (backend == "portable")
    return CreateLoopbackTransportPair();
  auto provider = CreateNativeSocketProvider();
  Require(provider != nullptr, "native provider");
  auto a = provider->CreateDatagramSocket(), b = provider->CreateDatagramSocket();
  Require(a->Bind({"127.0.0.1", 0}) && b->Bind({"127.0.0.1", 0}), "native binding");
  const auto pa = *a->LocalEndpoint(), pb = *b->LocalEndpoint();
  if (backend == "dtls") {
    DtlsPskOptions options;
    options.identity = "epoch-test-peer";
    std::random_device entropy;
    for (auto &value : options.key)
      value = static_cast<std::byte>(entropy() & 255U);
    a = CreateDtlsDatagramSocket(std::move(a), pb, options);
    options.server = true;
    b = CreateDtlsDatagramSocket(std::move(b), pa, options);
    Require(a && b, "DTLS epoch channels");
  }
  return {CreateDatagramTransport(std::move(a), pb), CreateDatagramTransport(std::move(b), pa)};
}
struct Driver {
  Connection &client, &server;
  bool native{};
  std::uint64_t time{};
  void Step() {
    ++time;
    client.Tick(time);
    server.Tick(time);
    client.Tick(time);
    if (native)
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  template <class Predicate> void Until(Predicate predicate, const char *message) {
    for (int i = 0; i < 2000 && !predicate(); ++i)
      Step();
    Require(predicate(), message);
  }
  void Connect() {
    bool admitted = false;
    Until(
        [&] {
          if (!admitted)
            admitted = client.Connect();
          return admitted;
        },
        "connection admission");
    Until(
        [&] {
          return client.State() == ConnectionState::Connected &&
                 server.State() == ConnectionState::Connected;
        },
        "four-stage connection");
  }
  void Disconnect() {
    client.Disconnect();
    Until([&] { return server.State() == ConnectionState::Disconnected; },
          "disconnect current epoch");
  }
};
ConnectionOptions Options() {
  ConnectionOptions options;
  options.handshake_retry_milliseconds = 5;
  options.handshake_timeout_milliseconds = 500;
  // Even a constant deterministic salt must get unique non-wrapping library counter tags.
  options.entropy_source = [](std::span<std::byte> salt) {
    std::ranges::fill(salt, std::byte{19});
    return true;
  };
  return options;
}
void EpochIsolation(std::string_view backend) {
  auto pair = Pair(backend);
  Tap wc(std::move(pair.client)), ws(std::move(pair.server));
  Connection c(wc, {7, "epoch-build"}, false, Options()),
      s(ws, {7, "epoch-build"}, true, Options());
  Driver driver{c, s, backend != "portable", 0};
  driver.Connect();
  const auto old_hello = wc.Last(Hello), old_confirm = wc.Last(Confirm);
  const auto old_challenge = ws.Last(Challenge), old_accept = ws.Last(Accept);
  wc.hold_users = ws.hold_users = true;
  Require(c.Send(1, ChannelSemantics::UnreliableSequenced, Bytes("old-client")) &&
              s.Send(2, ChannelSemantics::Unreliable, Bytes("old-server")),
          "hold old application traffic");
  wc.hold_users = ws.hold_users = false;
  driver.Disconnect();
  const auto old_disconnect = wc.Last(Disconnect);
  auto old_reject = old_accept;
  old_reject.payload[0] = std::byte{Reject};
  old_reject.payload.push_back(static_cast<std::byte>(RejectReason::ProtocolMismatch));
  auto old_server_disconnect = old_accept;
  old_server_disconnect.payload[0] = std::byte{Disconnect};
  Require(c.Connect(), "begin fresh client epoch");
  const auto before = wc.polled;
  for (const auto &packet : {old_accept, old_challenge, old_reject, old_server_disconnect})
    ws.Replay(packet);
  ws.Replay({0, ChannelSemantics::ReliableOrdered, 0, {std::byte{Accept}}});
  for (int i = 0; i < 5; ++i) {
    // Drive wire only on the server: its Connection must not process the fresh Hello yet.
    ws.Advance(driver.time);
    ws.Advance(driver.time);
    c.Tick(driver.time);
    if (driver.native)
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  Require(wc.polled >= before + 5 && c.State() == ConnectionState::Connecting,
          "old/legacy accept challenge reject and disconnect cannot admit or reject a fresh epoch");
  driver.Until(
      [&] {
        return c.State() == ConnectionState::Connected && s.State() == ConnectionState::Connected;
      },
      "fresh epoch handshake");
  const auto fresh_hello = wc.Last(Hello), fresh_confirm = wc.Last(Confirm);
  Require(!std::equal(old_hello.payload.begin() + 2, old_hello.payload.begin() + 18,
                      fresh_hello.payload.begin() + 2),
          "fresh client nonce with deterministic entropy");
  Require(c.Send(3, ChannelSemantics::ReliableOrdered, Bytes("current-client")) &&
              s.Send(4, ChannelSemantics::ReliableOrdered, Bytes("current-server")),
          "current traffic queued");
  std::size_t size{};
  driver.Until([&] { return s.PeekPendingPayloadSize(size) && c.PeekPendingPayloadSize(size); },
               "current inboxes populated");
  const auto current_user = wc.Last(User);
  wc.Release();
  ws.Release();
  for (const auto &packet : {old_hello, old_confirm, old_disconnect, fresh_hello, fresh_confirm})
    wc.Replay(packet);
  for (const auto &packet : {old_accept, old_challenge, old_reject, old_server_disconnect})
    ws.Replay(packet);
  auto bad = current_user;
  bad.payload[1] = std::byte{1};
  wc.Replay(bad);
  bad = current_user;
  bad.payload[2] ^= std::byte{1};
  wc.Replay(bad);
  bad = current_user;
  bad.payload.resize(ConnectionWireHeaderSize - 1);
  wc.Replay(bad);
  for (int i = 0; i < 40; ++i)
    driver.Step();
  Require(c.State() == ConnectionState::Connected && s.State() == ConnectionState::Connected,
          "old controls preserve current connected state");
  Packet packet;
  Require(s.Poll(packet) && packet.sequence == 1 &&
              std::ranges::equal(packet.payload, Bytes("current-client")),
          "stale/duplicate handshakes preserve current server inbox and sequence");
  Require(!s.Poll(packet), "old client traffic and malformed session headers never publish");
  Require(c.Poll(packet) && packet.sequence == 1 &&
              std::ranges::equal(packet.payload, Bytes("current-server")),
          "current client inbox preserved");
  Require(!c.Poll(packet), "old server traffic never publishes");
  Require(c.Send(5, ChannelSemantics::UnreliableSequenced, Bytes("next")),
          "current session remains writable");
  bool received = false;
  driver.Until(
      [&] {
        if (!received)
          received = s.Poll(packet);
        return received;
      },
      "current sequence continues");
  Require(packet.sequence == 2 && std::ranges::equal(packet.payload, Bytes("next")),
          "old confirms do not reset active delivery counters");
  driver.Disconnect();
  wc.Replay(old_hello);
  wc.Replay(old_confirm);
  wc.Replay(old_disconnect);
  for (int i = 0; i < 20; ++i)
    driver.Step();
  Require(s.State() == ConnectionState::Connecting && !s.Poll(packet),
          "replayed old Hello/Confirm cannot resurrect a session");
  const auto replay_challenge = ws.Last(Challenge);
  Require(!std::equal(old_challenge.payload.begin() + 18, old_challenge.payload.begin() + 34,
                      replay_challenge.payload.begin() + 18),
          "replayed Hello requires a new server challenge");
  driver.time += 501;
  driver.Step();
  Require(s.State() == ConnectionState::Rejected && s.Rejection() == RejectReason::HandshakeTimeout,
          "unconfirmed candidate expires without replacing a session");
  Connection recreated_client(wc, {7, "epoch-build"}, false, Options());
  Connection recreated_server(ws, {7, "epoch-build"}, true, Options());
  Driver recreated{recreated_client, recreated_server, driver.native, driver.time};
  wc.Replay(old_hello);
  wc.Replay(old_confirm);
  for (int i = 0; i < 5; ++i)
    recreated.Step();
  Require(recreated_server.State() != ConnectionState::Connected,
          "new server object rejects old confirmation");
  recreated.Connect();
  const auto recreated_hello = wc.Last(Hello);
  Require(!std::equal(old_hello.payload.begin() + 2, old_hello.payload.begin() + 18,
                      recreated_hello.payload.begin() + 2),
          "recreated client object does not reset nonce counter");
}
void StrictDeadlines() {
  auto pair = Pair("portable");
  Tap wc(std::move(pair.client)), ws(std::move(pair.server));
  wc.drops[Confirm] = 10000;
  auto server_options = Options();
  server_options.handshake_timeout_milliseconds = 20;
  Connection c(wc, {1, "deadline-build"}, false, Options());
  Connection s(ws, {1, "deadline-build"}, true, server_options);
  Driver driver{c, s, false, 0};
  Require(c.Connect(), "candidate expiry request");
  driver.Until(
      [&] {
        return !wc.sent.empty() && std::to_integer<unsigned>(wc.sent.back().payload[0]) == Confirm;
      },
      "client generated confirmation");
  const auto confirmation = wc.Last(Confirm);
  wc.Replay(confirmation);
  s.Tick(driver.time + 21);
  Require(s.State() == ConnectionState::Rejected && s.Rejection() == RejectReason::HandshakeTimeout,
          "late queued confirmation cannot revive an expired challenge");
  auto accept_pair = Pair("portable");
  Tap ac(std::move(accept_pair.client)), as(std::move(accept_pair.server));
  as.drops[Accept] = 10000;
  auto client_options = Options();
  client_options.handshake_timeout_milliseconds = 20;
  Connection client(ac, {1, "deadline-build"}, false, client_options);
  Connection server(as, {1, "deadline-build"}, true, Options());
  Driver late{client, server, false, 0};
  Require(client.Connect(), "late accept request");
  late.Until([&] { return server.State() == ConnectionState::Connected; },
             "server confirmed before late accept");
  as.Replay(as.Last(Accept));
  client.Tick(late.time + 21);
  Require(client.State() == ConnectionState::Rejected &&
              client.Rejection() == RejectReason::HandshakeTimeout,
          "late queued accept cannot revive an expired client attempt");
}
void RetryAndEntropy() {
  auto pair = Pair("portable");
  Tap wc(std::move(pair.client)), ws(std::move(pair.server));
  wc.drops[Hello] = wc.drops[Confirm] = ws.drops[Challenge] = ws.drops[Accept] = 1;
  Connection c(wc, {1, "retry-build"}, false, Options()),
      s(ws, {1, "retry-build"}, true, Options());
  Driver driver{c, s, false, 0};
  driver.Connect();
  Require(wc.drops[Hello] == 0 && wc.drops[Confirm] == 0 && ws.drops[Challenge] == 0 &&
              ws.drops[Accept] == 0,
          "all handshake stages exercise loss recovery");
  auto missing = Options();
  missing.entropy_source = [](std::span<std::byte>) { return false; };
  auto unavailable_pair = Pair("portable");
  Tap missing_client(std::move(unavailable_pair.client)),
      missing_server(std::move(unavailable_pair.server));
  Connection unavailable(missing_client, {1, "build"}, false, missing);
  Require(!unavailable.Connect() && unavailable.State() == ConnectionState::Disconnected &&
              missing_client.sent.empty(),
          "client entropy failure is transactional");
  Connection client(missing_client, {1, "build"}, false, Options()),
      server(missing_server, {1, "build"}, true, missing);
  Driver failed{client, server, false, 0};
  Require(client.Connect(), "server entropy rejection request");
  failed.Until([&] { return client.State() == ConnectionState::Rejected; },
               "server entropy failure rejected");
  Require(client.Rejection() == RejectReason::SessionUnavailable, "entropy failure reason");
  auto exception_options = Options();
  exception_options.entropy_source = [](std::span<std::byte>) -> bool {
    throw std::runtime_error("entropy unavailable");
  };
  Connection exception_client(missing_client, {1, "build"}, false, exception_options);
  const auto sent_before = missing_client.sent.size();
  Require(!exception_client.Connect() &&
              exception_client.State() == ConnectionState::Disconnected &&
              missing_client.sent.size() == sent_before,
          "entropy exceptions never use fallback nonces");
  auto version_pair = Pair("portable");
  Tap version_client(std::move(version_pair.client)),
      version_server(std::move(version_pair.server));
  version_client.drops[Hello] = 1;
  Connection vc(version_client, {1, "build"}, false, Options()),
      vs(version_server, {1, "build"}, true, Options());
  Driver version_driver{vc, vs, false, 0};
  Require(vc.Connect(), "wire version request");
  auto incompatible = version_client.Last(Hello);
  incompatible.payload[1] = std::byte{1};
  version_client.Replay(incompatible);
  version_driver.Until([&] { return vc.State() == ConnectionState::Rejected; },
                       "wire version mismatch rejection");
  Require(vc.Rejection() == RejectReason::WireVersionMismatch, "wire mismatch has explicit reason");
  auto timeout_pair = Pair("portable");
  Tap blocked(std::move(timeout_pair.client)), idle(std::move(timeout_pair.server));
  blocked.drops[Hello] = 10000;
  auto deadlines = Options();
  deadlines.handshake_timeout_milliseconds = 20;
  Connection timeout(blocked, {1, "build"}, false, deadlines),
      other(idle, {1, "build"}, true, deadlines);
  Driver expiry{timeout, other, false, 0};
  Require(timeout.Connect(), "lost hello admitted");
  expiry.Until([&] { return timeout.State() == ConnectionState::Rejected; },
               "client handshake deadline");
  Require(timeout.Rejection() == RejectReason::HandshakeTimeout &&
              other.State() != ConnectionState::Connected,
          "lost handshake cannot hang or admit a session");
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view backend = argc > 1 ? argv[1] : "portable";
    if (backend == "dtls" && !DtlsBackendAvailable())
      return 77;
    EpochIsolation(backend);
    if (backend == "portable") {
      RetryAndEntropy();
      StrictDeadlines();
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
