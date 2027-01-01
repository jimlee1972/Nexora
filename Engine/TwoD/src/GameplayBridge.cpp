#include "Nexora/TwoD/GameplayBridge.h"
#include "MaskPlan.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Nexora/TwoD/AnimationStateMachine.h"
#include "Nexora/TwoD/GameSpriteSession.h"
#include "Nexora/TwoD/PhysicsSession.h"
#include "Nexora/TwoD/SceneSession.h"
#include "Wire.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <thread>
#include <tuple>

namespace nexora::twod {
namespace {
constexpr auto Ok = NEXORA_GAMEPLAY_OK;
constexpr auto Invalid = NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
constexpr auto Unsupported = NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
constexpr auto Lifecycle = NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
Collider Decode(const NexoraTwoDCollider &v) {
  return {static_cast<ShapeKind>(v.kind),
          {v.offset.x, v.offset.y},
          {v.half_extent.x, v.half_extent.y},
          v.radius,
          v.group,
          v.mask};
}
NexoraTwoDCollider Encode(const Collider &v) {
  return {static_cast<std::uint32_t>(v.kind),
          {v.offset.x, v.offset.y},
          {v.halfExtent.x, v.halfExtent.y},
          v.radius,
          v.group,
          v.mask};
}
Sprite Decode(const NexoraTwoDSprite &v) {
  return {{v.atlas_high, v.atlas_low},
          v.region,
          {v.size.x, v.size.y},
          {v.pivot.x, v.pivot.y},
          {v.color[0], v.color[1], v.color[2], v.color[3]},
          v.layer,
          v.order,
          (v.flags & 1U) != 0,
          (v.flags & 2U) != 0,
          (v.flags & 4U) != 0,
          (v.flags & 8U) != 0};
}
NexoraTwoDSprite Encode(const Sprite &v) {
  return {v.atlas.high,
          v.atlas.low,
          v.region,
          (v.flipX ? 1U : 0U) | (v.flipY ? 2U : 0U) | (v.sortY ? 4U : 0U) | (v.visible ? 8U : 0U),
          {v.size.x, v.size.y},
          {v.pivot.x, v.pivot.y},
          {v.color[0], v.color[1], v.color[2], v.color[3]},
          v.layer,
          v.order};
}
std::optional<Instance> Decode(const NexoraTwoDInstance &v) {
  const auto &t = v.transform;
  auto transform = runtime::NormalizedTransform({t.position.x, t.position.y, t.position.z,
                                                 t.rotation.x, t.rotation.y, t.rotation.z,
                                                 t.rotation.w, t.scale.x, t.scale.y, t.scale.z});
  auto sprite = Decode(v.sprite);
  if (!transform || v.sprite.flags > 15 || !ValidateSprite(sprite))
    return std::nullopt;
  return Instance{*transform, sprite};
}
InstanceHandle Decode(NexoraTwoDInstanceHandle v) { return {v.owner, v.index, v.generation}; }
NexoraTwoDInstance Encode(const Instance &v) {
  const auto &t = v.transform;
  return {{{t.x, t.y, t.z}, {t.qx, t.qy, t.qz, t.qw}, {t.sx, t.sy, t.sz}}, Encode(v.sprite)};
}
Sprite Decode(const NexoraTwoDSourceSpriteV1 &v) {
  auto sprite = Decode(v.sprite);
  if (v.source_high || v.source_low)
    sprite.source = AssetId{v.source_high, v.source_low};
  return sprite;
}
NexoraTwoDSourceSpriteV1 EncodeSource(const Sprite &v) {
  return {Encode(v), v.source ? v.source->high : 0, v.source ? v.source->low : 0};
}
std::optional<Instance> Decode(const NexoraTwoDSourceInstanceV1 &v) {
  const auto &t = v.transform;
  auto transform = runtime::NormalizedTransform({t.position.x, t.position.y, t.position.z,
                                                 t.rotation.x, t.rotation.y, t.rotation.z,
                                                 t.rotation.w, t.scale.x, t.scale.y, t.scale.z});
  auto sprite = Decode(v.sprite);
  if (!transform || v.sprite.sprite.flags > 15 || !ValidateSprite(sprite))
    return std::nullopt;
  return Instance{*transform, sprite};
}
NexoraTwoDSourceInstanceV1 EncodeSource(const Instance &v) {
  const auto &t = v.transform;
  return {{{t.x, t.y, t.z}, {t.qx, t.qy, t.qz, t.qw}, {t.sx, t.sy, t.sz}}, EncodeSource(v.sprite)};
}
} // namespace

struct GameplayBridge::State {
  runtime::World *world;
  SpriteScene *scene{};
  SceneSession *session{};
  GameSpriteSession *game{};
  std::uint64_t revision{};
  runtime::Id primary{};
  ClipResolver clips;
  Tilemap *tiles;
  runtime::Id tileAnchor{};
  bool tileRetired{};
  InstancePool *pool;
  std::thread::id thread{std::this_thread::get_id()};
  bool entered{};
  // A native module may first acquire a table after startup. On a fresh
  // process it might not borrow again until after the next save.
  bool fullCheckpoint{};
  void *vetoContext{};
  ApiVeto veto{};
#if defined(NEXORA_HAS_PHYSICS_2D)
  std::unique_ptr<PhysicsSession> physics;
  PhysicsSession *Physics() {
    if (game)
      return game->Physics();
    if (world->Kind() != runtime::WorldKind::Play)
      return nullptr;
    if (!physics)
      physics = std::make_unique<PhysicsSession>(*world, pool);
    return physics.get();
  }
  std::vector<PhysicsSceneView> PhysicsScenes() const {
    if (game)
      return game->PhysicsScenes();
    std::vector<PhysicsSceneView> views;
    if (session) {
      views.reserve(session->Instances().size());
      for (const auto &instance : session->Instances())
        views.push_back({&instance.sprites, &instance.tiles, 0});
    } else
      views.push_back({scene, Tiles(), tileAnchor});
    return views;
  }
#endif
  NexoraTwoDCamera camera{{0, 0}, 20, 0};
  struct Playback {
    Animator animator;
    AssetId atlas;
    std::shared_ptr<const Clip> owner;
  };
  std::map<runtime::Id, Playback> animations;
  std::set<runtime::Id> knownGroups, knownMasks;
  bool rootsInitialized{};
  std::array<SpatialIndex, 2> indices;
  std::array<bool, 2> ready{};

