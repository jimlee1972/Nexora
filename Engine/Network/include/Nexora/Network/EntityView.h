#pragma once
#include "Nexora/Network/Replication.h"
#include <memory>
namespace nexora::network {
struct EntityViewRecord final {
  NetworkEntityID entity;
  std::vector<SnapshotField> fields, unknown_fields;
  friend bool operator==(const EntityViewRecord &, const EntityViewRecord &) = default;
};
struct EntityViewFrame final {
  std::uint64_t epoch{}, id{};
  std::vector<EntityViewRecord> entities;
  friend bool operator==(const EntityViewFrame &, const EntityViewFrame &) = default;
};
struct EntityViewLimits final {
  std::size_t maximum_bytes{65536}, maximum_entities{64}, maximum_fields{256};
  std::size_t maximum_history_indices{4096};
};
enum class EntityViewError : std::uint8_t {
  None,
  InvalidLimits,
  InvalidSchema,
  Capacity,
  WrongSchema,
  Malformed,
  InvalidInterest,
  EpochMismatch,
  StaleFrame,
  StaleEntity
};
// NEV1 complete scoped view. Canonical PRSN bodies all bind to this frame ID and exact schema.
// Epoch/frame IDs are nonzero. Unknown fields are retained. Invalid input encodes empty.
[[nodiscard]] NEXORA_NETWORK_API std::vector<std::byte>
EncodeEntityViewFrame(const ReplicationSchema &, const EntityViewFrame &, EntityViewLimits = {});
// Bounded structural preflight before allocation; refusal/exception preserves old output, even
// when input bytes alias its payload storage. Success returns a canonical owning value.
NEXORA_NETWORK_API EntityViewError DecodeEntityViewFrame(const ReplicationSchema &,
                                                         std::span<const std::byte>,
                                                         EntityViewFrame &, EntityViewLimits = {});
// Borrows one stable world/provider for this synchronous call. World has<=4096 unique active
// indices. A fresh provider scan must advance an inspected-candidate cursor0..4096,<=64/call;
// unknown/duplicate/stale IDs or invalid progress refuse. Only selected bounded fields are copied.
// Full selection must fit, never silently truncated. Output is unchanged on refusal/exception.
NEXORA_NETWORK_API EntityViewError BuildEntityViewFrame(const ReplicationSchema &,
                                                        std::uint64_t epoch, std::uint64_t frame_id,
                                                        std::span<const EntityViewRecord> world,
                                                        const IInterestProvider &, ConnectionID,
                                                        EntityViewFrame &, EntityViewLimits = {});
struct EntityViewChanges final {
  EntityViewError error{EntityViewError::None};
  std::vector<NetworkEntityID> spawned, updated, departed;
};
// Owns one complete decoded view and bounded generation high-water history; no ECS ownership.
// Initial epoch must be negotiated by the host. Copies schema<=256 fields with<=64-byte names.
// Invalid constructor arguments throw invalid_argument; allocation exceptions propagate.
class NEXORA_NETWORK_API EntityViewReceiver final {
public:
  EntityViewReceiver(const ReplicationSchema &, std::uint64_t epoch, EntityViewLimits = {});
  ~EntityViewReceiver();
  EntityViewReceiver(const EntityViewReceiver &) = delete;
  EntityViewReceiver &operator=(const EntityViewReceiver &) = delete;
  // Stage decode/history/diffs before atomic publication. Owning change lists outlive this owner.
  // Lower seen generations refuse the whole frame; same-generation interest re-entry is allowed.
  // A generation replacement emits both departure and spawn, not update. No callback or I/O.
  [[nodiscard]] EntityViewChanges Apply(std::span<const std::byte>);
  // Clears current view and history only for a strictly newer nonzero host-negotiated epoch.
  bool ResetEpoch(std::uint64_t) noexcept;
  // Borrowed until successful Apply/ResetEpoch or destruction. No partial publication.
  [[nodiscard]] const EntityViewFrame &Current() const noexcept;
  [[nodiscard]] std::size_t HistoryIndices() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
