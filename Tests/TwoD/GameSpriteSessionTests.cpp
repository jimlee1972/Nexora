#include "../../Apps/ProjectPlayer/GameplayPlayer.h"
#include "../../Apps/ProjectPlayer/SpriteFingerprint.h"
#include "../../Engine/TwoD/src/Wire.h"
#include "../Runtime/GameSceneFixture.h"
#include "Nexora/Runtime/GameAnimatorComponent.h"
#include "Nexora/Runtime/GameMaskComponents.h"
#include "Nexora/Runtime/GamePhysics2DComponent.h"
#include "Nexora/Runtime/GameRenderComponents.h"
#include "Nexora/Runtime/GameTilemapComponent.h"
#include "Nexora/TwoD/AnimatorComponent.h"
#include "Nexora/TwoD/GameSpriteSession.h"
#if defined(NEXORA_HAS_PHYSICS_2D)
#include "Nexora/TwoD/PhysicsSession.h"
#endif
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace nexora;
constexpr runtime::AssetUuid atlas_id{101, 1}, first_id{102, 1}, second_id{103, 1}, clip_id{105, 1};
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
runtime::GameProjectPackage SpritePackage(bool withTiles, bool withAnimator, bool withMasks) {
  auto package = testscene::Package();
  const twod::Image image{1, 2, 2, twod::Bytes(16, std::byte{255})};
  const auto atlas = twod::PackAtlas(atlas_id, std::span(&image, 1), 8);
  Check(bool(atlas), "Atlas fixture");
  twod::SpriteAsset source;
  source.id = first_id;
  source.atlas = atlas_id;
  source.region = 1;
  source.sourceWidth = source.sourceHeight = 4;
  source.trimX = source.trimY = 1;
  source.trimWidth = source.trimHeight = 2;
  source.pivotX = 2;
  source.pivotY = 3;
  source.pixelsPerUnit = 1;
  const auto first = twod::EncodeSpriteAsset(source);
  source.id = second_id;
  source.pivotX = 3;
  const auto second = twod::EncodeSpriteAsset(source);
  const twod::Clip clip{
      clip_id, {}, true, {{0, .25, "first", first_id}, {0, .25, "second", second_id}}};
  runtime::ByteBuffer reference{std::byte{1}};
  for (const auto word : {first_id.high, first_id.low})
    for (unsigned i = 0; i < 8; ++i)
      reference.push_back(static_cast<std::byte>(word >> (8 * i)));
  for (unsigned i = 0; i < 2; ++i) {
    auto scene = runtime::DecodeCookedScene(package.assets[i].payload);
    Check(bool(scene), "scene decode");
    scene.Value().opaque.push_back(
        {scene.Value().bindings[0].entity, runtime::kGameSpriteSourceReferenceType,
         std::string(runtime::kGameSpriteSourceReferenceName), reference});
    const auto authored = scene.Value().bindings[0].entity;
    scene.Value().opaque.push_back({authored, runtime::kGameSortingGroupType,
                                    std::string(runtime::kGameSortingGroupName),
                                    runtime::EncodeGameSortingGroup({2, 7, true})});
    scene.Value().opaque.push_back({authored, runtime::kGameSpriteRenderType,
                                    std::string(runtime::kGameSpriteRenderName),
                                    runtime::EncodeGameSpriteRender({0, 8, 7, authored})});
    std::vector<runtime::AssetUuid> dependencies{testscene::kMesh, testscene::kMaterial, first_id};
    if (withMasks) {
      runtime::World authoredWorld;
      Check(bool(authoredWorld.LoadSceneSnapshot(scene.Value().world_snapshot)), "mask hierarchy");
      const auto root = authoredWorld.FindEntity(authored)->parent;
      scene.Value().opaque.push_back({root, runtime::kGameSpriteMaskType,
                                      std::string(runtime::kGameSpriteMaskName),
                                      twod::EncodeMaskComponent({first_id})});
      scene.Value().opaque.push_back(
          {authored, runtime::kGameMaskReceiverType, std::string(runtime::kGameMaskReceiverName),
           twod::EncodeMaskReceiverComponent({twod::SpriteMaskInteraction::Inside, root})});
    }
    if (withAnimator) {
      twod::AnimationGraph graph;
      graph.id = {109, 1};
      graph.entry = 1;
      graph.states = {{1, clip, 1}};
      graph.parameters = {{1, twod::AnimationParameterType::Trigger, false}};
      scene.Value().opaque.push_back({authored, runtime::kGameAnimator2DType,
                                      std::string(runtime::kGameAnimator2DName),
                                      twod::EncodeAnimatorComponent(graph)});
      dependencies.push_back(clip_id);
    }
    if (withTiles) {
      twod::Tilemap tiles;
      tiles.atlas = atlas_id;
      const twod::Tile tile{0, 0, 0, 1, true};
      Check(tiles.Paint(std::span(&tile, 1)), "Tilemap fixture");
      scene.Value().opaque.push_back({authored, runtime::kGameTilemapType,
                                      std::string(runtime::kGameTilemapName), tiles.Encode()});
      dependencies.push_back(atlas_id);
    }
    package.assets[i] =
        testscene::Cook(package.assets[i].id, runtime::kCookedSceneType,
                        runtime::EncodeCookedScene(scene.Value()).Value(), std::move(dependencies));
  }
  package.assets.push_back(testscene::Cook(atlas_id, "sprite_atlas", twod::EncodeAtlas(*atlas)));
  package.assets.push_back(testscene::Cook(first_id, "sprite_source", first, {atlas_id}));
  package.assets.push_back(testscene::Cook(second_id, "sprite_source", second, {atlas_id}));
  package.assets.push_back(testscene::Cook(clip_id, "sprite_clip", twod::EncodeClip(clip),
                                           twod::ClipDependencies(clip)));
  package.animation_clips = {clip_id};
  return package;
}
std::shared_ptr<const runtime::LoadedGameProject>
Project(bool withTiles = false, bool withAnimator = false, bool withMasks = false) {
  auto project = runtime::LoadGameProjectPackage(SpritePackage(withTiles, withAnimator, withMasks));
  Check(bool(project), "source game package");
  return std::make_shared<const runtime::LoadedGameProject>(std::move(*project));
}
runtime::Id SpriteEntity(const runtime::GameSceneInstance &instance) {
  for (const auto &record : instance.source->SceneData().opaque)
    if (record.type == runtime::kGameSpriteSourceReferenceType)
      return instance.entities.at(record.entity);
  throw std::runtime_error("authored source fixture missing");
}
NexoraTwoDSourceSpriteV1 Read(const NexoraTwoDSourceApiV1 &api, runtime::Id id) {
  NexoraTwoDSourceSpriteV1 value{};
  Check(api.get_sprite(api.context, id, &value) == 0, "read live source Sprite");
  return value;
}
void Run() {
  auto project = Project();
  auto assets = twod::GameSpriteAssets::Load(project->SpriteAssets());
  Check(bool(assets), "typed source/Clip admission");
  player::PlayerGameplay gameplay;
  auto &game = gameplay.world;
  auto &world = game.InternalWorld();
  runtime::GameSceneSession scenes(game, project);
  twod::GameSpriteSession sprites(world, std::move(*assets), 4);
  const auto legacy_host = gameplay.Host();
  Check(!(legacy_host.capabilities & NEXORA_GAMEPLAY_CAPABILITY_2D_API) &&
            !legacy_host.get_twod_api,
        "source-free host unexpectedly advertises TwoD");
  Check(sprites.Bridge().SetApiVeto(&gameplay, &player::PlayerGameplay::RejectDuringProbe),
        "main checkpoint guard");
  gameplay.get_twod = [&](NexoraTwoDApiV1 *output) { return sprites.Bridge().GetApi(output); };
  const auto host = gameplay.Host();
  Check((host.capabilities & NEXORA_GAMEPLAY_CAPABILITY_2D_API) && host.get_twod_api,
        "main Player did not negotiate TwoD");
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  Check(host.get_twod_api(host.context, &api) == 0, "main 2D API");
  NexoraTwoDApiV1 prefix{};
  prefix.struct_size = NEXORA_2D_API_V1_BASE_SIZE;
  Check(host.get_twod_api(host.context, &prefix) == 0 &&
            prefix.struct_size == NEXORA_2D_API_V1_BASE_SIZE && !prefix.get_source_api,
        "legacy TwoD prefix negotiation");
  NexoraTwoDSourceApiV1 sources{};
  sources.struct_size = sizeof(sources);
  Check(api.get_source_api(api.context, &sources) == 0, "main source API");
  auto transition = [&](runtime::AssetUuid asset, runtime::GameSceneLoadMode mode, bool persistent,
                        bool refuse = false) {
    std::uint64_t request{};
    Check(scenes.RequestLoad(asset, mode, persistent, request) == runtime::GameSceneError::None,
          "queue main scene transition");
    const auto revision = sprites.Revision();
    bool prepared{};
    const auto processed =
        scenes.Process([&](const runtime::GameSceneView &view,
                           std::string &error) -> std::unique_ptr<runtime::GameScenePresentation> {
          auto candidate = sprites.Prepare(view, &error);
          Check(bool(candidate), error.c_str());
          Check(!sprites.Available() && !sprites.Prepare(view) && !sprites.Reconcile(),
                "outstanding metadata preparation admitted another operation");
          NexoraTwoDApiV1 blocked{};
          blocked.struct_size = sizeof(blocked);
          Check(sprites.Bridge().GetApi(&blocked) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE,
                "module entry admitted during native preparation");
          const auto frame = candidate->Extract(view.world, 960, 640);
          Check(frame && !frame->statistics.unavailable, "candidate source frame");
          Check(!candidate->Extract(world, 960, 640), "candidate accepted a foreign World borrow");
          Check(sprites.Revision() == revision, "candidate published before World commit");
          prepared = true;
          if (refuse) {
            error = "Injected native admission rejection";
            return {};
          }
          return candidate;
        });
    Check(prepared && processed != refuse && sprites.Available(), "native admission rollback");
    Check(sprites.Revision() == revision + (refuse ? 0 : 1), "metadata commit count");
  };
  transition(testscene::kLevel, runtime::GameSceneLoadMode::Replace, true);
  const auto level_scene = scenes.View().primary;
  const auto entity = SpriteEntity(scenes.View().instances.front());
  NexoraTwoDRenderApiV1 render{};
  render.struct_size = sizeof(render);
  Check(NexoraGetTwoDRenderV1(&api, &render) == 0, "main render extension");
  NexoraTwoDRenderSettingsV1 renderValue{};
  NexoraTwoDSortingGroupV1 groupValue{};
  Check(render.get_sprite(render.context, entity, &renderValue) == 0 &&
            renderValue.sorting_group == entity && renderValue.target_size.x == 8 &&
            render.get_group(render.context, entity, &groupValue) == 0 && groupValue.order == 7,
        "main package render component remapping");

  Check(sprites.Primary() == level_scene && sprites.FindEntity(entity) &&
            &sprites.FindEntity(entity)->WorldOwner() == &world,
        "main metadata is not bound to the same remapped World");
  auto value = Read(sources, entity);
  Check(value.source_high == first_id.high && value.source_low == first_id.low,
        "initial authored source changed");
  value.sprite.flags |= 1U | 4U;
  value.sprite.color[0] = .5F;
  Check(sources.set_sprite(sources.context, entity, &value) == 0, "live source style");
  runtime::WorldCommandBuffer edit;
  auto transform = world.FindEntity(entity)->transform;
  transform.sx = -1;
  edit.SetTransform(entity, transform);
  Check(edit.Apply(world), "negative World scale");
  const auto matrix = world.WorldMatrix(entity);
  Check(api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
        "main source animation");
  NexoraTwoDAnimationResult result{};
  std::array<NexoraTwoDEvent, 4> events{};
  const auto initial = sprites.Extract(960, 640);
  Check(initial && initial->statistics.input == 1, "initial mutable extraction");
  Check(api.advance_animation(api.context, entity, .25, nullptr, 0, &result) == 0 &&
            result.event_count == 1 && Read(sources, entity).source_high == first_id.high,
        "count probe advanced the live source clock");
  Check(api.advance_animation(api.context, entity, .25, events.data(), 4, &result) == 0,
        "advance actual main animation");
  value = Read(sources, entity);
  Check(value.source_high == second_id.high && value.source_low == second_id.low &&
            value.sprite.flags == (8U | 1U | 4U) && value.sprite.color[0] == .5F &&
            world.WorldMatrix(entity) == matrix,
        "source frame changed style or World/Pivot anchor");
  const auto changed = sprites.Extract(960, 640);
  Check(changed && changed->vertices.front().position[0] != initial->vertices.front().position[0],
        "main frame extraction replayed the immutable authored source");
  Check(api.pause_animation(api.context, entity, 1) == 0 &&
            api.advance_animation(api.context, entity, 1, events.data(), 4, &result) == 0 &&
            Read(sources, entity).source_high == second_id.high,
        "paused source clock changed");
  NexoraTwoDSourceInstanceV1 pooled{};
  pooled.transform.rotation.w = 1;
  pooled.transform.scale = {-1, 1, 1};
  pooled.sprite = value;
  NexoraTwoDInstanceHandle handle{};
  Check(sources.create_instances(sources.context, &pooled, 1, &handle) == 0 && handle.owner,
        "main source pool creation");
  // Save/load callbacks may have copied every table long before the checkpoint.
  gameplay.InstallInputApi();
  const auto input = gameplay.services.input;
  const NexoraGameplayInputBindingV1 binding{sizeof(binding), 1, 1, 0, 69, 1, 0, 0};
  Check(input.bind(input.context, 0, 1, &binding) == 0 && gameplay.actions.Submit(0, 1, 0, 69, 1),
        "cached action setup");
  unsigned writes{};
  NexoraStorageApiV1 slot{};
  slot.context = &writes;
  slot.save = [](void *p, const char *, uint32_t, uint32_t, const void *, uint32_t) -> int32_t {
    ++*static_cast<unsigned *>(p);
    return NEXORA_STORAGE_OK;
  };
  slot.remove = [](void *p, const char *, uint32_t) -> int32_t {
    ++*static_cast<unsigned *>(p);
    return NEXORA_STORAGE_OK;
  };
  gameplay.InstallStorageApi(slot);
  auto storage = gameplay.services.storage;
  auto denied = [&](auto call, int error = NEXORA_GAMEPLAY_ERROR_LIFECYCLE) {
    player::PlayerGameplay::CheckpointScope scope(gameplay);
    Check(call() == error && gameplay.rejected, "cached API escaped checkpoint guard");
  };
  denied([&] { return input.clear_bindings(input.context, 0, 1); });
  denied([&] { return input.bind(input.context, 0, 2, &binding); });
  denied([&] { return storage.save(storage.context, "x", 1, 1, "x", 1); }, NEXORA_STORAGE_IO_ERROR);
  denied([&] { return storage.remove(storage.context, "x", 1); }, NEXORA_STORAGE_IO_ERROR);
  denied([&] { return api.destroy_instances(api.context, &handle, 1); });
  denied([&] { return sources.set_sprite(sources.context, entity, nullptr); });
  denied([&] { return render.set_sprite(render.context, entity, &renderValue); });
  denied([&] { return api.pause_animation(api.context, entity, 0); });
#if defined(NEXORA_HAS_PHYSICS_2D)
  NexoraPhysics2DApiV1 physics{};
  Check(api.get_extension_api(api.context, NEXORA_2D_EXTENSION_PHYSICS, 1, &physics,
                              sizeof(physics)) == 0,
        "cached physics extension");
  NexoraPhysics2DHandle body{};
  denied([&] { return physics.set_entity_body(physics.context, entity, nullptr, &body); });
#endif
  {
    player::PlayerGameplay::CheckpointScope scope(gameplay);
    NexoraGameplayActionStateV1 action{};
    action.struct_size = sizeof(action);
    action.abi_version = 1;
    Check(input.read_action(input.context, 0, 1, &action) == 0 && action.held && !gameplay.rejected,
          "read-only cached action");
  }
  Check(!gameplay.probing && !writes && storage.remove(storage.context, "x", 1) == 0 &&
            writes == 1 && sprites.Pool().Find({handle.owner, handle.index, handle.generation}) &&
            Read(sources, entity).source_high == second_id.high,
        "checkpoint guard mutated state or failed to release");
  // The main Game router is not a single-scene reload owner, even with valid cloned inputs.
  auto cloned_world = world;
  twod::SpriteScene cloned_scene(cloned_world, level_scene);
  auto cloned_pool = sprites.Pool().ForkForReload();
  const auto revision = sprites.Revision();
  NexoraTwoDApiV1 rebound_api{};
  rebound_api.struct_size = sizeof(rebound_api);
  NexoraTwoDSourceInstanceV1 retained_pool{};
  Check(
      cloned_pool &&
          !sprites.Bridge().ForkForReload(cloned_world, cloned_scene, nullptr, cloned_pool.get()) &&
          !sprites.Bridge().RebindForReload(cloned_world, cloned_scene, nullptr,
                                            cloned_pool.get()) &&
          sprites.Available() && sprites.Revision() == revision &&
          sprites.Bridge().GetApi(&rebound_api) == 0 && rebound_api.context == api.context &&
          &sprites.FindEntity(entity)->WorldOwner() == &world &&
          world.WorldMatrix(entity) == matrix &&
          Read(sources, entity).source_high == second_id.high &&
          sources.read_instances(sources.context, &handle, 1, &retained_pool) == 0 &&
          retained_pool.sprite.source_high == second_id.high,
      "single-scene reload changed the main Game World/animation/pool owner");
  auto frame = sprites.Extract(960, 640);
  Check(frame && frame->statistics.input == 2 && frame->statistics.visible == 2,
        "live pool missing from main extraction");
  const NexoraTwoDCollider collider{0, {0, 0}, {.5F, .5F}, .5F, 1, UINT32_MAX};
  Check(api.set_collider(api.context, entity, &collider) == 0 &&
            api.rebuild_queries(api.context, 0) == 0 &&
            api.rebuild_queries(api.context, 1) == NEXORA_GAMEPLAY_ERROR_UNSUPPORTED,
        "main collider query or unsupported Tilemap contract");
  transition(testscene::kTitle, runtime::GameSceneLoadMode::Additive, false);
  Check(sprites.Primary() == level_scene && Read(sources, entity).source_high == second_id.high,
        "Additive lost retained source state");
  const auto before = world.SaveScene(level_scene);
  transition(testscene::kTitle, runtime::GameSceneLoadMode::Replace, false, true);
  Check(world.SaveScene(level_scene) == before && sprites.Primary() == level_scene &&
            Read(sources, entity).source_high == second_id.high,
        "failed candidate changed published World/source state");
  transition(testscene::kTitle, runtime::GameSceneLoadMode::Replace, false);
  Check(sprites.Primary() != level_scene && Read(sources, entity).source_high == second_id.high,
        "Replace discarded persistent source metadata");
  NexoraTwoDSourceInstanceV1 read{};
  Check(sources.read_instances(sources.context, &handle, 1, &read) == 0 &&
            read.sprite.source_high == second_id.high,
        "scene transition replaced a live pool handle");
  Check(api.pause_animation(api.context, entity, 0) == 0 &&
            api.advance_animation(api.context, entity, .25, events.data(), 4, &result) == 0 &&
            Read(sources, entity).source_high == first_id.high &&
            world.WorldMatrix(entity) == matrix,
        "persistent animator clock/style was lost during Replace");
  const auto title_scene = scenes.View().primary;
  const auto title =
      std::ranges::find(scenes.View().instances, title_scene, &runtime::GameSceneInstance::scene);
  const auto title_entity = SpriteEntity(*title);
  std::uint64_t request{};
  Check(scenes.RequestUnload(title_scene, request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return sprites.Prepare(view, &error);
            }),
        "unload main scene metadata");
  Check(sprites.Primary() == level_scene &&
            sources.get_sprite(sources.context, title_entity, &value) ==
                NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT &&
            sources.read_instances(sources.context, &handle, 1, &read) == 0,
        "unloaded metadata or pool handle lifetime");
  auto instances = std::vector(scenes.View().instances.begin(), scenes.View().instances.end());
  instances.front().entities.clear();
  Check(!sprites.Prepare({world, instances, level_scene, 0}) && sprites.Available(),
        "incomplete remapping admitted");
  bool guarded{};
  std::thread foreign([&] {
    NexoraTwoDApiV1 output{};
    output.struct_size = sizeof(output);
    guarded = sprites.Bridge().GetApi(&output) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE &&
              !sprites.Prepare(scenes.View()) && !sprites.Extract(960, 640);
  });
  foreign.join();
  Check(guarded, "main metadata owner-thread guards");
  // Destroying the authored parent removes its source-bound mesh descendant too.
  const auto instance = scenes.View().instances.front();
  const auto parent = world.Parent(entity);
  Check(parent && *parent && game.DestroyEntity(*parent) && sprites.Reconcile(),
        "destroy authored subtree");
  Check(!sprites.FindEntity(entity) &&
            api.pause_animation(api.context, entity, 1) == NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
        "destroyed descendant retained live animation metadata");
  frame = sprites.Extract(960, 640);
  Check(frame && frame->statistics.input == 1 && frame->statistics.visible == 1,
        "destroyed authored reference was replayed or pooled instance lost");
  const auto afterRemoval = sprites.Checkpoint();
  Check(!sprites.Bridge().SaveAuthoredPlayback() && afterRemoval &&
            sprites.RestoreCheckpoint(scenes.View(), *afterRemoval) &&
            !sprites.FindEntity(entity) &&
            sources.read_instances(sources.context, &handle, 1, &read) == 0,
        "checkpoint revived removed Sprite or lost pooled state");
  Check(api.destroy_instances(api.context, &handle, 1) == 0 &&
            sources.read_instances(sources.context, &handle, 1, &read) ==
                NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
        "main pool stale handle accepted");
}
void ReloadBranches() {
  auto project = Project();
  auto assets = twod::GameSpriteAssets::Load(project->SpriteAssets());
  Check(bool(assets), "reload assets");
  game::GameWorld game{runtime::WorldKind::Play};
  auto &world = game.InternalWorld();
  runtime::GameSceneSession scenes(game, project);
  auto live = std::make_unique<twod::GameSpriteSession>(world, std::move(*assets), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process(
                [&](const auto &view, std::string &error) { return live->Prepare(view, &error); }),
        "reload startup");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  const auto primary = live->Primary();
  const auto world_bytes = world.SaveScene(primary);
  const auto matrix = world.WorldMatrix(entity);
  NexoraTwoDApiV1 api{};
  NexoraTwoDSourceApiV1 sources{};
  const auto tables = [&](twod::GameSpriteSession &owner) {
    api.struct_size = sizeof(api);
    sources.struct_size = sizeof(sources);
    Check(owner.Bridge().GetApi(&api) == 0 && NexoraGetTwoDSourcesV1(&api, &sources) == 0,
          "reload source tables");
  };
  tables(*live);
  auto styled = Read(sources, entity);
  styled.sprite.color[0] = .5F;
  styled.sprite.flags |= 1U | 4U;
  Check(sources.set_sprite(sources.context, entity, &styled) == 0, "reload style");
  const NexoraTwoDCamera camera{{2, 3}, 22, .25F};
  Check(api.set_camera(api.context, &camera) == 0, "reload camera");
  NexoraTwoDSourceInstanceV1 pooled{};
  pooled.transform.rotation.w = 1;
  pooled.transform.scale = {-1, 1, 1};
  pooled.sprite = styled;
  NexoraTwoDInstanceHandle handle{};
  Check(sources.create_instances(sources.context, &pooled, 1, &handle) == 0, "reload pool");
  runtime::World empty{runtime::WorldKind::Play}, editor;
  Check(!live->ForkForReload(world) && !live->ForkForReload(empty) &&
            !live->ForkForReload(editor) && !live->RebindForReload(empty) &&
            !live->RebindForReload(editor) && &live->WorldOwner() == &world &&
            &live->FindEntity(entity)->WorldOwner() == &world,
        "invalid reload changed live owner");
  for (unsigned generation = 0; generation < 32; ++generation) {
    // A fresh Play after destroying the preceding owner also checks resolver ownership.
    Check(api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
          "reload retained a resolver borrowing its destroyed parent");
    NexoraTwoDAnimationResult result{};
    std::array<NexoraTwoDEvent, 4> events{};
    Check(api.advance_animation(api.context, entity, .125, events.data(), 4, &result) == 0 &&
              Read(sources, entity).source_high == first_id.high,
          "reload half-frame clock");
    auto staged_world = world;
    bool reentrant_rejected{};
    live->Pool().ForEach([&](auto &) {
      reentrant_rejected = !live->ForkForReload(staged_world) && !live->RebindForReload(world);
    });
    Check(reentrant_rejected, "reload admitted pool iteration reentry");
    auto branch = live->ForkForReload(staged_world);
    Check(branch && branch->Revision() == live->Revision() && branch->Primary() == primary &&
              &branch->WorldOwner() == &staged_world &&
              &branch->FindEntity(entity)->WorldOwner() == &staged_world,
          "reload metadata did not branch onto the clone");
    NexoraTwoDApiV1 next{};
    next.struct_size = sizeof(next);
    NexoraTwoDSourceApiV1 next_sources{};
    next_sources.struct_size = sizeof(next_sources);
    Check(branch->Bridge().GetApi(&next) == 0 && next.context != api.context &&
              NexoraGetTwoDSourcesV1(&next, &next_sources) == 0 &&
              next.advance_animation(next.context, entity, .125, events.data(), 4, &result) == 0 &&
              Read(next_sources, entity).source_high == second_id.high &&
              Read(sources, entity).source_high == first_id.high,
          "reload lost its clock or mutated the active source");
    NexoraTwoDSourceInstanceV1 current{}, candidate{};
    Check(sources.read_instances(sources.context, &handle, 1, &current) == 0 &&
              next_sources.read_instances(next_sources.context, &handle, 1, &candidate) == 0,
          "reload changed pool handle identity");
    candidate.sprite.sprite.color[0] = float(generation + 1) / 64;
    Check(next_sources.write_instances(next_sources.context, &handle, 1, &candidate) == 0 &&
              sources.read_instances(sources.context, &handle, 1, &pooled) == 0 &&
              pooled.sprite.sprite.color[0] == current.sprite.sprite.color[0] &&
              world.SaveScene(primary) == world_bytes,
          "unpublished source/pool branch changed the live World");
    // Reject one fully mutated sibling before committing the prepared branch.
    auto discarded = live->ForkForReload(staged_world);
    Check(bool(discarded), "discarded reload branch");
    discarded.reset();
    runtime::World retired{runtime::WorldKind::Play};
    retired = std::move(world);
    world = std::move(staged_world);
    Check(live->RebindForReload(retired) && branch->RebindForReload(world),
          "identical World move rebind");
    live.reset();
    live = std::move(branch);
    Check(live->Bridge().GetApi(&next) == 0 && next.context != api.context,
          "reload changed the candidate API address during rebind");
    tables(*live);
    NexoraTwoDCamera retained{};
    const auto value = Read(sources, entity);
    const auto frame = live->Extract(640, 480);
    Check(api.get_camera(api.context, &retained) == 0 && retained.center.x == camera.center.x &&
              retained.center.y == camera.center.y &&
              retained.vertical_size == camera.vertical_size &&
              retained.rotation_radians == camera.rotation_radians &&
              value.source_high == second_id.high &&
              value.sprite.color[0] == styled.sprite.color[0] &&
              value.sprite.flags == styled.sprite.flags &&
              sources.read_instances(sources.context, &handle, 1, &pooled) == 0 &&
              pooled.sprite.sprite.color[0] == candidate.sprite.sprite.color[0] &&
              world.SaveScene(primary) == world_bytes && world.WorldMatrix(entity) == matrix &&
              frame && frame->statistics.input == 2,
          "reload failed to retain camera/style/World/pool extraction");
  }
}
void MissingAssets() {
  auto project = Project();
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  auto empty = twod::GameSpriteAssets::Load({});
  Check(bool(empty), "empty typed catalog");
  twod::GameSpriteSession sprites(game.InternalWorld(), std::move(*empty));
  std::uint64_t request{};
  std::string reason;
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            !scenes.Process([&](const auto &view, std::string &error) {
              auto result = sprites.Prepare(view, &error);
              reason = error;
              return result;
            }) &&
            reason.find("source binding") != std::string::npos && sprites.Available() &&
            sprites.Revision() == 0 && scenes.View().instances.empty(),
        "missing frozen source admitted a startup World/metadata generation");
}
void SourceReimport() {
  const auto project = Project();
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  twod::GameSpriteSession sprites(game.InternalWorld(),
                                  *twod::GameSpriteAssets::Load(project->SpriteAssets()), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return sprites.Prepare(view, &error);
            }),
        "source reimport startup");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  Check(sprites.Bridge().GetApi(&api) == 0, "reimport parent API");
  NexoraTwoDSourceApiV1 source_api{};
  source_api.struct_size = sizeof(source_api);
  Check(api.get_source_api(api.context, &source_api) == 0, "reimport source API");
  auto styled = Read(source_api, entity);
  styled.sprite.flags |= 1;
  styled.sprite.color[0] = .5F;
  Check(source_api.set_sprite(source_api.context, entity, &styled) == 0, "reimport styling");
  NexoraTwoDSourceInstanceV1 instance{};
  instance.transform.rotation.w = 1;
  instance.transform.scale = {-1, 1, 1};
  instance.sprite = styled;
  NexoraTwoDInstanceHandle handle{};
  Check(source_api.create_instances(source_api.context, &instance, 1, &handle) == 0,
        "reimport pooled object");
  auto *const pooled = sprites.Pool().Find({handle.owner, handle.index, handle.generation});
  const auto world = game.InternalWorld().SaveScene(scenes.View().primary);
  auto blobs = std::vector(project->SpriteAssets().begin(), project->SpriteAssets().end());
  std::string error;
  for (unsigned cycle = 0; cycle < 32; ++cycle) {
    const auto source = std::ranges::find(blobs, first_id, &runtime::RuntimeBlob::id);
    auto changed = *twod::DecodeSpriteAsset(source->payload);
    changed.pivotX = cycle % 2 ? 2.0F : 3.0F;
    *source =
        testscene::Cook(first_id, "sprite_source", twod::EncodeSpriteAsset(changed), {atlas_id});
    auto atlas = std::ranges::find(blobs, atlas_id, &runtime::RuntimeBlob::id);
    auto pixels = *twod::DecodeAtlas(atlas->payload);
    pixels.rgba[0] = static_cast<std::byte>(cycle);
    *atlas = testscene::Cook(atlas_id, "sprite_atlas", twod::EncodeAtlas(pixels));
    Check(api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
          "reimport animation start");
    std::array<NexoraTwoDEvent, 4> events{};
    NexoraTwoDAnimationResult result{};
    Check(api.advance_animation(api.context, entity, .125, events.data(),
                                static_cast<std::uint32_t>(events.size()), &result) == 0,
          "reimport half-frame clock");
    const auto revision = sprites.Revision();
    auto previous = sprites.Assets().ResolveAtlas(atlas_id);
    std::weak_ptr<const twod::Atlas> retired = previous;
    auto candidate = sprites.PrepareSources(blobs, &error);
    Check(candidate && !sprites.Available() && sprites.Revision() == revision &&
              sprites.Assets().ResolveAtlas(atlas_id) == previous &&
              !sprites.PrepareSources(blobs) && !sprites.RebindForReload(game.InternalWorld()),
          "source preparation published early or allowed nested owner mutation");
    NexoraTwoDSourceSpriteV1 untouched{};
    untouched.source_high = 999;
    Check(source_api.get_sprite(source_api.context, entity, &untouched) ==
                  NEXORA_GAMEPLAY_ERROR_LIFECYCLE &&
              untouched.source_high == 999 &&
              source_api.set_sprite(source_api.context, entity, &styled) ==
                  NEXORA_GAMEPLAY_ERROR_LIFECYCLE,
          "source preparation did not freeze bridge calls/outputs");
    const auto frame = candidate->Extract(960, 640);
    Check(frame && frame->statistics.input == 2 && !frame->statistics.unavailable &&
              candidate->Assets().ResolveAtlas(atlas_id)->rgba[0] == static_cast<std::byte>(cycle),
          "candidate did not use the new source/Atlas catalog");
    candidate.reset(); // Rejected native admission must not consume half a frame or replace assets.
    Check(sprites.Available() && sprites.Revision() == revision &&
              sprites.Assets().ResolveAtlas(atlas_id) == previous,
          "discarded source preparation changed the live catalog");
    candidate = sprites.PrepareSources(blobs, &error);
    Check(bool(candidate), error.c_str());
    candidate->Commit();
    candidate.reset();
    previous.reset();
    Check(retired.expired(), "bridge retained a superseded decoded Atlas generation");
    NexoraTwoDSourceInstanceV1 read{};
    Check(sprites.Revision() == revision + 1 && sprites.Available() &&
              sprites.Pool().Find({handle.owner, handle.index, handle.generation}) == pooled &&
              source_api.read_instances(source_api.context, &handle, 1, &read) == 0 &&
              read.sprite.source_high == first_id.high && read.sprite.sprite.color[0] == .5F &&
              game.InternalWorld().SaveScene(scenes.View().primary) == world &&
              api.advance_animation(api.context, entity, .125, events.data(),
                                    static_cast<std::uint32_t>(events.size()), &result) == 0 &&
              Read(source_api, entity).source_high == second_id.high &&
              Read(source_api, entity).sprite.color[0] == .5F,
          "source publication reset clock/style/World/pool storage or handles");
  }
  const auto atlas = sprites.Assets().ResolveAtlas(atlas_id);
  auto bad = blobs;
  bad.erase(std::ranges::find(bad, atlas_id, &runtime::RuntimeBlob::id));
  Check(!sprites.PrepareSources(bad, &error) && !error.empty(),
        "missing reimport closure admitted");
  bad = blobs;
  const auto clip = std::ranges::find(bad, clip_id, &runtime::RuntimeBlob::id);
  auto changed_clip = *twod::DecodeClip(clip->payload);
  changed_clip.frames[0].seconds = .5;
  *clip = testscene::Cook(clip_id, "sprite_clip", twod::EncodeClip(changed_clip),
                          twod::ClipDependencies(changed_clip));
  {
    auto update = sprites.PrepareSources(bad, &error);
    Check(bool(update), "valid Clip content edit still requires restarting Play");
  }
  const auto saved = *pooled;
  pooled->sprite.source.reset();
  pooled->sprite.atlas = atlas_id;
  pooled->sprite.region = 999;
  pooled->sprite.visible = false;
  Check(!sprites.PrepareSources(blobs, &error) && error.find("pooled") != std::string::npos,
        "hidden unresolved pooled binding admitted");
  *pooled = saved;
  bool rejected{};
  std::thread foreign([&] { rejected = !sprites.PrepareSources(blobs); });
  foreign.join();
  Check(rejected && sprites.Assets().ResolveAtlas(atlas_id) == atlas,
        "foreign source preparation accessed/published assets");
  sprites.Pool().ForEach([&](auto &) {
    Check(!sprites.PrepareSources(blobs), "source reimport entered a pool update");
  });
  auto candidate = sprites.PrepareSources(blobs, &error);
  Check(candidate && candidate->Assets().ResolveAtlas(atlas_id) == atlas,
        "unchanged Atlas did not reuse its immutable owner");
}
void CheckSpriteFingerprint() {
  twod::SpriteFrame frame;
  auto first = std::make_shared<twod::Atlas>();
  first->id = {10, 11};
  first->width = first->height = 8;
  auto second = std::make_shared<twod::Atlas>(*first);
  second->id = {10, 12};
  frame.retainedAtlases = {{first, 7}, {second, 8}};
  auto &cmd = frame.batches.emplace_back();
  cmd.textureId = 7;
  auto &style = frame.lightingStyles.emplace_back();
  const auto initial = player::SpriteFingerprint(frame);
  Check(bool(initial), "missing Sprite checkpoint signature");
  frame.retainedAtlases[0].texture = cmd.textureId = 57;
  const auto remapped = player::SpriteFingerprint(frame);
  Check(remapped && initial->bindings == remapped->bindings,
        "GPU ID entered persistent fingerprint");
  const auto changed = [&](const auto &previous) {
    auto current = player::SpriteFingerprint(frame);
    Check(current && current->geometry == initial->geometry &&
              current->bindings != previous->bindings,
          "Sprite binding change was ignored");
    return current;
  };
  cmd.textureId = 8;
  auto previous = changed(initial);
  cmd.sampleBounds[0] = .25F;
  previous = changed(previous);
  style.emissionTexture = 57;
  previous = changed(previous);
  style.emission[2] = 1;
  previous = changed(previous);
  auto mask = std::make_shared<Nexora::Presentation::SpriteMaskStack>();
  mask->count = mask->interaction = 1;
  mask->textures[0] = 8;
  mask->layers[0].u[3] = mask->layers[0].v[3] = .125F;
  cmd.spriteMask = mask;
  previous = changed(previous);
  mask->textures[0] = 57;
  previous = changed(previous);
  mask->layers[0].parameters[1] = .5F;
  previous = changed(previous);
  mask->textures[0] = 999;
  Check(!player::SpriteFingerprint(frame), "accepted missing mask Atlas");
  mask->textures[0] = 57;
  frame.lightingStyles.clear();
  Check(!player::SpriteFingerprint(frame), "accepted missing Sprite style");
}
void RepeatedDynamicCheckpoint() {
  const auto project = Project();
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  const auto create = [&]() {
    return std::make_unique<twod::GameSpriteSession>(
        game.InternalWorld(), *twod::GameSpriteAssets::Load(project->SpriteAssets()), 4);
  };
  auto source = create();
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return source->Prepare(view, &error);
            }) &&
            source->Bridge().PrepareAnimations() && source->Bridge().SaveAuthoredPlayback(),
        "clean authored scene could not use the short snapshot");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  // This module opens the mutable API during a later tick. It does not
  // reacquire any table on startup, and has no live pool or solver.
  NexoraTwoDSourceApiV1 api{};
  api.struct_size = sizeof(api);
  Check(source->Bridge().GetSourceApi(&api) == 0 && !source->Bridge().SaveAuthoredPlayback(),
        "direct source API was omitted from checkpoint policy");
  auto edited = Read(api, entity);
  edited.sprite.color[0] = .25F;
  NexoraTwoDApiV1 base{};
  base.struct_size = sizeof(base);
  NexoraTwoDCamera camera{{7, -2}, 9, .125F};
  Check(api.set_sprite(api.context, entity, &edited) == 0 && source->Bridge().GetApi(&base) == 0 &&
            base.set_camera(base.context, &camera) == 0,
        "edit dynamic scene before saving");
  auto saved = source->Checkpoint();
  source.reset();
  for (unsigned pass = 0; pass < 3; ++pass) {
    auto resumed = create();
    Check(saved && resumed->RestoreCheckpoint(scenes.View(), *saved) &&
              !resumed->Bridge().SaveAuthoredPlayback(),
          "full import downgraded on a later save");
    auto next = resumed->Checkpoint();
    Check(next && *next == *saved, "immediate re-save changed dynamic state");
    if (pass == 2) {
      NexoraTwoDCamera actual{};
      Check(resumed->Bridge().GetSourceApi(&api) == 0 &&
                Read(api, entity).sprite.color[0] == .25F && resumed->Bridge().GetApi(&base) == 0 &&
                base.get_camera(base.context, &actual) == 0 && actual.center.x == 7 &&
                actual.center.y == -2 && actual.rotation_radians == .125F &&
                actual.vertical_size == 9,
            "re-saving an unborrowed import lost its Sprite or camera");
    }
    saved = std::move(next);
  }
}
void ReplacementCheckpoint() {
  const auto project = Project();
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  auto create = [&](std::size_t capacity = 4) {
    return std::make_unique<twod::GameSpriteSession>(
        game.InternalWorld(), *twod::GameSpriteAssets::Load(project->SpriteAssets()), capacity);
  };
  auto source = create();
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return source->Prepare(view, &error);
            }),
        "replacement scene");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  twod::Instance instance;
  instance.sprite = *source->FindEntity(entity)->Find(entity);
  const auto empty = source->Checkpoint();
  const auto standalone = source->FindEntity(entity)->Snapshot();
  Check(empty && standalone, "checkpoint fixture");
  // Make an NPS2 fixture with the standalone scene and the original explicit free stack.
  twod::detail::Reader reader(*empty);
  Check(reader.U32() == 0x3353504e && reader.U64() == scenes.View().primary && reader.U32() == 1 &&
            reader.U64() == scenes.View().primary,
        "compact scene header");
  const auto metadata = reader.Data();
  Check(metadata.size() < standalone->size() && !reader.U64() && !reader.U64() &&
            reader.Data().empty(),
        "duplicated World in Sprite checkpoint");
  auto pool = reader.Data();
  auto playback = reader.Data();
  auto physics = reader.Data();
  Check(reader.Done() && pool.size() == 20, "empty pool wrote unused slots");
  twod::detail::Reader header(pool);
  const auto owner = header.U64();
  auto checkpoint = [&](unsigned format, const twod::Bytes &slots) {
    twod::detail::Writer writer;
    writer.U32(format);
    writer.U64(scenes.View().primary);
    writer.U32(1);
    writer.U64(scenes.View().primary);
    writer.Data(format == 0x3253504e ? std::span<const std::byte>(*standalone) : metadata);
    writer.U64(0);
    writer.U64(0);
    writer.Data({});
    writer.Data(slots);
    writer.Data(playback);
    writer.Data(physics);
    return std::move(writer.bytes);
  };
  twod::detail::Writer legacy;
  legacy.U64(owner);
  legacy.U32(4);
  for (unsigned i = 0; i < 4; ++i) {
    legacy.U32(1);
    legacy.U32(0);
  }
  legacy.U32(4);
  for (unsigned i = 4; i > 0; --i)
    legacy.U32(i - 1);
  const auto handles = source->Pool().Create(std::array{instance, instance, instance});
  Check(!source->Bridge().SaveAuthoredPlayback(), "live C++ pool was dropped");
  Check(handles && source->Pool().Destroy(std::span(*handles).first(2)), "replacement free slots");
  const auto h = handles->back();
