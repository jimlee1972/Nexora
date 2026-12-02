#include "Nexora/Network/RemoteDiagnostics.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora::network;
using namespace nexora::network::diagnostics;
using namespace nexora::core::diagnostics;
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
std::unique_ptr<IDatagramSocket> Bound() {
  auto provider = CreateNativeSocketProvider();
  Require(provider != nullptr, "native provider");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && socket->Bind({"127.0.0.1", 0}), "native bind");
  return socket;
}
SessionOptions Options(bool server, const std::array<std::byte, 32> &key) {
  SessionOptions options;
  options.server = options.authentication.server = server;
  options.local_device_id = server ? "collector" : "producer";
  options.expected_device_id = server ? "producer" : "collector";
  options.authentication.identity = "producer";
  options.authentication.key = key;
  return options;
}
std::array<std::byte, 32> Key() {
  std::random_device entropy;
  std::array<std::byte, 32> result{};
  for (auto &value : result)
    value = static_cast<std::byte>(entropy() & 255U);
  return result;
}
TraceEvent Event(std::uint64_t span = 1, TraceId id = {1, 1}) {
  return {id, span,        span > 1 ? span - 1 : 0, TraceCategory::Io, span * 10, span * 10 + 5,
          10, "streaming", std::string(8192, 'r')};
}
void CollectorContract() {
  TraceCollector collector;
  auto event = Event();
  auto wire = EncodeTraceEvent(event);
  Require(collector.Ingest(wire), "admit bounded Core trace");
  Require(!collector.Ingest(wire), "duplicate span rejected without consuming quota");
  Require(collector.RecordCount() == 1 && collector.RetainedBytes() == wire.size(), "quota stable");
  for (std::size_t i = 0; i < wire.size(); i += 89)
    Require(!collector.Ingest(std::span(wire).first(i)), "truncated input never admitted");
  auto trailing = wire;
  trailing.push_back(std::byte{0});
  Require(!collector.Ingest(trailing), "trailing byte rejected");
  auto huge = event;
  huge.bytes = std::numeric_limits<std::uint64_t>::max();
  Require(!collector.Ingest(EncodeTraceEvent(huge)), "aggregate arithmetic cannot wrap");
  for (std::uint64_t i = 2; i <= MaximumRetainedTraces + 1; ++i)
    Require(collector.Ingest(EncodeTraceEvent(Event(1, {1, i}))), "bounded trace eviction");
  Require(collector.TraceCount() == MaximumRetainedTraces &&
              collector.Correlate({1, 1}).events.empty(),
          "oldest trace evicted");
  Require(collector.Erase({1, 2}) && !collector.Erase({1, 2}), "explicit erase idempotence");
  TraceCollector counts;
  auto small = Event();
  small.resource = "asset";
  for (std::uint64_t i = 1; i <= MaximumRetainedRecords; ++i) {
    small.span_id = i;
    Require(counts.Ingest(EncodeTraceEvent(small)), "record budget admission");
  }
  small.span_id++;
  Require(!counts.Ingest(EncodeTraceEvent(small)), "record limit hard bound");
  Require(counts.Ingest(EncodeTraceEvent(Event(1, {2, 1}))) && counts.RecordCount() == 1,
          "new trace can replace full oldest trace");
  TraceCollector bytes;
  std::uint64_t span = 1;
  while (bytes.Ingest(EncodeTraceEvent(Event(span))))
    ++span;
  Require(span > 1 && bytes.RetainedBytes() <= MaximumRetainedBytes &&
              bytes.RecordCount() < MaximumRetainedRecords,
          "byte budget independent of record count");
  auto metric = MetricSample{{2, 1}, 50, 12345, 0, 20, 30, "producer", "streaming"};
  Require(counts.Ingest(EncodeMetricSample(metric)), "metric admission");
  const auto correlated = counts.Correlate({2, 1});
  Require(correlated.metrics.size() == 1 &&
              correlated.plugin_costs.at("streaming").resident_memory_bytes == 12345,
          "Core cost attribution");
#if defined(__linux__)
  const auto before = SampleLinuxProcess();
  Require(before && before->cpu_available && before->memory_available && before->resident_bytes > 0,
          "real process CPU and RSS");
  // Touch actual resident pages and burn actual CPU; both observations still come from the OS.
  std::vector<std::byte> pages(4 * 1024 * 1024);
  for (std::size_t i = 0; i < pages.size(); ++i)
    pages[i] = static_cast<std::byte>(i & 255U);
  const auto after = SampleLinuxProcess();
  Require(after && after->process_cpu_ns >= before->process_cpu_ns &&
              after->timestamp_ns >= before->timestamp_ns && pages[1] == std::byte{1},
          "monotonic OS counters");
#else
  Require(!SampleLinuxProcess(), "non-Linux adapter explicitly unavailable");
#endif
}
class DropSocket final : public IDatagramSocket {
public:
  explicit DropSocket(std::unique_ptr<IDatagramSocket> owned) : socket_(std::move(owned)) {}
  bool Bind(const SocketEndpoint &endpoint) override { return socket_->Bind(endpoint); }
  bool SendTo(const SocketEndpoint &endpoint, std::span<const std::byte> bytes) override {
    if (drop_next && !bytes.empty() && bytes[0] == std::byte{23}) {
      drop_next = false;
      dropped = true;
      return true;
    }
    return socket_->SendTo(endpoint, bytes);
  }
  bool Poll(SocketDatagram &packet) override { return socket_->Poll(packet); }
  void Close() override { socket_->Close(); }
  bool IsOpen() const noexcept override { return socket_->IsOpen(); }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return socket_->LocalEndpoint(); }
  bool drop_next{}, dropped{};

