#pragma once
#include "Nexora/Network/EntityViewSnapshot.h"
#include "SnapshotStreamTestData.h"
namespace entity_snapshot_test {
using namespace stream_test;
inline EntityViewFrame ViewState(unsigned index, bool server, unsigned epoch = 1) {
  EntityViewFrame view{epoch, std::uint64_t(epoch) * 1000 + index, {}};
  if (epoch == 1 && index == 6)
    return view;
  const auto seed = (server ? 17U : 71U) + (epoch == 2 ? 100U : 0U);
  const auto generation = epoch == 1 && index >= 5 && index != 10 ? 2U : 1U;
  EntityViewRecord a{{1, generation}, {{1, WireType::Bytes, Pattern(30000, seed)}}, {}};
  if (index < 8)
    a.unknown_fields = {{999, WireType::Bytes, Pattern(19, seed)}};
  else
    a.unknown_fields = {{999, WireType::Unsigned, Integer(seed)}};
  if (index >= 9)
    a.unknown_fields.push_back({1000, WireType::Bytes, {}});
  view.entities.push_back(std::move(a));
  if (!(epoch == 1 && index == 4))
    view.entities.push_back({{2, 1}, {{1, WireType::Bytes, Pattern(4000, seed + index)}}, {}});
  return view;
}
inline Snapshot ViewStreamState(unsigned index, bool server, unsigned epoch = 1) {
  Snapshot snapshot;
  Require(EncodeEntityViewSnapshot(Schema(), ViewState(index, server, epoch), snapshot) ==
              EntityViewError::None,
          "actual bounded complete view to snapshot conversion");
  return snapshot;
}
inline EntityViewFrame CheckViewStreamState(const Snapshot &snapshot, bool server, unsigned epoch) {
  Require(snapshot.id >= std::uint64_t(epoch) * 1000, "snapshot view epoch namespace");
  const auto index = static_cast<unsigned>(snapshot.id - std::uint64_t(epoch) * 1000);
  EntityViewFrame view;
  Require(DecodeEntityViewSnapshot(Schema(), snapshot, view) == EntityViewError::None &&
              view == ViewState(index, server, epoch),
          "actual sparse stream restores full canonical generational fields/opaque view");
  return view;
}
inline bool ViewFull(unsigned index, unsigned epoch) {
  return index == 0 || (epoch == 1 && (index == 3 || index == 11));
}
} // namespace entity_snapshot_test
