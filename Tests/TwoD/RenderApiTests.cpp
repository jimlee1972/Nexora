#include "Nexora/TwoD/GameplayBridge.h"
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace nexora;
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
void Run() {
  runtime::World world(runtime::WorldKind::Play);
  auto sceneId = world.LoadScene("Render API");
  auto entity = world.CreateEntity(sceneId).id;
  auto anchor = world.CreateEntity(sceneId).id;
  twod::SpriteScene scene(world, sceneId);
  twod::Sprite sprite;
  sprite.source = twod::AssetId{3, 4};
  Check(scene.Set(entity, sprite), "source");
  twod::InstancePool pool(4);
  twod::GameplayBridge bridge(world, scene, {}, nullptr, &pool);
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  Check(bridge.GetApi(&api) == 0, "parent API");
  NexoraTwoDRenderApiV1 render{};
  render.struct_size = sizeof(render);
  Check(NexoraGetTwoDRenderV1(&api, &render) == 0, "extension negotiation");
  auto before = render;
  for (auto request : {0, 1, 2}) {
    Check(api.get_extension_api(api.context, request == 0 ? 99 : 1, request == 1 ? 2 : 1, &render,
                                request == 2 ? sizeof(render) - 1 : sizeof(render)) != 0 &&
              std::memcmp(&render, &before, sizeof(render)) == 0,
          "failed query wrote output");
  }
  for (auto prefix : {NEXORA_2D_API_V1_BASE_SIZE, NEXORA_2D_API_V1_SOURCE_SIZE}) {
    auto legacy = api;
    legacy.struct_size = static_cast<uint32_t>(prefix);
    legacy.get_extension_api = nullptr;
    Check(bridge.GetApi(&legacy) == 0 && legacy.struct_size == prefix && !legacy.get_extension_api,
          "legacy prefix negotiation");
  }
  NexoraTwoDSortingGroupV1 group{2, 3, 1, 0};
  Check(render.set_group(render.context, anchor, &group) == 0, "group creation");
  NexoraTwoDRenderSettingsV1 settings{1, 0, {8, 7}, anchor};
  Check(render.set_sprite(render.context, entity, &settings) == 0, "set settings");
  NexoraTwoDSprite old{1, 2, 1, 8, {1, 1}, {.5F, .5F}, {1, 1, 1, 1}, 0, 0};
  Check(api.set_sprite(api.context, entity, &old) != 0 &&
            scene.Find(entity)->render.mode == twod::SpriteDrawMode::Sliced,
        "legacy setter cleared extension");
  NexoraTwoDSourceApiV1 sources{};
  sources.struct_size = sizeof(sources);
  Check(api.get_source_api(api.context, &sources) == 0, "source API");
  NexoraTwoDSourceInstanceV1 value{};
  value.transform.rotation.w = 1;
  value.transform.scale = {1, 1, 1};
  value.sprite.source_high = 3;
  value.sprite.source_low = 4;
  value.sprite.sprite = old;
  NexoraTwoDInstanceHandle handles[2]{};
  NexoraTwoDSourceInstanceV1 values[2]{value, value};
  Check(sources.create_instances(sources.context, values, 2, handles) == 0, "pool creation");
  NexoraTwoDRenderSettingsV1 batch[2]{settings, settings};
  Check(render.write_instances(render.context, handles, 2, batch) == 0, "pool settings");
  batch[0].target_size.x = 19;
  batch[1].reserved = 1;
  Check(render.write_instances(render.context, handles, 2, batch) != 0, "invalid batch admitted");
  Check(render.read_instances(render.context, handles, 2, batch) == 0 &&
            batch[0].target_size.x == 8,
        "invalid batch partially committed");
  Check(render.set_group(render.context, anchor, nullptr) != 0, "referenced group removed");
  std::thread worker([&] {
    Check(render.get_sprite(render.context, entity, &settings) != 0, "foreign thread admitted");
  });
  worker.join();
  bridge.ForgetEntity(anchor);
  Check(render.read_instances(render.context, handles, 2, batch) == 0 &&
            batch[0].sorting_group == 0 && scene.Find(entity)->render.sortingGroup == 0,
        "anchor teardown did not detach references");
}
} // namespace
int main() {
  try {
    Run();
    std::cout << "PASS render extension negotiation and atomic writes\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