  State(runtime::World &w, SpriteScene &s, ClipResolver resolve, Tilemap *t, InstancePool *p)
      : world(&w), scene(&s), clips(std::move(resolve)), tiles(t), pool(p),
        indices{SpatialIndex{4}, SpatialIndex{4}} {}

  State(runtime::World &w, SceneSession &s, ClipResolver resolve, InstancePool *p)
      : world(&w), session(&s), revision(s.Revision()), primary(s.Primary()),
        clips(std::move(resolve)), tiles(nullptr), pool(p),
        indices{SpatialIndex{4}, SpatialIndex{4}} {}
  State(runtime::World &w, GameSpriteSession &s, ClipResolver resolve, InstancePool *p)
      : world(&w), game(&s), revision(s.Revision()), primary(s.Primary()),
        clips(std::move(resolve)), tiles(nullptr), pool(p),
        indices{SpatialIndex{4}, SpatialIndex{4}} {}
  SpriteScene *Scene(runtime::Id entity) const {
    return game ? game->FindEntity(entity) : session ? session->FindEntity(entity) : scene;
  }
  Tilemap *Tiles() const {
    return game          ? game->PrimaryTiles()
           : session     ? session->PrimaryTiles()
           : tileRetired ? nullptr
                         : tiles;
  }
  std::optional<std::vector<Shape>> TileShapes() const {
    if (game)
      return game->TileCollisionShapes();
    const auto *map = Tiles();
    if (!map)
      return {};
    if (!tileAnchor)
      return map->CollisionShapes();
    const auto poses = world->SceneWorldPoses(scene->SceneId());
    if (!poses)
      return {};
    for (const auto &pose : *poses)
      if (pose.id == tileAnchor)
        return map->CollisionShapes(pose.matrix);
    return {};
  }
  bool Live(runtime::Id entity) const {
    const auto *metadata = Scene(entity);
    const auto *s = metadata ? world->FindScene(metadata->SceneId()) : nullptr;
    return s && s->state != runtime::SceneState::Unloading &&
           s->state != runtime::SceneState::Unloaded &&
           std::any_of(s->entities.begin(), s->entities.end(),
                       [entity](const auto &e) { return e.id == entity; });
  }
  void Synchronize(bool refreshRoots = false) {
    const auto nextRevision = game ? game->Revision() : session ? session->Revision() : 0;
    if (rootsInitialized && revision == nextRevision && !refreshRoots)
      return;
    std::vector<const SpriteScene *> scenes;
    if (game)
      scenes = game->SpriteScenes();
    else if (session)
      for (const auto &instance : session->Instances())
        scenes.push_back(&instance.sprites);
    else if (scene)
      scenes.push_back(scene);
    std::set<runtime::Id> groups, masks;
    for (const auto *metadata : scenes) {
      for (const auto &[id, settings] : metadata->SortingGroups()) {
        static_cast<void>(settings);
        groups.insert(id);
      }
      for (const auto &[id, settings] : metadata->Masks()) {
        static_cast<void>(settings);
        masks.insert(id);
      }
    }
    const bool retiredGroups =
        std::ranges::any_of(knownGroups, [&](auto id) { return !groups.contains(id); });
    const bool retiredMasks =
        std::ranges::any_of(knownMasks, [&](auto id) { return !masks.contains(id); });
    if (pool && (retiredGroups || retiredMasks))
      pool->ForEach([&](Instance &instance) {
        const auto group = instance.sprite.render.sortingGroup, mask = instance.sprite.mask.root;
        if (group && knownGroups.contains(group) && !groups.contains(group))
          instance.sprite.render.sortingGroup = 0;
        if (mask && knownMasks.contains(mask) && !masks.contains(mask))
          instance.sprite.mask.root = 0;
      });
    knownGroups.swap(groups);
    knownMasks.swap(masks);
    rootsInitialized = true;
    if (revision == nextRevision)
      return;
    ready = {};
    std::erase_if(animations, [&](const auto &entry) { return !Live(entry.first); });
    const auto current = game ? game->Primary() : session->Primary();
    if (primary != current)
      camera = {{0, 0}, 20, 0};
    primary = current;
    revision = nextRevision;
  }
  template <class F> static int32_t Call(void *opaque, F &&f) noexcept {
    if (!opaque)
      return Invalid;
    auto &s = *static_cast<State *>(opaque);
    if (s.thread != std::this_thread::get_id() || s.entered || (s.game && !s.game->Available()))
      return Lifecycle;
    s.entered = true;
    struct Leave {
      bool &flag;
      ~Leave() { flag = false; }
    } leave{s.entered};
    if (s.veto && s.veto(s.vetoContext))
      return Lifecycle;
    try {
      s.Synchronize();
      return f(s);
    } catch (...) {
      return Lifecycle;
    }
  }
  int32_t Source(std::uint32_t source) const {
    if (source > 1)
      return Invalid;
    if (source == 1 && !Tiles())
      return Unsupported;
    return Ok;
  }
  int32_t SetSprite(runtime::Id id, const Sprite *value, bool preserveRender = true) {
    if (!Live(id))
      return Invalid;
    if (!value) {
      Scene(id)->Remove(id);
      animations.erase(id);
      machines.erase(AnimatorKey{0, id, 0, 0});
      return Ok;
    }
    auto candidate = *value;
    if (preserveRender)
      if (const auto *current = Scene(id)->Find(id)) {
        candidate.render = current->render;
        candidate.mask = current->mask;
      }
    if (!Scene(id)->Set(id, candidate))
      return Invalid;
    const auto it = animations.find(id);
    if (it != animations.end()) {
      const auto source = it->second.animator.SourceId();
      if (source ? value->source != source : value->source || it->second.atlas != value->atlas)
        animations.erase(it);
    }
    return Ok;
  }
#include "AnimatorApi.inl"
#include "MaskApi.inl"
#include "RenderApi.inl"
#if defined(NEXORA_HAS_PHYSICS_2D)
#include "PhysicsApi.inl"
#endif
  NexoraTwoDSourceApiV1 SourceApi() {
    NexoraTwoDSourceApiV1 api{};
    api.struct_size = sizeof(api);
    api.abi_version = 1;
    api.context = this;
    api.set_sprite = [](void *p, uint64_t id, const NexoraTwoDSourceSpriteV1 *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v)
          return s.SetSprite(id, nullptr);
        if (v->sprite.flags > 15)
          return Invalid;
        const auto value = Decode(*v);
        return s.SetSprite(id, &value);
      });
    };
    api.get_sprite = [](void *p, uint64_t id, NexoraTwoDSourceSpriteV1 *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v || !s.Live(id))
          return Invalid;
        const auto *sprite = s.Scene(id)->Find(id);
        if (!sprite)
          return Invalid;
        *v = EncodeSource(*sprite);
        return Ok;
      });
    };
    api.create_instances = [](void *p, const NexoraTwoDSourceInstanceV1 *v, uint32_t count,
                              NexoraTwoDInstanceHandle *handles) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !handles)))
          return Invalid;
        std::vector<Instance> instances;
        instances.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          const auto value = Decode(v[i]);
          if (!value)
            return Invalid;
          instances.push_back(*value);
        }
        const auto created = s.pool->Create(instances);
        if (!created)
          return Invalid;
        for (std::size_t i = 0; i < created->size(); ++i) {
          const auto h = (*created)[i];
          handles[i] = {h.owner, h.index, h.generation};
        }
        return Ok;
      });
    };
    api.read_instances = [](void *p, const NexoraTwoDInstanceHandle *v, uint32_t count,
                            NexoraTwoDSourceInstanceV1 *values) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !values)))
          return Invalid;
        if (!count)
          return Ok;
        std::vector<NexoraTwoDSourceInstanceV1> copies;
        copies.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          const auto *value = s.pool->Find(Decode(v[i]));
          if (!value)
            return Invalid;
          copies.push_back(EncodeSource(*value));
        }
        std::copy(copies.begin(), copies.end(), values);
        return Ok;
      });
    };
    api.write_instances = [](void *p, const NexoraTwoDInstanceHandle *v, uint32_t count,
                             const NexoraTwoDSourceInstanceV1 *values) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !values)))
          return Invalid;
        std::vector<std::pair<Instance *, Instance>> updates;
        updates.reserve(count);
        std::set<std::uint32_t> seen;
        for (uint32_t i = 0; i < count; ++i) {
          auto *target = s.pool->Find(Decode(v[i]));
          auto value = Decode(values[i]);
          if (!target || !value || !seen.insert(v[i].index).second)
            return Invalid;
          value->sprite.render = target->sprite.render;
          value->sprite.mask = target->sprite.mask;
          if (!ValidateSprite(value->sprite))
            return Invalid;
          updates.emplace_back(target, *value);
        }
        for (const auto &[target, value] : updates)
          *target = value;
        return Ok;
      });
    };
    return api;
  }
  static int32_t GetSources(void *p, NexoraTwoDSourceApiV1 *output) noexcept {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output)
        return Invalid;
      if (output->struct_size < sizeof(*output))
        return Unsupported;
      *output = s.SourceApi();
      return Ok;
    });
  }
  NexoraTwoDApiV1 Api() {
    NexoraTwoDApiV1 api{};
    api.struct_size = sizeof(api);
    api.abi_version = NEXORA_2D_API_VERSION;
    api.context = this;
    api.set_sprite = [](void *p, uint64_t id, const NexoraTwoDSprite *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v)
          return s.SetSprite(id, nullptr);
        if (v->flags > 15)
          return Invalid;
        const auto value = Decode(*v);
        return s.SetSprite(id, &value);
      });
    };
    api.get_sprite = [](void *p, uint64_t id, NexoraTwoDSprite *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v || !s.Live(id))
          return Invalid;
        const auto *sprite = s.Scene(id)->Find(id);
        if (!sprite)
          return Invalid;
        if (sprite->source.has_value())
          return Unsupported;
        *v = Encode(*sprite);
        return Ok;
      });
    };
    api.set_collider = [](void *p, uint64_t id, const NexoraTwoDCollider *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.Live(id))
          return Invalid;
        if (v && (v->kind > 1 || !s.Scene(id)->SetCollider(id, Decode(*v))))
          return Invalid;
        if (!v)
          s.Scene(id)->RemoveCollider(id);
        s.ready[0] = false;
        return Ok;
      });
    };
    api.get_collider = [](void *p, uint64_t id, NexoraTwoDCollider *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v || !s.Live(id))
          return Invalid;
        const auto *c = s.Scene(id)->FindCollider(id);
        if (!c)
          return Invalid;
        *v = Encode(*c);
        return Ok;
      });
    };
    api.set_camera = [](void *p, const NexoraTwoDCamera *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v || !std::isfinite(v->center.x) || !std::isfinite(v->center.y) ||
            std::abs(v->center.x) > 1e6F || std::abs(v->center.y) > 1e6F ||
            !std::isfinite(v->vertical_size) || v->vertical_size < 0.00001F ||
            v->vertical_size > 1e6F || !std::isfinite(v->rotation_radians) ||
            std::abs(v->rotation_radians) > 1e6F)
          return Invalid;
        s.camera = *v;
        return Ok;
      });
    };
    api.get_camera = [](void *p, NexoraTwoDCamera *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!v)
          return Invalid;
        *v = s.camera;
        return Ok;
      });
    };
    api.play_animation = [](void *p, uint64_t id, uint64_t hi, uint64_t lo, double speed) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.Live(id) || !s.Scene(id)->Find(id) || (!hi && !lo) || !std::isfinite(speed) ||
            speed <= 0 || speed > 1000)
          return Invalid;
        if (!s.clips)
          return Unsupported;
        const auto clip = s.clips({hi, lo});
        if (!clip)
          return Unsupported;
        const auto *current = s.Scene(id)->Find(id);
        if (!s.Live(id) || !current)
          return Invalid;
        const bool sources = ClipUsesSources(*clip);
        if (sources != current->source.has_value())
          return Unsupported;
        Playback playback;
        playback.atlas = clip->atlas;
        if (sources || s.game)
          playback.owner = clip;
        if (clip->id != AssetId{hi, lo} || (!sources && clip->atlas != current->atlas) ||
            !playback.animator.Play(*clip, speed))
          return Invalid;
        auto sprite = *current;
        if (sources)
          sprite.source = playback.animator.SourceId();
        else
          sprite.region = *playback.animator.RegionId();
        s.animations.insert_or_assign(id, std::move(playback));
        s.machines.erase(AnimatorKey{0, id, 0, 0});
        s.Scene(id)->RemoveAnimator(id);
        s.Scene(id)->Set(id, sprite);
        return Ok;
      });
    };
    api.pause_animation = [](void *p, uint64_t id, uint32_t paused) {
      return Call(p, [&](auto &s) -> int32_t {
        auto it = s.animations.find(id);
        if (paused > 1 || !s.Live(id) || it == s.animations.end())
          return Invalid;
        it->second.animator.Pause(paused != 0);
        return Ok;
      });
    };
    api.advance_animation = [](void *p, uint64_t id, double delta, NexoraTwoDEvent *events,
                               uint32_t capacity, NexoraTwoDAnimationResult *result) {
      return Call(p, [&](auto &s) -> int32_t {
        auto it = s.animations.find(id);
        if (!result || (!events && capacity) || capacity > 65536 || !s.Live(id) ||
            !s.Scene(id)->Find(id) || it == s.animations.end())
          return Invalid;
        const auto current_source = it->second.animator.SourceId();
        if (s.Scene(id)->Find(id)->source != current_source)
          return Unsupported;
        auto candidate = it->second.animator;
        auto update = candidate.Advance(delta);
        if (!update)
          return Invalid;
        const NexoraTwoDAnimationResult value{update->region, update->finished ? 1U : 0U,
                                              static_cast<uint32_t>(update->events.size()), 0};
        // Count-only probes and insufficient capacity never consume time/events.
        if (!events || capacity < update->events.size()) {
          *result = value;
          return events ? Unsupported : Ok;
        }
        auto sprite = *s.Scene(id)->Find(id);
        if (update->source)
          sprite.source = update->source;
        else
          sprite.region = update->region;
        if (!s.Scene(id)->Set(id, sprite))
          return Invalid;
        it->second.animator = std::move(candidate);
        for (std::size_t i = 0; i < update->events.size(); ++i) {
          events[i] = {};
          events[i].length = static_cast<uint32_t>(update->events[i].size());
          std::memcpy(events[i].name, update->events[i].data(), events[i].length);
        }
        *result = value;
        return Ok;
      });
    };
    api.rebuild_queries = [](void *p, uint32_t source) {
      return Call(p, [&](auto &s) -> int32_t {
        const auto status = s.Source(source);
        if (status != Ok)
          return status;
        auto shapes = source      ? s.TileShapes()
                      : s.game    ? s.game->CollisionShapes()
                      : s.session ? s.session->CollisionShapes()
                                  : s.scene->CollisionShapes();
        if (!shapes || !s.indices[source].Build(*shapes))
          return Invalid;
        s.ready[source] = true;
        return Ok;
      });
    };
    api.overlap = [](void *p, uint32_t source, const NexoraTwoDShape *v, uint64_t *hits,
                     uint32_t capacity, uint32_t *count) {
      return Call(p, [&](auto &s) -> int32_t {
        const auto status = s.Source(source);
        if (status != Ok)
          return status;
        if (!v || !count || (!hits && capacity) || capacity > 100000 || v->geometry.kind > 1)
          return Invalid;
        const auto c = Decode(v->geometry);
        Shape shape{v->exclude_id, c.kind, c.offset, c.halfExtent, c.radius, c.group, c.mask};
        if (!ValidateShape(shape))
          return Invalid;
        if (!s.ready[source])
          return Lifecycle;
        auto result = s.indices[source].Query(shape);
        *count = static_cast<uint32_t>(result.size());
        if (!hits)
          return Ok;
        if (capacity < result.size())
          return Unsupported;
        std::copy(result.begin(), result.end(), hits);
        return Ok;
      });
    };
    api.sweep = [](void *p, uint32_t source, const NexoraTwoDSweep *v, NexoraTwoDHit *hits,
                   uint32_t capacity, uint32_t *count) {
      return Call(p, [&](auto &s) -> int32_t {
        const auto status = s.Source(source);
        if (status != Ok)
          return status;
        if (!v || !count || (!hits && capacity) || capacity > 100000)
          return Invalid;
        auto validPoint = [](NexoraVec2 point) {
          return std::isfinite(point.x) && std::isfinite(point.y) && std::abs(point.x) <= 1e6F &&
                 std::abs(point.y) <= 1e6F;
        };
        if (!validPoint(v->from) || !validPoint(v->to) || !std::isfinite(v->radius) ||
            v->radius < 0 || v->radius > 1e6F)
          return Invalid;
        if (!s.ready[source])
          return Lifecycle;
        auto result = s.indices[source].Sweep({v->from.x, v->from.y}, {v->to.x, v->to.y}, v->radius,
                                              v->group, v->mask);
        *count = static_cast<uint32_t>(result.size());
        if (!hits)
          return Ok;
        if (capacity < result.size())
          return Unsupported;
        for (std::size_t i = 0; i < result.size(); ++i)
          hits[i] = {result[i].id, result[i].fraction};
        return Ok;
      });
    };
    api.paint_tiles = [](void *p, const NexoraTwoDTile *v, uint32_t count) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.Tiles())
          return Unsupported;
        if ((!v && count) || count > 100000)
          return Invalid;
        std::vector<Tile> tiles;
        tiles.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          if (v[i].collision > 1)
            return Invalid;
          if (s.game && v[i].region) {
            const auto atlas = s.game->Assets().ResolveAtlas(s.Tiles()->atlas);
            if (!atlas || !atlas->Find(v[i].region))
              return Invalid;
          }
          tiles.push_back({v[i].x, v[i].y, v[i].layer, v[i].region, v[i].collision != 0});
        }
        if (!s.Tiles()->Paint(tiles))
          return Invalid;
        s.ready[1] = false;
        return Ok;
      });
    };
    api.set_chunk_loaded = [](void *p, int32_t x, int32_t y, uint32_t loaded) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.Tiles())
          return Unsupported;
        if (loaded > 1 || !s.Tiles()->SetChunkLoaded({x, y}, loaded != 0))
          return Invalid;
        s.ready[1] = false;
        return Ok;
      });
    };
    api.get_tile = [](void *p, int32_t x, int32_t y, int32_t layer, NexoraTwoDTile *v) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.Tiles())
          return Unsupported;
        if (!v)
          return Invalid;
        auto it = s.Tiles()->Tiles().find({layer, y, x});
        if (it == s.Tiles()->Tiles().end())
          return Invalid;
        const auto &t = it->second;
        *v = {t.x, t.y, t.layer, t.region, t.collision ? 1U : 0U};
        return Ok;
      });
    };
    api.create_instances = [](void *p, const NexoraTwoDInstance *v, uint32_t count,
                              NexoraTwoDInstanceHandle *handles) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !handles)))
          return Invalid;
        std::vector<Instance> instances;
        instances.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          auto value = Decode(v[i]);
          if (!value)
            return Invalid;
          instances.push_back(*value);
        }
        auto created = s.pool->Create(instances);
        if (!created)
          return Invalid;
        for (std::size_t i = 0; i < created->size(); ++i) {
          const auto h = (*created)[i];
          handles[i] = {h.owner, h.index, h.generation};
        }
        return Ok;
      });
    };
    api.destroy_instances = [](void *p, const NexoraTwoDInstanceHandle *v, uint32_t count) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && !v))
          return Invalid;
        std::vector<InstanceHandle> handles;
        handles.reserve(count);
        for (uint32_t i = 0; i < count; ++i)
          handles.push_back(Decode(v[i]));
        return s.pool->Destroy(handles) ? Ok : Invalid;
      });
    };
    api.read_instances = [](void *p, const NexoraTwoDInstanceHandle *v, uint32_t count,
                            NexoraTwoDInstance *values) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !values)))
          return Invalid;
        if (!count)
          return Ok;
        std::vector<NexoraTwoDInstance> copies;
        copies.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
          const auto *value = s.pool->Find(Decode(v[i]));
          if (!value)
            return Invalid;
          if (value->sprite.source.has_value())
            return Unsupported;
          copies.push_back(Encode(*value));
        }
        std::copy(copies.begin(), copies.end(), values);
        return Ok;
      });
    };
    api.write_instances = [](void *p, const NexoraTwoDInstanceHandle *v, uint32_t count,
                             const NexoraTwoDInstance *values) {
      return Call(p, [&](auto &s) -> int32_t {
        if (!s.pool)
          return Unsupported;
        if (count > 100000 || (count && (!v || !values)))
          return Invalid;
        std::vector<std::pair<Instance *, Instance>> updates;
        updates.reserve(count);
        std::set<std::uint32_t> seen;
        for (uint32_t i = 0; i < count; ++i) {
          auto *target = s.pool->Find(Decode(v[i]));
          auto value = Decode(values[i]);
          if (!target || !value || !seen.insert(v[i].index).second)
            return Invalid;
          value->sprite.render = target->sprite.render;
          value->sprite.mask = target->sprite.mask;
          if (!ValidateSprite(value->sprite))
            return Invalid;
          updates.emplace_back(target, *value);
        }
        for (const auto &[target, value] : updates)
          *target = value;
        return Ok;
      });
    };
    api.get_source_api = GetSources;
    api.get_extension_api = GetExtension;
    return api;
  }
};

