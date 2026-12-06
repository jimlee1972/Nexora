#pragma once
#include "Nexora/Network/EntityView.h"
namespace nexora::network {
// EVS1 schema: optional Bytes slots1..64, required Bytes65 metadata. Slot order follows
// canonical network index, not persistent slot allocation. Inner PRSN IDs are0 so unchanged
// records keep identical bytes across outer frame IDs. Metadata binds the exact inner schema,
// nonzero epoch and count. Outer Snapshot.id is the nonzero view frame ID.
[[nodiscard]] NEXORA_NETWORK_API ReplicationSchema EntityViewSnapshotSchema();
// Stateless owning conversion for the existing acknowledged SnapshotReplicationStream/NDP1.
// maximum_fields bounds each inner record; the outer stream needs its own>=65-field budget.
// maximum_bytes must fit both NEV1 and the complete full NDP1 wrapper (<=65536). No truncation.
// Allocation exceptions propagate; refusal/exception preserves output and borrowed source.
NEXORA_NETWORK_API EntityViewError EncodeEntityViewSnapshot(const ReplicationSchema &,
                                                            const EntityViewFrame &, Snapshot &,
                                                            EntityViewLimits = {});
// Strict bounded structural/schema/slot/order/ID0 preflight before allocating decoded payloads.
// Restores nested frame IDs into canonical NEV1 then uses the existing complete-view decoder.
// Does not apply/ACK/admit epochs, freshness or generations; hosts explicitly use the stream and
// EntityViewReceiver. Decoder-baseline ACK remains separate from application acceptance.
NEXORA_NETWORK_API EntityViewError DecodeEntityViewSnapshot(const ReplicationSchema &,
                                                            const Snapshot &, EntityViewFrame &,
                                                            EntityViewLimits = {});
} // namespace nexora::network
