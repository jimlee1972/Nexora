#pragma once
#include "Nexora/Network/EntityViewPolicy.h"
#include "Nexora/Network/EntityViewStream.h"
namespace nexora::network {
struct PeerEntityViewStreamOptions final {
  EntityViewStreamOptions stream;
  // Separate logical candidate cache, including the confirmed candidate. Charge is NEV1 bytes
  // plus16 identity bytes and16 per ownership row. Schema/policies/backend/RSS are separate.
  std::size_t maximum_policy_bytes{262144};
};
struct PeerEntityViewSubmitResult final {
  SnapshotSubmitResult status{SnapshotSubmitResult::InvalidSnapshot};
  EntityViewPolicyResult policy{};
  EntityViewError stream_error{EntityViewError::None};
};
// Owns copied bounded schema/policies, immutable viewer, entity stream and reserved2..8-entry
// policy candidate cache. Borrows one exclusively used RMC for life; caller serializes all calls
// and destruction, authenticates/binds viewer/ownership and owns I/O/clocks/pumping/World commit.
// Exact actual ACK internally selects a retained candidate; no unconfirmed baseline injection.
// Invalid options/schema/policies/viewer throw invalid_argument. Policy bytes<=262144 and must
// fit two effective maximum view+identity+ownership charges. Existing stream bounds also apply.
class NEXORA_NETWORK_API PeerEntityViewReplicationStream final {
public:
  PeerEntityViewReplicationStream(ReliableMessageChannel &, const ReplicationSchema &,
                                  std::span<const EntityViewFieldPolicy>, ConnectionID viewer,
                                  PeerEntityViewStreamOptions = {});
  ~PeerEntityViewReplicationStream();
  PeerEntityViewReplicationStream(const PeerEntityViewReplicationStream &) = delete;
  PeerEntityViewReplicationStream &operator=(const PeerEntityViewReplicationStream &) = delete;
  // Stages complete policy/charge before backend Submit; only after Accepted does a reserved
  // nonthrowing move retain metadata. Refusal/exception preserves cache/backend/channel/fences.
  PeerEntityViewSubmitResult Submit(const EntityViewFrame &, std::span<const EntityViewOwnership>);
  // Same-message retry on Backpressure. Actual ACK retires older metadata without allocation.
  // Decoder ACK, PumpViews data admission and actual World commit remain separate.
  SnapshotConsumeResult Consume(const ReliableMessage &);
  EntityViewPumpResult PumpViews();
  [[nodiscard]] std::optional<EntityViewStreamEvent> TakeEvent() noexcept;
  bool Reset(std::uint64_t epoch) noexcept; // Channel-first, same strictly newer epoch.
  bool AbandonPending() noexcept; // Preserve confirmed metadata/source fence and RX/application.
  // Borrow only the actual confirmed candidate, null before ACK. Old epoch remains observable
  // until successful Reset. Expires on accepted Submit/ACK/Abandon/Reset/destruction.
  [[nodiscard]] const PeerEntityView *AcknowledgedView() const noexcept;
  [[nodiscard]] ConnectionID Viewer() const noexcept;
  [[nodiscard]] std::size_t PolicySnapshots() const noexcept;
  [[nodiscard]] std::size_t PolicyBytes() const noexcept;
  [[nodiscard]] const EntityViewFrame &Current() const noexcept;
  [[nodiscard]] std::size_t HistoryIndices() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t LastSubmitted() const noexcept;
  [[nodiscard]] std::uint64_t AcknowledgedBaseline() const noexcept;
  [[nodiscard]] std::size_t PendingSnapshots() const noexcept;
  [[nodiscard]] std::size_t TransmitBytes() const noexcept;
  [[nodiscard]] std::size_t ReceiveBytes() const noexcept;
  [[nodiscard]] bool NeedsFullSnapshot() const noexcept;
  [[nodiscard]] bool HasPendingView() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