#if defined(NEXORA_HAS_PHYSICS_2D)
  Check(source->Physics()->SetInstanceBody(h, physics2d::BodyDef{}), "bind replacement body");
  auto body = source->Physics()->InstanceBody(h);
  Check(bool(body), "replacement handle");
#endif
  auto saved = source->Checkpoint();
  auto branch = source->Pool().ForkForReload();
  source.reset();
  Check(saved && branch && !create()->RestoreCheckpoint(scenes.View(), *saved),
        "accepted duplicate pool identity");
  branch.reset();
  {
    auto restored = create(8);
    Check(restored->RestoreCheckpoint(scenes.View(), checkpoint(0x3253504e, legacy.bytes)) &&
              restored->Pool().Capacity() == 4 && !restored->Pool().Size(),
          "legacy capacity restore");
  }
  twod::detail::Writer invalid;
  invalid.U64(owner);
  invalid.U32(twod::InstancePool::kMaximumCapacity + 1);
  invalid.U32(0);
  invalid.U32(0);
  Check(!create()->RestoreCheckpoint(scenes.View(), checkpoint(0x3353504e, invalid.bytes)),
        "invalid pool capacity accepted");
  twod::detail::Writer forged;
  forged.U64(owner);
  forged.U32(4);
  forged.U32(1);
  forged.U32(2);
  forged.U32(0);
  forged.U32(1);
  forged.U32(3);
  Check(!create()->RestoreCheckpoint(scenes.View(), checkpoint(0x3353504e, forged.bytes)),
        "explicit free list referenced an implicit slot");
  auto replacement = create(1);
  auto previous = replacement->Pool().Create(std::span(&instance, 1));
  Check(previous && previous->front().owner != h.owner &&
            replacement->RestoreCheckpoint(scenes.View(), *saved) && replacement->Pool().Find(h) &&
            !replacement->Pool().Find(previous->front()) && replacement->Pool().Capacity() == 4,
        "pool restore depended on allocation order");
  const auto allocated = replacement->Pool().Create(std::array{instance, instance, instance});
  Check(allocated && (*allocated)[0] == twod::InstanceHandle{owner, 1, 2} &&
            (*allocated)[1] == twod::InstanceHandle{owner, 0, 2} &&
            (*allocated)[2] == twod::InstanceHandle{owner, 3, 1} &&
            !replacement->Pool().Find(handles->front()) &&
            !replacement->Pool().Create(std::span(&instance, 1)),
        "lost free order, generation or capacity");
