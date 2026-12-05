#include "Nexora/Network/Dormancy.h"
#include "Nexora/Network/InterestSnapshot.h"
#include "SnapshotStreamTestData.h"
#include <iostream>
using namespace stream_test;
namespace {
std::vector<NetworkEntityID> Visible(InterestManager &manager, ConnectionID connection,
                                     const IInterestProvider &provider) {
  for (unsigned i = 0; i < 4097; ++i) {
    auto change = manager.Update(connection, provider, 1);
    if (change.complete)
      return change.spawn;
  }
  throw std::runtime_error("complete interest scan deadline");
}
Snapshot Aggregate(std::uint64_t id, std::span<const NetworkEntityID> entities) {
  std::vector<std::byte> bytes;
  for (auto entity : entities)
    for (auto word : {entity.index, entity.generation})
      for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::byte>((word >> shift) & 255U));
  return {id, {{1, WireType::Bytes, std::move(bytes)}}, {}};
}
void Exchange(Portable &flow, SnapshotReplicationStream &sender,
              SnapshotReplicationStream &receiver, const Snapshot &source) {
  Require(sender.Submit(source) == SnapshotSubmitResult::Accepted,
          "actual scoped snapshot submission");
  Require(receiver.Consume(flow.Transfer()) == SnapshotConsumeResult::SnapshotReady,
          "actual Connection/message/stream scoped delivery");
  const auto ready = receiver.TakeReady();
  Require(ready && *ready == source, "complete aggregate contains only selected identities");
  Require(sender.Consume(flow.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
              sender.AcknowledgedBaseline() == source.id,
          "actual remote retained baseline ACK");
}
void Composition() {
  ServerEntityMap identities;
  const auto a = identities.Spawn(101), b = identities.Spawn(102), hidden = identities.Spawn(103);
  Require(a && b && hidden, "actual authoritative generational identities");
  std::vector<InterestEntity> world{
      {*a, {0, 0, 0}, 1, 1, 0}, {*b, {100, 0, 0}, 1, 1, 0}, {*hidden, {0, 0, 0}, 2, 1, 1}};
  InterestViewer one;
  one.connection = 1;
  one.position = {0, 0, 0};
  one.radius = 1;
  one.limit_zone = true;
  one.zone = 1;
  one.include_owned = true;
  one.subscriptions = {*hidden};
  auto two = one;
  two.connection = 2;
  two.position = {100, 0, 0};
  two.include_owned = false;
  two.subscriptions.clear();
  auto provider = CreateInterestSnapshot(world, std::array{one, two});
  Require(bool(provider), "actual scoped spatial source");
  InterestManager manager;
  const auto visible_one = Visible(manager, 1, *provider),
             visible_two = Visible(manager, 2, *provider);
  Require(visible_one == std::vector<NetworkEntityID>{*a} &&
              visible_two == std::vector<NetworkEntityID>{*b} && !manager.Contains(1, *hidden) &&
              !manager.Contains(2, *hidden),
          "mandatory zone gates prevent global/owner/subscription leakage");
  DormancyManager dormancy;
  Require(dormancy.Register(*a) == 1 && dormancy.Register(*b) == 1, "actual dirty tracking");
  auto first = dormancy.Evaluate(1, *a, manager.Contains(1, *a));
  Require(first.action == ReplicationAction::FullSnapshot,
          "first visible entity requires full state");
  Portable peer_one, peer_two;
  auto schema = message_test::Schema();
  SnapshotReplicationStream tx_one(peer_one.a, schema), rx_one(peer_one.b, schema),
      tx_two(peer_two.a, schema), rx_two(peer_two.b, schema);
  Exchange(peer_one, tx_one, rx_one, Aggregate(1, visible_one));
  Exchange(peer_two, tx_two, rx_two, Aggregate(1, visible_two));
  Require(dormancy.Acknowledge(1, *a, first.generation, tx_one.AcknowledgedBaseline()),
          "only actual retained stream baseline selects dormancy ACK");
  Require(dormancy.Evaluate(1, *a, true).action == ReplicationAction::None &&
              dormancy.Evaluate(2, *a, true).action == ReplicationAction::FullSnapshot,
          "confirmed dirty baseline remains connection-local");
  // Replace the immutable provider only after both complete scans. Moving a out and b in is one
  // manager publication; stream aggregate data is host-authored, not a new production world codec.
  world[0].position = {100, 0, 0};
  world[1].position = {0, 0, 0};
  auto moved = CreateInterestSnapshot(world, std::array{one, two});
  Require(bool(moved), "replacement immutable world snapshot");
  auto partial = manager.Update(1, *moved, 1);
  Require(!partial.complete && manager.Contains(1, *a) && !manager.Contains(1, *b),
          "partial replacement preserves prior visible set");
  (void)manager.Update(1, *moved, 1);
  auto departed = manager.Update(1, *moved, 1);
  Require(departed.complete && departed.spawn == std::vector<NetworkEntityID>{*b} &&
              departed.despawn == std::vector<NetworkEntityID>{*a},
          "atomic interest transition emits precise spawn/despawn");
  Require(dormancy.Evaluate(1, *a, false).action == ReplicationAction::Despawn &&
              !dormancy.Acknowledge(1, *a, 1, 1),
          "departure invalidates baseline and rejects delayed ACK");
  Exchange(peer_one, tx_one, rx_one, Aggregate(2, departed.spawn));
  auto entered = Visible(manager, 1, *provider);
  Require(entered == std::vector<NetworkEntityID>{*a},
          "explicit re-entry selects original spatial source");
  Require(dormancy.Evaluate(1, *a, true).action == ReplicationAction::FullSnapshot,
          "re-entry forces full entity snapshot independent of aggregate stream baseline");
  dormancy.SetDormant(*a, true);
  Require(dormancy.MarkDirty(*a) == 2 && !dormancy.IsDormant(*a),
          "actual dirty mutation wakes dormant entity");
  ClientEntityMap local;
  Require(local.Spawn(*a, 999) && local.Despawn(*a) && identities.Despawn(*a),
          "actual local/server retirement");
  const auto replacement = identities.Spawn(104);
  Require(replacement && replacement->index == a->index &&
              replacement->generation > a->generation && !local.Spawn(*a, 998),
          "retired generation cannot revive local mapping");
  world[0].entity = *replacement;
  world[0].position = {0, 0, 0};
  one.radius = 0;
  one.subscriptions = {*a};
  auto generation = CreateInterestSnapshot(world, std::array{one});
  Require(bool(generation), "fresh generation provider");
  // At the same coordinate radius0 includes both a fresh live ID and b; stale subscription never
  // fabricates its retired generation. Client mapping is still a separate explicit host action.
  auto fresh = generation->Query(1, 0, 64);
  Require(std::find(fresh.entities.begin(), fresh.entities.end(), *a) == fresh.entities.end() &&
              std::find(fresh.entities.begin(), fresh.entities.end(), *replacement) !=
                  fresh.entities.end(),
          "only actual live generational IDs leave provider");
  Require(peer_one.a.Reset(2) && peer_one.b.Reset(2) && tx_one.Reset(2) && rx_one.Reset(2),
          "coordinated real channel/stream epoch reset");
  Exchange(peer_one, tx_one, rx_one, Aggregate(1, fresh.entities));
  auto empty = CreateInterestSnapshot({}, {});
  Require(bool(empty), "explicit empty replacement source");
  auto removed = manager.Update(1, *empty, 64);
  Require(removed.complete && !removed.despawn.empty() && !manager.Contains(1, *a),
          "unknown viewer removes old set rather than global replication");
  std::cout << "NETWORK_INTEREST_SNAPSHOT_COMPOSITION actual_connection=1 message=1 stream=1 "
               "scoped=1 dirty=1 reentry=1 generation=1 epoch=1 no_global=1\n";
}
} // namespace
int main() {
  try {
    Composition();
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
