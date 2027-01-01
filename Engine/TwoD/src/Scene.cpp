#include "Nexora/TwoD/Scene.h"
#include "MaskPlan.h"
#include "MeshFxOrdering.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Nexora/TwoD/Lifecycle.h"
#include "RenderState.h"
#include "Sorting.h"
#include "SpriteGeometry.h"
#include "Wire.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
namespace nexora::twod {
namespace {
constexpr std::uint32_t kSceneMagic = 0x5332444e;
constexpr std::uint32_t kMetadataMagic = 0x4d32444e;
void WriteSprite(detail::Writer &w, const Sprite &s) {
  w.Id(s.atlas);
  w.U32(s.region);
  w.Float(s.size.x);
  w.Float(s.size.y);
  w.Float(s.pivot.x);
  w.Float(s.pivot.y);
  for (const float c : s.color)
    w.Float(c);
  w.U32(std::bit_cast<std::uint32_t>(s.layer));
  w.U32(std::bit_cast<std::uint32_t>(s.order));
  w.U32((s.flipX ? 1U : 0U) | (s.flipY ? 2U : 0U) | (s.sortY ? 4U : 0U) | (s.visible ? 8U : 0U));
}
std::optional<Sprite> ReadSprite(detail::Reader &r, bool sources, bool advanced, bool masked) {
  Sprite s;
  s.atlas = r.Id();
  s.region = r.U32();
  s.size = {r.Float(), r.Float()};
  s.pivot = {r.Float(), r.Float()};
  for (float &c : s.color)
    c = r.Float();
  s.layer = std::bit_cast<std::int32_t>(r.U32());
  s.order = std::bit_cast<std::int32_t>(r.U32());
  const auto flags = r.U32();
  if (flags > 15)
    return std::nullopt;
  s.flipX = (flags & 1) != 0;
  s.flipY = (flags & 2) != 0;
  s.sortY = (flags & 4) != 0;
  s.visible = (flags & 8) != 0;
  if (sources) {
    const auto present = r.U32();
    if (present > 1)
      return std::nullopt;
    if (present)
      s.source = r.Id();
  }
  if (advanced) {
    const auto mode = r.U32();
    if (mode > 2)
      return {};
    s.render.mode = static_cast<SpriteDrawMode>(mode);
    s.render.size = {r.Float(), r.Float()};
    s.render.sortingGroup = r.U64();
  }
  if (masked) {
    s.mask.interaction = static_cast<SpriteMaskInteraction>(r.U32());
    s.mask.root = r.U64();
  }
  return r.Valid() && ValidateSprite(s) ? std::optional(s) : std::nullopt;
}
void WriteCollider(detail::Writer &w, const Collider &c) {
  w.U32(static_cast<std::uint32_t>(c.kind));
  w.Float(c.offset.x);
  w.Float(c.offset.y);
  w.Float(c.halfExtent.x);
  w.Float(c.halfExtent.y);
  w.Float(c.radius);
  w.U32(c.group);
  w.U32(c.mask);
}
std::optional<Collider> ReadCollider(detail::Reader &r) {
  Collider c;
  const auto kind = r.U32();
  if (kind > 1)
    return std::nullopt;
  c.kind = static_cast<ShapeKind>(kind);
  c.offset = {r.Float(), r.Float()};
  c.halfExtent = {r.Float(), r.Float()};
  c.radius = r.Float();
  c.group = r.U32();
  c.mask = r.U32();
  return r.Valid() && ValidateCollider(c) ? std::optional(c) : std::nullopt;
}
struct DecodedScene {
  std::string world;
  std::map<runtime::Id, Sprite> sprites;
  std::map<runtime::Id, Collider> colliders;
  std::map<runtime::Id, SortingGroupSettings> groups;
  std::map<runtime::Id, SpriteMaskSettings> masks;
  std::map<runtime::Id, std::shared_ptr<const AnimationGraph>> animators;
#if defined(NEXORA_HAS_PHYSICS_2D)
  std::map<runtime::Id, physics2d::BodyDef> bodies;
#endif
};
std::optional<DecodedScene> DecodeScene(std::span<const std::byte> data,
                                        const runtime::World *restored = nullptr,
                                        runtime::Id sceneId = 0) {
  detail::Reader r(data);
  if (r.U32() != (restored ? kMetadataMagic : kSceneMagic))
    return std::nullopt;
  const auto version = r.U32();
  if (version != 2 && version != 3 && version != 4 && version != 5 && version != 6 && version != 7)
    return std::nullopt;
  DecodedScene scene;
  if (!restored)
    scene.world = r.Text(16 * 1024 * 1024);
  const auto count = r.U32();
  if (!r.Valid() || count > 100000)
    return std::nullopt;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto id = r.U64();
    auto sprite = ReadSprite(r, version >= 3, version >= 4, version >= 7);
    if (!id || !sprite || !scene.sprites.emplace(id, *sprite).second)
      return std::nullopt;
  }
  const auto colliderCount = r.U32();
  if (!r.Valid() || colliderCount > 100000)
    return std::nullopt;
  for (std::uint32_t i = 0; i < colliderCount; ++i) {
    const auto id = r.U64();
    auto collider = ReadCollider(r);
    if (!id || !collider || !scene.colliders.emplace(id, *collider).second)
      return std::nullopt;
  }
  if (version >= 4) {
    const auto groupCount = r.U32();
    if (!r.Valid() || groupCount > 4096)
      return {};
    for (std::uint32_t i = 0; i < groupCount; ++i) {
      const auto entity = r.U64();
      SortingGroupSettings group;
      group.layer = std::bit_cast<std::int32_t>(r.U32());
      group.order = std::bit_cast<std::int32_t>(r.U32());
      const auto flags = r.U32();
      group.sortY = flags != 0;
      if (!entity || flags > 1 || !scene.groups.emplace(entity, group).second)
        return {};
    }
  }
  if (version >= 5) {
    const auto countBodies = r.U32();
    if (!r.Valid() || countBodies > 4096)
      return {};
#if defined(NEXORA_HAS_PHYSICS_2D)
    for (std::uint32_t i = 0; i < countBodies; ++i) {
      const auto entity = r.U64();
      auto body = physics2d::DecodeBody(r.Data(65536));
      if (!entity || !body || !scene.bodies.emplace(entity, std::move(*body)).second)
        return {};
    }
#else
    if (countBodies)
      return {};
#endif
  }
  if (version >= 6) {
    const auto countAnimators = r.U32();
    if (!r.Valid() || countAnimators > 4096)
      return {};
    for (std::uint32_t i = 0; i < countAnimators; ++i) {
      const auto entity = r.U64();
      auto graph = DecodeAnimationGraph(r.Data(8 * 1024 * 1024));
      if (!entity || !scene.sprites.contains(entity) || !graph ||
          !scene.animators
               .emplace(entity, std::make_shared<const AnimationGraph>(std::move(*graph)))
               .second)
        return {};
    }
  }
  if (version >= 7) {
    const auto countMasks = r.U32();
    if (!r.Valid() || countMasks > 4096)
      return {};
    for (std::uint32_t i = 0; i < countMasks; ++i) {
      const auto entity = r.U64();
      SpriteMaskSettings settings;
      settings.source = r.Id();
      settings.cutoff = r.Float();
      settings.opacity = r.Float();
      const auto flags = r.U32();
      settings.soft = (flags & 1) != 0;
      settings.exclude = (flags & 2) != 0;
      settings.enabled = (flags & 4) != 0;
      settings.flipX = (flags & 8) != 0;
      settings.flipY = (flags & 16) != 0;
      if (!entity || flags > 31 || !ValidateSpriteMaskSettings(settings) ||
          !scene.masks.emplace(entity, settings).second)
        return {};
    }
  }
  if (!r.Done())
    return std::nullopt;
  std::optional<runtime::World> staging;
  if (!restored) {
    staging.emplace();
    const auto id = staging->LoadSceneSnapshot(scene.world);
    if (!id)
      return {};
    restored = &*staging;
    sceneId = *id;
  }
  const auto *loaded = restored->FindScene(sceneId);
  if (!loaded || loaded->state == runtime::SceneState::Unloading ||
      loaded->state == runtime::SceneState::Unloaded)
    return {};
  std::set<runtime::Id> members;
  for (const auto &e : loaded->entities)
    members.insert(e.id);
  for (const auto &[entity, sprite] : scene.sprites) {
    (void)sprite;
    if (!members.contains(entity))
      return std::nullopt;
  }
  for (const auto &[entity, collider] : scene.colliders) {
    (void)collider;
    if (!members.contains(entity))
      return std::nullopt;
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  for (const auto &[entity, body] : scene.bodies) {
    static_cast<void>(body);
    if (!members.contains(entity))
      return {};
  }
#endif
  if (!detail::CollectSceneMasks(*restored, sceneId, scene.sprites, scene.masks))
    return {};
  if (!detail::CollectSceneSorting(*restored, sceneId, scene.sprites, scene.groups))
    return {};
  return scene;
}
bool CameraValid(const Camera &c) {
  return std::isfinite(c.center.x) && std::isfinite(c.center.y) && std::isfinite(c.verticalSize) &&
         c.verticalSize >= 0.00001F && c.verticalSize <= 1000000 &&
         std::isfinite(c.rotationRadians) && std::abs(c.rotationRadians) <= 1000000 &&
         c.width > 0 && c.height > 0 && c.width <= 16384 && c.height <= 16384;
}
} // namespace
bool ValidateSprite(const Sprite &s) noexcept {
  if (std::uint32_t(s.mask.interaction) > 2 ||
      (s.mask.interaction == SpriteMaskInteraction::None && s.mask.root))
    return false;
  if (static_cast<std::uint32_t>(s.render.mode) > 2 || !std::isfinite(s.render.size.x) ||
      !std::isfinite(s.render.size.y) || s.render.size.x <= 0 || s.render.size.y <= 0 ||
      s.render.size.x > 1000000 || s.render.size.y > 1000000 ||
      (s.render.mode != SpriteDrawMode::Simple && !s.source))
    return false;
  if ((s.source ? !detail::ValidId(*s.source) : (!detail::ValidId(s.atlas) || !s.region)) ||
      !std::isfinite(s.size.x) || !std::isfinite(s.size.y) || s.size.x <= 0 || s.size.y <= 0 ||
      s.size.x > 1000000 || s.size.y > 1000000 || !std::isfinite(s.pivot.x) ||
      !std::isfinite(s.pivot.y) || std::abs(s.pivot.x) > 10 || std::abs(s.pivot.y) > 10)
    return false;
  for (float c : s.color)
    if (!std::isfinite(c) || c < 0 || c > 1)
      return false;
  return true;
}
bool ValidateCollider(const Collider &c) noexcept {
  Shape s;
  s.kind = c.kind;
  s.center = c.offset;
  s.halfExtent = c.halfExtent;
  s.radius = c.radius;
  return ValidateShape(s);
}
bool SpriteScene::SetCollider(runtime::Id id, Collider collider) {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || !ValidateCollider(collider) || scene->state == runtime::SceneState::Unloaded ||
      scene->state == runtime::SceneState::Unloading ||
      (!colliders_.contains(id) && colliders_.size() >= 100000) ||
      std::none_of(scene->entities.begin(), scene->entities.end(),
                   [&](const auto &e) { return e.id == id; }))
    return false;
  colliders_.insert_or_assign(id, collider);
  return true;
}
bool SpriteScene::RemoveCollider(runtime::Id id) { return colliders_.erase(id) != 0; }
const Collider *SpriteScene::FindCollider(runtime::Id id) const noexcept {
  auto it = colliders_.find(id);
  return it == colliders_.end() ? nullptr : &it->second;
}
std::optional<std::vector<Shape>> SpriteScene::CollisionShapes() const {
  auto poses = world_->SceneWorldPoses(scene_);
  if (!poses)
    return std::nullopt;
  std::vector<Shape> shapes;
  shapes.reserve(colliders_.size());
  for (const auto &pose : *poses) {
    const auto *c = FindCollider(pose.id);
    if (!c)
      continue;
    const auto &m = pose.matrix;
    Shape s;
    s.id = pose.id;
    s.kind = c->kind;
    s.group = c->group;
    s.mask = c->mask;
    s.center = {float(m[0] * c->offset.x + m[4] * c->offset.y + m[12]),
                float(m[1] * c->offset.x + m[5] * c->offset.y + m[13])};
    // Circle uses the largest singular value; boxes become conservative world AABBs.
    const double a = m[0] * m[0] + m[1] * m[1], b = m[4] * m[4] + m[5] * m[5],
                 d = m[0] * m[4] + m[1] * m[5];
    s.radius = float(c->radius * std::sqrt((a + b + std::sqrt((a - b) * (a - b) + 4 * d * d)) / 2));
    s.halfExtent = {float(std::abs(m[0]) * c->halfExtent.x + std::abs(m[4]) * c->halfExtent.y),
                    float(std::abs(m[1]) * c->halfExtent.x + std::abs(m[5]) * c->halfExtent.y)};
    if (!ValidateShape(s))
      return std::nullopt;
    shapes.push_back(s);
  }
  return shapes;
}
SpriteScene::SpriteScene(runtime::World &world, runtime::Id scene) : world_(&world), scene_(scene) {
  const auto *record = world.FindScene(scene);
  if (!record || record->state == runtime::SceneState::Unloaded ||
      record->state == runtime::SceneState::Unloading)
    throw std::invalid_argument("2D scene must be live");
}
std::optional<SpriteScene> SpriteScene::ForkForReload(runtime::World &world) const {
  if (&world == world_ || world_->Kind() != runtime::WorldKind::Play ||
      world.Kind() != runtime::WorldKind::Play)
    return {};
  auto branch = *this;
  if (!branch.RebindForReload(world))
    return {};
  return branch;
}
bool SpriteScene::CanRebindForReload(const runtime::World &world) const noexcept {
  if (world_->Kind() != runtime::WorldKind::Play || world.Kind() != runtime::WorldKind::Play)
    return false;
  const auto *record = world.FindScene(scene_);
  if (!record || record->state == runtime::SceneState::Unloading ||
      record->state == runtime::SceneState::Unloaded)
    return false;
  std::size_t sprites{}, colliders{}, groups{}, animators{}, masks{};
#if defined(NEXORA_HAS_PHYSICS_2D)
  std::size_t bodies{};
#endif
  for (const auto &entity : record->entities) {
    sprites += sprites_.contains(entity.id);
    colliders += colliders_.contains(entity.id);
    groups += groups_.contains(entity.id);
    masks += masks_.contains(entity.id);
    animators += animators_.contains(entity.id);
#if defined(NEXORA_HAS_PHYSICS_2D)
    bodies += bodies_.contains(entity.id);
#endif
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (bodies != bodies_.size())
    return false;
#endif
  if (sprites != sprites_.size() || colliders != colliders_.size() || groups != groups_.size() ||
      animators != animators_.size() || masks != masks_.size())
    return false;
  return true;
}
bool SpriteScene::RebindForReload(runtime::World &world) noexcept {
  if (!CanRebindForReload(world))
    return false;
  world_ = &world;
  return true;
}
bool SpriteScene::Set(runtime::Id entity, Sprite sprite) {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || scene->state == runtime::SceneState::Unloading ||
      scene->state == runtime::SceneState::Unloaded || !ValidateSprite(sprite))
    return false;
  if (std::none_of(scene->entities.begin(), scene->entities.end(),
                   [&](const runtime::Entity &e) { return e.id == entity; }))
    return false;
  if (!sprites_.contains(entity) && sprites_.size() >= 100000)
    return false;
  if (sprite.render.sortingGroup && !groups_.contains(sprite.render.sortingGroup))
    return false;
  if (sprite.mask.root && !masks_.contains(sprite.mask.root))
    return false;
  if (sprite.mask.interaction != SpriteMaskInteraction::None) {
    const std::map<runtime::Id, Sprite> receiver{{entity, sprite}};
    if (!detail::CollectSceneMasks(*world_, scene_, receiver, masks_))
      return false;
  }
  sprites_.insert_or_assign(entity, sprite);
  return true;
}
bool SpriteScene::Remove(runtime::Id entity) {
  animators_.erase(entity);
  return sprites_.erase(entity) != 0;
}
const Sprite *SpriteScene::Find(runtime::Id id) const noexcept {
  auto it = sprites_.find(id);
  return it == sprites_.end() ? nullptr : &it->second;
}
std::optional<SpriteFrame> SpriteScene::Extract(const Camera &camera,
                                                const AtlasResolver &resolve) const {
  return Extract(camera, resolve, {});
}
std::optional<SpriteFrame> SpriteScene::Extract(const Camera &camera, const AtlasResolver &resolve,
                                                const SpriteAssetResolver &sources) const {
  return Extract(camera, resolve, sources, {});
}
std::optional<SpriteFrame> SpriteScene::Extract(const Camera &camera, const AtlasResolver &resolve,
                                                const SpriteAssetResolver &sources,
                                                const SpriteSorting &sorting) const {
  return Extract(camera, resolve, sources, sorting, {});
}
std::optional<SpriteFrame> SpriteScene::Extract(const Camera &camera, const AtlasResolver &resolve,
                                                const SpriteAssetResolver &sources,
                                                const SpriteSorting &sorting,
                                                std::span<const SpriteDraw> draws) const {
  if (!CameraValid(camera) || !resolve)
    return std::nullopt;
  auto poses = world_->SceneWorldPoses(scene_);
  if (!poses)
    return std::nullopt;
  std::vector<SpriteInstance> instances;
  instances.reserve(sprites_.size());
  for (const auto &pose : *poses) {
    const auto *sprite = Find(pose.id);
    if (sprite)
      instances.push_back({pose.id, *sprite, pose.matrix});
  }
  std::optional<SceneSorting> stored;
  SpriteSorting actual = sorting;
  if (sorting.groups.empty() && sorting.members.empty() && !groups_.empty()) {
    stored = CollectSorting(*world_);
    if (!stored)
      return {};
    actual = {stored->groups, stored->members};
  }
  std::vector<SpriteIdentity> identities;
  if (!masks_.empty())
    for (const auto &instance : instances)
      identities.push_back({instance.id, instance.id});
  const SpriteScene *metadata[]{this};
  const auto masks = CollectFrameMasks(metadata, *world_, identities, instances);
  if (!masks)
    return {};
  auto frame = ExtractSprites(instances, camera, resolve, sources, actual, draws, masks->View());
  if (frame)
    frame->statistics.input = sprites_.size();
  return frame;
}
std::optional<SpriteFrame> ExtractSprites(std::span<const SpriteInstance> instances,
                                          const Camera &camera, const AtlasResolver &resolve) {
  // The legacy overload has no source resolver; reject unresolved source
  // inputs rather than silently treating them as unavailable Atlas Sprites.
  if (std::any_of(instances.begin(), instances.end(),
                  [](const auto &instance) { return instance.sprite.source.has_value(); }))
    return std::nullopt;
  return ExtractSprites(instances, camera, resolve, {});
}
std::optional<SpriteFrame> ExtractSprites(std::span<const SpriteInstance> instances,
                                          const Camera &camera, const AtlasResolver &resolve,
                                          const SpriteAssetResolver &sources) {
  return ExtractSprites(instances, camera, resolve, sources, {});
}
std::optional<SpriteFrame> ExtractSprites(std::span<const SpriteInstance> instances,
                                          const Camera &camera, const AtlasResolver &resolve,
                                          const SpriteAssetResolver &sources,
                                          const SpriteSorting &sorting) {
  return ExtractSprites(instances, camera, resolve, sources, sorting, {});
}
std::optional<SpriteFrame> ExtractSprites(std::span<const SpriteInstance> instances,
                                          const Camera &camera, const AtlasResolver &resolve,
                                          const SpriteAssetResolver &sources,
                                          const SpriteSorting &sorting,
                                          std::span<const SpriteDraw> draws) {
  return ExtractSprites(instances, camera, resolve, sources, sorting, draws, {});
}
std::optional<SpriteFrame> ExtractSprites(std::span<const SpriteInstance> instances,
                                          const Camera &camera, const AtlasResolver &resolve,
                                          const SpriteAssetResolver &sources,
                                          const SpriteSorting &sorting,
                                          std::span<const SpriteDraw> draws,
                                          const SpriteMasks &masks) {
  const auto maskPlan = detail::PrepareSpriteMasks(masks, instances);
  if (!maskPlan)
    return {};
  if (!CameraValid(camera) || !resolve || instances.size() > 100000 ||
      draws.size() > instances.size())
    return std::nullopt;
  struct DrawState {
    SpriteDraw settings;
    std::vector<SpritePatch> patches;
  };
  std::unordered_map<std::uint64_t, DrawState> drawSettings;
  drawSettings.reserve(draws.size());
  for (const auto &draw : draws)
    if (!ValidateSpriteDraw(draw) ||
        !drawSettings.emplace(draw.instance, DrawState{draw, {}}).second)
      return std::nullopt;
  std::size_t matchedDraws{};
  bool storedGroups{};
  struct Item {
    std::uint64_t id;
    Sprite sprite;
    runtime::TransformMatrix matrix;
    double y;
    std::optional<SpriteLocalQuad> localQuad;
    Nexora::Presentation::TwoDLightingStyle lighting;
    std::optional<EmissionSource> emission;
    std::size_t rank;
    DrawState *draw;
    std::shared_ptr<const MeshFxTriangles> mesh;
    std::uint32_t meshDepthGroup;
  };
  std::vector<Item> items;
  items.reserve(instances.size());
  std::vector<std::uint64_t> ids;
  ids.reserve(instances.size());
  std::size_t remainingTriangles = NEXORA_MESH_FX_MAX_VERTICES / 3;
  for (const auto &instance : instances) {
    storedGroups = storedGroups || instance.sprite.render.sortingGroup != 0;
    if (!instance.id || !ValidateSprite(instance.sprite) || instance.lighting.receiveLight > 1 ||
        instance.lighting.receiveShadow > 1 || instance.lighting.reserved)
      return std::nullopt;
    if (instance.mesh) {
      if (instance.mesh->empty() || instance.mesh->size() > remainingTriangles ||
          instance.localQuad || instance.emission || instance.sprite.source ||
          instance.sprite.flipX || instance.sprite.flipY)
        return std::nullopt;
      remainingTriangles -= instance.mesh->size();
      for (const auto &triangle : *instance.mesh)
        if (!std::all_of(triangle.begin(), triangle.end(), ValidMeshVertex))
          return std::nullopt;
    }
    if (instance.emission) {
      const auto &e = *instance.emission;
      if ((!e.atlas.high && !e.atlas.low) || !e.region || !std::isfinite(e.intensity) ||
          e.intensity < 0 || e.intensity > 1000000)
        return std::nullopt;
      for (float c : e.color)
        if (!std::isfinite(c) || c < 0 || c > 1000000)
          return std::nullopt;
    }
    ids.push_back(instance.id);
    if (instance.matrix[3] != 0 || instance.matrix[7] != 0 || instance.matrix[11] != 0 ||
        instance.matrix[15] != 1)
      return std::nullopt;
    for (const auto value : instance.matrix)
      if (!std::isfinite(value) || std::abs(value) > 1e12)
        return std::nullopt;
    if (instance.localQuad) {
      if (instance.sprite.source)
        return std::nullopt;
      const auto &q = *instance.localQuad;
      for (auto value : {q.minimum.x, q.minimum.y, q.maximum.x, q.maximum.y})
        if (!std::isfinite(value) || std::abs(value) > 1000000)
          return std::nullopt;
      if (q.minimum.x >= q.maximum.x || q.minimum.y >= q.maximum.y)
        return std::nullopt;
    }
    const auto &sprite = instance.sprite;
    if (sprite.render.mode != SpriteDrawMode::Simple && !drawSettings.contains(instance.id))
      drawSettings.emplace(instance.id,
                           DrawState{{instance.id, sprite.render.mode, sprite.render.size}, {}});
    DrawState *draw = nullptr;
    if (const auto setting = drawSettings.find(instance.id); setting != drawSettings.end()) {
      if (!sprite.source)
        return std::nullopt;
      draw = &setting->second;
      ++matchedDraws;
    }
    if (sprite.visible && sprite.color[3] > 0)
      items.push_back({instance.id, sprite, instance.matrix,
                       sprite.sortY ? -instance.matrix[13] : 0, instance.localQuad,
                       instance.lighting, instance.emission, ids.size() - 1, draw, instance.mesh,
                       instance.meshDepthGroup});
  }
  if (matchedDraws != drawSettings.size())
    return std::nullopt;
  if (!std::is_sorted(ids.begin(), ids.end()))
    std::sort(ids.begin(), ids.end());
  if (std::adjacent_find(ids.begin(), ids.end()) != ids.end())
    return std::nullopt;
  auto members = std::vector<SortingGroupMember>(sorting.members.begin(), sorting.members.end());
  if (storedGroups) {
    std::unordered_set<std::uint64_t> assigned;
    for (const auto &member : members)
      assigned.insert(member.instance);
    for (const auto &instance : instances)
      if (instance.sprite.render.sortingGroup && assigned.insert(instance.id).second)
        members.push_back({instance.id, instance.sprite.render.sortingGroup});
  }
  const SpriteSorting actualSorting{sorting.groups, members};
  const bool grouped = !actualSorting.groups.empty() || !actualSorting.members.empty();
  if (grouped) {
    const auto ranks = detail::SpriteSortRanks(instances, actualSorting);
    if (!ranks)
      return std::nullopt;
    for (auto &item : items)
      item.rank = (*ranks)[item.rank];
    // Explicit frame memberships take precedence over stored sprite settings.
    if (std::any_of(items.begin(), items.end(),
                    [](const Item &i) { return i.meshDepthGroup != 0; })) {
      std::unordered_map<std::uint64_t, std::uint64_t> membership;
      for (const auto &member : members)
        membership.emplace(member.instance, member.group);
      for (auto &item : items)
        if (item.meshDepthGroup)
          item.sprite.render.sortingGroup = membership[item.id];
    }
  }
  SpriteFrame frame;
  frame.statistics.input = instances.size();
  std::unordered_map<AssetId, std::size_t, runtime::AssetUuidHash> assets;
  std::set<std::uint64_t> textureIds;
  std::unordered_set<AssetId, runtime::AssetUuidHash> unavailable;
  bool invalidBinding = false;
  const auto bind = [&](AssetId id) -> const AtlasBinding * {
    if (unavailable.contains(id))
      return nullptr;
    if (const auto cached = assets.find(id); cached != assets.end())
      return &frame.retainedAtlases[cached->second];
    auto binding = resolve(id);
    if (!binding) {
      unavailable.insert(id);
      return nullptr;
    }
    if (!binding->atlas || binding->atlas->id != id || !ValidateAtlas(*binding->atlas) ||
        !binding->texture || binding->texture >= UINT64_MAX - 1 ||
        !textureIds.insert(binding->texture).second || assets.size() >= 64) {
      invalidBinding = true;
      return nullptr;
    }
    assets.emplace(id, frame.retainedAtlases.size());
    frame.retainedAtlases.push_back(std::move(*binding));
    return &frame.retainedAtlases.back();
  };
  std::unordered_map<AssetId, std::shared_ptr<const SpriteAsset>, runtime::AssetUuidHash>
      sourceCache;
  const auto maskStacks = detail::ResolveSpriteMasks(*maskPlan, camera, bind, [&](AssetId id) {
    const auto found = sourceCache.find(id);
    if (found != sourceCache.end())
      return found->second;
    auto source = sources ? sources(id) : nullptr;
    sourceCache.emplace(id, source);
    return source;
  });
  if (!maskStacks || invalidBinding)
    return {};
  std::size_t preparedCount = 0;
  std::size_t preparedQuads = 0;
  for (auto &item : items) {
    if (item.sprite.source) {
      const auto id = *item.sprite.source;
      auto cached = sourceCache.find(id);
      if (cached == sourceCache.end()) {
        auto source = sources ? sources(id) : nullptr;
        if (source && (source->id != id || !ValidateSpriteAsset(*source)))
          return std::nullopt;
        cached = sourceCache.emplace(id, std::move(source)).first;
      }
      const auto &source = cached->second;
      if (!source) {
        ++frame.statistics.unavailable;
        continue;
      }
      const auto *binding = bind(source->atlas);
      if (invalidBinding)
        return std::nullopt;
      if (!binding) {
        ++frame.statistics.unavailable;
        continue;
      }
      const auto *region = binding->atlas->Find(source->region);
      if (!region || region->width != source->trimWidth || region->height != source->trimHeight)
        return std::nullopt;
      auto resolved = detail::SpriteGeometry(*source, {item.id, item.sprite, item.matrix});
      if (!resolved)
        return std::nullopt;
      item.sprite = resolved->sprite;
      item.localQuad = resolved->localQuad;
      if (item.draw) {
        auto patches =
            BuildSpritePatches(*source, item.draw->settings, item.sprite.flipX, item.sprite.flipY,
                               std::min<std::size_t>(4096, 100000 - preparedQuads));
        if (!patches)
          return std::nullopt;
        item.draw->patches = std::move(*patches);
        auto bounds = item.draw->patches.front().quad;
        for (const auto &patch : item.draw->patches) {
          bounds.minimum.x = std::min(bounds.minimum.x, patch.quad.minimum.x);
          bounds.minimum.y = std::min(bounds.minimum.y, patch.quad.minimum.y);
          bounds.maximum.x = std::max(bounds.maximum.x, patch.quad.maximum.x);
          bounds.maximum.y = std::max(bounds.maximum.y, patch.quad.maximum.y);
        }
        item.localQuad = bounds;
      }
    }
    const auto count = item.draw ? item.draw->patches.size() : 1;
    if (count > 100000 - preparedQuads)
      return std::nullopt;
    preparedQuads += count;
    if (&items[preparedCount] != &item)
      items[preparedCount] = std::move(item);
    ++preparedCount;
  }
  items.resize(preparedCount);
  // Sort compact references while preserving the pre-resolver matrix/identity snapshot.
  std::vector<const Item *> ordered;
  ordered.reserve(items.size());
  for (const auto &item : items)
    ordered.push_back(&item);
  const auto byOrder = [grouped](const Item *a, const Item *b) {
    if (grouped)
      return a->rank < b->rank;
    return std::tie(a->sprite.layer, a->sprite.order, a->y, a->id) <
           std::tie(b->sprite.layer, b->sprite.order, b->y, b->id);
  };
  if (!std::is_sorted(ordered.begin(), ordered.end(), byOrder))
    std::sort(ordered.begin(), ordered.end(), byOrder);
  frame.vertices.reserve(preparedQuads * 4);
  frame.indices.reserve(preparedQuads * 6);
  const double scale = double(camera.height) / camera.verticalSize,
               cosine = std::cos(camera.rotationRadians), sine = std::sin(camera.rotationRadians);
  // Atlas objects are retained by the frame. The binding vector may grow during
  // resolution, so store values and pointers into the immutable atlas only.
  struct MeshMaterial {
    const Atlas *atlas;
    const Region *region;
    std::uint64_t texture;
    Nexora::Presentation::TwoDLightingStyle style;
    bool visible{};
  };
  std::vector<MeshMaterial> materials;
  detail::meshfx::Faces faces;
  const auto maskFor = [&](const Item *item) {
    const auto maskMember = maskPlan->members.find(item->id);
    return maskMember != maskPlan->members.end() && maskMember->second != SIZE_MAX
               ? (*maskStacks)[maskMember->second]
               : std::shared_ptr<const Nexora::Presentation::SpriteMaskStack>{};
  };
  for (std::size_t cursor = 0; cursor < ordered.size();) {
    const auto *item = ordered[cursor++];
    const auto &s = item->sprite;
    const auto spriteMask = maskFor(item);
    const auto &matrix = item->matrix;
    struct Projected {
      std::array<Nexora::Presentation::UiVertex, 4> vertices{};
      double minimumX = INFINITY, minimumY = INFINITY, maximumX = -INFINITY, maximumY = -INFINITY;
    };
    const auto projectPoint = [&](Projected &result, std::size_t i, double wx, double wy,
                                  double z) {
      const double px = (cosine * wx + sine * wy) * scale + double(camera.width) / 2;
      const double py = -(-sine * wx + cosine * wy + z) * scale + double(camera.height) / 2;
      if (!std::isfinite(px) || !std::isfinite(py) ||
          std::abs(px) > std::numeric_limits<float>::max() ||
          std::abs(py) > std::numeric_limits<float>::max())
        return false;
      result.vertices[i].position[0] = static_cast<float>(px);
      result.vertices[i].position[1] = static_cast<float>(py);
      result.minimumX = std::min(result.minimumX, px);
      result.maximumX = std::max(result.maximumX, px);
      result.minimumY = std::min(result.minimumY, py);
      result.maximumY = std::max(result.maximumY, py);
      return true;
    };
    const auto project = [&](std::optional<SpriteLocalQuad> local) -> std::optional<Projected> {
      Projected result;
      for (std::size_t i = 0; i < 4; ++i) {
        const bool right = i == 1 || i == 2, top = i >= 2;
        const double x = local ? (right ? local->maximum.x : local->minimum.x)
                               : (right ? 1 : 0) * double(s.size.x) - double(s.pivot.x) * s.size.x;
        const double y = local ? (top ? local->maximum.y : local->minimum.y)
                               : (top ? 1 : 0) * double(s.size.y) - double(s.pivot.y) * s.size.y;
        const double wx = matrix[0] * x + matrix[4] * y + matrix[12] - camera.center.x;
        const double wy = matrix[1] * x + matrix[5] * y + matrix[13] - camera.center.y;
        if (!projectPoint(result, i, wx, wy, 0))
          return {};
      }
      return result;
    };
    const auto outside = [&](const Projected &p) {
      return p.maximumX < 0 || p.maximumY < 0 || p.minimumX >= camera.width ||
             p.minimumY >= camera.height;
    };
    auto coarse = project(item->localQuad);
    if (!coarse)
      return {};
    if (!item->mesh && outside(*coarse)) {
      ++frame.statistics.culled;
      continue;
    }
    const auto *resolvedBinding = bind(s.atlas);
    if (invalidBinding)
      return std::nullopt;
    if (!resolvedBinding) {
      ++frame.statistics.unavailable;
      continue;
    }
    const auto &binding = *resolvedBinding;
    const auto spriteTexture = binding.texture;
    const auto &atlas = *binding.atlas;
    const auto *region = atlas.Find(s.region);
    if (!region)
      return std::nullopt;
    auto lighting = item->lighting;
    if (item->emission) {
      const auto &e = *item->emission;
      const auto *maskBinding = bind(e.atlas);
      if (invalidBinding)
        return std::nullopt;
      if (!maskBinding) {
        ++frame.statistics.unavailable;
        continue;
      }
      const auto &mask = *maskBinding->atlas;
      const auto *maskRegion = mask.Find(e.region);
      if (!maskRegion || mask.nearest || maskRegion->width != region->width ||
          maskRegion->height != region->height)
        return std::nullopt;
      lighting.emissionTexture = maskBinding->texture;
      lighting.emission = {e.color[0], e.color[1], e.color[2], e.intensity};
      const float sx = float(maskRegion->width) * atlas.width / (float(mask.width) * region->width);
      const float sy =
          float(maskRegion->height) * atlas.height / (float(mask.height) * region->height);
      lighting.emissionUv = {
          sx, sy, float(maskRegion->x) / mask.width - sx * float(region->x) / atlas.width,
          float(maskRegion->y) / mask.height - sy * float(region->y) / atlas.height};
    }
    std::uint32_t color = 0;
    for (unsigned i = 0; i < 4; ++i)
      color |= static_cast<std::uint32_t>(std::lround(s.color[i] * 255)) << (8 * i);
    const auto finishPrimitive = [&](const Projected &p, const std::array<float, 4> &sampleBounds,
                                     std::uint32_t offset, std::uint32_t count,
                                     std::uint64_t textureId,
                                     const Nexora::Presentation::TwoDLightingStyle &style) {
      if (!frame.batches.empty() && frame.batches.back().indexedMesh == bool(item->mesh) &&
          frame.batches.back().textureId == textureId && frame.lightingStyles.back() == style &&
          frame.batches.back().sampleBounds == sampleBounds &&
          frame.batches.back().spriteMask == spriteMask)
        frame.batches.back().elementCount += count;
      else {
        if (frame.batches.size() >= 65536)
          return false;
        frame.batches.push_back({0, 0, camera.width, camera.height, textureId, count, offset, 0});
        frame.batches.back().indexedMesh = bool(item->mesh);
        frame.batches.back().sampleBounds = sampleBounds;
        frame.batches.back().spriteMask = spriteMask;
        frame.lightingStyles.push_back(style);
      }
      frame.statistics.coveredPixels +=
          (std::min(p.maximumX, double(camera.width)) - std::max(p.minimumX, 0.0)) *
          (std::min(p.maximumY, double(camera.height)) - std::max(p.minimumY, 0.0));
      return true;
    };
    if (item->mesh) {
      materials.clear();
      faces.clear();
      const auto addMesh = [&](const Item &source, const Atlas &image, const Region &area,
                               std::uint64_t texture) {
        const auto index = materials.size();
        auto style = source.lighting;
        if (style.emission[3] > 0) {
          if (image.nearest)
            return false;
          style.emissionTexture = texture;
          style.emissionUv = {1, 1, 0, 0};
        }
        materials.push_back({&image, &area, texture, style});
        for (const auto &triangle : *source.mesh)
          faces.push_back({triangle, index});
        return true;
      };
      faces.reserve(item->mesh->size());
      if (!addMesh(*item, atlas, *region, spriteTexture))
        return {};
      while (item->meshDepthGroup && cursor < ordered.size()) {
        const auto *next = ordered[cursor];
        if (!next->mesh || next->meshDepthGroup != item->meshDepthGroup ||
            next->sprite.layer != s.layer || next->sprite.order != s.order || next->y != item->y ||
            next->sprite.render.sortingGroup != s.render.sortingGroup ||
            maskFor(next) != spriteMask)
          break;
        ++cursor;
        const auto *other = bind(next->sprite.atlas);
        if (invalidBinding)
          return {};
        if (!other) {
          ++frame.statistics.unavailable;
          continue;
        }
        const auto *area = other->atlas->Find(next->sprite.region);
        if (!area)
          return {};
        if (!addMesh(*next, *other->atlas, *area, other->texture))
          return {};
      }
      for (const auto &face : detail::OrderMeshFaces(faces, sine, cosine)) {
        auto &material = materials[face.source];
        const auto &area = *material.region;
        Projected p;
        for (std::size_t i = 0; i < 3; ++i) {
          const auto &v = face.vertices[i];
          if (!projectPoint(p, i, double(v.x) - camera.center.x, double(v.y) - camera.center.y,
                            v.z))
            return {};
          auto &out = p.vertices[i];
          out.uv[0] = (area.x + .5F + v.u * (area.width - 1)) / material.atlas->width;
          out.uv[1] = (area.y + .5F + v.v * (area.height - 1)) / material.atlas->height;
          out.color = v.rgba;
        }
        if (outside(p))
          continue;
        // The presentation packet has a 1e12 coordinate limit, including viewport offset.
        if (p.minimumX < -1e12 || p.minimumY < -1e12 || p.maximumX > 1e12 - 16384 ||
            p.maximumY > 1e12 - 16384)
          continue;
        material.visible = true;
        frame.hasMesh = true;
        const auto offset = static_cast<std::uint32_t>(frame.indices.size());
        for (std::size_t i = 0; i < 3; ++i) {
          frame.indices.push_back(static_cast<std::uint32_t>(frame.vertices.size()));
          frame.vertices.push_back(p.vertices[i]);
        }
        if (!finishPrimitive(p, {0, 0, 1, 1}, offset, 3, material.texture, material.style))
          return {};
      }
      for (const auto &material : materials) {
        if (material.visible)
          ++frame.statistics.visible;
        else
          ++frame.statistics.culled;
      }
      continue;
    }
    const auto emit = [&](Projected p, const SpritePatch &patch) {
      std::array<float, 4> sampleBounds{0, 0, 1, 1};
      if (item->draw && !atlas.nearest) {
        const float minX = region->x + patch.sampleMinimum.x * region->width;
        const float minY = region->y + patch.sampleMinimum.y * region->height;
        const float maxX = region->x + patch.sampleMaximum.x * region->width;
        const float maxY = region->y + patch.sampleMaximum.y * region->height;
        sampleBounds = {(minX + .5F) / atlas.width, (minY + .5F) / atlas.height,
                        (maxX - .5F) / atlas.width, (maxY - .5F) / atlas.height};
      }

      for (std::size_t i = 0; i < 4; ++i) {
        bool right = i == 1 || i == 2, top = i >= 2;
        if (s.flipX)
          right = !right;
        if (s.flipY)
          top = !top;
        const double u = right ? patch.uvMaximum.x : patch.uvMinimum.x;
        const double v = top ? patch.uvMinimum.y : patch.uvMaximum.y;
        p.vertices[i].uv[0] = float(region->x + u * region->width) / float(atlas.width);
        p.vertices[i].uv[1] = float(region->y + v * region->height) / float(atlas.height);
        p.vertices[i].color = color;
      }
      const auto base = static_cast<std::uint32_t>(frame.vertices.size());
      const auto offset = static_cast<std::uint32_t>(frame.indices.size());
      frame.vertices.insert(frame.vertices.end(), p.vertices.begin(), p.vertices.end());
      for (const auto index : {0U, 1U, 2U, 0U, 2U, 3U})
        frame.indices.push_back(base + index);
      return finishPrimitive(p, sampleBounds, offset, 6, spriteTexture, lighting);
    };
    bool visible = false;
    if (!item->draw) {
      if (!emit(*coarse, {}))
        return {};
      visible = true;
    } else {
      for (const auto &patch : item->draw->patches) {
        auto projected = project(patch.quad);
        if (!projected)
          return {};
        if (!outside(*projected)) {
          if (!emit(*projected, patch))
            return {};
          visible = true;
        }
      }
    }
    if (visible)
      ++frame.statistics.visible;
    else
      ++frame.statistics.culled;
  }
  frame.statistics.batches = frame.batches.size();
  frame.statistics.vertices = frame.vertices.size();
  frame.statistics.indices = frame.indices.size();
  return frame;
}
void SpriteFrame::OffsetViewport(std::uint32_t x, std::uint32_t y) {
  for (auto &v : vertices) {
    v.position[0] += float(x);
    v.position[1] += float(y);
  }
  std::map<const Nexora::Presentation::SpriteMaskStack *,
           std::shared_ptr<const Nexora::Presentation::SpriteMaskStack>>
      movedMasks;
  for (auto &v : batches) {
    if (v.spriteMask) {
      auto found = movedMasks.find(v.spriteMask.get());
      if (found == movedMasks.end()) {
        auto mask = std::make_shared<Nexora::Presentation::SpriteMaskStack>(*v.spriteMask);
        for (unsigned i = 0; i < mask->count; ++i) {
          auto &layer = mask->layers[i];
          layer.u[2] -= layer.u[0] * x + layer.u[1] * y;
          layer.v[2] -= layer.v[0] * x + layer.v[1] * y;
        }
        found = movedMasks.emplace(v.spriteMask.get(), std::move(mask)).first;
      }
      v.spriteMask = found->second;
    }
    v.clipX += int32_t(x);
    v.clipY += int32_t(y);
  }
}
std::vector<Nexora::Presentation::UiTextureUpload> SpriteFrame::Uploads() const {
  std::vector<Nexora::Presentation::UiTextureUpload> uploads;
  uploads.reserve(retainedAtlases.size());
  for (const auto &binding : retainedAtlases) {
    const auto &a = *binding.atlas;
    uploads.push_back({binding.texture, a.width, a.height, a.width * 4, a.rgba, a.nearest, true,
                       a.id.high, a.id.low});
  }
  return uploads;
}
Nexora::Presentation::SurfaceStatus
SpriteFrame::Draw(Nexora::Presentation::RenderSurface &surface,
                  const Nexora::Presentation::UiDrawData &overlay, std::uint32_t background) const {
  auto uploads = Uploads();
  return surface.DrawSprites({vertices, std::as_bytes(std::span(indices)), batches, uploads, true},
                             overlay, true, background);
}
Nexora::Presentation::SurfaceStatus
SpriteFrame::DrawLinear(Nexora::Presentation::RenderSurface &surface,
                        const Nexora::Presentation::TwoDLightingUniform &uniforms,
                        const Nexora::Presentation::UiDrawData &overlay,
                        const std::array<std::uint32_t, 4> &viewport, std::uint32_t background,
                        std::span<const Nexora::Presentation::TwoDShadowEdge> edges,
                        uint64_t effectsRevision,
                        const std::vector<Nexora::Presentation::UiTextureUpload> *prepared) const {
  using namespace Nexora::Presentation;
  if (!lightingStyles.empty() && lightingStyles.size() != batches.size())
    return SurfaceStatus::InvalidDescriptor;
  std::vector<TwoDLightingStyle> styles(batches.size() + 1);
  styles[0] = {UINT32_MAX, 0, 0, 0};
  if (!lightingStyles.empty())
    std::copy(lightingStyles.begin(), lightingStyles.end(), styles.begin() + 1);
  const TwoDLighting lighting{uniforms, styles, edges, effectsRevision};
  std::vector<UiTextureUpload> owned;
  if (!prepared)
    owned = Uploads();
  return surface.DrawSpritesLinear(
      {vertices, std::as_bytes(std::span(indices)), batches, prepared ? *prepared : owned, true},
      overlay, true, background, viewport, &lighting);
}
std::optional<Bytes> InstancePool::Checkpoint() const {
  if (updating_)
    return {};
  detail::Writer w;
  w.U64(owner_);
  w.U32(static_cast<std::uint32_t>(slots_.size()));
  // Never-issued slots form the descending prefix of the free stack. Keep
  // recycled slots explicit, including their generation and exact stack order.
  std::size_t omitted{};
  while (omitted < free_.size()) {
    const auto index = slots_.size() - 1 - omitted;
    if (free_[omitted] != index || slots_[index].generation != 1 || slots_[index].live)
      break;
    ++omitted;
  }
  const auto stored = slots_.size() - omitted;
  w.U32(static_cast<std::uint32_t>(stored));
  for (const auto &slot : std::span(slots_).first(stored)) {
    w.U32(slot.generation);
    w.U32(slot.live);
    if (!slot.live)
      continue;
    const auto &t = slot.value.transform;
    const auto &s = slot.value.sprite;
    if (!runtime::IsValidTransform(t) || !ValidateSprite(s))
      return {};
    for (double value : {t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz})
      w.Double(value);
    WriteSprite(w, s);
    w.U32(s.source.has_value());
    if (s.source)
      w.Id(*s.source);
    w.U32(unsigned(s.render.mode));
    w.Float(s.render.size.x);
    w.Float(s.render.size.y);
    w.U64(s.render.sortingGroup);
    w.U32(unsigned(s.mask.interaction));
    w.U64(s.mask.root);
    if (w.bytes.size() > foundation::kCheckpointSectionBytes)
      return {};
  }
  w.U32(static_cast<std::uint32_t>(free_.size() - omitted));
  for (auto index : std::span(free_).subspan(omitted))
    w.U32(index);
  return std::move(w.bytes);
}
bool InstancePool::RestoreCheckpoint(std::span<const std::byte> bytes, bool compact) {
  detail::Reader r(bytes);
  const auto owner = r.U64();
  const auto capacity = r.U32();
  const auto stored = compact ? r.U32() : capacity;
  if (updating_ || !r.Valid() || !owner || !capacity || capacity > kMaximumCapacity ||
      stored > capacity || stored > bytes.size() / 8)
    return false;
  std::vector<Slot> slots(capacity);
  std::size_t live{};
  for (auto &slot : std::span(slots).first(stored)) {
    slot.generation = r.U32();
    const auto active = r.U32();
    if (!slot.generation || active > 1)
      return false;
    if (!active)
      continue;
    slot.live = true;
    ++live;
    auto &t = slot.value.transform;
    t = {r.Double(), r.Double(), r.Double(), r.Double(), r.Double(),
         r.Double(), r.Double(), r.Double(), r.Double(), r.Double()};
    auto sprite = ReadSprite(r, true, true, true);
    if (!runtime::IsValidTransform(t) || !sprite)
      return false;
    slot.value.sprite = *sprite;
  }
  const auto count = r.U32();
  if (count > stored - live)
    return false;
  std::vector<bool> marked(stored);
  std::vector<std::uint32_t> free;
  free.reserve(capacity);
  for (auto end = capacity; end > stored; --end)
    free.push_back(end - 1);
  for (unsigned i = 0; i < count; ++i) {
    const auto index = r.U32();
    if (index >= stored || slots[index].live || marked[index])
      return false;
    marked[index] = true;
    free.push_back(index);
  }
  for (std::size_t i = 0; i < stored; ++i)
    if (!slots[i].live && !marked[i] && slots[i].generation != UINT32_MAX)
      return false;
  if (!r.Done() || !RestoreOwner(owner))
    return false;
  count_ = live;
  slots_.swap(slots);
  free_.swap(free);
  return true;
}

