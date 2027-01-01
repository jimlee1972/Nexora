#include "Nexora/TwoD/GameSpriteSession.h"
#include "MaskPlan.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Nexora/Runtime/GameAnimatorComponent.h"
#include "Nexora/Runtime/GameMaskComponents.h"
#include "Nexora/Runtime/GamePhysics2DComponent.h"
#include "Nexora/Runtime/GameRenderComponents.h"
#include "Nexora/Runtime/GameTilemapComponent.h"
#include "Nexora/TwoD/AnimatorComponent.h"
#include "Nexora/TwoD/PhysicsSession.h"
#include "Wire.h"
#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <unordered_set>

namespace nexora::twod {
namespace {
constexpr std::uint32_t kFullCheckpoint = 0x3253504e;    // NPS2
constexpr std::uint32_t kCompactCheckpoint = 0x3353504e; // NPS3
} // namespace
struct GameSpriteSession::State final {
  struct Entry final {
    SpriteScene metadata;
    runtime::AssetUuid asset;
    std::shared_ptr<const runtime::LoadedStaticProject> source;
    std::unordered_map<runtime::Id, runtime::Id> entities;
    std::optional<Tilemap> tiles{};
    runtime::Id tileAnchor{};
  };
  std::map<runtime::Id, Entry> scenes;
  runtime::Id primary{};
#if defined(NEXORA_HAS_PHYSICS_2D)
  std::unique_ptr<PhysicsSession> physics;
#endif
};

GameSpriteSession::GameSpriteSession(runtime::World &world, GameSpriteAssets assets,
                                     std::size_t capacity)
    : world_(&world), assets_(std::make_shared<const GameSpriteAssets>(std::move(assets))),
      pool_(capacity), state_(std::make_unique<State>()) {
  if (world.Kind() != runtime::WorldKind::Play)
    throw std::invalid_argument("Main game Sprite metadata requires a Play World.");
#if defined(NEXORA_HAS_PHYSICS_2D)
  state_->physics = std::make_unique<PhysicsSession>(world, &pool_);
#endif
  bridge_ = std::make_unique<GameplayBridge>(world, *this, assets_->ClipLookup(), &pool_);
}
GameSpriteSession::~GameSpriteSession() = default;
bool GameSpriteSession::Owner() const noexcept { return thread_ == std::this_thread::get_id(); }
bool GameSpriteSession::Available() const noexcept {
  return Owner() && !preparing_ && !pool_.updating_;
}
const char *
GameSpriteSession::BindingError(const GameSpriteAssets &assets,
                                const std::unordered_map<runtime::Id, Sprite> *sprites,
                                const GameplayBridge::AssetUpdate *playback) const noexcept {
  const auto resolved = [&](const Sprite &sprite) {
    if (!ValidateSprite(sprite))
      return false;
    if (sprite.source)
      return bool(assets.Source(*sprite.source));
    const auto atlas = assets.ResolveAtlas(sprite.atlas);
    return atlas && atlas->Find(sprite.region);
  };
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    for (const auto &[entity, mask] : entry.metadata.masks_) {
      static_cast<void>(entity);
      if (!assets.Source(mask.source))
        return "Reimport would leave an unresolved Sprite mask source.";
    }
    if (entry.tiles) {
      const auto atlas = assets.ResolveAtlas(entry.tiles->atlas);
      if (!atlas)
        return "Reimport would leave an unresolved Tilemap Atlas.";
      for (const auto &[key, tile] : entry.tiles->Tiles()) {
        static_cast<void>(key);
        if (!atlas->Find(tile.region))
          return "Reimport would leave an unresolved Tilemap region.";
      }
    }
    for (const auto &[entity, sprite] : entry.metadata.sprites_) {
      static_cast<void>(entity);
      const auto staged = sprites ? sprites->find(entity)
                                  : std::unordered_map<runtime::Id, Sprite>::const_iterator{};
      if (!resolved(sprites && staged != sprites->end() ? staged->second : sprite))
        return "Reimport would leave an unresolved live Sprite binding.";
    }
  }
  for (const auto &slot : pool_.slots_)
    if (slot.live && !resolved(playback ? *bridge_->StagedPoolSprite(*playback, &slot.value.sprite)
                                        : slot.value.sprite))
      return "Reimport would leave an unresolved pooled Sprite binding.";
  return nullptr;
}
bool GameSpriteSession::HasAllAuthoredEntities() const {
  for (const auto &[id, entry] : state_->scenes) {
    const auto *scene = world_->FindScene(id);
    if (!scene || scene->state != runtime::SceneState::Active ||
        scene->entities.size() < entry.entities.size())
      return false;
    std::unordered_set<runtime::Id> alive;
    for (const auto &entity : scene->entities)
      alive.insert(entity.id);
    for (const auto &[source, target] : entry.entities)
      if (!alive.contains(target))
        return false;
  }
  return true;
}
std::optional<Bytes> GameSpriteSession::Checkpoint() const try {
  if (!ValidateBindings())
    return {};
  detail::Writer w;
  w.U32(kCompactCheckpoint);
  w.U64(state_->primary);
  if (!w.Size32(state_->scenes.size()))
    return {};
  for (const auto &[id, entry] : state_->scenes) {
    auto metadata = entry.metadata.EncodeSnapshot(false);
    if (!metadata)
      return {};
    w.U64(id);
    w.Data(*metadata);
    w.U64(entry.tileAnchor);
    w.U64(entry.tiles ? entry.tiles->Revision() : 0);
    auto tiles = entry.tiles ? entry.tiles->Encode() : Bytes{};
    if (entry.tiles && tiles.empty())
      return {};
    w.Data(tiles);
    if (w.bytes.size() > foundation::kCheckpointSectionBytes)
      return {};
  }
  auto pool = pool_.Checkpoint();
  auto bridge = bridge_->Checkpoint();
  if (!pool || !bridge)
    return {};
  w.Data(*pool);
  w.Data(*bridge);
#if defined(NEXORA_HAS_PHYSICS_2D)
  auto physics = state_->physics->Checkpoint();
  if (!physics)
    return {};
  w.Data(*physics);
#else
  w.Data({});
#endif
  if (w.bytes.size() > foundation::kCheckpointSectionBytes)
    return {};
  return std::move(w.bytes);
} catch (...) {
  return {};
}