GameplayBridge::GameplayBridge(runtime::World &world, SpriteScene &scene, ClipResolver clips,
                               Tilemap *tiles, InstancePool *pool)
    : state_(std::make_unique<State>(world, scene, std::move(clips), tiles, pool)) {
  if (&scene.WorldOwner() != &world)
    throw std::invalid_argument("2D gameplay scene must belong to the supplied World");
}
GameplayBridge::GameplayBridge(runtime::World &world, SceneSession &session, ClipResolver clips,
                               InstancePool *pool)
    : state_(std::make_unique<State>(world, session, std::move(clips), pool)) {
  if (&session.WorldOwner() != &world)
    throw std::invalid_argument("2D scene session must belong to the supplied World");
}
GameplayBridge::~GameplayBridge() = default;
bool GameplayBridge::SetTilemapAnchor(runtime::Id anchor) noexcept {
  if (!CanStage() || state_->game || state_->session || !state_->tiles ||
      (anchor && !state_->Live(anchor)))
    return false;
  state_->tileAnchor = anchor;
  state_->tileRetired = false;
  state_->ready[1] = false;
  return true;
}

struct GameplayBridge::AssetUpdate final {
  ClipResolver clips;
  std::map<runtime::Id, State::Playback> animations;
  std::map<State::AnimatorKey, State::MachineBinding> machines;
  std::map<const Sprite *, Sprite> pooled;
};
std::shared_ptr<GameplayBridge::AssetUpdate>
GameplayBridge::StageAssets(const GameSpriteAssets &assets,
                            std::unordered_map<runtime::Id, Sprite> &sprites, std::string *error) {
  auto update = std::make_shared<AssetUpdate>();
  update->clips = assets.ClipLookup();
  update->animations = state_->animations;
  update->machines = state_->machines;
  std::erase_if(update->animations,
                [&](const auto &entry) { return !sprites.contains(entry.first); });
  for (auto &[id, playback] : update->animations) {
    const auto clip = playback.owner ? assets.ResolveClip(playback.owner->id) : nullptr;
    if (!clip || (clip != playback.owner && !playback.animator.RebindClip(*clip))) {
      if (error)
        *error = "Reimport would remove or invalidate a playing Clip.";
      return {};
    }
    if (clip == playback.owner)
      continue;
    auto &sprite = sprites.at(id);
    sprite.source = playback.animator.SourceId();
    if (!sprite.source) {
      sprite.atlas = clip->atlas;
      sprite.region = *playback.animator.RegionId();
    }
    playback.owner = clip;
    playback.atlas = clip->atlas;
  }
  std::erase_if(update->machines,
                [&](const auto &entry) { return !state_->AnimatorSprite(entry.first); });
  for (auto &[key, binding] : update->machines) {
    auto graph = binding.machine.Graph();
    for (auto &entry : graph.states) {
      const auto next = assets.ResolveClip(entry.clip.id);
      const auto previous = state_->clips ? state_->clips(entry.clip.id) : nullptr;
      if (!next && previous) {
        if (error)
          *error = "Reimport would remove an animation state-machine Clip.";
        return {};
      }
      if (next)
        entry.clip = *next;
      for (const auto &frame : entry.clip.frames) {
        if (frame.source) {
          if (!assets.Source(*frame.source)) {
            if (error)
              *error = "Reimport would remove an animation state-machine Sprite source.";
            return {};
          }
        } else {
          const auto atlas = assets.ResolveAtlas(entry.clip.atlas);
          if (!atlas || !atlas->Find(frame.region)) {
            if (error)
              *error = "Reimport would invalidate an animation state-machine Atlas region.";
            return {};
          }
        }
      }
    }
    if (!binding.machine.Rebind(graph)) {
      if (error)
        *error = "Reimport would invalidate an animation state-machine clock.";
      return {};
    }
    binding.graphBytes = EncodeAnimationGraph(graph).size();
    const auto sampled = state_->AnimatorSample(key, binding.machine);
    if (!sampled)
      return {};
    if (std::get<0>(key) == 0) {
      const auto target = sprites.find(std::get<1>(key));
      if (target == sprites.end())
        return {};
      target->second = *sampled;
    } else
      update->pooled.emplace(state_->AnimatorSprite(key), *sampled);
  }
  std::size_t graphBytes{};
  for (const auto &[key, binding] : update->machines) {
    static_cast<void>(key);
    if (binding.graphBytes > 64 * 1024 * 1024 - graphBytes) {
      if (error)
        *error = "Reimport exceeds the animation graph retention budget.";
      return {};
    }
    graphBytes += binding.graphBytes;
  }
  return update;
}
const Sprite *GameplayBridge::StagedPoolSprite(const AssetUpdate &update,
                                               const Sprite *current) const noexcept {
  const auto found = update.pooled.find(current);
  return found == update.pooled.end() ? current : &found->second;
}
std::vector<AssetId> GameplayBridge::PlaybackRoots() const {
  std::set<std::pair<std::uint64_t, std::uint64_t>> unique;
  for (const auto &[id, playback] : state_->animations) {
    static_cast<void>(id);
    if (playback.owner)
      unique.emplace(playback.owner->id.high, playback.owner->id.low);
  }
  for (const auto &[key, binding] : state_->machines) {
    if (!state_->AnimatorSprite(key))
      continue;
    for (const auto &entry : binding.machine.Graph().states) {
      if (state_->clips && state_->clips(entry.clip.id))
        unique.emplace(entry.clip.id.high, entry.clip.id.low);
      else
        for (auto id : ClipDependencies(entry.clip))
          unique.emplace(id.high, id.low);
    }
  }
  std::vector<AssetId> result;
  for (const auto &[high, low] : unique)
    result.push_back({high, low});
  return result;
}
void GameplayBridge::CommitAssets(AssetUpdate &update) noexcept {
  state_->clips.swap(update.clips);
  state_->animations.swap(update.animations);
  state_->machines.swap(update.machines);
  for (const auto &[destination, sprite] : update.pooled)
    *const_cast<Sprite *>(destination) = sprite;
}
bool GameplayBridge::HasPlayback(runtime::Id id) const noexcept {
  return state_->animations.contains(id) ||
         state_->machines.contains(State::AnimatorKey{0, id, 0, 0});
}
GameplayBridge::GameplayBridge(runtime::World &world, GameSpriteSession &session,
                               ClipResolver clips, InstancePool *pool)
    : state_(std::make_unique<State>(world, session, std::move(clips), pool)) {
  if (&session.WorldOwner() != &world)
    throw std::invalid_argument("Main game Sprite session must belong to the supplied World");
}
bool GameplayBridge::CanStage() const noexcept {
  return state_->thread == std::this_thread::get_id() && !state_->entered;
}
void GameplayBridge::CopyStagedState(GameplayBridge &destination) const {
  auto &target = *destination.state_;
  target.vetoContext = state_->vetoContext;
  target.veto = state_->veto;
  target.clips = state_->clips;
  target.revision = state_->revision;
  target.primary = state_->primary;
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (state_->physics) {
    target.physics = state_->physics->Fork(*target.world, target.pool);
    if (!target.physics)
      throw std::runtime_error("Physics2D reload branch is unavailable");
  }
#endif
  target.camera = state_->camera;
  target.tileAnchor = state_->tileAnchor;
  target.tileRetired = state_->tileRetired;
  target.knownGroups = state_->knownGroups;
  target.knownMasks = state_->knownMasks;
  target.rootsInitialized = state_->rootsInitialized;
  target.animations = state_->animations;
  target.machines = state_->machines;
  target.indices = state_->indices;
  target.ready = state_->ready;
}
void GameplayBridge::RebindGameWorld(runtime::World &world) noexcept {
  // Only the owning GameSpriteSession can call this after complete metadata admission.
  state_->world = &world;
}
std::unique_ptr<GameplayBridge> GameplayBridge::ForkForReload(runtime::World &world,
                                                              SpriteScene &scene, Tilemap *tiles,
                                                              InstancePool *pool) const {
  if (state_->thread != std::this_thread::get_id() || state_->entered || state_->session ||
      state_->game)
    return {};
  const auto *record = world.FindScene(scene.SceneId());
  if (&world == state_->world || &scene == state_->scene ||
      state_->world->Kind() != runtime::WorldKind::Play ||
      world.Kind() != runtime::WorldKind::Play || &scene.WorldOwner() != &world ||
      scene.SceneId() != state_->scene->SceneId() || bool(tiles) != bool(state_->tiles) ||
      bool(pool) != bool(state_->pool) || (tiles && tiles == state_->tiles) ||
      (pool && (pool == state_->pool || pool->owner_ != state_->pool->owner_)) || !record ||
      record->state == runtime::SceneState::Unloaded ||
      record->state == runtime::SceneState::Unloading)
    return {};
  auto branch = std::make_unique<GameplayBridge>(world, scene, state_->clips, tiles, pool);
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (state_->physics) {
    branch->state_->physics = state_->physics->Fork(world, pool);
    if (!branch->state_->physics)
      return {};
  }
#endif
  branch->state_->tileAnchor = state_->tileAnchor;
  branch->state_->tileRetired = state_->tileRetired;
  branch->state_->camera = state_->camera;
  branch->state_->knownGroups = state_->knownGroups;
  branch->state_->knownMasks = state_->knownMasks;
  branch->state_->rootsInitialized = state_->rootsInitialized;
  branch->state_->animations = state_->animations;
  branch->state_->machines = state_->machines;
  branch->state_->indices = state_->indices;
  branch->state_->ready = state_->ready;
  return branch;
}
bool GameplayBridge::RebindForReload(runtime::World &world, SpriteScene &scene, Tilemap *tiles,
                                     InstancePool *pool) noexcept {
  if (state_->thread != std::this_thread::get_id() || state_->entered || state_->session ||
      state_->game)
    return false;
  const auto *record = world.FindScene(scene.SceneId());
  if (state_->world->Kind() != runtime::WorldKind::Play ||
      world.Kind() != runtime::WorldKind::Play || &scene.WorldOwner() != &world ||
      scene.SceneId() != state_->scene->SceneId() || bool(tiles) != bool(state_->tiles) ||
      bool(pool) != bool(state_->pool) || (pool && pool->owner_ != state_->pool->owner_) ||
      !record || record->state == runtime::SceneState::Unloaded ||
      record->state == runtime::SceneState::Unloading)
    return false;
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (state_->physics && !state_->physics->Rebind(world, pool))
    return false;
#endif
  state_->world = &world;
  state_->scene = &scene;
  state_->tiles = tiles;
  state_->pool = pool;
  return true;
}
bool GameplayBridge::SetApiVeto(void *context, ApiVeto veto) noexcept {
  if (!CanStage() || (veto && !context))
    return false;
  state_->vetoContext = context;
  state_->veto = veto;
  return true;
}
int32_t GameplayBridge::GetApi(NexoraTwoDApiV1 *output) noexcept {
  return State::Call(state_.get(), [&](auto &s) -> int32_t {
    if (!output)
      return Invalid;
    if (output->struct_size < NEXORA_2D_API_V1_BASE_SIZE)
      return Unsupported;
    auto api = s.Api();
    const auto bytes = output->struct_size >= sizeof(api) ? sizeof(api)
                       : output->struct_size >= NEXORA_2D_API_V1_SOURCE_SIZE
                           ? NEXORA_2D_API_V1_SOURCE_SIZE
                           : NEXORA_2D_API_V1_BASE_SIZE;
    api.struct_size = static_cast<uint32_t>(bytes);
    std::memcpy(output, &api, bytes);
    s.fullCheckpoint = true;
    return Ok;
  });
}
int32_t GameplayBridge::GetSourceApi(NexoraTwoDSourceApiV1 *output) noexcept {
  const auto result = State::GetSources(state_.get(), output);
  if (result == Ok)
    state_->fullCheckpoint = true;
  return result;
}
int32_t GameplayBridge::GetExtensionApi(std::uint64_t kind, std::uint32_t version, void *output,
                                        std::uint32_t capacity) noexcept {
  const auto result = State::GetExtension(state_.get(), kind, version, output, capacity);
  if (result == Ok)
    state_->fullCheckpoint = true;
  return result;
}
Camera GameplayBridge::RenderCamera(std::uint32_t width, std::uint32_t height) const {
  if (state_->thread != std::this_thread::get_id())
    throw std::logic_error("2D gameplay camera requires owner thread");
  state_->Synchronize();
  const auto &c = state_->camera;
  return {{c.center.x, c.center.y}, c.vertical_size, c.rotation_radians, width, height};
}
void GameplayBridge::ForgetEntity(runtime::Id entity) {
  if (state_->thread != std::this_thread::get_id() || state_->entered)
    throw std::logic_error("2D gameplay teardown requires serialized owner thread");
  const auto *owner = state_->Scene(entity);
  const bool group = owner && owner->FindSortingGroup(entity);
  const bool mask = owner && owner->Masks().contains(entity);
  if (state_->game)
    state_->game->ForgetEntity(entity);
  else if (state_->session)
    state_->session->ForgetEntity(entity);
  else {
    state_->scene->ForgetEntity(entity);
  }
  if ((group || mask) && !state_->game && state_->pool)
    state_->pool->ForEach([&](Instance &value) {
      if (group && value.sprite.render.sortingGroup == entity)
        value.sprite.render.sortingGroup = 0;
      if (mask && value.sprite.mask.root == entity)
        value.sprite.mask.root = 0;
    });
#if defined(NEXORA_HAS_PHYSICS_2D)
  if (state_->physics)
    state_->physics->ForgetEntity(entity);
#endif
  state_->animations.erase(entity);
  state_->machines.erase(State::AnimatorKey{0, entity, 0, 0});
  if (entity == state_->tileAnchor) {
    state_->tileRetired = true;
    state_->ready[1] = false;
  }
  state_->ready[0] = false;
}

