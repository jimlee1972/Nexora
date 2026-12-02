#include "Nexora/Network/RemoteDiagnostics.h"
#include "NetworkInternal.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>
#include <utility>
#if defined(__linux__)
#include <time.h>
#include <unistd.h>
#endif

namespace nexora::network::diagnostics {
namespace {
using namespace core::diagnostics;
constexpr std::size_t kHeader = 21;
constexpr std::size_t kFragment = MaximumDatagramPacketPayload - ConnectionWireHeaderSize - kHeader;
constexpr std::size_t kQueuedRecords = 64;
constexpr std::uint64_t kSafeCounter =
    std::numeric_limits<std::uint64_t>::max() / MaximumRetainedRecords;
enum class Kind : std::uint8_t { Registration = 1, Trace = 2, Metric = 3, Host = 4 };
bool Label(const std::string &value) {
  return !value.empty() && value.size() <= 127 && std::ranges::all_of(value, [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_' || c == '.';
  });
}
bool Valid(const TraceEvent &event) {
  return event.trace.Valid() && event.span_id != 0 && event.end_ns >= event.begin_ns &&
         event.end_ns - event.begin_ns <= kSafeCounter && event.bytes <= kSafeCounter &&
         static_cast<unsigned>(event.category) <= static_cast<unsigned>(TraceCategory::Memory) &&
         event.plugin_id.size() <= 127 && event.resource.size() <= 8192;
}
bool Valid(const MetricSample &sample) {
  return sample.trace.Valid() && Label(sample.device_id) && sample.plugin_id.size() <= 127 &&
         sample.gpu_time_ns <= kSafeCounter && sample.io_bytes <= kSafeCounter &&
         sample.network_bytes <= kSafeCounter;
}
void Append(std::vector<std::byte> &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(static_cast<std::byte>((value >> (8U * i)) & 255U));
}
std::uint64_t Read(std::span<const std::byte> bytes, std::size_t offset, unsigned count) {
  std::uint64_t result = 0;
  for (unsigned i = 0; i < count; ++i)
    result |= std::to_integer<std::uint64_t>(bytes[offset + i]) << (8U * i);
  return result;
}
std::vector<std::byte> EncodeHost(const HostCounters &sample) {
  if ((!sample.cpu_available && sample.process_cpu_ns != 0) ||
      (!sample.memory_available && sample.resident_bytes != 0) ||
      (!sample.io_available && (sample.read_bytes != 0 || sample.written_bytes != 0)))
    return {};
  std::vector<std::byte> bytes{static_cast<std::byte>((sample.cpu_available ? 1U : 0U) |
                                                      (sample.memory_available ? 2U : 0U) |
                                                      (sample.io_available ? 4U : 0U))};
  for (auto value : {sample.timestamp_ns, sample.process_cpu_ns, sample.resident_bytes,
                     sample.read_bytes, sample.written_bytes})
    Append(bytes, value, 8);
  return bytes;
}
std::optional<HostCounters> DecodeHost(std::span<const std::byte> bytes) {
  if (bytes.size() != 41 || std::to_integer<unsigned>(bytes[0]) > 7)
    return {};
  const auto flags = std::to_integer<unsigned>(bytes[0]);
  HostCounters result{Read(bytes, 1, 8),  Read(bytes, 9, 8), Read(bytes, 17, 8), Read(bytes, 25, 8),
                      Read(bytes, 33, 8), (flags & 1U) != 0, (flags & 2U) != 0,  (flags & 4U) != 0};
  if (EncodeHost(result).empty())
    return {};
  return result;
}
} // namespace

bool TraceCollector::Ingest(std::span<const std::byte> record) {
  if (record.empty() || record.size() > MaximumRecordBytes)
    return false;
  auto event = DecodeTraceEvent(record);
  auto sample = event ? std::optional<MetricSample>{} : DecodeMetricSample(record);
  if ((!event || !Valid(*event)) && (!sample || !Valid(*sample)))
    return false;
  const auto id = event ? event->trace : sample->trace;
  auto found = std::ranges::find(traces_, id, &Bucket::id);
  if (found != traces_.end()) {
    if (records_ >= MaximumRetainedRecords || record.size() > MaximumRetainedBytes - bytes_)
      return false;
    if (!(event ? found->aggregator.Ingest(std::move(*event))
                : found->aggregator.Ingest(std::move(*sample))))
      return false;
    found->bytes += record.size();
    ++found->records;
  } else {
    while (!traces_.empty() &&
           (traces_.size() >= MaximumRetainedTraces || records_ >= MaximumRetainedRecords ||
            record.size() > MaximumRetainedBytes - bytes_)) {
      bytes_ -= traces_.front().bytes;
      records_ -= traces_.front().records;
      traces_.pop_front();
    }
    Bucket bucket{id, {}, record.size(), 1};
    if (!(event ? bucket.aggregator.Ingest(std::move(*event))
                : bucket.aggregator.Ingest(std::move(*sample))))
      return false;
    traces_.push_back(std::move(bucket));
  }
  bytes_ += record.size();
  ++records_;
  return true;
}
core::diagnostics::TraceCorrelation TraceCollector::Correlate(core::diagnostics::TraceId id) const {
  const auto found = std::ranges::find(traces_, id, &Bucket::id);
  return found == traces_.end() ? core::diagnostics::TraceCorrelation{id, {}, {}, {}, false}
                                : found->aggregator.Correlate(id);
}
bool TraceCollector::Erase(core::diagnostics::TraceId id) {
  const auto found = std::ranges::find(traces_, id, &Bucket::id);
  if (found == traces_.end())
    return false;
  bytes_ -= found->bytes;
  records_ -= found->records;
  traces_.erase(found);
  return true;
}

std::optional<HostCounters> SampleLinuxProcess() {
#if defined(__linux__)
  HostCounters result;
  result.timestamp_ns =
      static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
  timespec cpu{};
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu) == 0 && cpu.tv_sec >= 0 && cpu.tv_nsec >= 0 &&
      static_cast<std::uint64_t>(cpu.tv_sec) <=
          (std::numeric_limits<std::uint64_t>::max() - static_cast<std::uint64_t>(cpu.tv_nsec)) /
              1000000000ULL) {
    result.cpu_available = true;
    result.process_cpu_ns = static_cast<std::uint64_t>(cpu.tv_sec) * 1000000000ULL +
                            static_cast<std::uint64_t>(cpu.tv_nsec);
  }
  const auto page_size = sysconf(_SC_PAGESIZE);
  std::uint64_t size_pages{}, resident_pages{};
  std::ifstream memory("/proc/self/statm");
  if (page_size > 0 && (memory >> size_pages >> resident_pages) &&
      resident_pages <=
          std::numeric_limits<std::uint64_t>::max() / static_cast<std::uint64_t>(page_size)) {
    result.memory_available = true;
    result.resident_bytes = resident_pages * static_cast<std::uint64_t>(page_size);
  }
  std::ifstream io("/proc/self/io");
  std::string name;
  std::uint64_t value{};
  bool read = false, written = false;
  for (unsigned i = 0; i < 32 && (io >> name >> value); ++i) {
    if (name == "read_bytes:") {
      result.read_bytes = value;
      read = true;
    }
    if (name == "write_bytes:") {
      result.written_bytes = value;
      written = true;
    }
  }
  result.io_available = read && written;
  if (!result.io_available)
    result.read_bytes = result.written_bytes = 0;
  return result;
