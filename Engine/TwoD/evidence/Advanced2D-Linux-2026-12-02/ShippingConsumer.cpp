#include "Nexora/TwoD/AnimationStateMachine.h"
#include "Nexora/TwoD/GameplayBridge.h"
#include <iostream>
#include <source_location>
#include <stdexcept>
using namespace nexora;
void Check(bool value, const std::source_location location = std::source_location::current()) {
  if (!value)
    throw std::runtime_error("Shipping advanced 2D contract line " +
                             std::to_string(location.line()));
}
int main() {
  runtime::World world(runtime::WorldKind::Play);
  const auto id = world.LoadScene("Shipping consumer");
  Check(world.Activate(id));
  const auto root = world.CreateEntity(id).id, entity = world.CreateEntity(id).id;
  runtime::WorldCommandBuffer hierarchy;
  hierarchy.SetParent(entity, root, false);
  Check(hierarchy.Apply(world));
  twod::SpriteScene scene(world, id);
  const twod::Image image{1, 2, 2, twod::Bytes(16, std::byte{255})};
  auto atlas = std::make_shared<const twod::Atlas>(
      *twod::PackAtlas({1, 2}, std::span(&image, 1), 8, 8, false));
  auto source = std::make_shared<twod::SpriteAsset>();
  source->id = {3, 4};
  source->atlas = atlas->id;
  source->region = 1;
  source->sourceWidth = source->sourceHeight = source->trimWidth = source->trimHeight = 2;
  source->pivotX = source->pivotY = 1;
  source->pixelsPerUnit = 1;
  twod::Sprite sprite;
  sprite.source = source->id;
  sprite.render.mode = twod::SpriteDrawMode::Tiled;
  sprite.render.size = {8, 7};
  sprite.mask.interaction = twod::SpriteMaskInteraction::Inside;
  Check(scene.SetMask(root, {source->id}) && scene.SetSortingGroup(root, {2, 7, true}) &&
        scene.Set(entity, sprite));
  const auto frame = scene.Extract(
      {{}, 10, 0, 320, 240}, [&](auto) { return std::optional(twod::AtlasBinding{atlas, 1}); },
      [&](auto) { return source; });
  Check(frame && frame->indices.size() > 6 && frame->batches.front().spriteMask &&
        frame->batches.front().spriteMask->count == 1);
  const auto packet = Nexora::Presentation::PrepareSpriteDraws(
      {frame->vertices, std::as_bytes(std::span(frame->indices)), frame->batches, {}, true}, {},
      320, 240, true);
  Check(packet && packet->spriteInstances.size() > 1);
  twod::AnimationGraph graph;
  graph.id = {5, 6};
  graph.entry = 1;
  const twod::Clip clip{{7, 8}, {}, true, {{0, .1, "", source->id}}};
  graph.states = {{1, clip, 1}, {2, clip, 1}};
  graph.parameters = {{1, twod::AnimationParameterType::Trigger, false}};
  graph.transitions = {{1, 1, 2, 0, {}, false, {{1, twod::AnimationComparison::Equal, true}}}};
  twod::AnimationStateMachine machine;
  Check(machine.Bind(graph) && machine.Trigger(1) && machine.Advance(0)->state == 2);
  const auto saved = machine.Save();
  Check(machine.Advance(.15) && machine.Restore(saved) && machine.Save() == saved);
  Check(scene.SetAnimator(entity, graph) && scene.SetBody(entity, {}));
  const auto bytes = scene.Snapshot();
  runtime::World restored;
  const auto copy = bytes ? twod::SpriteScene::Load(restored, *bytes) : std::nullopt;
  Check(copy && copy->Snapshot() == bytes);
  twod::InstancePool pool(4);
  twod::GameplayBridge bridge(world, scene, {}, nullptr, &pool);
  NexoraTwoDApiV1 parent{};
  parent.struct_size = sizeof(parent);
  Check(bridge.GetApi(&parent) == 0);
  NexoraTwoDRenderApiV1 render{};
  render.struct_size = sizeof(render);
  NexoraTwoDAnimatorApiV1 animator{};
  NexoraTwoDMaskApiV1 mask{};
  NexoraPhysics2DApiV1 physics{};
  physics.struct_size = sizeof(physics);
  Check(NexoraGetTwoDRenderV1(&parent, &render) == 0 &&
        NexoraGetTwoDAnimatorV1(&parent, &animator) == 0 &&
        NexoraGetTwoDMaskV1(&parent, &mask) == 0 && NexoraGetPhysics2DV1(&parent, &physics) == 0);
  for (unsigned tick = 0; tick < 60; ++tick)
    Check(bridge.AdvanceSimulation(1.0 / 60));
  Check(world.WorldTransform(entity)->y < -4);
  std::cout << "PASS external Shipping consumer: filtered Tiled, masks/groups, graph "
               "save, "
               "NX2S7, four negotiated C tables and fixed rigid-body simulation\n";
}