bool GameSpriteSession::RestoreCheckpoint(const runtime::GameSceneView &view,
                                          std::span<const std::byte> bytes) try {
  if (!Available() || !bridge_->CanStage() || &view.world != world_ ||
      bytes.size() > foundation::kCheckpointSectionBytes)
    return false;
  detail::Reader r(bytes);
  const auto format = r.U32();
  const bool compact = format == kCompactCheckpoint;
  if ((!compact && format != kFullCheckpoint) || r.U64() != view.primary ||
      r.U32() != view.instances.size())
    return false;
  std::map<runtime::Id, State::Entry> scenes;
  for (size_t i = 0; i < view.instances.size(); ++i) {
    auto id = r.U64();
    auto it = std::ranges::find(view.instances, id, &runtime::GameSceneInstance::scene);
    if (it == view.instances.end() || scenes.contains(id))
      return false;
    std::optional<SpriteScene> metadata;
    if (compact) {
      metadata = SpriteScene::LoadSnapshot(*world_, r.Data(), id);
    } else {
      runtime::World temporary(runtime::WorldKind::Play);
      metadata = SpriteScene::Load(temporary, r.Data());
      if (!metadata)
        return false;
      metadata->scene_ = id;
      if (!metadata->RebindForReload(*world_))
        return false;
    }
    if (!metadata)
      return false;
    auto anchor = r.U64(), revision = r.U64();
    auto data = r.Data();
    std::optional<Tilemap> tiles;
    if (!data.empty()) {
      tiles = Tilemap::Decode(data);
      const auto *scene = world_->FindScene(id);
      if (!tiles || !scene || std::ranges::none_of(scene->entities, [&](const auto &entity) {
            return entity.id == anchor;
          }))
        return false;
      tiles->revision_ = revision;
    } else if (anchor || revision)
      return false;
    scenes.emplace(id, State::Entry{std::move(*metadata), it->asset, it->source, it->entities,
                                    std::move(tiles), anchor});
  }
  auto pool = r.Data(), bridge = r.Data(), physics = r.Data();
  if (!r.Done() || !scenes.contains(view.primary) || !pool_.RestoreCheckpoint(pool, compact))
    return false;
  // Preserve addresses borrowed by the loaded native module.
  state_->scenes.swap(scenes);
  state_->primary = view.primary;
  ++revision_;
  if (!bridge_->RestoreCheckpoint(bridge))
    return false;
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (!state_->physics->RestoreCheckpoint(physics))
    return false;
#else
  if (!physics.empty())
    return false;
#endif
  return ValidateBindings();
} catch (...) {
  return false;
}

bool GameSpriteSession::ValidateBindings() const noexcept {
  return Available() && bridge_->CanStage() && !BindingError(*assets_);
}
std::optional<std::vector<AssetId>> GameSpriteSession::LiveAssetRoots() const {
  if (!Available() || !bridge_->CanStage())
    return {};
  std::unordered_set<AssetId, runtime::AssetUuidHash> seen;
  const auto add = [&](const Sprite &sprite) { seen.insert(sprite.source.value_or(sprite.atlas)); };
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    if (entry.tiles)
      seen.insert(entry.tiles->atlas);
    for (const auto &[entity, mask] : entry.metadata.masks_) {
      static_cast<void>(entity);
      seen.insert(mask.source);
    }
    for (const auto &[entity, graph] : entry.metadata.animators_) {
      static_cast<void>(entity);
      for (const auto clip : AnimationGraphClips(*graph))
        seen.insert(clip);
    }
    for (const auto &[entity, sprite] : entry.metadata.sprites_)
      if (!bridge_->HasPlayback(entity))
        add(sprite);
  }
  for (const auto &slot : pool_.slots_)
    if (slot.live)
      add(slot.value.sprite);
  for (auto id : bridge_->PlaybackRoots())
    seen.insert(id);
  std::vector<AssetId> result(seen.begin(), seen.end());
  std::ranges::sort(
      result, [](auto a, auto b) { return a.high != b.high ? a.high < b.high : a.low < b.low; });
  return result;
}
runtime::Id GameSpriteSession::Primary() const noexcept { return state_->primary; }
std::vector<const SpriteScene *> GameSpriteSession::SpriteScenes() const {
  if (!Available())
    return {};
  std::vector<const SpriteScene *> scenes;
  scenes.reserve(state_->scenes.size());
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    scenes.push_back(&entry.metadata);
  }
  return scenes;
}
std::size_t GameSpriteSession::SortingGroupCount() const noexcept {
  if (!Owner())
    return 0;
  std::size_t count{};
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    count += entry.metadata.SortingGroups().size();
  }
  return count;
}

