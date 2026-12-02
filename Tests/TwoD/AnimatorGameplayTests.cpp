#include "../../Apps/Editor/PlayTwoDApiProxy.h"
#include "Nexora/TwoD/AnimationStateMachine.h"
#include "Nexora/TwoD/GameplayBridge.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace nexora;
namespace {
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
void Run() {
  runtime::World world(runtime::WorldKind::Play);
  const auto sceneId = world.LoadScene("Animator gameplay");
  Check(world.Activate(sceneId), "activate");
  const auto entity = world.CreateEntity(sceneId).id;
  twod::SpriteScene scene(world, sceneId);
  twod::Sprite sprite;
  sprite.atlas = {1, 2};
  sprite.region = 1;
  Check(scene.Set(entity, sprite), "Sprite");
  twod::InstancePool pool(4);
  const twod::Instance instance{{}, sprite};
  auto handles = pool.Create(std::span(&instance, 1));
  Check(bool(handles), "pool");
  twod::GameplayBridge bridge(world, scene, {}, nullptr, &pool);
  NexoraTwoDApiV1 parent{};
  parent.struct_size = sizeof(parent);
  Check(bridge.GetApi(&parent) == 0, "parent API");
  NexoraTwoDAnimatorApiV1 api{};
  Check(NexoraGetTwoDAnimatorV1(&parent, &api) == 0, "animator negotiation");
  auto old = parent;
  old.struct_size = NEXORA_2D_API_V1_BASE_SIZE;
  old.get_extension_api = nullptr;
  Check(NexoraGetTwoDAnimatorV1(&old, &api) == NEXORA_GAMEPLAY_ERROR_UNSUPPORTED, "old prefix");
  twod::AnimationGraph graph;
  graph.id = {3, 4};
  graph.entry = 1;
  const twod::Clip first{{5, 6}, {1, 2}, true, {{1, .25, ""}, {2, .25, "tick"}}};
  auto second = first;
  second.id = {7, 8};
  second.frames[0].region = 3;
  graph.states = {{1, first, 1}, {2, second, 1}};
  graph.parameters = {{1, twod::AnimationParameterType::Trigger, false}};
  graph.transitions = {{1, 1, 2, 0, {}, false, {{1, twod::AnimationComparison::Equal, true}}}};
  const auto bytes = twod::EncodeAnimationGraph(graph);
  Check(scene.SetAnimator(entity, graph), "authored animator component");
  const auto sceneBytes = scene.Snapshot();
  runtime::World restoredWorld;
  auto restoredScene =
      sceneBytes ? twod::SpriteScene::Load(restoredWorld, *sceneBytes) : std::nullopt;
  Check(sceneBytes && (*sceneBytes)[4] == std::byte{6} && restoredScene &&
            restoredScene->Snapshot() == sceneBytes && restoredScene->Animators().size() == 1,
        "authored animator persistence");
  Check(bridge.PrepareAnimations(), "prepare authored clocks before module start");

  NexoraTwoDAnimatorTargetV1 target{0, 0, entity, 0, 0};
  const auto h = handles->front();
  NexoraTwoDAnimatorTargetV1 pooled{1, 0, h.owner, h.index, h.generation};
  Check(api.bind(api.context, &target, bytes.data(), static_cast<uint32_t>(bytes.size())) == 0 &&
            api.bind(api.context, &pooled, bytes.data(), static_cast<uint32_t>(bytes.size())) == 0,
        "entity/pool bind");
  for (unsigned tick = 0; tick < 15; ++tick)
    Check(bridge.AdvanceSimulation(1.0 / 60), "host fixed tick");
  Check(scene.Find(entity)->region == 2 && pool.Find(h)->sprite.region == 2, "host automatic tick");
  const NexoraTwoDAnimatorValueV1 trigger{3, 0, 1, 0};
  Check(api.set_parameter(api.context, &target, 1, &trigger) == 0, "trigger");
  uint32_t size{};
  Check(api.save(api.context, &target, nullptr, 0, &size) == 0 && size, "save probe");
  twod::Bytes saved(size), shortBuffer(size, std::byte{0x55});
  Check(api.save(api.context, &target, saved.data(), size, &size) == 0, "save");
  Check(api.save(api.context, &target, shortBuffer.data(), size - 1, &size) ==
                NEXORA_GAMEPLAY_ERROR_UNSUPPORTED &&
            std::ranges::all_of(shortBuffer, [](auto b) { return b == std::byte{0x55}; }),
        "short save output");
  NexoraTwoDAnimatorStateV1 state{};
  Check(api.advance(api.context, &target, 0, &state) == 0 && state.state == 2 &&
            scene.Find(entity)->region == 3,
        "trigger publishes Sprite");
  Check(api.restore(api.context, &target, saved.data(), static_cast<uint32_t>(saved.size())) == 0 &&
            scene.Find(entity)->region == 2,
        "restore publishes saved Sprite");
  Check(api.read_events(api.context, &target, nullptr, 0, &size) == 0 && size == 8,
        "restore clears transient events");
  auto cloneWorld = world;
  auto cloneScene = scene.ForkForReload(cloneWorld);
  auto clonePool = pool.ForkForReload();
  auto clone = bridge.ForkForReload(cloneWorld, *cloneScene, nullptr, clonePool.get());
  Check(bool(clone), "reload clone");
  Check(clone->AdvanceSimulation(0) && cloneScene->Find(entity)->region == 3 &&
            scene.Find(entity)->region == 2,
        "reload clock isolation");
  editor::preview::PlayServiceGate gate;
  editor::preview::PlayTwoDApiProxy proxy(gate, bridge);
  NexoraTwoDApiV1 guarded{};
  guarded.struct_size = sizeof(guarded);
  Check(proxy.GetApi(&guarded) == 0, "guarded parent");
  NexoraTwoDAnimatorApiV1 guardedApi{};
  Check(NexoraGetTwoDAnimatorV1(&guarded, &guardedApi) == 0, "guarded animator");
  Check(gate.SetPhase(editor::preview::PlayServiceGate::Phase::Capture), "capture phase");
  Check(guardedApi.set_parameter(guardedApi.context, &target, 1, &trigger) ==
                NEXORA_GAMEPLAY_ERROR_LIFECYCLE &&
            guardedApi.read_state(guardedApi.context, &target, &state) == 0,
        "capture read/write guard");
  int32_t wrongThread{};
  std::thread worker(
      [&] { wrongThread = guardedApi.read_state(guardedApi.context, &target, &state); });
  worker.join();
  Check(wrongThread == NEXORA_GAMEPLAY_ERROR_LIFECYCLE, "foreign thread guard");
  Check(pool.Destroy(*handles) &&
            api.read_state(api.context, &pooled, &state) == NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
        "stale pool identity");
  Check(api.bind(api.context, &target, nullptr, 0) == 0 &&
            api.read_state(api.context, &target, &state) == NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
        "remove binding");
}
} // namespace
int main() {
  try {
    Run();
    std::cout << "PASS animator C bindings, host ticks, snapshots, pool/reload lifetime and "
                 "generation guards\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
