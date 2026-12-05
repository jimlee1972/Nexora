#pragma once
#include "Nexora/Network/EntityViewSnapshot.h"
#include "Nexora/Network/SnapshotStream.h"
namespace nexora::network {
struct EntityViewStreamOptions final {
  EntityViewLimits views;
  SnapshotStreamOptions snapshots;
};
struct EntityViewSubmitResult final {
  SnapshotSubmitResult status{SnapshotSubmitResult::InvalidSnapshot};
  EntityViewError error{EntityViewError::None};
};
enum class EntityViewEventStage : std::uint8_t { Conversion, Admission };
struct EntityViewStreamEvent final {
  std::uint64_t epoch{}, snapshot_id{};
  EntityViewEventStage stage{EntityViewEventStage::Conversion};
  EntityViewError error{EntityViewError::None};
  EntityViewFrame view;
  EntityViewChanges changes;
};
enum class EntityViewPumpResult : std::uint8_t {
  Empty,
  Published,
  Rejected,
  Backpressure,
  EpochMismatch
};
// Owns copied bounded inner schema, EVS1 snapshot stream, generational receiver and one event.
// Borrows an exclusively used RMC which outlives this nonmovable owner; serialize all calls and
// destruction with channel/source/output access. No I/O, clock, worker, callback or ECS owner.
// Effective wire bound is min(view, snapshot bytes),106..65536 and must fit the channel. Outer
// fields>=65; inner field/history/entity and existing snapshot count/byte limits remain separate.
// Invalid options/schema throw invalid_argument; allocation exceptions preserve live publication.
class NEXORA_NETWORK_API EntityViewReplicationStream final {
public:
  EntityViewReplicationStream(ReliableMessageChannel &, const ReplicationSchema &,
                              EntityViewStreamOptions = {});
  ~EntityViewReplicationStream();
  EntityViewReplicationStream(const EntityViewReplicationStream &) = delete;
  EntityViewReplicationStream &operator=(const EntityViewReplicationStream &) = delete;
  EntityViewSubmitResult Submit(const EntityViewFrame &);
  // Only decoder-baseline admission/ACK; application publication requires explicit PumpViews.
  // On Backpressure retain/retry this exact complete message before later data messages.
  SnapshotConsumeResult Consume(const ReliableMessage &);
  // One owning event applies backpressure. Failed allocating work retains the raw snapshot for
  // retry, preserving Current/history/event without re-consuming or re-ACKing the message.
  // Codec/admission refusal publishes an owning rejection event; Current remains unchanged.
  EntityViewPumpResult PumpViews();
  [[nodiscard]] std::optional<EntityViewStreamEvent> TakeEvent() noexcept;
  // Host resets borrowed channel first, then this same strictly newer epoch. Explicitly drops
  // TX/RX/application/raw/event history. Wrong reset preserves every owner-controlled state.
  bool Reset(std::uint64_t epoch) noexcept;
  // TX recovery only; received raw/application/event state is not abandoned.
  bool AbandonPending() noexcept;
  [[nodiscard]] const EntityViewFrame &Current() const noexcept;
  [[nodiscard]] std::size_t HistoryIndices() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::uint64_t LastSubmitted() const noexcept;
  [[nodiscard]] std::uint64_t AcknowledgedBaseline() const noexcept;
  [[nodiscard]] std::size_t PendingSnapshots() const noexcept;
  [[nodiscard]] std::size_t TransmitBytes() const noexcept;
  [[nodiscard]] std::size_t ReceiveBytes() const noexcept;
  [[nodiscard]] bool NeedsFullSnapshot() const noexcept;
  // Raw application-retry storage only; the backend can independently hold one ready snapshot.
  [[nodiscard]] bool HasPendingView() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
