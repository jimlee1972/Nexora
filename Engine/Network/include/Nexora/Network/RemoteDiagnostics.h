#pragma once

#include "Nexora/Core/RemoteDiagnostics.h"
#include "Nexora/Network/DatagramTransport.h"

namespace nexora::network::diagnostics {

inline constexpr std::size_t MaximumRecordBytes = 16 * 1024;
inline constexpr std::size_t MaximumRetainedBytes = 256 * 1024;
inline constexpr std::size_t MaximumRetainedRecords = 256;
inline constexpr std::size_t MaximumRetainedTraces = 16;

// Caller-serialized, owning, bounded alternative to retaining an unbounded Core aggregator.
// New traces evict oldest traces; a full existing trace rejects further records until Erase.
class NEXORA_NETWORK_API TraceCollector final {
public:
  TraceCollector() = default;
  TraceCollector(const TraceCollector &) = delete;
  TraceCollector &operator=(const TraceCollector &) = delete;
  [[nodiscard]] bool Ingest(std::span<const std::byte> record);
  [[nodiscard]] core::diagnostics::TraceCorrelation Correlate(core::diagnostics::TraceId id) const;
  [[nodiscard]] bool Erase(core::diagnostics::TraceId id);
  [[nodiscard]] std::size_t TraceCount() const noexcept { return traces_.size(); }
  [[nodiscard]] std::size_t RecordCount() const noexcept { return records_; }
  [[nodiscard]] std::size_t RetainedBytes() const noexcept { return bytes_; }

private:
  struct Bucket final {
    core::diagnostics::TraceId id;
    core::diagnostics::TraceAggregator aggregator;
    std::size_t bytes{}, records{};
  };
  std::deque<Bucket> traces_;
  std::size_t bytes_{}, records_{};
};

// Absolute process counters, not deltas or CPU utilization. Each bit explicitly marks availability.
// GPU and network counters are not inferred from these measurements.
struct HostCounters final {
  std::uint64_t timestamp_ns{}, process_cpu_ns{}, resident_bytes{}, read_bytes{}, written_bytes{};
  bool cpu_available{}, memory_available{}, io_available{};
  bool operator==(const HostCounters &) const = default;
};
[[nodiscard]] NEXORA_NETWORK_API std::optional<HostCounters> SampleLinuxProcess();

struct SessionOptions final {
  bool server{};
  std::string local_device_id;
  std::string expected_device_id;
  DtlsPskOptions authentication;
};

struct DeviceObservation final {
  std::string device_id;
  SocketEndpoint endpoint;
  std::uint64_t last_seen_milliseconds{};
};

enum class SessionState : std::uint8_t { Connecting, Ready, Closed };

// Owns its DTLS socket, reliable transport, Connection, queues and collector. No plaintext factory.
// Tick must be called on the owner thread. A closed session is terminal: reconnect with a new
// socket/session and fresh Connection nonces. No producer queue or partial record survives Close.
class NEXORA_NETWORK_API RemoteSession final {
public:
  ~RemoteSession();
  RemoteSession(const RemoteSession &) = delete;
  RemoteSession &operator=(const RemoteSession &) = delete;
  [[nodiscard]] bool Publish(const core::diagnostics::TraceEvent &event);
  [[nodiscard]] bool Publish(const core::diagnostics::MetricSample &sample);
  [[nodiscard]] bool Publish(const HostCounters &sample);
  void Tick(std::uint64_t now_milliseconds);
  void Close();
  [[nodiscard]] SessionState State() const noexcept;
  [[nodiscard]] const TraceCollector &Collector() const noexcept;
  [[nodiscard]] std::optional<HostCounters> LatestHost() const noexcept;
  [[nodiscard]] std::uint64_t DroppedRecords() const noexcept;
  [[nodiscard]] std::size_t QueuedBytes() const noexcept;
  [[nodiscard]] std::size_t PartialRecordBytes() const noexcept;
  [[nodiscard]] std::optional<DeviceObservation> AuthenticatedPeer() const;

private:
  struct Impl;
  explicit RemoteSession(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
  friend NEXORA_NETWORK_API std::unique_ptr<RemoteSession>
  CreateRemoteSession(std::unique_ptr<IDatagramSocket>, SocketEndpoint, const SessionOptions &);
};

// Owner-thread directory of at most 16 authenticated, numeric, observed peers. A snapshot expires
// 10 seconds after the session's last healthy Tick, not after an arbitrary lookup/Observe. Never
// probes a network, supplies credentials or authorizes a new peer. Bootstrap endpoints are
// external.
class NEXORA_NETWORK_API DeviceDirectory final {
public:
  [[nodiscard]] bool Observe(const RemoteSession &session, std::uint64_t now_milliseconds);
  [[nodiscard]] std::optional<DeviceObservation> Find(const std::string &device,
                                                      std::uint64_t now_milliseconds);
  void Forget(const std::string &device);

private:
  void Expire(std::uint64_t now_milliseconds);
  std::vector<DeviceObservation> devices_;
  std::uint64_t now_{};
};

// Takes a bound socket and one numeric peer. Ownership transfers on failure, too. Device labels
// must be ASCII identifiers, 1..127 bytes, and PSK identity must equal the producer device ID:
// local_device_id on the client, expected_device_id on the collector/server.
// authentication.server must match server. Return null on
// invalid options or unavailable DTLS. Key provisioning and bootstrap endpoint discovery are host
// work.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<RemoteSession>
CreateRemoteSession(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                    const SessionOptions &options);

} // namespace nexora::network::diagnostics