GameSpriteSession::GameSpriteSession(const GameSpriteSession &source, runtime::World &world,
                                     ReloadCopy)
    : world_(&world), assets_(source.assets_), pool_(source.pool_, InstancePool::ReloadCopy{}),
      state_(std::make_unique<State>()), revision_(source.revision_) {
  state_->primary = source.state_->primary;
  for (const auto &[id, entry] : source.state_->scenes) {
    auto metadata = entry.metadata.ForkForReload(world);
    if (!metadata)
      throw std::invalid_argument("Main game Sprite reload scene membership changed.");
    state_->scenes.emplace(id, State::Entry{std::move(*metadata), entry.asset, entry.source,
                                            entry.entities, entry.tiles, entry.tileAnchor});
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  state_->physics = source.state_->physics->Fork(world, &pool_);
  if (!state_->physics)
    throw std::invalid_argument("Main game Physics2D reload branch is unavailable.");
#endif
  bridge_ = std::make_unique<GameplayBridge>(world, *this, assets_->ClipLookup(), &pool_);
  source.bridge_->CopyStagedState(*bridge_);
}
std::unique_ptr<GameSpriteSession> GameSpriteSession::ForkForReload(runtime::World &world) const {
  if (!Available() || !bridge_->CanStage() || &world == world_ ||
      world.Kind() != runtime::WorldKind::Play)
    return {};
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    if ((entry.tileAnchor && !world.FindEntity(entry.tileAnchor)) ||
        !entry.metadata.CanRebindForReload(world))
      return {};
  }
  return std::unique_ptr<GameSpriteSession>(new GameSpriteSession(*this, world, ReloadCopy{}));
}
bool GameSpriteSession::RebindForReload(runtime::World &world) noexcept {
  if (!Available() || !bridge_->CanStage() || world.Kind() != runtime::WorldKind::Play)
    return false;
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    if ((entry.tileAnchor && !world.FindEntity(entry.tileAnchor)) ||
        !entry.metadata.CanRebindForReload(world))
      return false;
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (!state_->physics->Rebind(world, &pool_))
    return false;
#endif
  // All potentially failing admission precedes these nonallocating owner-thread writes.
  for (auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    entry.metadata.world_ = &world;
  }
  world_ = &world;
  bridge_->RebindGameWorld(world);
  return true;
}