bool GameplayBridge::PrepareAnimations() { return CanStage() && state_->AdvanceMachines(0, true); }
std::optional<Bytes> GameplayBridge::Checkpoint() const {
  if (!CanStage() || !state_->game)
    return {};
  auto &s = *state_;
  s.Synchronize(true);
  detail::Writer w;
  w.Float(s.camera.center.x);
  w.Float(s.camera.center.y);
  w.Float(s.camera.vertical_size);
  w.Float(s.camera.rotation_radians);
  // A published query index can intentionally lag scene edits until the next rebuild.
  for (size_t i = 0; i < s.ready.size(); ++i) {
    w.U32(s.ready[i]);
    if (!s.ready[i])
      continue;
    const auto &shapes = s.indices[i].shapes_;
    if (!w.Size32(shapes.size()))
      return {};
    for (const auto &v : shapes) {
      w.U64(v.id);
      w.U32(static_cast<unsigned>(v.kind));
      w.Float(v.center.x);
      w.Float(v.center.y);
      w.Float(v.halfExtent.x);
      w.Float(v.halfExtent.y);
      w.Float(v.radius);
      w.U32(v.group);
      w.U32(v.mask);
    }
  }
  if (!w.Size32(s.animations.size()))
    return {};
  for (const auto &[id, v] : s.animations) {
    const auto &a = v.animator;
    if (!a.ready_ || !s.Live(id))
      return {};
    w.U64(id);
    w.Id(a.clip_.id);
    if (!w.Size32(a.frame_))
      return {};
    w.Double(a.elapsed_);
    w.Double(a.speed_);
    w.U32(a.paused_);
    w.U32(a.finished_);
  }
  if (!w.Size32(s.machines.size()))
    return {};
  for (const auto &[key, b] : s.machines) {
    if (!s.AnimatorSprite(key) || !b.events)
      return {};
    auto [kind, id, index, generation] = key;
    w.U32(kind);
    w.U64(id);
    w.U32(index);
    w.U32(generation);
    w.U32(b.automatic);
    w.U32(bool(b.authored));
    if (!b.authored) {
      auto graph = EncodeAnimationGraph(b.machine.Graph());
      if (graph.empty())
        return {};
      w.Data(graph);
    }
    auto saved = b.machine.Save();
    if (saved.empty())
      return {};
    w.Data(saved);
    w.Data(*b.events);
    if (w.bytes.size() > foundation::kCheckpointSectionBytes)
      return {};
  }
  return std::move(w.bytes);
}

