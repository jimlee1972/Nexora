#include "../../Apps/Editor/PlayTwoDApiProxy.h"
#include "Nexora/TwoD/GameplayBridge.h"
#include <cmath>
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
  const auto id = world.LoadScene("Physics C API");
  Check(world.Activate(id), "activate");
  const auto floor = world.CreateEntity(id).id, body = world.CreateEntity(id).id;
  const runtime::TransformWrite poses[]{{floor, {0, -.5}}, {body, {0, 3}}};
  Check(world.SetTransforms(poses), "initial poses");
  twod::SpriteScene scene(world, id);
  twod::InstancePool pool(8);
  twod::GameplayBridge bridge(world, scene, {}, nullptr, &pool);
  NexoraTwoDApiV1 parent{};
  parent.struct_size = sizeof(parent);
  Check(bridge.GetApi(&parent) == 0, "parent API");
  NexoraPhysics2DApiV1 api{};
  api.struct_size = sizeof(api);
  Check(NexoraGetPhysics2DV1(&parent, &api) == 0, "physics extension");
  auto untouched = api;
  Check(parent.get_extension_api(parent.context, NEXORA_2D_EXTENSION_PHYSICS, 1, &api,
                                 sizeof(api) - 1) != 0 &&
            std::memcmp(&api, &untouched, sizeof(api)) == 0,
        "short physics negotiation wrote output");
  NexoraPhysics2DFixtureV1 fixture{};
  fixture.kind = 1;
  fixture.half_extent = {10, .5};
  fixture.radius = .5;
  fixture.density = 1;
  fixture.friction = .6F;
  fixture.category = 1;
  fixture.mask = UINT64_MAX;
  NexoraPhysics2DBodyV1 definition{};
  definition.flags = 28;
  definition.gravity_scale = 1;
  definition.sleep_threshold = .05F;
  definition.fixture_count = 1;
  definition.fixtures = &fixture;
  NexoraPhysics2DHandle ground{}, dynamic{};
  Check(api.set_entity_body(api.context, floor, &definition, &ground) == 0, "static body C API");
  fixture.half_extent = {.5, .5};
  definition.type = 2;
  Check(api.set_entity_body(api.context, body, &definition, &dynamic) == 0, "dynamic body C API");
  fixture.half_extent = {0, 0}; // The host must own its copy.
  bool contacted{};
  for (unsigned frame = 0; frame < 180; ++frame) {
    Check(bridge.AdvancePhysics(1.0 / 60), "host physics update");
    std::uint32_t count = 99;
    Check(api.read_events(api.context, nullptr, 0, &count) == 0, "event count probe");
    if (count) {
      NexoraPhysics2DEventV1 events[32]{};
      Check(count <= 32 && api.read_events(api.context, events, 32, &count) == 0,
            "copied contact events");
      for (unsigned i = 0; i < count; ++i)
        contacted |= events[i].kind == 0;
    }
  }
  NexoraPhysics2DBodyStateV1 state{};
  Check(contacted && api.read_body(api.context, dynamic, &state) == 0 &&
            std::abs(state.position.y - .5) < .03 &&
            std::abs(world.FindEntity(body)->transform.y - .5) < .03,
        "C body state and Runtime pose diverged");
  auto invalid = definition;
  invalid.flags = 32;
  NexoraPhysics2DHandle output{77, 88, 99};
  const auto preserved = output;
  Check(api.set_entity_body(api.context, body, &invalid, &output) != 0 &&
            std::memcmp(&preserved, &output, sizeof(output)) == 0,
        "invalid body changed output");
  NexoraPhysics2DQueryV1 query{};
  query.from = {0, 5};
  query.to = {0, -5};
  query.flags = 1;
  query.category = 1;
  query.mask = UINT64_MAX;
  std::uint32_t count{};
  NexoraPhysics2DHitV1 hits[8]{};
  Check(api.raycast(api.context, &query, nullptr, 0, &count) == 0 && count == 2,
        "physics ray count");
  hits[0].reserved = 77;
  const auto hitBefore = hits[0];
  Check(api.raycast(api.context, &query, hits, 1, &count) == 0 && count == 2 &&
            std::memcmp(&hitBefore, &hits[0], sizeof(hitBefore)) == 0,
        "short ray buffer partially wrote");
  Check(api.raycast(api.context, &query, hits, 8, &count) == 0 &&
            hits[0].body.owner == dynamic.owner && hits[0].fraction < hits[1].fraction,
        "ordered copied ray hits");
  NexoraPhysics2DOwnerV1 owner{};
  Check(api.describe_body(api.context, dynamic, &owner) == 0 && owner.kind == 0 &&
            owner.entity == body,
        "physics owner identity");
  Check(api.set_mass(api.context, dynamic, 2, 1, {0, 0}) == 0 &&
            api.apply_force(api.context, dynamic, {0, 10}, state.position, 3) == 0,
        "mass and impulse C API");
  NexoraTwoDInstance instance{};
  instance.transform.rotation.w = 1;
  instance.transform.scale = {1, 1, 1};
  instance.sprite = {1, 2, 1, 8, {1, 1}, {.5, .5}, {1, 1, 1, 1}, 0, 0};
  NexoraTwoDInstanceHandle pooled{};
  Check(parent.create_instances(parent.context, &instance, 1, &pooled) == 0, "pool handle");
  fixture.half_extent = {.5, .5};
  NexoraPhysics2DHandle pooledBody{};
  Check(api.set_instance_body(api.context, &pooled, &definition, &pooledBody) == 0 &&
            parent.destroy_instances(parent.context, &pooled, 1) == 0 &&
            api.read_body(api.context, pooledBody, &state) != 0,
        "cached physics body outlived pooled instance");
  editor::preview::PlayServiceGate gate;
  editor::preview::PlayTwoDApiProxy proxy(gate, bridge);
  NexoraTwoDApiV1 guardedParent{};
  guardedParent.struct_size = sizeof(guardedParent);
  Check(proxy.GetApi(&guardedParent) == 0, "guarded parent");
  NexoraPhysics2DApiV1 guarded{};
  guarded.struct_size = sizeof(guarded);
  Check(NexoraGetPhysics2DV1(&guardedParent, &guarded) == 0 &&
            gate.SetPhase(editor::preview::PlayServiceGate::Phase::Capture),
        "guarded extension");
  Check(guarded.apply_torque(guarded.context, dynamic, 2, 3) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE &&
            guarded.read_body(guarded.context, dynamic, &state) == 0,
        "capture phase physics guards");
  Check(gate.SetPhase(editor::preview::PlayServiceGate::Phase::Live), "reset phase");
  std::thread worker([&] {
    Check(guarded.read_body(guarded.context, dynamic, &state) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE,
          "foreign physics callback admitted");
  });
  worker.join();
  Check(api.set_entity_body(api.context, body, nullptr, &output) == 0 && output.owner == 0 &&
            api.read_body(api.context, dynamic, &state) != 0,
        "component removal retained body handle");
}
} // namespace
int main() {
  try {
    Run();
    std::cout
        << "PASS Physics2D C negotiation, bodies, probes, pool lifetime and generation guards\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