#if defined(NEXORA_HAS_PHYSICS_2D)
  Check(replacement->Physics()->InstanceBody(h) == body &&
            replacement->Physics()->Solver()->ReadBody(*body),
        "lost pooled body after owner change");
#endif
  // A dense live pool exceeds the former 4 MiB limit even with implicit blank slots.
  replacement.reset();
  constexpr unsigned largeCount = 24000;
  twod::detail::Writer blank;
  blank.U64(owner);
  blank.U32(largeCount);
  blank.U32(0);
  blank.U32(0);
  auto large = create(1);
  Check(large->RestoreCheckpoint(scenes.View(), checkpoint(0x3353504e, blank.bytes)),
        "large blank pool restore");
  const auto batch = large->Pool().Create(std::vector<twod::Instance>(largeCount, instance));
  auto big = large->Checkpoint();
  large.reset();
  auto resumed = create(1);
  Check(batch && big && big->size() > (4u << 20) &&
            resumed->RestoreCheckpoint(scenes.View(), *big) &&
            resumed->Pool().Size() == largeCount && resumed->Pool().Find(batch->back()),
        "large dynamic session restore");
}
void AnimatorDependencyReimport() {
  const auto project = Project(false, true);
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  twod::GameSpriteSession sprites(game.InternalWorld(),
                                  *twod::GameSpriteAssets::Load(project->SpriteAssets()), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return sprites.Prepare(view, &error);
            }) &&
            sprites.Bridge().PrepareAnimations(),
        "authored Animator startup");
  auto initial = sprites.Bridge().SaveAuthoredPlayback();
  Check(initial && sprites.Bridge().AdvanceSimulation(0.01), "save authored playback");
  auto advanced = sprites.Bridge().SaveAuthoredPlayback();
  Check(advanced && advanced != initial && sprites.Bridge().RestoreAuthoredPlayback(*initial) &&
            sprites.Bridge().SaveAuthoredPlayback() == initial,
        "restore authored playback");
  advanced->pop_back();
  Check(!sprites.Bridge().RestoreAuthoredPlayback(*advanced) &&
            sprites.Bridge().SaveAuthoredPlayback() == initial,
        "truncated playback mutated live animation");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  NexoraTwoDAnimatorApiV1 api{};
  Check(sprites.Bridge().GetExtensionApi(NEXORA_2D_EXTENSION_ANIMATOR, 1, &api, sizeof(api)) == 0,
        "main Animator API");
  const NexoraTwoDAnimatorTargetV1 target{0, 0, entity, 0, 0};
  auto graph = *sprites.FindEntity(entity)->Animators().at(entity);
  twod::Instance instance;
  instance.sprite = *sprites.FindEntity(entity)->Find(entity);
  const auto handles = sprites.Pool().Create(std::span(&instance, 1));
  Check(bool(handles), "animated pool fixture");
  const auto handle = handles->front();
  const NexoraTwoDAnimatorTargetV1 pooled{1, 0, handle.owner, handle.index, handle.generation};
  const auto wire = twod::EncodeAnimationGraph(graph);
  Check(api.bind(api.context, &pooled, wire.data(), static_cast<uint32_t>(wire.size())) == 0,
        "pool Animator binding");
  const NexoraTwoDAnimatorValueV1 trigger{3, 0, 1, 0};
  NexoraTwoDAnimatorStateV1 state{};
  Check(api.set_parameter(api.context, &target, 1, &trigger) == 0 &&
            api.advance(api.context, &target, .125, &state) == 0 &&
            api.advance(api.context, &pooled, .125, &state) == 0,
        "Animator phase setup");
  NexoraTwoDApiV1 borrowed{};
  borrowed.struct_size = sizeof(borrowed);
  NexoraTwoDCamera camera{{-2, 3}, 9, .5F}, actual{};
  Check(sprites.Bridge().GetApi(&borrowed) == 0 &&
            borrowed.set_camera(borrowed.context, &camera) == 0,
        "set saved camera");
  const NexoraTwoDCamera changedCamera{{0, 0}, 12, 0};
  const auto dynamic = sprites.Checkpoint();
  Check(dynamic && sprites.Pool().Destroy(*handles) &&
            borrowed.set_camera(borrowed.context, &changedCamera) == 0 &&
            sprites.RestoreCheckpoint(scenes.View(), *dynamic) && sprites.Pool().Find(handle) &&
            borrowed.get_camera(borrowed.context, &actual) == 0 && actual.center.x == -2 &&
            actual.vertical_size == 9 && api.advance(api.context, &pooled, 0, &state) == 0,
        "dynamic snapshot lost borrowed API, camera or pool Animator");

  auto blobs = std::vector(project->SpriteAssets().begin(), project->SpriteAssets().end());
  constexpr runtime::AssetUuid newSource{110, 1};
  auto source = *sprites.Assets().Source(first_id);
  source.id = newSource;
  blobs.push_back(
      testscene::Cook(newSource, "sprite_source", twod::EncodeSpriteAsset(source), {atlas_id}));
  auto changed = *sprites.Assets().ResolveClip(clip_id);
  changed.frames[0].source = newSource;
  changed.frames[0].seconds = changed.frames[1].seconds = .5;
  *std::ranges::find(blobs, clip_id, &runtime::RuntimeBlob::id) = testscene::Cook(
      clip_id, "sprite_clip", twod::EncodeClip(changed), twod::ClipDependencies(changed));
  const auto roots = sprites.LiveAssetRoots();
  Check(roots && std::ranges::find(*roots, clip_id) != roots->end(),
        "future state Clip is not a live root");
  std::string error;
  auto candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  const auto frame = candidate->Extract(320, 240);
  Check(frame && frame->statistics.unavailable == 0 &&
            sprites.FindEntity(entity)->Find(entity)->source == first_id &&
            sprites.Pool().Find(handle)->sprite.source == first_id,
        "candidate Animator migration escaped private metadata");
  candidate.reset();
  Check(api.read_state(api.context, &target, &state) == 0 && state.source_high == first_id.high,
        "discarded Animator migration changed clock");
  candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  candidate->Commit();
  candidate.reset();
  Check(sprites.FindEntity(entity)->Find(entity)->source == newSource &&
            sprites.Pool().Find(handle)->sprite.source == newSource,
        "Clip reimport did not publish entity and pool Animator frames");
  NexoraTwoDAnimatorValueV1 value{};
  Check(api.get_parameter(api.context, &target, 1, &value) == 0 && value.integer == 1 &&
            api.advance(api.context, &target, .25, &state) == 0 &&
            state.source_high == second_id.high &&
            api.advance(api.context, &pooled, .25, &state) == 0 &&
            state.source_high == second_id.high,
        "Clip migration lost normalized progress or trigger state");
}