bool GameplayBridge::RestoreCheckpoint(std::span<const std::byte> bytes) {
  if (!CanStage() || !state_->game)
    return false;
  auto &s = *state_;
  detail::Reader r(bytes);
  s.knownMasks.clear();
  s.knownGroups.clear();
  s.animations.clear();
  s.machines.clear();
  s.Synchronize(true);
  NexoraTwoDCamera camera{{r.Float(), r.Float()}, r.Float(), r.Float()};
  if (s.Api().set_camera(&s, &camera) != Ok)
    return false;
  for (size_t i = 0; i < s.ready.size(); ++i) {
    auto ready = r.U32();
    if (ready > 1)
      return false;
    s.ready[i] = ready;
    if (!ready)
      continue;
    auto count = r.U32();
    if (count > bytes.size() / 40)
      return false;
    std::vector<Shape> shapes(count);
    for (auto &v : shapes) {
      v.id = r.U64();
      auto kind = r.U32();
      if (kind > 1)
        return false;
      v.kind = static_cast<ShapeKind>(kind);
      v.center = {r.Float(), r.Float()};
      v.halfExtent = {r.Float(), r.Float()};
      v.radius = r.Float();
      v.group = r.U32();
      v.mask = r.U32();
    }
    if (!r.Valid() || !s.indices[i].Build(shapes))
      return false;
  }
  auto count = r.U32();
  if (count > bytes.size() / 52)
    return false;
  for (unsigned i = 0; i < count; ++i) {
    auto id = r.U64();
    auto asset = r.Id();
    auto frame = r.U32();
    auto elapsed = r.Double(), speed = r.Double();
    auto paused = r.U32(), finished = r.U32();
    if (!r.Valid() || !s.Live(id) || !s.Scene(id)->Find(id) || !s.clips || paused > 1 ||
        finished > 1)
      return false;
    State::Playback v;
    v.owner = s.clips(asset);
    if (!v.owner || v.owner->id != asset || frame >= v.owner->frames.size() ||
        !std::isfinite(elapsed) || elapsed < 0 || elapsed > v.owner->frames[frame].seconds ||
        !v.animator.Play(*v.owner, speed))
      return false;
    v.atlas = v.owner->atlas;
    v.animator.frame_ = frame;
    v.animator.elapsed_ = elapsed;
    v.animator.paused_ = paused;
    v.animator.finished_ = finished;
    if (!s.animations.emplace(id, std::move(v)).second)
      return false;
  }
  count = r.U32();
  if (count > 4096)
    return false;
  size_t total{};
  for (unsigned i = 0; i < count; ++i) {
    State::AnimatorKey key{r.U32(), r.U64(), r.U32(), r.U32()};
    auto automatic = r.U32(), authored = r.U32();
    if (!r.Valid() || automatic > 1 || authored > 1 || std::get<0>(key) > 1 ||
        !s.AnimatorSprite(key))
      return false;
    State::MachineBinding b;
    b.automatic = automatic;
    if (authored) {
      if (std::get<0>(key))
        return false;
      auto id = std::get<1>(key);
      const auto &graphs = s.Scene(id)->Animators();
      auto it = graphs.find(id);
      if (it == graphs.end() || !b.machine.Bind(*it->second))
        return false;
      b.authored = it->second;
      b.graphBytes = EncodeAnimationGraph(*b.authored).size();
    } else {
      auto data = r.Data();
      auto graph = DecodeAnimationGraph(data);
      if (!graph || !b.machine.Bind(*graph))
        return false;
      b.graphBytes = data.size();
    }
    total += b.graphBytes;
    if (total > (64u << 20) || !b.machine.Restore(r.Data()))
      return false;
    auto events = r.Data();
    if (!r.Valid() || events.empty())
      return false;
    b.events = std::make_shared<const Bytes>(events.begin(), events.end());
    if (!s.machines.emplace(key, std::move(b)).second)
      return false;
  }
  if (!r.Done())
    return false;
  s.fullCheckpoint = true;
  return true;
}