std::unique_ptr<GameSpriteSession::Prepared>
GameSpriteSession::Prepare(const runtime::GameSceneView &view, std::string *error) {
  if (error)
    error->clear();
  const auto reject = [&](const char *text) -> std::unique_ptr<Prepared> {
    if (error)
      *error = text;
    return {};
  };
  if (!Available() || revision_ == std::numeric_limits<std::uint64_t>::max())
    return reject("Main game Sprite preparation requires the idle owner thread.");
  if (view.world.Kind() != runtime::WorldKind::Play || view.instances.empty() ||
      view.instances.size() > runtime::kMaximumGameScenes)
    return reject("Main game Sprite scene scope is invalid.");
  auto next = std::make_unique<State>();
  next->primary = view.primary;
  std::unordered_set<runtime::Id> mapped;
  for (const auto &instance : view.instances) {
    const auto *scene = view.world.FindScene(instance.scene);
    if (!scene || scene->state != runtime::SceneState::Active || !instance.source ||
        instance.asset == runtime::AssetUuid{} || next->scenes.contains(instance.scene))
      return reject("Main game Sprite instance ownership is invalid.");
    const auto *source = instance.source->WorldView().FindScene(instance.source->SceneId());
    if (!source || instance.entities.size() != source->entities.size())
      return reject("Main game Sprite entity mapping is incomplete.");
    if (instance.entities.size() > runtime::kCookedSceneMaximumEntities - mapped.size())
      return reject("Main game Sprite mapping budget exceeded.");
    const auto retained = state_->scenes.find(instance.scene);
    if (retained != state_->scenes.end() &&
        (retained->second.asset != instance.asset || retained->second.source != instance.source ||
         retained->second.entities != instance.entities))
      return reject("A retained main game Sprite instance changed identity.");
    std::unordered_set<runtime::Id> alive;
    for (const auto &entity : scene->entities)
      alive.insert(entity.id);
    for (const auto &entity : source->entities) {
      const auto found = instance.entities.find(entity.id);
      if (found == instance.entities.end() || !found->second ||
          !mapped.insert(found->second).second ||
          (retained == state_->scenes.end() && !alive.contains(found->second)))
        return reject("Main game Sprite remapped entity is invalid.");
    }
    State::Entry entry{SpriteScene(*world_, instance.scene, SpriteScene::PreparedMetadata{}),
                       instance.asset, instance.source, instance.entities};
    if (retained != state_->scenes.end()) {
      entry.metadata.sprites_ = retained->second.metadata.sprites_;
      entry.metadata.colliders_ = retained->second.metadata.colliders_;
      entry.metadata.groups_ = retained->second.metadata.groups_;
      entry.metadata.masks_ = retained->second.metadata.masks_;
      std::erase_if(entry.metadata.masks_,
                    [&](const auto &value) { return !alive.contains(value.first); });
      entry.metadata.animators_ = retained->second.metadata.animators_;
      std::erase_if(entry.metadata.animators_,
                    [&](const auto &entry) { return !alive.contains(entry.first); });
#if defined(NEXORA_HAS_PHYSICS_2D)
      entry.metadata.bodies_ = retained->second.metadata.bodies_;
      std::erase_if(entry.metadata.bodies_,
                    [&](const auto &value) { return !alive.contains(value.first); });
#endif
      if (alive.contains(retained->second.tileAnchor)) {
        entry.tiles = retained->second.tiles;
        entry.tileAnchor = retained->second.tileAnchor;
      }
      std::erase_if(entry.metadata.groups_,
                    [&](const auto &v) { return !alive.contains(v.first); });
      std::erase_if(entry.metadata.sprites_,
                    [&](const auto &v) { return !alive.contains(v.first); });
      std::erase_if(entry.metadata.colliders_,
                    [&](const auto &v) { return !alive.contains(v.first); });
      for (auto &[id, sprite] : entry.metadata.sprites_) {
        static_cast<void>(id);
        if (sprite.render.sortingGroup &&
            !entry.metadata.groups_.contains(sprite.render.sortingGroup))
          sprite.render.sortingGroup = 0;
      }
    } else {
      for (const auto &record : instance.source->SceneData().opaque) {
        if (record.type != runtime::kGameSpriteSourceReferenceType &&
            record.type_name != runtime::kGameSpriteSourceReferenceName)
          continue;
        const auto id =
            runtime::ReadGameSpriteSourceReference(record.type, record.type_name, record.data);
        const auto entity = instance.entities.find(record.entity);
        if (!id || !assets_->Source(*id) || entity == instance.entities.end())
          return reject("Main game Sprite source binding is unresolved.");
        Sprite sprite;
        sprite.source = *id;
        if (!entry.metadata.sprites_.emplace(entity->second, sprite).second)
          return reject("Main game Sprite source binding is duplicated.");
      }
      for (const auto &record : instance.source->SceneData().opaque) {
        const auto entity = instance.entities.find(record.entity);
        if (record.type == runtime::kGameSpriteMaskType ||
            record.type_name == runtime::kGameSpriteMaskName) {
          const auto settings = DecodeMaskComponent(record.type, record.type_name, record.data);
          if (!settings || !assets_->Source(settings->source) ||
              entity == instance.entities.end() || entry.metadata.masks_.size() >= 4096 ||
              !entry.metadata.masks_.emplace(entity->second, *settings).second)
            return reject("Main game Sprite mask is invalid or unresolved.");
        }
        if (record.type == runtime::kGameMaskReceiverType ||
            record.type_name == runtime::kGameMaskReceiverName) {
          auto receiver = DecodeMaskReceiverComponent(record.type, record.type_name, record.data);
          if (!receiver || entity == instance.entities.end() ||
              !entry.metadata.Find(entity->second))
            return reject("Main game mask receiver requires a Sprite component.");
          if (receiver->root) {
            const auto root = instance.entities.find(receiver->root);
            if (root == instance.entities.end())
              return reject("Main game Sprite mask root is unresolved.");
            receiver->root = root->second;
          }
          entry.metadata.sprites_.at(entity->second).mask = *receiver;
        }
        if (record.type == runtime::kGameAnimator2DType ||
            record.type_name == runtime::kGameAnimator2DName) {
          auto graph = DecodeAnimatorComponent(record.type, record.type_name, record.data,
                                               assets_->ClipLookup());
          if (!graph || entity == instance.entities.end() || !entry.metadata.Find(entity->second) ||
              entry.metadata.animators_.size() >= 4096 ||
              !entry.metadata.animators_
                   .emplace(entity->second,
                            std::make_shared<const AnimationGraph>(std::move(*graph)))
                   .second)
            return reject("Main game Animator2D component is invalid or unresolved.");
          const auto &boundGraph = *entry.metadata.animators_.at(entity->second);
          const auto start =
              std::ranges::find(boundGraph.states, boundGraph.entry, &AnimationState::id);
          auto &sprite = entry.metadata.sprites_.at(entity->second);
          sprite.source = start->clip.frames.front().source;
          if (!sprite.source) {
            sprite.atlas = start->clip.atlas;
            sprite.region = start->clip.frames.front().region;
          }
          if (!ValidateSprite(sprite))
            return reject(
                "Main game Animator2D entry frame is incompatible with Sprite draw settings.");
        }
        if (record.type == runtime::kGameBody2DType ||
            record.type_name == runtime::kGameBody2DName) {
#if defined(NEXORA_HAS_PHYSICS_2D)
          auto body = physics2d::DecodeBody(record.data);
          if (!runtime::IsGameBody2DComponent(record.type, record.type_name, record.data) ||
              !body || entity == instance.entities.end() || entry.metadata.bodies_.size() >= 4096 ||
              !entry.metadata.bodies_.emplace(entity->second, std::move(*body)).second)
            return reject("Main game Body2D component is invalid or duplicated.");
#else
          return reject("Main game Body2D requires the Physics2D feature.");
#endif
        }
        if (record.type == runtime::kGameTilemapType ||
            record.type_name == runtime::kGameTilemapName) {
          const auto atlas =
              runtime::ReadGameTilemapReference(record.type, record.type_name, record.data);
          auto tiles = Tilemap::Decode(record.data);
          if (!atlas || !tiles || entry.tiles || entity == instance.entities.end())
            return reject("Main game Tilemap component is invalid or duplicated.");
          const auto texture = assets_->ResolveAtlas(*atlas);
          if (!texture)
            return reject("Main game Tilemap Atlas is unresolved.");
          for (const auto &[key, tile] : tiles->Tiles()) {
            static_cast<void>(key);
            if (!texture->Find(tile.region))
              return reject("Main game Tilemap region is unresolved.");
          }
          entry.tiles = std::move(*tiles);
          entry.tileAnchor = entity->second;
        }

        if (record.type == runtime::kGameSortingGroupType ||
            record.type_name == runtime::kGameSortingGroupName) {
          const auto group =
              runtime::ReadGameSortingGroup(record.type, record.type_name, record.data);
          if (!group || entity == instance.entities.end() ||
              !entry.metadata.groups_
                   .emplace(entity->second,
                            SortingGroupSettings{group->layer, group->order, group->sort_y})
                   .second)
            return reject("Main game SortingGroup component is invalid or duplicated.");
        }
        if (record.type == runtime::kGameSpriteRenderType ||
            record.type_name == runtime::kGameSpriteRenderName) {
          const auto render =
              runtime::ReadGameSpriteRender(record.type, record.type_name, record.data);
          if (!render || entity == instance.entities.end())
            return reject("Main game Sprite render component is invalid.");
          const auto sprite = entry.metadata.sprites_.find(entity->second);
          const auto group = instance.entities.find(render->group);
          if (sprite == entry.metadata.sprites_.end() ||
              (render->group && group == instance.entities.end()))
            return reject("Main game Sprite render component has an unresolved owner or group.");
          sprite->second.render = {static_cast<SpriteDrawMode>(render->mode),
                                   {render->width, render->height},
                                   render->group ? group->second : 0};
          if (!ValidateSprite(sprite->second))
            return reject("Main game Sprite draw settings require a valid source.");
        }
      }
    }
    if (!detail::CollectSceneMasks(view.world, instance.scene, entry.metadata.sprites_,
                                   entry.metadata.masks_))
      return reject("Main game Sprite mask scope or membership is invalid.");
    if (!entry.metadata.CollectSorting(view.world))
      return reject("Main game SortingGroup hierarchy or membership is invalid.");
    next->scenes.emplace(instance.scene, std::move(entry));
  }
  std::size_t maskCount{};
  for (const auto &[id, entry] : next->scenes) {
    static_cast<void>(id);
    maskCount += entry.metadata.masks_.size();
  }
  if (maskCount > 4096)
    return reject("Main game Sprite mask budget exceeded.");
  if (!next->scenes.contains(next->primary))
    return reject("Main game Sprite primary scene is missing.");
#if defined(NEXORA_HAS_PHYSICS_2D)
  next->physics = state_->physics->Fork(*world_, &pool_);
  std::vector<PhysicsSceneView> physicsScenes;
  physicsScenes.reserve(next->scenes.size());
  for (const auto &[id, entry] : next->scenes) {
    static_cast<void>(id);
    physicsScenes.push_back(
        {&entry.metadata, entry.tiles ? &*entry.tiles : nullptr, entry.tileAnchor});
  }
  if (!next->physics || !next->physics->Synchronize(view.world, physicsScenes, error))
    return {};
#endif

  auto prepared = std::unique_ptr<Prepared>(
      new Prepared(*this, std::move(next), reinterpret_cast<std::uintptr_t>(&view.world)));
  preparing_ = true;
  return prepared;
}

