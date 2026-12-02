#include "Nexora/TwoD/PhysicsSession.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace nexora;
namespace {
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
void Run() {
  runtime::World world(runtime::WorldKind::Play);
  const auto sceneId = world.LoadScene("Physics bindings");
  Check(world.Activate(sceneId), "activate");
  const auto floor = world.CreateEntity(sceneId).id, body = world.CreateEntity(sceneId).id;
  const auto parent = world.CreateEntity(sceneId).id, child = world.CreateEntity(sceneId).id;
  runtime::TransformWrite poses[4]{
      {floor, {0, -.5}}, {body, {0, 4}}, {parent, {3, 0}}, {child, {1, 0}}};
  Check(world.SetTransforms(poses), "initial poses");
  runtime::WorldCommandBuffer hierarchy;
  hierarchy.SetParent(child, parent, false);
  Check(hierarchy.Apply(world), "parent");
  twod::SpriteScene scene(world, sceneId);
  twod::InstancePool pool(8);
  twod::PhysicsSession physics(world, &pool);
  const twod::PhysicsSceneView views[]{{&scene, nullptr, 0}};
  physics2d::BodyDef ground;
  ground.type = physics2d::BodyType::Static;
  ground.fixtures[0].halfExtent = {10, .5};
  Check(physics.SetEntityBody(scene, floor, ground, views) &&
            physics.SetEntityBody(scene, body, physics2d::BodyDef{}, views),
        "entity body admission");
  for (unsigned i = 0; i < 240; ++i)
    Check(physics.Advance(1.0 / 60, views), "bound physics step");
  const auto handle = physics.EntityBody(body);
  Check(handle && std::abs(world.FindEntity(body)->transform.y - .5) < .03 &&
            !physics.Solver()->ReadBody(*handle)->awake,
        "solver pose/sleep did not reach Runtime World");
  physics2d::BodyDef moving;
  moving.velocity = {2, 0};
  moving.gravityScale = 0;
  Check(physics.SetEntityBody(scene, parent, moving, views) &&
            physics.SetEntityBody(scene, child, moving, views),
        "parented bodies");
  for (unsigned i = 0; i < 30; ++i)
    Check(physics.Advance(1.0 / 60, views), "parented body step");
  const auto childWorld = world.WorldMatrix(child);
  const auto childBody = physics.Solver()->ReadBody(*physics.EntityBody(child));
  Check(childWorld && childBody && std::abs((*childWorld)[12] - childBody->position.x) < 1e-5,
        "parented dynamic body was written in world rather than local coordinates");
  auto before = world.FindEntity(parent)->transform;
  before.sx = 2;
  Check(world.SetTransforms(std::span<const runtime::TransformWrite>(
            std::array{runtime::TransformWrite{parent, before}})),
        "parent scaling");
  std::string error;
  Check(!physics.Synchronize(world, views, &error) && !error.empty(),
        "nonuniform dynamic parent admitted");
  before.sx = 1;
  Check(world.SetTransforms(std::span<const runtime::TransformWrite>(
            std::array{runtime::TransformWrite{parent, before}})),
        "parent restore");
  twod::Instance instance;
  instance.transform = {-4, 3};
  instance.sprite.atlas = {1, 1};
  instance.sprite.region = 1;
  const auto handles = pool.Create(std::span(&instance, 1));
  Check(bool(handles), "pooled Sprite");
  Check(physics.SetInstanceBody(handles->front(), physics2d::BodyDef{}), "pooled body admission");
  const auto pooledBody = physics.InstanceBody(handles->front());
  Check(pooledBody && physics.Describe(*pooledBody)->kind == twod::PhysicsOwner::Kind::Instance,
        "pooled body identity");
  for (unsigned i = 0; i < 120; ++i)
    Check(physics.Advance(1.0 / 60, views), "pooled body step");
  Check(pool.Find(handles->front())->transform.y < .55, "pooled solver pose not published");
  auto cloneWorld = world;
  auto clonePool = pool.ForkForReload();
  auto cloneScene = scene.ForkForReload(cloneWorld);
  auto clone = physics.Fork(cloneWorld, clonePool.get());
  Check(clone && cloneScene, "physics reload ownership");
  const twod::PhysicsSceneView clonedViews[]{{&*cloneScene, nullptr, 0}};
  Check(clone->Solver()->ApplyForce(*pooledBody, {0, 10}, {-4, .5}, true) &&
            clone->Advance(1.0 / 60, clonedViews),
        "candidate physics operation");
  Check(clonePool->Find(handles->front())->transform.y > pool.Find(handles->front())->transform.y,
        "candidate pool aliases active physics");
  Check(pool.Destroy(*handles) && !physics.Describe(*pooledBody) &&
            physics.Advance(1.0 / 60, views) && !physics.Solver()->ReadBody(*pooledBody),
        "retired pool body retained native lifetime");
  physics.ForgetEntity(body);
  scene.ForgetEntity(body);
  Check(!physics.EntityBody(body) && !physics.Solver()->ReadBody(*handle),
        "entity teardown retained native body");
}
void TilemapPhysics() {
  runtime::World world(runtime::WorldKind::Play);
  const auto id = world.LoadScene("Physical Tilemap");
  Check(world.Activate(id), "tile scene activate");
  const auto anchor = world.CreateEntity(id).id, actor = world.CreateEntity(id).id;
  twod::SpriteScene scene(world, id);
  twod::Tilemap tiles;
  tiles.atlas = {1, 2};
  std::vector<twod::Tile> cells;
  for (int x = -5; x < 5; ++x)
    cells.push_back({x, -1, 0, 1, true});
  Check(tiles.Paint(cells), "tile collision paint");
  const twod::PhysicsSceneView views[]{{&scene, &tiles, anchor}};
  twod::PhysicsSession physics(world);
  const runtime::TransformWrite pose{actor, {0, 3}};
  Check(world.SetTransforms(std::span(&pose, 1)) &&
            physics.SetEntityBody(scene, actor, physics2d::BodyDef{}, views),
        "tile actor");
  for (unsigned i = 0; i < 180; ++i)
    Check(physics.Advance(1.0 / 60, views), "tile drop");
  Check(std::abs(world.FindEntity(actor)->transform.y - .5) < .03,
        "Tilemap did not participate in rigid contacts");
  physics2d::BodyDef platform;
  platform.type = physics2d::BodyType::Kinematic;
  platform.velocity = {0, 1};
  platform.fixtures.clear();
  Check(physics.SetEntityBody(scene, anchor, platform, views), "moving Tilemap admission");
  for (unsigned i = 0; i < 60; ++i)
    Check(physics.Advance(1.0 / 60, views), "moving Tilemap step");
  Check(std::abs(world.FindEntity(anchor)->transform.y - 1) < .01 &&
            std::abs(world.FindEntity(actor)->transform.y - 1.5) < .05,
        "kinematic Tilemap did not carry rigid actor");
  const auto revision = tiles.Revision();
  Check(tiles.SetChunkLoaded({0, -1}, false) && tiles.SetChunkLoaded({-1, -1}, false) &&
            tiles.Revision() > revision,
        "tile unload revision");
  for (unsigned i = 0; i < 90; ++i)
    Check(physics.Advance(1.0 / 60, views), "unloaded tile step");
  Check(world.FindEntity(actor)->transform.y < -4, "unloaded Tilemap retained physical geometry");
}
} // namespace
int main() {
  try {
    Run();
    TilemapPhysics();
    std::cout << "PASS Runtime/pool rigid-body binding, parent conversion, lifetime and reload\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