std::optional<Bytes> GameplayBridge::SaveAuthoredPlayback() const {
  // Rebuilding metadata from the package would revive a deleted source subtree.
  if (!CanStage() || !state_->game || state_->fullCheckpoint || !state_->animations.empty() ||
      !state_->game->ValidateBindings() || !state_->game->HasAllAuthoredEntities())
    return {};
  // An emptied native pool can still carry generations and free-list order.
  if (state_->pool && (state_->pool->Size() ||
                       std::ranges::any_of(state_->pool->slots_,
                                           [](const auto &slot) { return slot.generation != 1; })))
    return {};
#if defined(NEXORA_HAS_PHYSICS_2D)
  // Tilemap collisions can keep a solver alive even without authored rigid bodies.
  if (auto *physics = state_->game->Physics(); physics && physics->Solver())
    return {};
#endif
  std::size_t expected = 0;
  for (const auto *scene : state_->game->SpriteScenes()) {
#if defined(NEXORA_HAS_PHYSICS_2D)
    if (!scene->Bodies().empty())
      return {};
#endif
    expected += scene->Animators().size();
  }
  if (expected != state_->machines.size() || expected > 4096)
    return {};
  detail::Writer out;
  out.U32(1);
  out.U32(static_cast<std::uint32_t>(expected));
  for (const auto &[key, binding] : state_->machines) {
    if (std::get<0>(key) || !binding.authored || !binding.automatic || !binding.events)
      return {};
    auto bytes = binding.machine.Save();
    if (bytes.empty() || out.bytes.size() + bytes.size() + binding.events->size() + 16 >
                             foundation::kCheckpointSectionBytes)
      return {};
    out.U64(std::get<1>(key));
    out.Data(bytes);
    out.Data(*binding.events);
  }
  return std::move(out.bytes);
}