GameSpriteSession::Prepared::Prepared(GameSpriteSession &owner, std::unique_ptr<State> state,
                                      std::uintptr_t world_token)
    : owner_(owner), state_(std::move(state)), world_token_(world_token) {
  std::unordered_set<runtime::Id> retained, retainedMasks, previous, previousMasks;
  const auto collect = [](const State &state, auto &groups, auto &masks) {
    for (const auto &[id, entry] : state.scenes) {
      static_cast<void>(id);
      for (const auto &[anchor, settings] : entry.metadata.groups_) {
        static_cast<void>(settings);
        groups.insert(anchor);
      }
      for (const auto &[anchor, settings] : entry.metadata.masks_) {
        static_cast<void>(settings);
        masks.insert(anchor);
      }
    }
  };
  collect(*state_, retained, retainedMasks);
  collect(*owner_.state_, previous, previousMasks);
  for (auto &slot : owner_.pool_.slots_)
    if (slot.live) {
      const auto group = slot.value.sprite.render.sortingGroup;
      if (group && previous.contains(group) && !retained.contains(group))
        detached_.push_back(&slot.value);
      const auto mask = slot.value.sprite.mask.root;
      if (mask && previousMasks.contains(mask) && !retainedMasks.contains(mask))
        detachedMasks_.push_back(&slot.value);
    }
}
GameSpriteSession::Prepared::~Prepared() {
  if (!committed_ && owner_.Owner())
    owner_.preparing_ = false;
}
std::optional<SpriteFrame> GameSpriteSession::Prepared::Extract(const runtime::World &world,
                                                                std::uint32_t width,
                                                                std::uint32_t height) {
  if (committed_ || !owner_.Owner() || reinterpret_cast<std::uintptr_t>(&world) != world_token_)
    return {};
  auto camera = owner_.bridge_->RenderCamera(width, height);
  if (state_->primary != owner_.Primary())
    camera = {{}, 20, 0, width, height};
  return owner_.ExtractState(*state_, world, camera, *owner_.assets_);
}
void GameSpriteSession::Prepared::Commit() noexcept {
  if (committed_ || !owner_.Owner())
    return;
  owner_.state_.swap(state_);
  for (auto *instance : detached_)
    instance->sprite.render.sortingGroup = 0;
  for (auto *instance : detachedMasks_)
    instance->sprite.mask.root = 0;
  ++owner_.revision_;
  owner_.preparing_ = false;
  committed_ = true;
}

