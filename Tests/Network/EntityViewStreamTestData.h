#pragma once
#include "EntityViewSnapshotTestData.h"
#include "Nexora/Network/EntityViewStream.h"
namespace entity_stream_test {
using namespace entity_snapshot_test;
struct OwnedPair final {
  Portable transport;
  EntityViewReplicationStream sender{transport.a, Schema()}, receiver{transport.b, Schema()};
  void Send(const EntityViewFrame &view) {
    Require(sender.Submit(view).status == SnapshotSubmitResult::Accepted, "owned view submit");
    Require(receiver.Consume(transport.Transfer()) == SnapshotConsumeResult::SnapshotReady,
            "actual owned decoder-baseline receive");
  }
  void Ack() {
    Require(sender.Consume(transport.Transfer(false)) == SnapshotConsumeResult::Acknowledged,
            "actual owned remote ACK");
  }
};
inline EntityViewFrame Fixture(unsigned index) {
  EntityViewFrame view{1, index + 1, {}};
  if (index != 2)
    view.entities.push_back({{7, index == 4 ? 2U : 1U},
                             {{1, WireType::Bytes, {static_cast<std::byte>(index + 1)}}},
                             {}});
  return view;
}
inline EntityViewStreamEvent
Apply(OwnedPair &pair, const EntityViewFrame &view,
      EntityViewPumpResult expected = EntityViewPumpResult::Published) {
  pair.Send(view);
  pair.Ack();
  Require(pair.receiver.PumpViews() == expected, "explicit owned application publication");
  auto event = pair.receiver.TakeEvent();
  Require(bool(event), "one owning application event");
  return std::move(*event);
}
} // namespace entity_stream_test