bool GameplayBridge::RestoreAuthoredPlayback(std::span<const std::byte> bytes) {
  if (!CanStage() || !state_->game || bytes.size() > foundation::kCheckpointSectionBytes)
    return false;
  detail::Reader in(bytes);
  if (in.U32() != 1 || in.U32() != state_->machines.size())
    return false;
  auto staged = state_->machines;
  for (auto &[key, binding] : staged) {
    if (!binding.authored || !binding.automatic || std::get<0>(key) || in.U64() != std::get<1>(key))
      return false;
    auto saved = in.Data();
    if (!binding.machine.Restore(saved))
      return false;
    auto events = in.Data();
    if (!in.Valid() || events.empty())
      return false;
    binding.events = std::make_shared<const Bytes>(events.begin(), events.end());
  }
  if (!in.Done())
    return false;
  state_->machines.swap(staged);
  if (PrepareAnimations())
    return true;
  state_->machines.swap(staged);
  return false;
}

bool GameplayBridge::AdvanceSimulation(double seconds, std::string *error) {
  if (!CanStage())
    return false;
  state_->Synchronize(true);
  if (!state_->AdvanceMachines(seconds)) {
    if (error)
      *error = "Animation state-machine tick rejected; clocks and Sprites were preserved.";
    return false;
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  return AdvancePhysics(seconds, error);
#else
  return true;
#endif
}

#if defined(NEXORA_HAS_PHYSICS_2D)
bool GameplayBridge::AdvancePhysics(double seconds, std::string *error) {
  if (!CanStage())
    return false;
  if (state_->game)
    return state_->game->AdvancePhysics(seconds, error);
  auto *physics = state_->Physics();
  return physics && physics->Advance(seconds, state_->PhysicsScenes(), error);
}
#endif
} // namespace nexora::twod