std::unique_ptr<GameSpriteSession::PreparedSources>
GameSpriteSession::PrepareSources(std::span<const runtime::RuntimeBlob> blobs, std::string *error) {
  if (error)
    error->clear();
  const auto reject = [&](const char *message) -> std::unique_ptr<PreparedSources> {
    if (error)
      *error = message;
    return {};
  };
  if (!Available() || !bridge_->CanStage() ||
      revision_ == std::numeric_limits<std::uint64_t>::max())
    return reject("Sprite source reimport requires the idle owner thread.");
  auto next = assets_->ReimportSources(blobs, error);
  if (!next)
    return {};
  std::unordered_map<runtime::Id, Sprite> sprites;
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    for (const auto &[entity, sprite] : entry.metadata.sprites_) {
      if (sprites.size() == 100000)
        return reject("Sprite reimport exceeds the 100000 live Sprite budget.");
      sprites.emplace(entity, sprite);
    }
  }
  auto playback = bridge_->StageAssets(*next, sprites, error);
  if (!playback)
    return {};
  if (const auto *message = BindingError(*next, &sprites, playback.get()))
    return reject(message);
  auto result = std::unique_ptr<PreparedSources>(
      new PreparedSources(*this, std::make_shared<const GameSpriteAssets>(std::move(*next)),
                          std::move(sprites), std::move(playback)));
  preparing_ = true;
  return result;
}
GameSpriteSession::PreparedSources::PreparedSources(
    GameSpriteSession &owner, std::shared_ptr<const GameSpriteAssets> assets,
    std::unordered_map<runtime::Id, Sprite> sprites,
    std::shared_ptr<GameplayBridge::AssetUpdate> playback)
    : owner_(owner), assets_(std::move(assets)), sprites_(std::move(sprites)),
      playback_(std::move(playback)) {
  writes_.reserve(sprites_.size());
  for (auto &[id, entry] : owner_.state_->scenes) {
    static_cast<void>(id);
    for (auto &[entity, sprite] : entry.metadata.sprites_)
      writes_.emplace_back(&sprite, &sprites_.at(entity));
  }
}
GameSpriteSession::PreparedSources::~PreparedSources() {
  if (!committed_ && owner_.Owner())
    owner_.preparing_ = false;
}
std::optional<SpriteFrame> GameSpriteSession::PreparedSources::Extract(std::uint32_t width,
                                                                       std::uint32_t height) {
  if (committed_ || !owner_.Owner() || !width || !height)
    return {};
  return owner_.ExtractState(*owner_.state_, *owner_.world_,
                             owner_.bridge_->RenderCamera(width, height), *assets_, &sprites_,
                             playback_.get());
}
void GameSpriteSession::PreparedSources::Commit() noexcept {
  if (committed_ || !owner_.Owner())
    return;
  owner_.assets_.swap(assets_);
  for (const auto &[destination, source] : writes_)
    *destination = *source;
  owner_.bridge_->CommitAssets(*playback_);
  ++owner_.revision_;
  owner_.preparing_ = false;
  committed_ = true;
}

