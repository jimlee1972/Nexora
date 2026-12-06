#include "RpcAdmissionTestData.h"
#include <iostream>
#include <random>
#include <string>
#include <string_view>
using namespace rpc_admission_test;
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
    p.identity = "generated-replication";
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
  std::unique_ptr<INetTransport> transport;
  LossSocket *wire;
  Connection connection;
  ReliableMessageChannel channel;
  RpcDispatchStream calls;
  bool server;
  unsigned stage{}, received{}, sent{};
  unsigned rate_limited{};
  bool ready{}, ready_sent{}, release{}, released{}, done_sent{}, peer_done{}, pressure{},
      held_barrier{}, epoch_ready_sent{}, peer_epoch_ready{};
  std::optional<ReliableMessage> pending;
  std::vector<ReliableMessage> deferred;
  std::optional<Packet> packet;
  std::optional<RpcCall> applying;
  std::vector<RpcCall> completed;
  std::optional<ReliableMessage> old_data;
  std::uint64_t release_at{};
  Host(std::unique_ptr<INetTransport> t, LossSocket *w, bool s)
      : transport(std::move(t)), wire(w),
        connection(*transport, {1, "generated-replication-native"}, s), channel(connection),
        calls(channel, s ? RpcRole::Server : RpcRole::Client, Methods(), Options(), Rules()),
        server(s) {
    completed.reserve(4);
    deferred.reserve(2);
    if (!s)
      Require(connection.Connect(), "event client proposal");
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Message(const ReliableMessage &m) {
    if (server && stage == 0 && received == 0 && m.bytes.size() >= 4 &&
        m.bytes[0] == std::byte{'N'} && m.bytes[2] == std::byte{'E'}) {
      const auto before = State(calls);
      Require(calls.Consume(m) == RpcConsumeResult::OwnershipDenied && State(calls) == before,
              "actual network RPC waits for trusted host ownership admission");
    }
    const auto before_budget = Budget(calls);
    const auto before_state = State(calls);
    const auto result = calls.Consume(m, true);
    if (result == RpcConsumeResult::RateLimited) {
      Require(Budget(calls) == before_budget && State(calls) == before_state,
              "rate refusal retains whole input/quota/state");
      ++rate_limited;
      return false;
    }
    if (result == RpcConsumeResult::Backpressure)
      return false;
    if (result == RpcConsumeResult::Acknowledged ||
        result == RpcConsumeResult::IgnoredAcknowledgement)
      return true;
    if (stage == 2 && m.epoch == 1) {
      Require(result == RpcConsumeResult::EpochMismatch, "delayed old complete event rejected");
      return true;
    }
    Require(result == RpcConsumeResult::CallReady, "actual typed native event ready");
    if (m.epoch == 1 && !old_data)
      old_data = m;
    Require(!applying, "single application obligation remains exclusive");
    applying = calls.TakeCall();
    const auto expected = ReferenceCall((stage == 0 ? 1U : 3U) + (received % 2), calls.Epoch(),
                                        received % 2 == 0 ? 50000 : 0, !server);
    Require(applying && *applying == expected,
            "independent full native entity/epoch/ID/known/opaque payload");
    ValidateGeneratedCall(*applying, !server, calls);
    ++received;
    if (received == 1) {
      Require(calls.LastCommitted() == 0 && calls.PendingCommit() == 1 && !calls.TakeCall(),
              "taking native event is not application commit");
      held_barrier = true;
    }
    return true;
  }
  bool Route(const Packet &p) {
    if (p.channel == 9) {
      Require(p.payload.size() == 1, "bounded native event control");
      const auto value = std::to_integer<unsigned>(p.payload[0]);
      if (value == 1)
        ready = true;
      else if (value == 2)
        release = true;
      else if (value == 3 && stage < 2)
        peer_done = true;
      else if (value == 4)
        peer_epoch_ready = true;
      else if (value == 5 && stage == 2)
        peer_done = true;
      else
        Require(false, "event control identity");
      return true;
    }
    const auto r = channel.Consume(p);
    if (r == MessageConsumeResult::Backpressure)
      return false;
    Require(r == MessageConsumeResult::Accepted || r == MessageConsumeResult::Complete ||
                r == MessageConsumeResult::Ignored || r == MessageConsumeResult::StaleEpoch,
            "actual reliable event fragment route");
    return true;
  }
  void Apply() {
    if (!applying || (stage == 0 && !(released && release)))
      return;
    const auto result = calls.Commit(applying->epoch, applying->id);
    if (result == EntityEventCommitResult::Backpressure)
      return;
    Require(result == EntityEventCommitResult::Accepted,
            "actual explicit native application commit");
    completed.push_back(std::move(*applying));
    applying.reset();
  }
  // Drain ACKs independently while retaining older rate-limited complete Data in order.
  // These peers send only two Data calls per epoch, so one pending+two deferred slots suffice.
  void DrainReady() {
    while (auto message = channel.TakeReady()) {
      if (message->bytes.size() >= 4 && message->bytes[0] == std::byte{'N'} &&
          message->bytes[1] == std::byte{'R'} && message->bytes[2] == std::byte{'C'} &&
          message->bytes[3] == std::byte{'1'}) {
        Require(Message(*message), "quota-free ACK while complete Data is retained");
      } else {
        Require(deferred.size() < 2, "bounded retained complete RPC Data");
        deferred.push_back(std::move(*message));
      }
    }
    Apply();
    if (pending) {
      if (!Message(*pending))
        return;
      pending.reset();
      Apply();
    }
    while (!deferred.empty()) {
      auto message = std::move(deferred.front());
      deferred.erase(deferred.begin());
      if (!Message(message)) {
        pending = std::move(message);
        return;
      }
      Apply();
    }
  }
  void Step(std::uint64_t now) {
    connection.Tick(now);
    if (connection.State() != ConnectionState::Connected)
      return;
    wire->loss = true;
    Require(calls.AdvanceAdmissionClock(now), "explicit caller admission clock");
    Require(channel.Advance(now), "event native clock");
    const auto queued = channel.QueuedMessages();
    const auto count = channel.PumpSends();
    pressure = pressure || (queued && count < 32 && channel.QueuedMessages());
    if (!ready_sent)
      ready_sent = Control(1);
    // Independent peers first fill two TX obligations and take their first event without ACK.
    if (ready && sent < 2) {
      for (; sent < 2; ++sent) {
        const auto e = Call(sent + 1, 1, sent == 0 ? 50000 : 0, server, calls);
        Require(calls.Submit(e) == RpcSubmitResult::Accepted,
                "two large/empty application calls admitted");
      }
      const auto blocked = Call(3, 1, 4, server, calls);
      Require(calls.Submit(blocked) == RpcSubmitResult::Backpressure,
              "native source slots held before commit");
    }
    if (applying && received == 1 && !release_at)
      release_at = now + 50;
    if (release_at && now >= release_at && !released) {
      Require(calls.PendingCalls() == 2 && calls.LastAcknowledged() == 0 &&
                  calls.PendingCommit() == 1,
              "no remote source released while application commit paused");
      released = Control(2);
    }
    // Both peers explicitly announce readiness to commit, independent of fragment completion.
    if (released && release)
      Apply();
    DrainReady();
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
    Apply();
    DrainReady();
    channel.PumpSends();
    if (stage == 0 && received == 2 && completed.size() == 2 && !calls.PendingCalls()) {
      Require(calls.LastAcknowledged() == 2 && calls.LastCommitted() == 2 && held_barrier,
              "all first-epoch application acknowledgements");
      stage = 1;
    }
    // Epoch changes use an explicit host barrier over the separate control stream below.
    if (stage == 1 && !done_sent)
      done_sent = Control(3);
  }
  bool FirstDone() const { return stage == 1 && done_sent && peer_done; }
  void NextEpoch() {
    Require(FirstDone() && old_data && calls.Reset(2), "strict native coordinated epoch barrier");
    Require(calls.Consume(*old_data, true) == RpcConsumeResult::EpochMismatch,
            "old owning complete event rejected after reset");
    Require(calls.Commit(1, 1) == EntityEventCommitResult::EpochMismatch,
            "old taken event cannot commit reset session");
    stage = 2;
    done_sent = peer_done = false;
    sent = 0;
  }
  void EpochStep(std::uint64_t now) {
    connection.Tick(now);
    Require(calls.AdvanceAdmissionClock(now), "explicit caller admission clock");
    Require(connection.State() == ConnectionState::Connected && channel.Advance(now),
            "second epoch connection/channel");
    if (!epoch_ready_sent)
      epoch_ready_sent = Control(4);
    if (epoch_ready_sent && peer_epoch_ready && sent < 2) {
      for (; sent < 2; ++sent) {
        const auto e = Call(3 + sent, 2, sent == 0 ? 50000 : 0, server, calls);
        Require(calls.Submit(e) == RpcSubmitResult::Accepted, "second epoch actual calls");
      }
    }
    channel.PumpSends();
    Apply();
    DrainReady();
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
    DrainReady();
    channel.PumpSends();
    if (received == 4 && completed.size() == 4 && !calls.PendingCalls() && !done_sent) {
      Require(calls.LastAcknowledged() == 4 && calls.LastCommitted() == 4 &&
                  !calls.PendingCommit() && !calls.TransmitBytes() && !calls.ReceiveBytes(),
              "all source and RX obligations released after actual commits");
      done_sent = Control(5);
    }
  }
  bool Done() const { return stage == 2 && done_sent && peer_done; }
  void Verify() const {
    Require(deferred.empty() && !pending, "all retained complete Data consumed");
    Require(rate_limited > 0 && calls.AdmissionClock() > 0 &&
                calls.AdmissionState(0)->admitted_calls == 2 &&
                calls.AdmissionState(31)->admitted_calls == 1,
            "actual caller-clock limited retries and epoch-local quotas");
    Require(Done() && received == 4 && completed.size() == 4 && held_barrier && pressure &&
                wire->dropped && wire->maximum_wire <= 1200,
            "native commit barrier/duplex/loss/backpressure/MTU/full owning event lifetime");
    for (unsigned i = 0; i < 4; ++i)
      Require(completed[i] == ReferenceCall(i + 1, i < 2 ? 1 : 2, i % 2 == 0 ? 50000 : 0, !server),
              "all retained calls survive epoch reset");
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
      [&] { return server.FirstDone() && client.FirstDone(); },
      "native application commit first epoch", 15000);
  server.NextEpoch();
  client.NextEpoch();
  Until(
      [&] {
        const auto now = Now();
        server.EpochStep(now);
        client.EpochStep(now);
      },
      [&] { return server.Done() && client.Done(); }, "native application commit second epoch",
      15000);
  server.Verify();
  client.Verify();
  std::cout << "NETWORK_RPC_ADMISSION_NATIVE udp=" << !secure << " dtls=" << secure
            << " actual_socket=1 duplex=1 large=1 commit_barrier=1 exact_ack=1 owning=1 opaque=1 "
               "epoch2=1 stale=1 loss=1 backpressure=1 mtu=1 generated_codec=1 typed_decode=1 "
               "registry=1 method_direction=1 ownership=1 generated_arguments=1 typed_binding=1 "
               "contract_fence=1 rate_limited=1 caller_clock=1 same_input_retry=1 quota_epoch=1\n";
}
int Process(bool server, unsigned remote, bool secure) {
  auto socket = std::make_unique<LossSocket>(Bound());
  auto *wire = socket.get();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  if (server) {
    Require(bool(std::cin >> remote) && remote && remote <= 65535,
            "private native event remote endpoint");
  }
  const auto key = ReadKey();
  Host h(Transport(std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(remote)}, secure,
                   server, key),
         wire, server);
  Until([&] { h.Step(Now()); }, [&] { return h.FirstDone(); }, "process event commit first epoch",
        15000);
  h.NextEpoch();
  Until([&] { h.EpochStep(Now()); }, [&] { return h.Done(); }, "process event commit second epoch",
        15000);
  h.Verify();
  Drain(h);
  std::cout << "RPC_ADMISSION_PEER_OK server=" << server << " calls=4 committed=4\n";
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
      Require(argc == 4, "event client arguments");
      return Process(false, static_cast<unsigned>(std::stoul(argv[3])), secure);
    }
    Require(mode == "udp" || mode == "dtls", "native event mode");
    Native(secure);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