#else
  return {};
#endif
}

struct RemoteSession::Impl final {
  struct Outgoing final {
    Kind kind;
    std::uint64_t id;
    std::vector<std::byte> bytes;
    std::size_t offset{};
  };
  std::unique_ptr<INetTransport> transport;
  Connection connection;
  const std::string local_device, expected_device;
  const SocketEndpoint peer_endpoint;
  SessionState state{SessionState::Connecting};
  std::deque<Outgoing> outgoing;
  TraceCollector collector;
  std::optional<HostCounters> host;
  std::size_t queued_bytes{};
  std::uint64_t next_send{1}, next_receive{1}, dropped{}, now{}, start{}, partial_start{};
  bool clock_started{}, registration_sent{}, registered{};
  Kind partial_kind{};
  std::size_t partial_total{};
  std::vector<std::byte> partial;

  Impl(std::unique_ptr<INetTransport> owned, const SessionOptions &options, SocketEndpoint peer)
      : transport(std::move(owned)),
        connection(*transport, {1, "Nexora.Diagnostics.v1"}, options.server),
        local_device(options.local_device_id), expected_device(options.expected_device_id),
        peer_endpoint(std::move(peer)) {}
  bool Queue(Kind kind, std::vector<std::byte> bytes) {
    if (state == SessionState::Closed ||
        (kind != Kind::Registration && state != SessionState::Ready) || bytes.empty() ||
        bytes.size() > MaximumRecordBytes || outgoing.size() >= kQueuedRecords ||
        bytes.size() > MaximumRetainedBytes - queued_bytes ||
        next_send == std::numeric_limits<std::uint64_t>::max())
      return false;
    queued_bytes += bytes.size();
    outgoing.push_back({kind, next_send++, std::move(bytes), 0});
    return true;
  }
  void Close() {
    state = SessionState::Closed;
    transport->Close();
    outgoing.clear();
    queued_bytes = 0;
    partial.clear();
    partial_total = 0;
    registered = false;
  }
  bool Complete(Kind kind, std::span<const std::byte> bytes) {
    if (kind == Kind::Registration) {
      if (registered || bytes.size() != expected_device.size())
        return false;
      for (std::size_t i = 0; i < bytes.size(); ++i)
        if (bytes[i] != static_cast<std::byte>(static_cast<unsigned char>(expected_device[i])))
          return false;
      registered = true;
      return true;
    }
    if (!registered)
      return false;
    if (kind == Kind::Host) {
      auto sample = DecodeHost(bytes);
      if (!sample || (host && sample->timestamp_ns < host->timestamp_ns))
        return false;
      host = *sample;
      return true;
    }
    if (kind == Kind::Trace) {
      const auto event = core::diagnostics::DecodeTraceEvent(bytes);
      if (!event || !Valid(*event))
        return false;
    } else if (kind == Kind::Metric) {
      const auto sample = core::diagnostics::DecodeMetricSample(bytes);
      if (!sample || !Valid(*sample) || sample->device_id != expected_device)
        return false;
    } else {
      return false;
    }
    if (!collector.Ingest(bytes) && dropped != std::numeric_limits<std::uint64_t>::max())
      ++dropped;
    return true;
  }
  bool Receive(const Packet &packet) {
    const auto bytes = std::span(packet.payload);
    if (packet.channel != 1 || packet.semantics != ChannelSemantics::ReliableOrdered ||
        bytes.size() <= kHeader || bytes.size() > kHeader + kFragment ||
        bytes[0] != std::byte{'N'} || bytes[1] != std::byte{'X'} || bytes[2] != std::byte{'R'} ||
        bytes[3] != std::byte{1} || Read(bytes, 5, 8) != next_receive ||
        next_receive == std::numeric_limits<std::uint64_t>::max())
      return false;
    const auto kind = static_cast<Kind>(bytes[4]);
    const auto total = static_cast<std::size_t>(Read(bytes, 13, 4));
    const auto offset = static_cast<std::size_t>(Read(bytes, 17, 4));
    if (total == 0 || total > MaximumRecordBytes || offset != partial.size() || offset >= total ||
        bytes.size() - kHeader != (std::min)(kFragment, total - offset))
      return false;
    if (partial.empty()) {
      if (static_cast<unsigned>(kind) < 1 || static_cast<unsigned>(kind) > 4 ||
          (kind == Kind::Registration && (registered || total > 127)) ||
          (kind != Kind::Registration && !registered))
        return false;
      partial_total = total;
      partial_kind = kind;
      partial_start = now;
    } else if (total != partial_total || kind != partial_kind) {
      return false;
    }
    partial.insert(partial.end(), bytes.begin() + kHeader, bytes.end());
    if (partial.size() == partial_total) {
      if (!Complete(kind, partial))
        return false;
      partial.clear();
      partial_total = 0;
      ++next_receive;
    }
    return true;
  }
  void Tick(std::uint64_t timestamp) {
    if (state == SessionState::Closed)
      return;
    now = (std::max)(now, timestamp);
    if (!clock_started) {
      clock_started = true;
      start = now;
    }
    // Expire before polling: a late complete fragment cannot resurrect an expired record/session.
    if ((state != SessionState::Ready && now - start >= 15000) ||
        (!partial.empty() && now - partial_start >= 5000)) {
      Close();
      return;
    }
    connection.Tick(now);
    if (!transport->IsOpen() || connection.State() == ConnectionState::Rejected ||
        (state == SessionState::Ready && connection.State() != ConnectionState::Connected)) {
      Close();
      return;
    }
    if (connection.State() != ConnectionState::Connected)
      return;
    Packet packet;
    for (unsigned i = 0; i < 32 && connection.Poll(packet); ++i)
      if (!Receive(packet)) {
        Close();
        return;
      }
    for (unsigned i = 0; i < 32 && !outgoing.empty(); ++i) {
      auto &record = outgoing.front();
      if (record.kind != Kind::Registration && !registered)
        break;
      const auto count = (std::min)(kFragment, record.bytes.size() - record.offset);
      std::vector<std::byte> bytes{std::byte{'N'}, std::byte{'X'}, std::byte{'R'}, std::byte{1},
                                   static_cast<std::byte>(record.kind)};
      Append(bytes, record.id, 8);
      Append(bytes, record.bytes.size(), 4);
      Append(bytes, record.offset, 4);
      bytes.insert(bytes.end(), record.bytes.begin() + static_cast<std::ptrdiff_t>(record.offset),
                   record.bytes.begin() + static_cast<std::ptrdiff_t>(record.offset + count));
      if (!connection.Send(1, ChannelSemantics::ReliableOrdered, bytes))
        break;
      record.offset += count;
      if (record.offset == record.bytes.size()) {
        registration_sent = registration_sent || record.kind == Kind::Registration;
        queued_bytes -= record.bytes.size();
        outgoing.pop_front();
      }
    }
    if (registered && registration_sent)
      state = SessionState::Ready;
  }
};
RemoteSession::RemoteSession(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
RemoteSession::~RemoteSession() { impl_->Close(); }
bool RemoteSession::Publish(const core::diagnostics::TraceEvent &event) {
  return Valid(event) && impl_->Queue(Kind::Trace, core::diagnostics::EncodeTraceEvent(event));
}
bool RemoteSession::Publish(const core::diagnostics::MetricSample &sample) {
  return Valid(sample) && sample.device_id == impl_->local_device &&
         impl_->Queue(Kind::Metric, core::diagnostics::EncodeMetricSample(sample));
}
bool RemoteSession::Publish(const HostCounters &sample) {
  return impl_->Queue(Kind::Host, EncodeHost(sample));
}
void RemoteSession::Tick(std::uint64_t now) { impl_->Tick(now); }
void RemoteSession::Close() { impl_->Close(); }
SessionState RemoteSession::State() const noexcept { return impl_->state; }
const TraceCollector &RemoteSession::Collector() const noexcept { return impl_->collector; }
std::optional<HostCounters> RemoteSession::LatestHost() const noexcept { return impl_->host; }
std::uint64_t RemoteSession::DroppedRecords() const noexcept { return impl_->dropped; }
std::size_t RemoteSession::QueuedBytes() const noexcept { return impl_->queued_bytes; }
std::size_t RemoteSession::PartialRecordBytes() const noexcept { return impl_->partial.size(); }
std::optional<DeviceObservation> RemoteSession::AuthenticatedPeer() const {
  if (impl_->state != SessionState::Ready)
    return {};
  return DeviceObservation{impl_->expected_device, impl_->peer_endpoint, impl_->now};
}
void DeviceDirectory::Expire(std::uint64_t timestamp) {
  now_ = (std::max)(now_, timestamp);
  std::erase_if(devices_, [&](const auto &device) {
    return now_ >= device.last_seen_milliseconds && now_ - device.last_seen_milliseconds >= 10000;
  });
}
bool DeviceDirectory::Observe(const RemoteSession &session, std::uint64_t timestamp) {
  Expire(timestamp);
  auto peer = session.AuthenticatedPeer();
  if (!peer || peer->last_seen_milliseconds > now_ || now_ - peer->last_seen_milliseconds >= 10000)
    return false;
  auto found = std::ranges::find(devices_, peer->device_id, &DeviceObservation::device_id);
  if (found != devices_.end()) {
    if (found->endpoint != peer->endpoint ||
        found->last_seen_milliseconds > peer->last_seen_milliseconds)
      return false;
    *found = std::move(*peer);
  } else {
    if (devices_.size() >= 16)
      return false;
    devices_.push_back(std::move(*peer));
  }
  return true;
}
std::optional<DeviceObservation> DeviceDirectory::Find(const std::string &device,
                                                       std::uint64_t timestamp) {
  Expire(timestamp);
  const auto found = std::ranges::find(devices_, device, &DeviceObservation::device_id);
  return found == devices_.end() ? std::optional<DeviceObservation>{} : *found;
}
void DeviceDirectory::Forget(const std::string &device) {
  std::erase_if(devices_, [&](const auto &entry) { return entry.device_id == device; });
}
std::unique_ptr<RemoteSession> CreateRemoteSession(std::unique_ptr<IDatagramSocket> socket,
                                                   SocketEndpoint peer,
                                                   const SessionOptions &options) {
  const auto normalized_peer = detail::NormalizeEndpoint(peer);
  if (!normalized_peer || !Label(options.local_device_id) || !Label(options.expected_device_id) ||
      options.authentication.server != options.server ||
      options.authentication.identity !=
          (options.server ? options.expected_device_id : options.local_device_id))
    return {};
  auto secure = CreateDtlsDatagramSocket(std::move(socket), peer, options.authentication);
  if (!secure)
    return {};
  DatagramTransportOptions transport_options;
  // Connection has an owning inbox: never admit more frames per Tick than we drain below.
  transport_options.max_datagrams_per_advance = 32;
  transport_options.max_received_packets = 32;
  auto transport = CreateDatagramTransport(std::move(secure), std::move(peer), transport_options);
  if (!transport)
    return {};
  auto impl =
      std::make_unique<RemoteSession::Impl>(std::move(transport), options, *normalized_peer);
  if (!options.server && !impl->connection.Connect())
    return {};
  std::vector<std::byte> registration;
  for (unsigned char c : options.local_device_id)
    registration.push_back(static_cast<std::byte>(c));
  if (!impl->Queue(Kind::Registration, std::move(registration)))
    return {};
  return std::unique_ptr<RemoteSession>(new RemoteSession(std::move(impl)));
}
} // namespace nexora::network::diagnostics
