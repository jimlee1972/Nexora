#include "../../Apps/Editor/PlayTwoDApiProxy.h"
#include "Nexora/TwoD/GameplayBridge.h"
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace nexora;
namespace {
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Run() {
  runtime::World world(runtime::WorldKind::Play);
  const auto sceneId = world.LoadScene("Mask gameplay");
  Check(world.Activate(sceneId), "activate");
  twod::SpriteScene scene(world, sceneId);
  const auto receiver = world.CreateEntity(sceneId).id;
  twod::Sprite sprite;
  sprite.atlas = {1, 2};
  sprite.region = 1;
  Check(scene.Set(receiver, sprite), "Sprite");
  twod::InstancePool pool(4);
  const std::array<twod::Instance, 2> instances{{{{}, sprite}, {{}, sprite}}};
  const auto handles = pool.Create(instances);
  Check(bool(handles), "pool");
  const auto h = handles->front();
  std::array<NexoraTwoDInstanceHandle, 2> native{
      {{h.owner, h.index, h.generation},
       {handles->back().owner, handles->back().index, handles->back().generation}}};
  twod::GameplayBridge bridge(world, scene, {}, nullptr, &pool);
  NexoraTwoDApiV1 parent{};
  parent.struct_size = sizeof(parent);
  Check(bridge.GetApi(&parent) == 0, "parent API");
  NexoraTwoDMaskApiV1 api{};
  Check(NexoraGetTwoDMaskV1(&parent, &api) == 0, "mask extension");
  auto old = parent;
  old.struct_size = NEXORA_2D_API_V1_BASE_SIZE;
  old.get_extension_api = nullptr;
  Check(NexoraGetTwoDMaskV1(&old, &api) == NEXORA_GAMEPLAY_ERROR_UNSUPPORTED, "old prefix");
  unsigned calls{};
  auto future = parent;
  future.abi_version = 2;
  future.context = &calls;
  future.get_extension_api = [](void *context, uint64_t, uint32_t, void *, uint32_t) -> int32_t {
    ++*static_cast<unsigned *>(context);
    return 0;
  };
  NexoraTwoDAnimatorApiV1 unknownAnimator{};
  Check(NexoraGetTwoDMaskV1(&future, &api) == NEXORA_GAMEPLAY_ERROR_UNSUPPORTED &&
            NexoraGetTwoDAnimatorV1(&future, &unknownAnimator) ==
                NEXORA_GAMEPLAY_ERROR_UNSUPPORTED &&
            calls == 0,
        "unknown parent ABI dispatched an extension callback");
  std::array<runtime::Id, 9> roots{};
  const NexoraTwoDMaskV1 mask{3, 4, .5f, 1, 4, 0};
  for (unsigned i = 0; i < roots.size(); ++i) {
    roots[i] = world.CreateEntity(sceneId).id;
    if (i) {
      runtime::WorldCommandBuffer commands;
      commands.SetParent(roots[i], roots[i - 1], false);
      Check(commands.Apply(world), "nested hierarchy");
    }
    Check(api.set_mask(api.context, roots[i], &mask) == 0, "independent writer");
  }
  const NexoraTwoDMaskReceiverV1 inside{roots[0], 1, 0};
  Check(api.set_receiver(api.context, receiver, &inside) == 0, "entity receiver");
  std::array<NexoraTwoDMaskReceiverV1, 2> values{{inside, {roots[0], 2, 0}}};
  Check(api.write_instances(api.context, native.data(), values.data(), 2) == 0, "pool receivers");
  auto invalid = values;
  invalid[0].interaction = 2;
  invalid[1].root = 999999;
  Check(api.write_instances(api.context, native.data(), invalid.data(), 2) != 0 &&
            pool.Find(h)->sprite.mask.interaction == twod::SpriteMaskInteraction::Inside,
        "invalid batch partially published");
  auto duplicate = native;
  duplicate[1] = duplicate[0];
  Check(api.write_instances(api.context, duplicate.data(), values.data(), 2) != 0,
        "duplicate batch accepted");
  const NexoraTwoDMaskReceiverV1 deep{roots.back(), 1, 0};
  Check(api.write_instances(api.context, native.data(), &deep, 1) != 0,
        "nine enabled layers accepted");
  auto disabled = mask;
  disabled.flags = 0;
  Check(api.set_mask(api.context, roots.back(), &disabled) == 0 &&
            api.write_instances(api.context, native.data(), &deep, 1) == 0,
        "eight active layers rejected");
  Check(api.set_mask(api.context, roots.back(), &mask) != 0,
        "writer update ignored pooled depth limit");
  Check(api.set_mask(api.context, roots[0], nullptr) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE,
        "referenced writer removed");
  auto cloneWorld = world;
  auto cloneScene = scene.ForkForReload(cloneWorld);
  auto clonePool = pool.ForkForReload();
  auto clone = bridge.ForkForReload(cloneWorld, *cloneScene, nullptr, clonePool.get());
  Check(bool(clone), "reload branch");
  NexoraTwoDApiV1 clonedParent{};
  clonedParent.struct_size = sizeof(clonedParent);
  NexoraTwoDMaskApiV1 cloned{};
  Check(clone->GetApi(&clonedParent) == 0 && NexoraGetTwoDMaskV1(&clonedParent, &cloned) == 0 &&
            cloned.write_instances(cloned.context, native.data(), &inside, 1) == 0 &&
            pool.Find(h)->sprite.mask.root == roots.back(),
        "reload mask alias");
  editor::preview::PlayServiceGate gate;
  editor::preview::PlayTwoDApiProxy proxy(gate, bridge);
  NexoraTwoDApiV1 guardedParent{};
  guardedParent.struct_size = sizeof(guardedParent);
  NexoraTwoDMaskApiV1 guarded{};
  Check(proxy.GetApi(&guardedParent) == 0 && NexoraGetTwoDMaskV1(&guardedParent, &guarded) == 0 &&
            gate.SetPhase(editor::preview::PlayServiceGate::Phase::Capture),
        "guard setup");
  NexoraTwoDMaskV1 output{};
  Check(guarded.set_mask(guarded.context, roots[0], &mask) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE &&
            guarded.get_mask(guarded.context, roots[0], &output) == 0,
        "capture guard");
  int32_t result{};
  std::thread worker([&] { result = guarded.get_mask(guarded.context, roots[0], &output); });
  worker.join();
  Check(result == NEXORA_GAMEPLAY_ERROR_LIFECYCLE, "thread guard");
  scene.ForgetEntity(roots.back());
  runtime::WorldCommandBuffer destroy;
  destroy.DestroyEntity(roots.back());
  Check(destroy.Apply(world) && bridge.AdvanceSimulation(0) && pool.Find(h)->sprite.mask.root == 0,
        "retired pooled scope remained dangling");
}
} // namespace
int main() {
  try {
    Run();
    std::cout << "PASS mask C API atomicity, depth, lifecycle, reload and phase guards\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