void ClipDependencyReimport() {
  const auto project = Project();
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  twod::GameSpriteSession sprites(game.InternalWorld(),
                                  *twod::GameSpriteAssets::Load(project->SpriteAssets()), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return sprites.Prepare(view, &error);
            }),
        "Clip reimport startup");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  NexoraTwoDSourceApiV1 source_api{};
  source_api.struct_size = sizeof(source_api);
  Check(sprites.Bridge().GetApi(&api) == 0 && api.get_source_api(api.context, &source_api) == 0,
        "Clip reimport services");
  const auto world = game.InternalWorld().SaveScene(scenes.View().primary);
  constexpr runtime::AssetUuid new_source{106, 1}, new_atlas{107, 1};
  auto blobs = std::vector(project->SpriteAssets().begin(), project->SpriteAssets().end());
  auto source = *sprites.Assets().Source(first_id);
  source.id = new_source;
  source.atlas = new_atlas;
  auto atlas = *sprites.Assets().ResolveAtlas(atlas_id);
  atlas.id = new_atlas;
  atlas.rgba[0] = std::byte{0};
  blobs.push_back(testscene::Cook(new_atlas, "sprite_atlas", twod::EncodeAtlas(atlas)));
  blobs.push_back(
      testscene::Cook(new_source, "sprite_source", twod::EncodeSpriteAsset(source), {new_atlas}));
  twod::Clip changed{
      clip_id, {}, true, {{0, .5, "new-first", new_source}, {0, .5, "new-second", second_id}}};
  const auto replace = [&] {
    *std::ranges::find(blobs, clip_id, &runtime::RuntimeBlob::id) = testscene::Cook(
        clip_id, "sprite_clip", twod::EncodeClip(changed), twod::ClipDependencies(changed));
  };
  replace();
  std::array<NexoraTwoDEvent, 4> events{};
  NexoraTwoDAnimationResult result{};
  const auto advance = [&](double delta) {
    return api.advance_animation(api.context, entity, delta, events.data(),
                                 static_cast<std::uint32_t>(events.size()), &result);
  };
  const auto start = [&] {
    Check(api.play_animation(api.context, entity, clip_id.high, clip_id.low, 2) == 0 &&
              advance(.0625) == 0,
          "start quarter-cycle at double speed");
  };
  start();
  const auto revision = sprites.Revision();
  const auto original = sprites.Assets().ResolveClip(clip_id);
  std::string error;
  auto candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  const auto frame = candidate->Extract(640, 480);
  Check(frame && frame->retainedAtlases.size() == 1 &&
            frame->retainedAtlases[0].atlas->id == new_atlas &&
            sprites.Assets().ResolveClip(clip_id) == original,
        "candidate extraction did not migrate bindings privately");
  candidate.reset();
  Check(sprites.Revision() == revision && Read(source_api, entity).source_high == first_id.high &&
            advance(.0625) == 0 && Read(source_api, entity).source_high == second_id.high,
        "discarded Clip update consumed the original clock or binding");
  start();
  Check(api.pause_animation(api.context, entity, 1) == 0, "pause migration");
  candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  candidate->Commit();
  candidate.reset();
  Check(sprites.Revision() == revision + 1 &&
            Read(source_api, entity).source_high == new_source.high && advance(1) == 0 &&
            result.event_count == 0 && Read(source_api, entity).source_high == new_source.high,
        "Clip publication lost normalized phase/pause or replayed events");
  Check(api.pause_animation(api.context, entity, 0) == 0 && advance(.124) == 0 &&
            Read(source_api, entity).source_high == new_source.high && advance(.001) == 0 &&
            Read(source_api, entity).source_high == second_id.high && result.event_count == 1 &&
            std::string(events[0].name, events[0].length) == "new-second",
        "migrated speed/clock/event boundary is wrong");
  Check(api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0 &&
            Read(source_api, entity).source_high == new_source.high,
        "cached API still resolved the retired Clip");
  auto missing = blobs;
  missing.erase(std::ranges::find(missing, clip_id, &runtime::RuntimeBlob::id));
  Check(!sprites.PrepareSources(missing, &error) && error.find("playing Clip") != std::string::npos,
        "removed active Clip admitted");
  changed.frames = {{0, 1, "only-new", new_source}};
  replace();
  blobs.erase(std::ranges::find(blobs, second_id, &runtime::RuntimeBlob::id));
  NexoraTwoDSourceInstanceV1 pooled{};
  pooled.transform.rotation.w = 1;
  pooled.transform.scale = {1, 1, 1};
  pooled.sprite.sprite.size = {1, 1};
  for (auto &channel : pooled.sprite.sprite.color)
    channel = 1;
  pooled.sprite.source_high = second_id.high;
  pooled.sprite.source_low = second_id.low;
  NexoraTwoDInstanceHandle handle{};
  Check(source_api.create_instances(source_api.context, &pooled, 1, &handle) == 0 &&
            !sprites.PrepareSources(blobs, &error) && error.find("pooled") != std::string::npos,
        "shrinking Clip closure orphaned a hidden live pool binding");
  Check(api.destroy_instances(api.context, &handle, 1) == 0, "release protected pool dependency");
  candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  candidate->Commit();
  candidate.reset();
  Check(!sprites.Assets().Source(second_id) && sprites.Assets().Source(new_source) &&
            game.InternalWorld().SaveScene(scenes.View().primary) == world,
        "unused dependency did not retire or Play World changed");
  auto branch_world = game.InternalWorld();
  auto branch = sprites.ForkForReload(branch_world);
  Check(bool(branch), "Clip update broke module reload branch");
  NexoraTwoDApiV1 branch_api{};
  branch_api.struct_size = sizeof(branch_api);
  Check(branch->Bridge().GetApi(&branch_api) == 0 &&
            branch_api.play_animation(branch_api.context, entity, clip_id.high, clip_id.low, 1) ==
                0,
        "reload branch lost current Clip resolver");
  // The same transaction also migrates region Clips and their Atlas dependencies.
  changed.atlas = new_atlas;
  changed.frames = {{1, .25, "legacy"}};
  replace();
  candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  candidate->Commit();
  candidate.reset();
  Check(!sprites.FindEntity(entity)->Find(entity)->source &&
            sprites.FindEntity(entity)->Find(entity)->atlas == new_atlas &&
            api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
        "source-to-legacy Clip rebind failed");
  changed.atlas = atlas_id;
  changed.frames[0].seconds = .5;
  replace();
  candidate = sprites.PrepareSources(blobs, &error);
  Check(bool(candidate), error.c_str());
  candidate->Commit();
  candidate.reset();
  Check(sprites.FindEntity(entity)->Find(entity)->atlas == atlas_id && advance(.5) == 0 &&
            result.event_count == 1,
        "legacy Clip retained a retired Atlas/clock");
}