std::optional<Bytes> SpriteScene::Snapshot() const { return EncodeSnapshot(true); }
std::optional<Bytes> SpriteScene::EncodeSnapshot(bool includeWorld) const {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || scene->state == runtime::SceneState::Unloading ||
      scene->state == runtime::SceneState::Unloaded)
    return {};
  std::set<runtime::Id> members;
  for (const auto &e : scene->entities)
    members.insert(e.id);
  detail::Writer w;
  w.U32(includeWorld ? kSceneMagic : kMetadataMagic);
  const bool sources = std::any_of(sprites_.begin(), sprites_.end(), [](const auto &entry) {
    return entry.second.source.has_value();
  });
  bool physical{};
#if defined(NEXORA_HAS_PHYSICS_2D)
  physical = !bodies_.empty();
#endif
  const bool masked = !masks_.empty() || std::ranges::any_of(sprites_, [](const auto &entry) {
    return entry.second.mask != SpriteMaskReceiver{};
  });
  const bool advanced = physical || masked || !animators_.empty() || !groups_.empty() ||
                        std::ranges::any_of(sprites_, [](const auto &entry) {
                          return entry.second.render != SpriteRenderSettings{};
                        });
  if (!CollectSorting(*world_))
    return {};
  w.U32(masked ? 7 : !animators_.empty() ? 6 : physical ? 5 : advanced ? 4 : sources ? 3 : 2);
  if (includeWorld) {
    const auto world = world_->SaveScene(scene_, 16 * 1024 * 1024);
    if (!world)
      return {};
    w.Text(*world);
  }
  w.U32(static_cast<std::uint32_t>(sprites_.size()));
  for (const auto &[id, sprite] : sprites_) {
    if (!members.contains(id) || !ValidateSprite(sprite))
      return std::nullopt;
    w.U64(id);
    WriteSprite(w, sprite);
    if (sources || advanced) {
      w.U32(sprite.source ? 1 : 0);
      if (sprite.source)
        w.Id(*sprite.source);
    }
    if (advanced) {
      w.U32(static_cast<std::uint32_t>(sprite.render.mode));
      w.Float(sprite.render.size.x);
      w.Float(sprite.render.size.y);
      w.U64(sprite.render.sortingGroup);
    }
    if (masked) {
      w.U32(std::uint32_t(sprite.mask.interaction));
      w.U64(sprite.mask.root);
    }
  }
  w.U32(static_cast<std::uint32_t>(colliders_.size()));
  for (const auto &[id, collider] : colliders_) {
    if (!members.contains(id) || !ValidateCollider(collider))
      return std::nullopt;
    w.U64(id);
    WriteCollider(w, collider);
  }
  if (advanced) {
    w.U32(static_cast<std::uint32_t>(groups_.size()));
    for (const auto &[id, group] : groups_) {
      w.U64(id);
      w.U32(std::bit_cast<std::uint32_t>(group.layer));
      w.U32(std::bit_cast<std::uint32_t>(group.order));
      w.U32(group.sortY ? 1 : 0);
    }
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (physical || masked || !animators_.empty()) {
    w.U32(static_cast<std::uint32_t>(bodies_.size()));
    for (const auto &[id, body] : bodies_) {
      if (!members.contains(id))
        return {};
      auto bytes = physics2d::EncodeBody(body);
      if (bytes.empty())
        return {};
      w.U64(id);
      w.Data(bytes);
    }
  }
#else
  if (masked || !animators_.empty())
    w.U32(0);
#endif
  if (masked || !animators_.empty()) {
    w.U32(static_cast<std::uint32_t>(animators_.size()));
    for (const auto &[entity, graph] : animators_) {
      if (!members.contains(entity) || !sprites_.contains(entity) || !graph)
        return {};
      const auto bytes = EncodeAnimationGraph(*graph);
      if (bytes.empty())
        return {};
      w.U64(entity);
      w.Data(bytes);
    }
  }
  if (masked) {
    if (!detail::CollectSceneMasks(*world_, scene_, sprites_, masks_))
      return {};
    w.U32(static_cast<std::uint32_t>(masks_.size()));
    for (const auto &[entity, settings] : masks_) {
      w.U64(entity);
      w.Id(settings.source);
      w.Float(settings.cutoff);
      w.Float(settings.opacity);
      w.U32(unsigned(settings.soft) | (unsigned(settings.exclude) << 1) |
            (unsigned(settings.enabled) << 2) | (unsigned(settings.flipX) << 3) |
            (unsigned(settings.flipY) << 4));
    }
  }
  return std::move(w.bytes);
}
bool SpriteScene::Restore(std::span<const std::byte> bytes) {
  auto candidate = DecodeScene(bytes);
  if (!candidate || !world_->ReplaceSceneSnapshot(scene_, candidate->world))
    return false;
  sprites_.swap(candidate->sprites);
  colliders_.swap(candidate->colliders);
  groups_.swap(candidate->groups);
  masks_.swap(candidate->masks);
  animators_.swap(candidate->animators);
#if defined(NEXORA_HAS_PHYSICS_2D)
  bodies_.swap(candidate->bodies);
#endif
  return true;
}
std::optional<SpriteScene> SpriteScene::Load(runtime::World &world,
                                             std::span<const std::byte> bytes) {
  return LoadSnapshot(world, bytes, std::nullopt);
}
std::optional<SpriteScene> SpriteScene::LoadSnapshot(runtime::World &world,
                                                     std::span<const std::byte> bytes,
                                                     std::optional<runtime::Id> existing) {
  auto candidate = DecodeScene(bytes, existing ? &world : nullptr, existing.value_or(0));
  if (!candidate)
    return std::nullopt;
  auto id = existing ? existing : world.LoadSceneSnapshot(candidate->world);
  if (!id)
    return std::nullopt;
  SpriteScene result(world, *id);
  result.sprites_ = std::move(candidate->sprites);
  result.colliders_ = std::move(candidate->colliders);
  result.groups_ = std::move(candidate->groups);
  result.masks_ = std::move(candidate->masks);
  result.animators_ = std::move(candidate->animators);
#if defined(NEXORA_HAS_PHYSICS_2D)
  result.bodies_ = std::move(candidate->bodies);
#endif
  return result;
}