SpriteScene *GameSpriteSession::FindEntity(runtime::Id id) noexcept {
  if (!Owner())
    return nullptr;
  for (auto &[scene_id, entry] : state_->scenes) {
    const auto *scene = world_->FindScene(scene_id);
    if (scene && scene->state == runtime::SceneState::Active &&
        std::ranges::any_of(scene->entities, [id](const auto &entity) { return entity.id == id; }))
      return &entry.metadata;
  }
  return nullptr;
}
void GameSpriteSession::ForgetEntity(runtime::Id id) {
  if (!Available())
    throw std::logic_error("Main game Sprite teardown requires the idle owner thread.");
#if defined(NEXORA_HAS_PHYSICS_2D)
  state_->physics->ForgetEntity(id);
#endif
  bool grouped{}, masked{};
  for (auto &[scene, entry] : state_->scenes) {
    static_cast<void>(scene);
    grouped = grouped || entry.metadata.groups_.contains(id);
    masked = masked || entry.metadata.masks_.contains(id);
    entry.metadata.ForgetEntity(id);
    if (entry.tileAnchor == id) {
      entry.tiles.reset();
      entry.tileAnchor = 0;
    }
  }
  if (grouped || masked)
    for (auto &slot : pool_.slots_)
      if (slot.live) {
        if (grouped && slot.value.sprite.render.sortingGroup == id)
          slot.value.sprite.render.sortingGroup = 0;
        if (masked && slot.value.sprite.mask.root == id)
          slot.value.sprite.mask.root = 0;
      }
}
bool GameSpriteSession::Reconcile() {
  if (!Available())
    return false;
  std::set<runtime::Id> removed;
  for (const auto &[id, entry] : state_->scenes) {
    const auto *scene = world_->FindScene(id);
    if (!scene || scene->state != runtime::SceneState::Active)
      return false;
    std::unordered_set<runtime::Id> alive;
    for (const auto &entity : scene->entities)
      alive.insert(entity.id);
    for (const auto &[entity, value] : entry.metadata.sprites_)
      if (!alive.contains(entity))
        removed.insert(entity);
    for (const auto &[entity, value] : entry.metadata.colliders_)
      if (!alive.contains(entity))
        removed.insert(entity);
    if (entry.tileAnchor && !alive.contains(entry.tileAnchor))
      removed.insert(entry.tileAnchor);
#if defined(NEXORA_HAS_PHYSICS_2D)
    for (const auto &[entity, value] : entry.metadata.bodies_)
      if (!alive.contains(entity))
        removed.insert(entity);
#endif
    for (const auto &[entity, value] : entry.metadata.groups_)
      if (!alive.contains(entity))
        removed.insert(entity);
    for (const auto &[entity, value] : entry.metadata.masks_)
      if (!alive.contains(entity))
        removed.insert(entity);
  }
  for (const auto id : removed)
    bridge_->ForgetEntity(id);
  return true;
}

