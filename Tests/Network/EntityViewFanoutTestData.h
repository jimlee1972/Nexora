#pragma once
#include "Nexora/Network/EntityViewFanout.h"
#include "PeerViewStreamTestData.h"
namespace fanout_test {
using namespace peer_stream_test;
inline PeerEntityViewStreamOptions FanoutPeerOptions() {
  auto o = PeerOptions();
  o.stream.snapshots.maximum_transmit_snapshots = 2;
  return o;
}
struct LinkPair final {
  Portable transport;
  PeerEntityViewReplicationStream sender, receiver;
  explicit LinkPair(ConnectionID viewer)
      : sender(transport.a, PolicySchema(), Rules(), viewer, FanoutPeerOptions()),
        receiver(transport.b, PolicySchema(), Rules(), 99, FanoutPeerOptions()) {}
};
inline void Seed(LinkPair &link, unsigned index) {
  const auto s = SmallSource(index);
  Require(link.sender.Submit(s, SmallOwners(s, 7)).status == SnapshotSubmitResult::Accepted,
          "seed actual bounded peer");
}
inline EntityViewStreamEvent Deliver(LinkPair &link) {
  Require(link.receiver.Consume(link.transport.Transfer()) ==
                  SnapshotConsumeResult::SnapshotReady &&
              link.receiver.PumpViews() == EntityViewPumpResult::Published,
          "real fanout application event");
  auto e = link.receiver.TakeEvent();
  Require(bool(e), "owning fanout receiving event");
  return std::move(*e);
}
inline void Confirm(LinkPair &link) {
  Require(link.sender.Consume(link.transport.Transfer(false)) ==
              SnapshotConsumeResult::Acknowledged,
          "actual fanout peer ACK");
}
inline EntityViewFanoutEvent Attempt(EntityViewFanout &fanout) {
  Require(fanout.Pump() == FanoutPumpResult::Published, "one peer fanout attempt");
  auto e = fanout.TakeEvent();
  Require(bool(e), "one owning fanout event");
  return *e;
}
inline EntityViewFrame FanoutExpected(unsigned index, unsigned slot) {
  auto view = QuantizedSource(index, true, 1, true);
  const auto initial = QuantizedSource(index >= 2 ? (slot == 0 ? 1 : 0) : index, true, 1, true);
  const auto viewer = slot == 0 ? 7U : 8U;
  for (auto &record : view.entities) {
    const auto own = record.entity.index == 1 ? 7U : 8U;
    std::vector<SnapshotField> filtered;
    const auto old = std::find_if(initial.entities.begin(), initial.entities.end(),
                                  [&](const auto &r) { return r.entity == record.entity; });
    Require(old != initial.entities.end(), "independent initial lifetime record");
    for (const auto &f : record.fields) {
      if ((f.id == 2 || f.id == 4) && own != viewer)
        continue;
      const auto *v = (f.id == 3 || f.id == 4) ? Field(*old, f.id) : &f;
      Require(v != nullptr, "independent initial field");
      filtered.push_back(*v);
    }
    record.fields = std::move(filtered);
  }
  return view;
}
} // namespace fanout_test
