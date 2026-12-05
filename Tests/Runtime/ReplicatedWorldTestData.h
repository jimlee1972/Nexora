#pragma once
#include "MessageChannelTestData.h"
#include "Nexora/Network/InterestSnapshot.h"
#include "Nexora/NetworkIntegration/ReplicatedWorld.h"
#include <cmath>
namespace replicated_world_test {
namespace runtime = nexora::runtime;
using namespace message_test;
using namespace nexora::network::integration;
inline runtime::Transform Pose(unsigned index, bool server, unsigned epoch = 1) {
  return {(server ? 100.0 : -100.0) + index, 2.0 * epoch, -3.0, 0, 0, 0, 2, -2, 3, 0.5};
}
inline EntityViewRecord Record(NetworkEntityID id, runtime::Transform transform,
                               unsigned seed = 0) {
  auto payload = EncodeReplicatedTransform(transform);
  Require(payload.size() == 80, "actual typed TRS payload");
  return {id,
          {{1, WireType::Bytes, std::move(payload)}},
          {{999, WireType::Bytes, Pattern(30000, seed)}}};
}
inline EntityViewFrame Expected(unsigned index, bool server, unsigned epoch = 1) {
  const auto step = epoch == 1 ? (index >= 8 ? 6U : std::min(index, 5U)) : index;
  const auto id = std::uint64_t(epoch) * 1000 + step;
  if (epoch == 1 && index == 4)
    return {epoch, id, {}};
  const auto entity = epoch == 2 ? (index ? NetworkEntityID{1, 1} : NetworkEntityID{2, 1})
                                 : ((index == 0 || index == 3)
                                        ? NetworkEntityID{1, 1}
                                        : NetworkEntityID{2, (index == 1 || index == 5) ? 1U : 2U});
  auto record = Record(entity, Pose(step, server, epoch), (server ? 17U : 71U) + step);
  if (epoch == 1 && index == 8)
    record.fields[0].payload.pop_back();
  return {epoch, id, {std::move(record)}};
}
inline EntityViewFrame Selected(unsigned index, bool server, unsigned epoch = 1) {
  auto expected = Expected(index, server, epoch);
  std::vector<EntityViewRecord> world{Record({1, 1}, {}), Record({2, 1}, {}), Record({99, 1}, {})};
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
  Require(bool(provider), "actual scoped transform source");
  EntityViewFrame frame;
  Require(BuildEntityViewFrame(ReplicatedTransformSchema(), epoch, expected.id, world, *provider, 7,
                               frame) == EntityViewError::None &&
              frame == expected,
          "actual selected transform/foreign fields never include hidden owner/subscription");
  return frame;
}
inline std::vector<std::byte> ViewPayload(unsigned index, bool server, unsigned epoch = 1) {
  auto bytes = EncodeEntityViewFrame(ReplicatedTransformSchema(), Selected(index, server, epoch));
  Require(!bytes.empty(), "actual scoped transform NEV1 encoding");
  return bytes;
}
inline void CheckPoses(const ReplicatedTransformWorld &owner) {
  const auto poses = owner.World().SceneWorldPoses(owner.Scene());
  Require(poses && poses->size() == owner.Current().entities.size() &&
              owner.World().Kind() == runtime::WorldKind::Play &&
              owner.World().ActiveSceneCount() == 1 &&
              owner.World().ActiveEntityCount() == poses->size(),
          "actual dedicated active Runtime World membership");
  for (const auto &record : owner.Current().entities) {
    const auto local = owner.Resolve(record.entity);
    Require(local && owner.Resolve(*local) == record.entity,
            "actual bidirectional generational/local binding");
    const auto found = std::find_if(poses->begin(), poses->end(),
                                    [&](const auto &pose) { return pose.id == *local; });
    Require(found != poses->end(), "actual Runtime entity exists");
    runtime::Transform expected;
    Require(DecodeReplicatedTransform(record.fields[0].payload, expected),
            "actual typed TRS expected pose");
    const std::array a{found->transform.x,  found->transform.y,  found->transform.z,
                       found->transform.qx, found->transform.qy, found->transform.qz,
                       found->transform.qw, found->transform.sx, found->transform.sy,
                       found->transform.sz};
    const std::array b{expected.x,  expected.y,  expected.z,  expected.qx, expected.qy,
                       expected.qz, expected.qw, expected.sx, expected.sy, expected.sz};
    for (unsigned i = 0; i < a.size(); ++i)
      Require(std::abs(a[i] - b[i]) < 1e-10,
              "actual normalized mirrored/nonuniform TRS matches decoded source");
    Require(found->matrix[12] == expected.x && found->matrix[13] == expected.y &&
                found->matrix[14] == expected.z,
            "actual affine world origin matches source");
  }
}
inline void Prime(ReplicatedTransformWorld &owner) {
  const auto schema = ReplicatedTransformSchema();
  auto record = Record({555, 1}, {});
  record.unknown_fields.clear();
  Require(owner.Apply(EncodeEntityViewFrame(schema, {1, 1, {record}})).error ==
                  ReplicatedWorldError::None &&
              owner.Apply(EncodeEntityViewFrame(schema, {1, 2, {}})).error ==
                  ReplicatedWorldError::None,
          "explicit prior local lifetime gives peers independent local IDs");
}
inline void CheckWorld(ReplicatedTransformWorld &receiver, const ReliableMessage &message,
                       unsigned index, bool server, unsigned epoch) {
  Require(message.epoch == epoch && message.id == index + 1,
          "actual transform reliable message identity");
  const auto before = receiver.Current();
  const auto history = receiver.HistoryIndices();
  const auto scene = receiver.World().SaveScene(receiver.Scene());
  const std::vector<ReplicatedEntityBinding> bindings(receiver.Bindings().begin(),
                                                      receiver.Bindings().end());
  const auto change = receiver.Apply(message.bytes);
  if (epoch == 1 && (index == 5 || index == 7 || index == 8)) {
    const bool typed = index == 8;
    Require(change.error == (typed ? ReplicatedWorldError::InvalidTransform
                                   : ReplicatedWorldError::ViewRejected) &&
                change.view_error == (typed        ? EntityViewError::None
                                      : index == 5 ? EntityViewError::StaleEntity
                                                   : EntityViewError::StaleFrame) &&
                receiver.Current() == before && receiver.HistoryIndices() == history &&
                receiver.World().SaveScene(receiver.Scene()) == scene &&
                std::vector<ReplicatedEntityBinding>(receiver.Bindings().begin(),
                                                     receiver.Bindings().end()) == bindings &&
                change.spawned.empty() && change.updated.empty() && change.departed.empty(),
            "refused view/typed fields preserve actual World/local IDs/receiver/history/fences");
    return;
  }
  Require(change.error == ReplicatedWorldError::None &&
              receiver.Current() == Expected(index, server, epoch),
          "actual World publication and owning known/foreign state");
  CheckPoses(receiver);
  for (const auto &departed : change.departed)
    Require(!receiver.Resolve(departed.local) && !receiver.World().FindEntity(departed.local),
            "departed/old-generation Runtime handle does not revive");
  if (epoch == 1 && index == 2)
    Require(change.departed.size() == 1 && change.spawned.size() == 1 &&
                change.departed[0].network == NetworkEntityID{2, 1} &&
                change.spawned[0].network == NetworkEntityID{2, 2} &&
                change.spawned[0].local > change.departed[0].local,
            "actual generation replacement allocates fresh monotonic Runtime entity");
  if (epoch == 1 && index == 9)
    Require(change.updated.size() == 1 && change.spawned.empty() &&
                receiver.Resolve(NetworkEntityID{2, 2}) == bindings[0].local,
            "corrected same frame updates actual existing local entity");
  if (epoch == 2 && index == 0)
    Require(receiver.HistoryIndices() == 1 && change.spawned.size() == 1 &&
                change.spawned[0].network == NetworkEntityID{2, 1},
            "fresh negotiated epoch clears network history without resetting local ID watermark");
}
} // namespace replicated_world_test