#if defined(NEXORA_HAS_PHYSICS_2D)
PhysicsSession *GameSpriteSession::Physics() noexcept {
  return Available() ? state_->physics.get() : nullptr;
}
std::vector<PhysicsSceneView> GameSpriteSession::PhysicsScenes() const {
  std::vector<PhysicsSceneView> views;
  if (!Available())
    return views;
  views.reserve(state_->scenes.size());
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    views.push_back({&entry.metadata, entry.tiles ? &*entry.tiles : nullptr, entry.tileAnchor});
  }
  return views;
}
bool GameSpriteSession::AdvancePhysics(double seconds, std::string *error) {
  if (!Available() || !bridge_->CanStage() || !Reconcile()) {
    if (error)
      *error = "Main game Physics2D advancement requires the idle owner thread.";
    return false;
  }
  std::vector<PhysicsSceneView> views;
  views.reserve(state_->scenes.size());
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    views.push_back({&entry.metadata, entry.tiles ? &*entry.tiles : nullptr, entry.tileAnchor});
  }
  return state_->physics->Advance(seconds, views, error);
}
#endif
Tilemap *GameSpriteSession::PrimaryTiles() noexcept {
  if (!Owner())
    return nullptr;
  const auto found = state_->scenes.find(state_->primary);
  return found != state_->scenes.end() && found->second.tiles ? &*found->second.tiles : nullptr;
}
std::optional<std::vector<Shape>> GameSpriteSession::TileCollisionShapes() const {
  if (!Available())
    return {};
  const auto found = state_->scenes.find(state_->primary);
  if (found == state_->scenes.end() || !found->second.tiles)
    return {};
  const auto poses = world_->SceneWorldPoses(state_->primary);
  if (!poses)
    return {};
  for (const auto &pose : *poses)
    if (pose.id == found->second.tileAnchor)
      return found->second.tiles->CollisionShapes(pose.matrix);
  return {};
}
std::optional<std::vector<Shape>> GameSpriteSession::CollisionShapes() const {
  if (!Available())
    return {};
  std::vector<Shape> result;
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    const auto values = entry.metadata.CollisionShapes();
    if (!values || values->size() > 100000 - result.size())
      return {};
    result.insert(result.end(), values->begin(), values->end());
  }
  return result;
}
std::optional<SpriteFrame>
GameSpriteSession::ExtractState(const State &state, const runtime::World &world, Camera camera,
                                const GameSpriteAssets &assets,
                                const std::unordered_map<runtime::Id, Sprite> *sprites,
                                const GameplayBridge::AssetUpdate *playback) {
  std::vector<SpriteInstance> instances;
  std::vector<SpriteIdentity> identities;
  std::vector<const SpriteScene *> maskScenes;
  std::vector<SortingGroup> groups;
  std::vector<SortingGroupMember> members;
  std::unordered_map<runtime::Id, runtime::Id> membership;
  std::unordered_set<runtime::Id> currentGroups, previousGroups, currentMasks, previousMasks;
  for (const auto &[id, entry] : state_->scenes) {
    static_cast<void>(id);
    for (const auto &[anchor, settings] : entry.metadata.groups_) {
      static_cast<void>(settings);
      previousGroups.insert(anchor);
    }
    for (const auto &[anchor, settings] : entry.metadata.masks_) {
      static_cast<void>(settings);
      previousMasks.insert(anchor);
    }
  }
  for (const auto &[id, entry] : state.scenes) {
    maskScenes.push_back(&entry.metadata);
    for (const auto &[anchor, settings] : entry.metadata.masks_) {
      static_cast<void>(settings);
      currentMasks.insert(anchor);
    }
    if (!entry.metadata.groups_.empty()) {
      auto sorting = entry.metadata.CollectSorting(world);
      if (!sorting || sorting->groups.size() > 4096 - groups.size())
        return {};
      for (const auto &group : sorting->groups) {
        currentGroups.insert(group.id);
        groups.push_back(group);
      }
      for (const auto &member : sorting->members)
        membership.emplace(member.instance, member.group);
    }
    const auto poses = world.SceneWorldPoses(id);
    if (!poses)
      return {};
    for (const auto &pose : *poses)
      if (const auto *sprite = entry.metadata.Find(pose.id)) {
        if (instances.size() == 100000)
          return {};
        const auto staged = sprites ? sprites->find(pose.id)
                                    : std::unordered_map<runtime::Id, Sprite>::const_iterator{};
        instances.push_back(
            {pose.id, sprites && staged != sprites->end() ? staged->second : *sprite, pose.matrix});
      }
  }
  std::ranges::sort(instances, {}, &SpriteInstance::id);
  // Render-local identities preserve entity ordering then stable pool slot order, without
  // reserving any part of Runtime's full uint64 World identity space for pooled values.
  std::uint64_t identity{};
  for (auto &value : instances) {
    const auto group = membership.find(value.id);
    if (group != membership.end())
      members.push_back({identity + 1, group->second});
    identities.push_back({value.id, identity + 1});
    value.id = ++identity;
  }
  bool overflow{};
  pool_.ForEach([&](const Instance &value) {
    if (instances.size() == 100000) {
      overflow = true;
      return;
    }
    auto sprite = playback ? *bridge_->StagedPoolSprite(*playback, &value.sprite) : value.sprite;
    if (sprite.render.sortingGroup && !currentGroups.contains(sprite.render.sortingGroup) &&
        &state != state_.get() && previousGroups.contains(sprite.render.sortingGroup))
      sprite.render.sortingGroup = 0;
    if (sprite.mask.root && !currentMasks.contains(sprite.mask.root) && &state != state_.get() &&
        previousMasks.contains(sprite.mask.root))
      sprite.mask.root = 0;
    instances.push_back({++identity, sprite, runtime::ToMatrix(value.transform)});
  });
  for (const auto &[sceneId, entry] : state.scenes) {
    if (!entry.tiles)
      continue;
    const auto poses = world.SceneWorldPoses(sceneId);
    if (!poses)
      return {};
    const auto anchor = std::ranges::find(*poses, entry.tileAnchor, &runtime::SceneWorldPose::id);
    if (anchor == poses->end())
      return {};
    const auto tiles = entry.tiles->Collect(camera, anchor->matrix);
    if (!tiles || tiles->instances.size() > 100000 - instances.size())
      return {};
    auto group = entry.tileAnchor;
    while (group && !entry.metadata.FindSortingGroup(group)) {
      const auto *entity = world.FindEntity(group);
      if (!entity)
        return {};
      group = entity->parent;
    }
    for (auto value : tiles->instances) {
      value.id = ++identity;
      value.sprite.render.sortingGroup = group;
      instances.push_back(std::move(value));
    }
  }
  if (overflow)
    return {};
  const auto masks = CollectFrameMasks(maskScenes, world, identities, instances);
  return masks ? assets.Extract(instances, camera, {groups, members}, masks->View()) : std::nullopt;
}
std::optional<SpriteFrame> GameSpriteSession::Extract(std::uint32_t width, std::uint32_t height) {
  if (!Available())
    return {};
  return ExtractState(*state_, *world_, bridge_->RenderCamera(width, height), *assets_);
}
} // namespace nexora::twod
