#pragma once
#include "Nexora/NetworkIntegration/ReplicatedCapture.h"
#include "ReplicatedInterpolationTestData.h"
namespace replicated_capture_test {
using namespace replicated_interpolation_test;
using CaptureError = ReplicatedCaptureError;
inline std::unique_ptr<IInterestProvider> Select(std::span<const NetworkEntityID> selected,
                                                 std::span<const NetworkEntityID> all) {
  std::vector<InterestEntity> positions;
  for (auto id : all)
    positions.push_back(
        {id,
         {std::find(selected.begin(), selected.end(), id) == selected.end() ? 100 : 0, 0, 0},
         1,
         1,
         0});
  InterestViewer viewer;
  viewer.connection = 7;
  viewer.radius = 1;
  return CreateInterestSnapshot(positions, std::array{viewer});
}
inline EntityViewFrame Captured(unsigned index, bool server, unsigned epoch = 1) {
  const auto expected = Expected(index, server, epoch);
  const auto step = epoch == 1 ? (index >= 8 ? 6U : std::min(index, 5U)) : index;
  runtime::World source(runtime::WorldKind::Play);
  const auto scene = source.LoadScene("Authoritative Transform Source");
  Require(source.Activate(scene), "actual active source World");
  ServerEntityMap mapping;
  const auto dummy = source.CreateEntity(scene).id;
  const auto a = source.CreateEntity(scene).id;
  auto b = source.CreateEntity(scene).id;
  const auto hidden = source.CreateEntity(scene).id;
  Require(mapping.Spawn(dummy) == NetworkEntityID{0, 1} &&
              mapping.Spawn(a) == NetworkEntityID{1, 1} &&
              mapping.Spawn(b) == NetworkEntityID{2, 1} &&
              mapping.Spawn(hidden) == NetworkEntityID{3, 1},
          "actual server mapping allocates outgoing identities");
  if (!expected.entities.empty() && expected.entities[0].entity.generation == 2) {
    Require(mapping.Despawn({2, 1}), "server generation replacement");
    runtime::WorldCommandBuffer remove;
    remove.DestroyEntity(b);
    Require(remove.Apply(source), "actual source generation departure");
    b = source.CreateEntity(scene).id;
    Require(mapping.Spawn(b) == NetworkEntityID{2, 2},
            "server allocator recycled advanced generation");
  }
  std::vector<InterestEntity> positions{{{1, 1}, {100, 0, 0}, 1, 1, 0},
                                        {*mapping.Resolve(b), {100, 0, 0}, 1, 1, 0},
                                        {{3, 1}, {0, 0, 0}, 9, 1, 7}};
  if (!expected.entities.empty()) {
    const auto id = expected.entities[0].entity;
    const auto local = mapping.Resolve(id);
    Require(local && source.SetTransforms(
                         std::array{runtime::TransformWrite{*local, Pose(step, server, epoch)}}),
            "authoritative source owns actual outgoing Runtime transform");
    positions[id.index - 1].position = {0, 0, 0};
  }
  InterestViewer viewer;
  viewer.connection = 7;
  viewer.radius = 1;
  viewer.zone = 1;
  viewer.limit_zone = true;
  viewer.include_owned = true;
  viewer.subscriptions = {{3, 1}};
  const auto interest = CreateInterestSnapshot(positions, std::array{viewer});
  Require(bool(interest), "immutable scoped source interest");
  const auto before = source.SaveScene(scene);
  EntityViewFrame frame;
  const auto result = CaptureReplicatedTransformView(
      source, scene, mapping, std::array{b, hidden, a}, *interest, 7, epoch, expected.id, frame);
  Require(result.error == CaptureError::None && source.SaveScene(scene) == before &&
              mapping.Size() == 4,
          "actual World/map/interest extraction has no source writes");
  if (!frame.entities.empty()) {
    // Explicit host-added opaque extension and deliberate malformed wire injection are separate
    // from the typed source capture; retain the existing large-message/retry regression oracle.
    frame.entities[0].unknown_fields = expected.entities[0].unknown_fields;
    if (epoch == 1 && index == 8)
      frame.entities[0].fields[0].payload.pop_back();
  }
  Require(frame == expected,
          "actual source capture equals independent receiver transition reference");
  return frame;
}
inline std::vector<std::byte> CapturedPayload(unsigned index, bool server, unsigned epoch = 1) {
  return EncodeEntityViewFrame(ReplicatedTransformSchema(), Captured(index, server, epoch));
}
struct Source final {
  runtime::World world{runtime::WorldKind::Play};
  runtime::Id scene{}, parent{}, child{};
  ServerEntityMap mapping;
  NetworkEntityID parent_network, child_network;
  Source() {
    scene = world.LoadScene("Authoritative hierarchy");
    Require(world.Activate(scene), "active authoritative scene");
    parent = world.CreateEntity(scene).id;
    child = world.CreateEntity(scene).id;
    parent_network = *mapping.Spawn(parent);
    child_network = *mapping.Spawn(child);
    Set({10, 20, 30, 0, 0, 0, 1, 2, 3, 4}, {1, 2, 3});
    runtime::WorldCommandBuffer attach;
    attach.SetParent(child, parent, false);
    Require(attach.Apply(world), "actual source hierarchy");
  }
  void Set(runtime::Transform a, runtime::Transform b) {
    Require(world.SetTransforms(
                std::array{runtime::TransformWrite{parent, a}, runtime::TransformWrite{child, b}}),
            "actual source transforms");
  }
  std::unique_ptr<IInterestProvider> Interest(bool both = false) const {
    const std::array all{parent_network, child_network};
    return Select(both ? std::span<const NetworkEntityID>(all)
                       : std::span<const NetworkEntityID>(all).subspan(1),
                  all);
  }
};
} // namespace replicated_capture_test