private:
  std::unique_ptr<IDatagramSocket> socket_;
};
struct Pair final {
  std::unique_ptr<RemoteSession> client, server;
  DropSocket *fault{};
  void Tick() {
    const auto now = Now();
    client->Tick(now);
    server->Tick(now);
  }
  void Ready() {
    Until([&] { Tick(); },
          [&] {
            return client->State() == SessionState::Ready && server->State() == SessionState::Ready;
          },
          "authenticated device registration");
  }
};
Pair Sessions(bool wrong_key = false) {
  auto client_socket = Bound(), server_socket = Bound();
  const auto client_endpoint = *client_socket->LocalEndpoint();
  const auto server_endpoint = *server_socket->LocalEndpoint();
  auto key = Key();
  auto faulty = std::make_unique<DropSocket>(std::move(client_socket));
  auto *fault = faulty.get();
  auto client = CreateRemoteSession(std::move(faulty), server_endpoint, Options(false, key));
  if (wrong_key)
    key[0] ^= std::byte{1};
  auto server = CreateRemoteSession(std::move(server_socket), client_endpoint, Options(true, key));
  Require(client && server, "secure remote sessions created");
  return {std::move(client), std::move(server), fault};
}
void NativeContract() {
  auto pair = Sessions();
  Require(!pair.client->Publish(Event()), "no pre-authentication producer queue");
  DeviceDirectory directory;
  Require(!directory.Observe(*pair.server, Now()), "unregistered peer cannot enter directory");
  pair.Ready();
  const auto observed_at = Now();
  Require(directory.Observe(*pair.server, observed_at),
          "authenticated numeric endpoint discovered");
  const auto device = directory.Find("producer", observed_at);
  Require(device && device->endpoint.host == "127.0.0.1" && device->endpoint.port != 0,
          "directory copies actual configured canonical peer");
  Require(!directory.Find("unknown", observed_at), "unknown device has no fallback endpoint");
  Require(!directory.Find("producer", observed_at + 10000) &&
              !directory.Observe(*pair.server, observed_at + 10000),
          "stale snapshot cannot refresh itself");
  pair.fault->drop_next = true;
  auto event = Event();
  Require(pair.client->Publish(event), "large fragmented trace admitted");
  auto invalid = event;
  invalid.resource.resize(8193);
  Require(!pair.client->Publish(invalid), "oversize rejected before encoding");
  invalid = event;
  invalid.category = static_cast<TraceCategory>(255);
  Require(!pair.client->Publish(invalid), "unknown category rejected");
  Require(!pair.client->Publish(MetricSample{{1, 1}, 1, 0, 0, 0, 0, "other-device", "p"}),
          "producer cannot claim different device");
  std::size_t admitted = 1;
  while (pair.client->Publish(Event(++admitted))) {
  }
  Require(admitted <= 65 && pair.client->QueuedBytes() <= MaximumRetainedBytes,
          "bounded send pressure");
  Until([&] { pair.Tick(); },
        [&] { return !pair.server->Collector().Correlate({1, 1}).events.empty(); },
        "actual fragmented DTLS delivery");
  Require(pair.server->Collector().Correlate({1, 1}).events.front().resource == event.resource,
          "fragment reassembly preserves exact resource");
  Require(pair.fault->dropped, "actual encrypted datagram loss recovered");
  // Drain admission into the bounded collector, including duplicate and byte-pressure outcomes.
  Until([&] { pair.Tick(); }, [&] { return pair.client->QueuedBytes() == 0; },
        "queued fragments drained");
  auto host = SampleLinuxProcess().value_or(HostCounters{10, 0, 0, 0, 0, false, false, false});
  Require(pair.client->Publish(host), "explicit host availability flags");
  Until([&] { pair.Tick(); }, [&] { return pair.server->LatestHost().has_value(); },
        "host counters on wire");
  Require(pair.server->LatestHost() == host, "host counters unchanged, no invented GPU");
  Require(pair.client->Publish(Event()), "duplicate record can traverse transport");
  Until([&] { pair.Tick(); }, [&] { return pair.server->DroppedRecords() > 0; },
        "collector duplicate/pressure rejection is observable");
  Require(pair.server->State() == SessionState::Ready,
          "collector admission pressure does not close channel");
  pair.client->Close();
  Require(pair.client->State() == SessionState::Closed && pair.client->QueuedBytes() == 0 &&
              !pair.client->Publish(event),
          "terminal close clears work");
  auto fresh = Sessions();
  fresh.Ready();
  Require(fresh.server->Collector().TraceCount() == 0 && !fresh.server->LatestHost(),
          "new session cannot inherit old partial records, traces or host counters");
  auto rejected = Sessions(true);
  for (std::uint64_t t = 0; t <= 16000; t += 10) {
    rejected.client->Tick(t);
    rejected.server->Tick(t);
    Require(rejected.client->State() != SessionState::Ready &&
                rejected.server->State() != SessionState::Ready,
            "wrong PSK never admits a device");
  }
  Require(rejected.server->Collector().TraceCount() == 0 && !rejected.server->LatestHost(),
          "authentication failure publishes no records");
}
// A real authenticated peer speaks the documented envelope directly to test receiver rejection.
void Append(std::vector<std::byte> &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(static_cast<std::byte>((value >> (8U * i)) & 255U));
}
std::vector<std::byte> Frame(std::uint8_t kind, std::uint64_t id, std::uint32_t total,
                             std::uint32_t offset, std::span<const std::byte> payload) {
  std::vector<std::byte> bytes{std::byte{'N'}, std::byte{'X'}, std::byte{'R'}, std::byte{1},
                               static_cast<std::byte>(kind)};
  Append(bytes, id, 8);
  Append(bytes, total, 4);
  Append(bytes, offset, 4);
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  return bytes;
}
void MalformedPeer(unsigned fault) {
  auto left = Bound(), right = Bound();
  const auto left_endpoint = *left->LocalEndpoint(), right_endpoint = *right->LocalEndpoint();
  const auto key = Key();
  const auto client_options = Options(false, key);
  auto socket =
      CreateDtlsDatagramSocket(std::move(left), right_endpoint, client_options.authentication);
  auto transport = CreateDatagramTransport(std::move(socket), right_endpoint);
  Require(transport != nullptr, "malformed test authenticated transport");
  Connection sender(*transport, {1, "Nexora.Diagnostics.v1"}, false);
  auto receiver = CreateRemoteSession(std::move(right), left_endpoint, Options(true, key));
  Require(receiver && sender.Connect(), "malformed test connection");
  const auto tick = [&] {
    const auto now = Now();
    sender.Tick(now);
    receiver->Tick(now);
  };
  Until(
      tick, [&] { return sender.State() == ConnectionState::Connected; },
      "malformed peer connected");
  const std::vector<std::byte> registration{std::byte{'p'}, std::byte{'r'}, std::byte{'o'},
                                            std::byte{'d'}, std::byte{'u'}, std::byte{'c'},
                                            std::byte{'e'}, std::byte{'r'}};
  auto first = Frame(1, 1, 8, 0, registration);
  if (fault == 0)
    first[21] = std::byte{'x'}; // Device does not match authenticated identity policy.
  Require(sender.Send(1, ChannelSemantics::ReliableOrdered, first), "registration queued");
  if (fault != 0) {
    Until(tick, [&] { return receiver->State() == SessionState::Ready; }, "receiver registered");
    auto record = EncodeTraceEvent(Event());
    std::vector<std::byte> frame;
    if (fault == 1)
      frame = Frame(2, 2, 16385, 0, std::span(record).first(941));
    if (fault == 2)
      frame =
          Frame(2, 3, static_cast<std::uint32_t>(record.size()), 0, std::span(record).first(941));
    if (fault == 3)
      frame =
          Frame(2, 2, static_cast<std::uint32_t>(record.size()), 1, std::span(record).first(941));
    if (fault == 4)
      frame =
          Frame(2, 2, static_cast<std::uint32_t>(record.size()), 0, std::span(record).first(940));
    if (fault == 5)
      frame =
          Frame(9, 2, static_cast<std::uint32_t>(record.size()), 0, std::span(record).first(941));
    if (fault == 6) {
      frame =
          Frame(2, 2, static_cast<std::uint32_t>(record.size()), 0, std::span(record).first(941));
      frame[3] = std::byte{2};
    }
    if (fault == 7)
      frame =
          Frame(2, 2, static_cast<std::uint32_t>(record.size()), 0, std::span(record).first(941));
    if (fault == 8) {
      const std::vector<std::byte> unknown_flags(41, std::byte{255});
      frame = Frame(4, 2, 41, 0, unknown_flags);
    }
    if (fault == 9) {
      const auto metric =
          EncodeMetricSample(MetricSample{{1, 1}, 1, 1, 0, 0, 0, "forged-device", "p"});
      frame = Frame(3, 2, static_cast<std::uint32_t>(metric.size()), 0, metric);
    }
    if (fault == 10) {
      auto event = Event();
      event.resource = "asset";
      auto trailing = EncodeTraceEvent(event);
      trailing.push_back(std::byte{0});
      frame = Frame(2, 2, static_cast<std::uint32_t>(trailing.size()), 0, trailing);
    }
    Require(sender.Send(1, ChannelSemantics::ReliableOrdered, frame), "malformed fragment queued");
    if (fault == 7) {
      Until(
          tick, [&] { return receiver->PartialRecordBytes() == 941; }, "partial fragment received");
      receiver->Tick(Now() + 5001);
    }
  }
  Until(
      tick, [&] { return receiver->State() == SessionState::Closed; },
      "malformed/expired record closes session");
  Require(receiver->Collector().TraceCount() == 0, "partial record never published");
}
void Peer(bool server) {
  auto socket = Bound();
  std::cout << socket->LocalEndpoint()->port << std::endl;
  unsigned port{};
  std::string hex;
  Require(static_cast<bool>(std::cin >> port >> hex) && port > 0 && port <= 65535 &&
              hex.size() == 64,
          "peer bootstrap input");
  std::array<std::byte, 32> key{};
  const auto digit = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f')
      return static_cast<unsigned>(c - 'a' + 10);
    throw std::runtime_error("invalid bootstrap key encoding");
  };
  for (std::size_t i = 0; i < key.size(); ++i)
    key[i] = static_cast<std::byte>((digit(hex[2 * i]) << 4U) | digit(hex[2 * i + 1]));
  auto session = CreateRemoteSession(
      std::move(socket), {"127.0.0.1", static_cast<std::uint16_t>(port)}, Options(server, key));
  Require(session != nullptr, "process secure session");
  Until([&] { session->Tick(Now()); }, [&] { return session->State() == SessionState::Ready; },
        "process registration");
  if (!server) {
    for (std::uint64_t span = 1; span <= 3; ++span) {
      auto event = Event(span);
      event.category = span == 1   ? TraceCategory::Io
                       : span == 2 ? TraceCategory::CookArtifact
                                   : TraceCategory::GpuUpload;
      Require(session->Publish(event), "process trace publication");
    }
    const auto host =
        SampleLinuxProcess().value_or(HostCounters{10, 0, 0, 0, 0, false, false, false});
    Require(session->Publish(host), "process host publication");
    Require(session->Publish(MetricSample{
                {1, 1}, host.timestamp_ns, host.resident_bytes, 0, 0, 0, "producer", "streaming"}),
            "process metric publication");
  }
  Until([&] { session->Tick(Now()); },
        [&] {
          const auto correlation = session->Collector().Correlate({1, 1});
          if (!server)
            return correlation.events.size() == 1;
          return correlation.streaming_chain && correlation.metrics.size() == 1 &&
                 session->LatestHost().has_value();
        },
        "independent process correlation/receipt");
  if (server) {
    const auto correlation = session->Collector().Correlate({1, 1});
    Require(correlation.events.size() == 3 && correlation.events.front().resource.size() == 8192 &&
                correlation.plugin_costs.at("streaming").bytes == 30 &&
                correlation.plugin_costs.at("streaming").resident_memory_bytes ==
                    session->LatestHost()->resident_bytes,
            "remote exact payload and real memory attribution");
    auto receipt = Event(4);
    receipt.resource = "receipt";
    Require(session->Publish(receipt), "collector acknowledgment");
  } else {
    auto receipt = Event(5);
    receipt.resource = "acknowledged";
    Require(session->Publish(receipt), "producer receipt");
  }
  Until([&] { session->Tick(Now()); },
        [&] {
          return server ? session->Collector().Correlate({1, 1}).events.size() == 4
                        : session->QueuedBytes() == 0;
        },
        "process acknowledgment drain");
  const auto end = Now() + 300;
  while (Now() < end) {
    session->Tick(Now());
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  std::cout << "OK" << std::endl;
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 1) {
      CollectorContract();
      return 0;
    }
    if (!DtlsBackendAvailable())
      return 77;
    if (argc == 4 && std::string(argv[1]) == "--peer") {
      Peer(std::string(argv[2]) == "server");
      return 0;
    }
    NativeContract();
    for (unsigned i = 0; i < 11; ++i)
      MalformedPeer(i);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "remote diagnostics test failure: " << error.what() << '\n';
    return 1;
  }
}
