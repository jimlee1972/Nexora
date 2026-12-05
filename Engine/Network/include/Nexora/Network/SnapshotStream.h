#pragma once
#include "Nexora/Network/MessageChannel.h"
#include "Nexora/Network/Replication.h"
namespace nexora::network {
struct SnapshotStreamOptions final {
  std::size_t maximum_wire_bytes{65536};
  std::size_t maximum_fields{256};
  std::size_t maximum_transmit_snapshots{8};
  std::size_t maximum_receive_baselines{8};
  std::size_t maximum_retained_bytes{131072};
};
enum class SnapshotSubmitResult : std::uint8_t {
  Accepted,
  Backpressure,
  InvalidSnapshot,
  EpochMismatch
};
enum class SnapshotConsumeResult : std::uint8_t {
  SnapshotReady,
  Acknowledged,
  FullRequested,
  BaselineMissing,
  Ignored,
  Backpressure,
  Malformed,
  EpochMismatch
};
// One exact-schema stream over a borrowed, exclusively used ReliableMessageChannel.
// The host owns routing/polling/clocks/pumping and serializes calls/destruction. The channel
// outlives this owner. ACK means decoded/retained baseline, not application state consumption.
class NEXORA_NETWORK_API SnapshotReplicationStream final {
public:
  explicit SnapshotReplicationStream(ReliableMessageChannel &, const ReplicationSchema &,
                                     SnapshotStreamOptions options = {});
  ~SnapshotReplicationStream();
  SnapshotReplicationStream(const SnapshotReplicationStream &) = delete;
  SnapshotReplicationStream &operator=(const SnapshotReplicationStream &) = delete;
  // Copies bounded canonical content and queues NDP1. IDs strictly increase until coordinated
  // epoch reset. Only an actual remote ACK selects a sparse baseline. No application input is
  // retained; refusal/exception preserves stream/channel admission and ID state.
  SnapshotSubmitResult Submit(const Snapshot &);
  // Borrows a complete owning message. On Backpressure retain/retry it before later stream
  // messages after draining ready output or channel TX. Decoded baseline/ready publication occurs
  // only after ACK admission, with all potentially throwing staging done first.
  SnapshotConsumeResult Consume(const ReliableMessage &);
  [[nodiscard]] std::optional<Snapshot> TakeReady();
  // Explicit recovery: retire only unacknowledged TX records, preserving the acknowledged
  // baseline and last submitted ID. Late ACKs cannot revive retired records. Next Submit is full.
  // Already queued messages are still owned by the borrowed channel and are not cancelled.
  bool AbandonPending() noexcept;
  // Host resets the borrowed channel first, then this owner to the same strictly newer epoch.
  // Clears pending/acked/RX/ready state and IDs; neither drives nor resets the channel itself.
  bool Reset(std::uint64_t epoch) noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t AcknowledgedBaseline() const noexcept;
  [[nodiscard]] std::size_t PendingSnapshots() const noexcept;
  [[nodiscard]] std::size_t TransmitBytes() const noexcept;
  [[nodiscard]] std::size_t ReceiveBytes() const noexcept;
  [[nodiscard]] bool NeedsFullSnapshot() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