void MainTilemap() {
  const auto project = Project(true);
  auto assets = twod::GameSpriteAssets::Load(project->SpriteAssets());
  Check(bool(assets), "Tilemap assets");
  player::PlayerGameplay gameplay;
  auto &world = gameplay.world.InternalWorld();
  runtime::GameSceneSession scenes(gameplay.world, project);
  twod::GameSpriteSession sprites(world, std::move(*assets), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(testscene::kLevel, runtime::GameSceneLoadMode::Replace, true, request) ==
            runtime::GameSceneError::None,
        "Tilemap main scene request");
  Check(scenes.Process([&](const runtime::GameSceneView &view,
                           std::string &error) -> std::unique_ptr<runtime::GameScenePresentation> {
    auto prepared = sprites.Prepare(view, &error);
    Check(bool(prepared), error.c_str());
    auto frame = prepared->Extract(view.world, 320, 240);
    Check(frame && frame->statistics.input == 2, "main Tilemap missing from prepared frame");
    return prepared;
  }),
        "Tilemap main scene load");
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  Check(sprites.Bridge().GetApi(&api) == 0, "Tilemap main API");
  NexoraTwoDTile cell{};
  Check(api.get_tile(api.context, 0, 0, 0, &cell) == 0 && cell.region == 1 && cell.collision == 1,
        "main Tilemap read");
  const NexoraTwoDTile painted{2, 0, 0, 1, 1};
  Check(api.paint_tiles(api.context, &painted, 1) == 0 && api.rebuild_queries(api.context, 1) == 0,
        "main Tilemap paint/query routing");
  const auto anchor = SpriteEntity(scenes.View().instances.front());
  const auto shapes = sprites.TileCollisionShapes();
  Check(shapes && shapes->size() == 2, "main Tilemap collision cells");
  const auto roots = sprites.LiveAssetRoots();
  Check(roots && std::ranges::find(*roots, atlas_id) != roots->end(), "Tilemap reimport roots");
  auto candidateWorld = world;
  auto candidate = sprites.ForkForReload(candidateWorld);
  Check(candidate && candidate->PrimaryTiles() && candidate->PrimaryTiles()->Tiles().size() == 2,
        "main Tilemap reload state");
  Check(api.set_chunk_loaded(api.context, 0, 0, 0) == 0 && sprites.TileCollisionShapes()->empty(),
        "main Tilemap chunk/query visibility");
  Check(candidate->PrimaryTiles()->CollisionShapes()->size() == 2,
        "candidate Tilemap shares mutable chunks");
  sprites.Bridge().ForgetEntity(anchor);
  Check(!sprites.PrimaryTiles() && api.get_tile(api.context, 0, 0, 0, &cell) != 0,
        "destroyed Tilemap anchor retained service");
}
void MainMasks() {
  const auto project = Project(false, false, true);
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  twod::GameSpriteSession sprites(game.InternalWorld(),
                                  *twod::GameSpriteAssets::Load(project->SpriteAssets()), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              auto prepared = sprites.Prepare(view, &error);
              Check(bool(prepared), error.c_str());
              const auto frame = prepared->Extract(view.world, 320, 240);
              Check(frame && frame->batches.size() == 1 && frame->batches[0].spriteMask &&
                        frame->batches[0].spriteMask->count == 1,
                    "packaged mask omitted from prepared frame");
              return prepared;
            }),
        "main masks load");
  const auto entity = SpriteEntity(scenes.View().instances.front());
  const auto root = sprites.FindEntity(entity)->Find(entity)->mask.root;
  Check(root && game.InternalWorld().FindEntity(entity)->parent == root &&
            !sprites.FindEntity(root)->Find(root) &&
            sprites.FindEntity(root)->Masks().contains(root),
        "independent writer or entity remapping lost");
  twod::Instance instance;
  instance.sprite = *sprites.FindEntity(entity)->Find(entity);
  const auto handles = sprites.Pool().Create(std::span(&instance, 1));
  Check(bool(handles), "masked pool");
  const auto frame = sprites.Extract(320, 240);
  Check(frame && frame->statistics.input == 2 &&
            std::ranges::all_of(
                frame->batches,
                [](const auto &batch) { return batch.spriteMask && batch.spriteMask->count == 1; }),
        "main pool scope mapping");
  auto candidateWorld = game.InternalWorld();
  auto candidate = sprites.ForkForReload(candidateWorld);
  Check(candidate && candidate->Extract(320, 240), "main mask reload branch");
  const auto roots = sprites.LiveAssetRoots();
  Check(roots && std::ranges::find(*roots, first_id) != roots->end(), "mask dependency root");
}
#if defined(NEXORA_HAS_PHYSICS_2D)
void MainBodyOnly() {
  auto package = testscene::Package();
  for (unsigned i = 0; i < 2; ++i) {
    auto scene = runtime::DecodeCookedScene(package.assets[i].payload);
    Check(bool(scene), "body-only scene");
    scene.Value().opaque.push_back({scene.Value().bindings.front().entity, runtime::kGameBody2DType,
                                    std::string(runtime::kGameBody2DName),
                                    physics2d::EncodeBody({})});
    package.assets[i] = testscene::Cook(package.assets[i].id, runtime::kCookedSceneType,
                                        runtime::EncodeCookedScene(scene.Value()).Value(),
                                        {testscene::kMaterial, testscene::kMesh});
  }
  const auto loaded = runtime::LoadGameProjectPackage(package);
  Check(loaded && loaded->RequiresTwoD() && loaded->SpriteAssets().empty(),
        "body-only package did not request TwoD services");
  const auto project = std::make_shared<const runtime::LoadedGameProject>(*loaded);
  game::GameWorld game{runtime::WorldKind::Play};
  runtime::GameSceneSession scenes(game, project);
  auto assets = twod::GameSpriteAssets::Load(project->SpriteAssets());
  Check(bool(assets), "body-only empty asset catalog");
  twod::GameSpriteSession sprites(game.InternalWorld(), std::move(*assets), 4);
  std::uint64_t request{};
  Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                           request) == runtime::GameSceneError::None &&
            scenes.Process([&](const auto &view, std::string &error) {
              return sprites.Prepare(view, &error);
            }),
        "body-only main scene load");
  const auto metadata = sprites.SpriteScenes();
  Check(metadata.size() == 1 && metadata.front()->Bodies().size() == 1,
        "body-only metadata omitted");
  const auto entity = metadata.front()->Bodies().begin()->first;
  const auto before = game.InternalWorld().WorldTransform(entity)->y;
  for (unsigned i = 0; i < 60; ++i)
    Check(sprites.Bridge().AdvanceSimulation(1.0 / 60), "body-only main fixed step");
  Check(game.InternalWorld().WorldTransform(entity)->y < before - 4 &&
            sprites.Extract(320, 240)->statistics.input == 0,
        "body-only main Player bridge did not simulate without Sprites");
}
#endif
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 3 && std::string_view(argv[1]) == "--write-game") {
      const auto bytes =
          nexora::runtime::EncodeGameProjectPackage(SpritePackage(false, false, true));
      Check(bool(bytes), "Sprite game encoding");
      std::ofstream output(argv[2], std::ios::binary | std::ios::trunc);
      output.write(reinterpret_cast<const char *>(bytes->data()),
                   static_cast<std::streamsize>(bytes->size()));
      output.close();
      Check(bool(output), "Sprite game write");
      return 0;
    }
    if (argc != 1)
      return 2;
    Run();
    MainTilemap();
    MainMasks();
#if defined(NEXORA_HAS_PHYSICS_2D)
    MainBodyOnly();
#endif
    ReloadBranches();
    MissingAssets();
    SourceReimport();
    ClipDependencyReimport();
    CheckSpriteFingerprint();
    RepeatedDynamicCheckpoint();
    ReplacementCheckpoint();
    AnimatorDependencyReimport();
    std::cout << "Main game mutable source/animation/pool, scene preparation and rollback passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
