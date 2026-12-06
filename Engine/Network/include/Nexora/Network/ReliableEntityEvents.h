#pragma once
#include "Nexora/Network/MessageChannel.h"
#include "Nexora/Network/Replication.h"
namespace nexora::network {
struct ReliableEntityEvent final {
  std::uint64_t epoch{}, id{};
  NetworkEntityID target;
  Snapshot payload;
  friend bool operator==(const ReliableEntityEvent &, const ReliableEntityEvent &) = default;
};
struct ReliableEntityEventOptions final {
  std::size_t maximum_wire_bytes{65536}, maximum_fields{256}, maximum_pending_events{8},
      maximum_pending_bytes{131072};
};
enum class EntityEventSubmitResult : std::uint8_t {
  Accepted,
  Backpressure,
  InvalidEvent,
  EpochMismatch
};
enum class EntityEventConsumeResult : std::uint8_t {
  EventReady,
  Acknowledged,
  IgnoredAcknowledgement,
  StaleEvent,
  Backpressure,
  Malformed,
  PayloadRejected,
  EpochMismatch
};
enum class EntityEventCommitResult : std::uint8_t {
  Accepted,
  Backpressure,
  InvalidState,
  EpochMismatch
};
// One caller-serialized typed event stream over an exclusively borrowed RMC. Host owns numeric
// target authorization/generation policy, session/IO/clocks and World effects. No automatic
// callbacks, delivery retries, timeout, persistence or cross-crash exactly-once claim.
// Options:60..65536 wire bytes,1..256 fields,1..8 pending TX events, wire..524288 pending bytes.
// Schema is copied after bounded validation (names<=64). Invalid construction throws.
class NEXORA_NETWORK_API ReliableEntityEventStream final {
public:
  ReliableEntityEventStream(ReliableMessageChannel &, const ReplicationSchema &,
                            ReliableEntityEventOptions = {});
  ~ReliableEntityEventStream();
  ReliableEntityEventStream(const ReliableEntityEventStream &) = delete;
  ReliableEntityEventStream &operator=(const ReliableEntityEventStream &) = delete;
  // Strictly increasing nonzero IDs (gaps allowed), matching bound epoch and payload.id==id.
  // Owning NRE1 serialization stages before channel admission; metadata publication cannot throw.
  // TX wire charges remain until an exact remote application commit ACK, not transport completion.
  EntityEventSubmitResult Submit(const ReliableEntityEvent &);
  // Complete owning RMC message. One RX event/commit identity. New data backpressures until Commit;
  // structurally valid stale IDs discard before payload decoding, never redeliver or emit an ACK.
  // Refusal/exception preserves stream state; host retains/retries only unaccepted input.
  EntityEventConsumeResult Consume(const ReliableMessage &);
  // Owning payload can outlive stream/reset. Taking does not ACK or free the receive obligation.
  [[nodiscard]] std::optional<ReliableEntityEvent> TakeEvent() noexcept;
  // Host calls after applying the taken event. Explicit epoch prevents old taken events from
  // committing a new session's same ID. Queue refusal/exception leaves this identity retryable;
  // host retries Commit without repeating its World effects. No ACK before Take.
  EntityEventCommitResult Commit(std::uint64_t epoch, std::uint64_t id);
  // Channel-first strictly newer coordinated epoch. Clears pending obligations and clocks;
  // caller-owned taken events remain valid values. Never silently abandons individual events.
  bool Reset(std::uint64_t epoch) noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t LastSubmitted() const noexcept;
  [[nodiscard]] std::uint64_t LastReceived() const noexcept;
  [[nodiscard]] std::uint64_t LastCommitted() const noexcept;
  [[nodiscard]] std::uint64_t LastAcknowledged() const noexcept;
  [[nodiscard]] std::uint64_t PendingCommit() const noexcept;
  [[nodiscard]] std::size_t PendingEvents() const noexcept;
  [[nodiscard]] std::size_t TransmitBytes() const noexcept;
  [[nodiscard]] std::size_t ReceiveBytes() const noexcept;
  [[nodiscard]] bool HasEvent() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