bool SpriteScene::SetAnimator(runtime::Id entity, const AnimationGraph &graph) {
  if (!Find(entity) || !ValidateAnimationGraph(graph) ||
      (!animators_.contains(entity) && animators_.size() >= 4096))
    return false;
  const auto bytes = EncodeAnimationGraph(graph);
  std::size_t total = bytes.size();
  for (const auto &[other, value] : animators_)
    if (other != entity)
      total += EncodeAnimationGraph(*value).size();
  if (total > 32 * 1024 * 1024)
    return false;
  auto sprite = *Find(entity);
  const auto state = std::ranges::find(graph.states, graph.entry, &AnimationState::id);
  sprite.source = state->clip.frames.front().source;
  if (!sprite.source) {
    sprite.atlas = state->clip.atlas;
    sprite.region = state->clip.frames.front().region;
  }
  if (!ValidateSprite(sprite))
    return false;
  animators_.insert_or_assign(entity, std::make_shared<const AnimationGraph>(graph));
  sprites_.at(entity) = sprite;
  return true;
}
bool SpriteScene::RemoveAnimator(runtime::Id entity) { return animators_.erase(entity) != 0; }

#if defined(NEXORA_HAS_PHYSICS_2D)
bool SpriteScene::SetBody(runtime::Id entity, physics2d::BodyDef body) {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || scene->state == runtime::SceneState::Unloading ||
      scene->state == runtime::SceneState::Unloaded || !physics2d::ValidateBody(body) ||
      (!bodies_.contains(entity) && bodies_.size() >= 4096) ||
      std::ranges::none_of(scene->entities, [&](const auto &e) { return e.id == entity; }))
    return false;
  bodies_.insert_or_assign(entity, std::move(body));
  return true;
}
bool SpriteScene::RemoveBody(runtime::Id entity) { return bodies_.erase(entity) != 0; }
const physics2d::BodyDef *SpriteScene::FindBody(runtime::Id entity) const noexcept {
  const auto found = bodies_.find(entity);
  return found == bodies_.end() ? nullptr : &found->second;
}
#endif
} // namespace nexora::twod
