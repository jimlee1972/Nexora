#pragma once
#include "MessageChannelTestData.h"
#include "Nexora/Network/EntityView.h"
#include "Nexora/Network/InterestSnapshot.h"
namespace entity_view_test {
using namespace message_test;
inline EntityViewRecord Record(NetworkEntityID entity, std::size_t bytes, unsigned seed) {
  return {entity,
          {{1, WireType::Bytes, Pattern(bytes, seed)}},
          {{999, WireType::Bytes, Pattern(19, seed + 9)}}};
}
inline EntityViewFrame Expected(unsigned index, bool server, unsigned epoch = 1) {
  const auto id = std::uint64_t(epoch) * 1000 + (epoch == 1 ? std::min(index, 5U) : index);
  if (epoch == 1 && index == 4)
    return {epoch, id, {}};
  const NetworkEntityID entity =
      epoch == 2
          ? (index ? NetworkEntityID{1, 1} : NetworkEntityID{2, 1})
          : ((index == 0 || index == 3) ? NetworkEntityID{1, 1}
                                        : NetworkEntityID{2, (index == 1 || index == 5) ? 1U : 2U});
  return {epoch,
          id,
          {Record(entity, 30000,
                  (server ? 17U : 71U) + (epoch == 2 ? 100U : 0U) +
                      (epoch == 1 ? std::min(index, 5U) : index))}};
}
inline EntityViewFrame Selected(unsigned index, bool server, unsigned epoch = 1) {
  auto expected = Expected(index, server, epoch);
  std::vector<EntityViewRecord> world{Record({1, 1}, 30000, 3), Record({2, 1}, 30000, 4),
                                      Record({99, 1}, 4000, 5)};
  if (!expected.entities.empty())
    world[expected.entities[0].entity.index - 1] = expected.entities[0];
  std::vector<InterestEntity> positions;
  for (const auto &record : world)
    positions.push_back({record.entity, {100, 0, 0}, 1, 1, 0});
  if (!expected.entities.empty())
    positions[expected.entities[0].entity.index - 1].position = {0, 0, 0};
  positions[2].position = {0, 0, 0};
  positions[2].zone = 9;
  positions[2].owner = 7;
  InterestViewer viewer;
  viewer.connection = 7;
  viewer.radius = 1;
  viewer.zone = 1;
  viewer.limit_zone = true;
  viewer.include_owned = true;
  viewer.subscriptions = {{99, 1}};
  auto provider = CreateInterestSnapshot(positions, std::array{viewer});
  Require(bool(provider), "actual immutable scoped source");
  EntityViewFrame frame;
  Require(BuildEntityViewFrame(Schema(), epoch, expected.id, world, *provider, 7, frame) ==
                  EntityViewError::None &&
              frame == expected,
          "actual full field selection matches independent peer scope, never hidden "
          "owner/subscription");
  return frame;
}
inline std::vector<std::byte> ViewPayload(unsigned index, bool server, unsigned epoch = 1) {
  auto bytes = EncodeEntityViewFrame(Schema(), Selected(index, server, epoch));
  Require(!bytes.empty() && bytes.size() <= 65536,
          "actual complete NEV1 wire within message capacity");
  return bytes;
}
inline void CheckView(EntityViewReceiver &receiver, const ReliableMessage &message, unsigned index,
                      bool server, unsigned epoch) {
  Require(message.epoch == epoch && message.id == index + 1,
          "actual reliable view message identity");
  const auto before = receiver.Current();
  const auto history = receiver.HistoryIndices();
  const auto change = receiver.Apply(message.bytes);
  if (epoch == 1 && (index == 5 || index == 7)) {
    Require(change.error ==
                    (index == 5 ? EntityViewError::StaleEntity : EntityViewError::StaleFrame) &&
                receiver.Current() == before && receiver.HistoryIndices() == history &&
                change.spawned.empty() && change.updated.empty() && change.departed.empty(),
            "stale generation/frame refuses atomically without publishing or consuming frame ID");
    return;
  }
  Require(change.error == EntityViewError::None &&
              receiver.Current() == Expected(index, server, epoch),
          "actual selected full fields/foreign bytes and complete atomic receiver view");
  if (epoch == 1 && index == 2)
    Require(change.departed == std::vector<NetworkEntityID>{{2, 1}} &&
                change.spawned == std::vector<NetworkEntityID>{{2, 2}},
            "native generation replacement emits exact old departure/new spawn");
  if (epoch == 1 && index == 3)
    Require(change.spawned == std::vector<NetworkEntityID>{{1, 1}},
            "native same-generation interest re-entry is allowed");
  if (epoch == 1 && index == 4)
    Require(change.departed == std::vector<NetworkEntityID>{{1, 1}},
            "native empty complete view emits departure");
  if (epoch == 2 && index == 0)
    Require(receiver.HistoryIndices() == 1 &&
                change.spawned == std::vector<NetworkEntityID>{{2, 1}},
            "fresh negotiated epoch clears older generation high-water history");
}
} // namespace entity_view_test
