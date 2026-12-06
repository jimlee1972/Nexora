#pragma once
#include "Nexora/Network/PeerEntityViewStream.h"
namespace nexora::network {
struct EntityViewFanoutOptions final {
  std::size_t maximum_offers{64}, maximum_source_bytes{262144};
  std::uint32_t maximum_attempts{64};
};
struct EntityViewFanoutOffer final {
  PeerEntityViewReplicationStream *peer{};
  const EntityViewFrame *source{};
  std::span<const EntityViewOwnership> ownership{};
};
enum class FanoutBeginResult : std::uint8_t {
  Accepted,
  Busy,
  InvalidCycle,
  InvalidOffer,
  Capacity
};
enum class FanoutPumpResult : std::uint8_t { Empty, Published, Backpressure };
struct EntityViewFanoutEvent final {
  std::uint64_t cycle{}, viewer{}, source_epoch{}, source_frame{}, peer_epoch{};
  std::uint32_t attempt{};
  PeerEntityViewSubmitResult result{};
  bool retry{}; // Pending at publication; Cancel does not rewrite a held event.
};
// Caller-driven fair scheduling, not IO/interest selection/World ownership or a cross-peer
// transaction. Host supplies already-scoped complete sources and authenticates peer bindings.
// Options:1..64 offers,56..4260864 logical source bytes,1..65535 attempts/offer; invalid throws.
// Serialize calls/destruction and input/peer access. Borrowed nonmovable peers outlive active
// offers; host may Consume/Reset them between calls, but competing Submit can cause stale refusal.
class NEXORA_NETWORK_API EntityViewFanout final {
public:
  explicit EntityViewFanout(EntityViewFanoutOptions = {});
  ~EntityViewFanout();
  EntityViewFanout(const EntityViewFanout &) = delete;
  EntityViewFanout &operator=(const EntityViewFanout &) = delete;
  // Nonzero strictly increasing cycle. Idle/no-held-event only. Atomically copies bounded source
  // frames/ownership after structural preflight; unique peer pointers/viewers. Each source stays
  // within64 entities/256 fields/64KiB. Logical charge: NEV1 bytes+16 tags+16 per ownership row.
  // Schema/policy semantics are reported per peer at Pump; no input span remains borrowed.
  // Refusal/allocation exception preserves prior scheduler state and never touches peer admission.
  FanoutBeginResult Begin(std::uint64_t cycle, std::span<const EntityViewFanoutOffer>);
  // At most one target attempt. Round-robin retry skips completed peers. One held owning event
  // backpressures with no work. Exception preserves this attempt/cursor/event/source; earlier
  // accepted peers remain committed. Following peer Submit, only nonthrowing publication/drop.
  FanoutPumpResult Pump();
  [[nodiscard]] std::optional<EntityViewFanoutEvent> TakeEvent() noexcept;
  // Drop pending source data/references only; preserve held event and cycle fence. Already
  // admitted peer/channel messages are unaffected. Host can then destroy previously borrowed peers.
  bool Cancel() noexcept;
  [[nodiscard]] std::uint64_t LastCycle() const noexcept;
  [[nodiscard]] std::size_t Remaining() const noexcept;
  [[nodiscard]] std::size_t SourceBytes() const noexcept;
  [[nodiscard]] bool HasEvent() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
