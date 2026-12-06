#pragma once
#include "Nexora/Network/PeerEntityViewStream.h"
#include "QuantizedFieldTestData.h"
namespace peer_stream_test {
using namespace quantized_test;
inline PeerEntityViewStreamOptions PeerOptions() {
  PeerEntityViewStreamOptions options;
  options.stream.snapshots.maximum_transmit_snapshots = 3;
  return options;
}
struct PeerPair final {
  Portable transport;
  PeerEntityViewReplicationStream sender, receiver;
  explicit PeerPair(PeerEntityViewStreamOptions options = PeerOptions())
      : sender(transport.a, PolicySchema(), Rules(), 7, options),
        receiver(transport.b, PolicySchema(), Rules(), 8, options) {}
};
inline PeerEntityViewSubmitResult Submit(PeerPair &pair, const EntityViewFrame &source,
                                         ConnectionID owner = 7) {
  return pair.sender.Submit(source, SmallOwners(source, owner));
}
inline EntityViewStreamEvent
Receive(PeerPair &pair, EntityViewPumpResult expected = EntityViewPumpResult::Published) {
  Require(pair.receiver.Consume(pair.transport.Transfer()) ==
                  SnapshotConsumeResult::SnapshotReady &&
              pair.receiver.PumpViews() == expected,
          "actual policy stream decoder ACK/application event");
  auto event = pair.receiver.TakeEvent();
  Require(bool(event), "owning peer stream event");
  return std::move(*event);
}
inline void Ack(PeerPair &pair,
                SnapshotConsumeResult expected = SnapshotConsumeResult::Acknowledged) {
  Require(pair.sender.Consume(pair.transport.Transfer(false)) == expected,
          "actual remote policy metadata ACK");
}
inline unsigned Initial(const PeerEntityViewReplicationStream &owner) {
  const auto *profile = owner.AcknowledgedView();
  Require(profile && profile->view.entities.size() == 1, "actual confirmed profile");
  const auto *field = Field(profile->view.entities[0], 3);
  Require(field && field->payload.size() == 1, "confirmed scalar initial value");
  return std::to_integer<unsigned>(field->payload[0]);
}
} // namespace peer_stream_test
