#include "Nexora/Runtime/GameSceneSession.h"
#include "Nexora/Core/Diagnostics.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "ReplayFingerprint.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>

namespace nexora::runtime {
namespace {
constexpr std::uint32_t kQueued = 1, kApplied = 2, kFailed = 3, kCancelled = 4;
bool ValidCheckpointScene(const Scene &scene) {
  switch (scene.state) {
  case SceneState::LoadedInactive:
  case SceneState::Active:
    return true;
  case SceneState::Unloading:
    return !scene.persistent;
  case SceneState::Unloaded:
    return !scene.persistent && scene.entities.empty();
  }
  return false;
}
std::int32_t Code(GameSceneError error) { return static_cast<std::int32_t>(error); }
} // namespace
GameSceneSession::GameSceneSession(game::GameWorld &world,
                                   std::shared_ptr<const LoadedGameProject> project)
    : game_(&world), project_(std::move(project)) {
  if (game_->InternalWorld().Kind() != WorldKind::Play || !project_)
    throw std::invalid_argument(
        "Game scene sessions require a Play World and an owning verified catalog.");
}
GameSceneSession::~GameSceneSession() { Stop(); }
bool GameSceneSession::SaveCheckpoint(std::ostream &out, const World &world,
                                      const GameSceneSession *s) {
  if (world.Kind() != WorldKind::Play || world.scenes_.empty() ||
      world.scenes_.size() > kMaximumGameScenes ||
      (s && (!s->Owner() || s->processing_ || s->stopped_ || &s->game_->InternalWorld() != &world ||
             !s->primary_ || s->instances_.empty())))
    return false;
  out << (s ? "NXW2 " : "NXW1 ") << (s != nullptr) << ' ' << world.next_id_ << ' '
      << world.scenes_.size();
  std::size_t remaining = kCookedSceneMaximumEntities;
  for (const auto &scene : world.scenes_) {
    if (scene.name.empty() || scene.entities.size() > remaining)
      return false;
    remaining -= scene.entities.size();
    // Public scene export rejects deferred unloads. A checkpoint must retain
    // their native owners and entities until the resumed host ends the frame.
    if (!ValidCheckpointScene(scene))
      return false;
    auto data = World::SaveSceneRecord(scene, foundation::kCheckpointSectionBytes);
    if (!data)
      return false;
    out << ' ' << scene.id << ' ' << unsigned(scene.state) << ' ' << data->size() << ' ' << *data;
    if (!out || out.tellp() > static_cast<std::streamoff>(foundation::kCheckpointSectionBytes))
      return false;
  }
  if (!s)
    return bool(out);
  out << ' ' << s->primary_ << ' ' << s->next_request_ << ' ' << std::quoted(s->error_.data());
  for (auto *entry : {&s->status_, &s->completed_})
    out << ' ' << entry->request << ' ' << entry->state << ' ' << entry->scene << ' '
        << entry->result;
  if (s->pending_) {
    const auto &p = *s->pending_;
    out << ' ' << p.asset.high << ' ' << p.asset.low << ' ' << p.unload << ' ' << unsigned(p.mode)
        << ' ' << p.persistent;
  }
  out << ' ' << s->instances_.size();
  for (const auto &instance : s->instances_) {
    const auto *scene = world.FindScene(instance.scene);
    if (!scene || scene->state != SceneState::Active)
      return false;
    out << ' ' << instance.scene << ' ' << instance.asset.high << ' ' << instance.asset.low << ' '
        << instance.entities.size();
    std::vector<std::pair<Id, Id>> sorted(instance.entities.begin(), instance.entities.end());
    std::ranges::sort(sorted);
    for (auto [id, live] : sorted)
      out << ' ' << id << ' ' << live;
  }
  const auto &host = *s->game_;
  struct Precision {
    std::ostream &out;
    std::streamsize previous;
    ~Precision() { out.precision(previous); }
  } precision{out, out.precision(std::numeric_limits<double>::max_digits10)};
  auto keys = [](const auto &records) {
    std::vector<Id> ids;
    ids.reserve(records.size());
    for (const auto &pair : records)
      ids.push_back(pair.first);
    std::ranges::sort(ids);
    return ids;
  };
  out << ' ' << host.audio_.MasterGain() << ' ' << host.entity_audio_.size();
  for (auto id : keys(host.entity_audio_)) {
    const auto &v = host.entity_audio_.at(id);
    if (!std::isfinite(v.gain) || v.gain < 0)
      return false;
    out << ' ' << id << ' ' << v.resource << ' ' << v.gain << ' ' << v.spatial << ' '
        << host.playing_audio_.contains(id);
  }
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  auto vector = [&](SimulationVector v) { out << ' ' << v.x << ' ' << v.y << ' ' << v.z; };
  out << ' ' << host.physics_.bodies_.size();
  for (auto id : keys(host.physics_.bodies_)) {
    auto &b = host.physics_.bodies_.at(id);
    out << ' ' << id << ' ' << b.dynamic << ' ' << b.trigger;
    vector(b.minimum);
    vector(b.maximum);
    vector(b.velocity);
  }
  out << ' ' << host.characters_.size();
  for (auto id : keys(host.characters_)) {
    const auto &binding = host.characters_.at(id);
    const auto &config = binding.controller.config_;
    const auto &state = binding.state;
    out << ' ' << id << ' ' << config.radius << ' ' << config.standing_height << ' '
        << config.crouching_height << ' ' << config.max_walkable_slope_degrees << ' '
        << config.step_height << ' ' << config.ground_snap_distance;
    vector(state.position);
    vector(state.velocity);
    vector(binding.local);
    vector(binding.motor.external_velocity_);
    out << ' ' << unsigned(state.ground) << ' ' << state.crouched << ' ' << state.ground_body;
  }
#else
  out << " 0 0";
#endif
  return bool(out) &&
         out.tellp() <= static_cast<std::streamoff>(foundation::kCheckpointSectionBytes);
}

bool GameSceneSession::RestoreCheckpoint(std::istream &in, World &world, GameSceneSession *s) {
  if (world.Kind() != WorldKind::Play ||
      (s && (!s->Owner() || s->processing_ || s->stopped_ || &s->game_->InternalWorld() != &world)))
    return false;
  std::string magic;
  bool game{};
  Id next{};
  std::size_t count{};
  if (!(in >> magic >> game >> next >> count) || (magic != "NXW1" && (magic != "NXW2" || !s)) ||
      game != (s != nullptr) || !next || !count || count > kMaximumGameScenes)
    return false;
  game::GameWorld bindings(WorldKind::Play, s ? s->game_->audio_.voice_limit_ : 0);
  auto &staged = bindings.world_;
  // Authored static snapshots can reuse a scene ID in the entity namespace.
  std::unordered_set<Id> ids, sceneIds;
  std::size_t total{}, remaining = foundation::kCheckpointSectionBytes;
  for (std::size_t n = 0; n < count; ++n) {
    Id id{};
    unsigned state{};
    std::size_t size{};
    if (!(in >> id >> state >> size) || !id || id >= next ||
        state > unsigned(SceneState::Unloaded) || !sceneIds.insert(id).second || size > remaining ||
        in.get() != ' ')
      return false;
    remaining -= size;
    std::string data(size, ' ');
    World parsed(WorldKind::Play);
    parsed.next_id_ = id;
    if (!in.read(data.data(), size) || !parsed.LoadSceneRecord(data, World::SceneInput::Checkpoint))
      return false;
    auto &scene = parsed.scenes_.front();
    scene.state = SceneState(state);
    if (!ValidCheckpointScene(scene))
      return false;
    total += scene.entities.size();
    if (total > kCookedSceneMaximumEntities)
      return false;
    for (const auto &e : scene.entities)
      if (e.id >= next || !ids.insert(e.id).second)
        return false;
    staged.scenes_.push_back(std::move(scene));
  }
  staged.next_id_ = next;
  if (s) {
    GameSceneSession candidate(*s->game_, s->project_);
    std::string error;
    if (!(in >> candidate.primary_ >> candidate.next_request_ >> std::quoted(error)) ||
        !candidate.next_request_ || error.size() >= candidate.error_.size())
      return false;
    if (!error.empty() && !foundation::IsValidUtf8(error))
      return false;
    std::copy(error.begin(), error.end(), candidate.error_.begin());
    for (auto *entry : {&candidate.status_, &candidate.completed_})
      if (!(in >> entry->request >> entry->state >> entry->scene >> entry->result) ||
          entry->state > kFailed || entry->request >= candidate.next_request_)
        return false;
    if (candidate.status_.request != candidate.next_request_ - 1 ||
        candidate.completed_.state == kQueued)
      return false;
    if (candidate.status_.state == kQueued) {
      Request p{};
      unsigned mode{};
      p.id = candidate.status_.request;
      if (!(in >> p.asset.high >> p.asset.low >> p.unload >> mode >> p.persistent) || mode > 1 ||
          (p.unload ? !staged.FindScene(p.unload) || staged.FindScene(p.unload)->persistent
                    : !s->project_->ResolveScene(p.asset)))
        return false;
      p.mode = GameSceneLoadMode(mode);
      candidate.pending_ = p;
    }
    if (!(in >> count) || !count || count > staged.scenes_.size())
      return false;
    std::unordered_set<Id> mapped;
    for (std::size_t n = 0; n < count; ++n) {
      GameSceneInstance instance{};
      std::size_t size{};
      if (!(in >> instance.scene >> instance.asset.high >> instance.asset.low >> size) ||
          !mapped.insert(instance.scene).second)
        return false;
      instance.source = s->project_->ResolveScene(instance.asset);
      const auto *scene = staged.FindScene(instance.scene);
      if (!scene || scene->state != SceneState::Active || !instance.source)
        return false;
      const auto *authored = instance.source->WorldView().FindScene(instance.source->SceneId());
      if (!authored || size != authored->entities.size() || size >= next - instance.scene)
        return false;
      // Process reserves a contiguous range in source order before gameplay can run.
      // Despawn removes the entity, not its mapping. Never bind a missing entity to
      // a later spawn, a different instance, or a scene ID on import.
      std::unordered_set<Id> live;
      for (const auto &e : scene->entities)
        live.insert(e.id);
      std::unordered_map<Id, Id> expected;
      Id reserved = instance.scene;
      for (const auto &e : authored->entities) {
        ++reserved;
        if (sceneIds.contains(reserved) ||
            (!live.contains(reserved) && !ids.insert(reserved).second))
          return false;
        expected.emplace(e.id, reserved);
      }
      for (std::size_t i = 0; i < size; ++i) {
        Id from{}, to{};
        if (!(in >> from >> to))
          return false;
        const auto slot = expected.find(from);
        if (slot == expected.end() || slot->second != to ||
            !instance.entities.emplace(from, to).second)
          return false;
      }
      candidate.instances_.push_back(std::move(instance));
    }
    // Game presentation permits a host camera when the primary has no authored camera.
    if (!mapped.contains(candidate.primary_))
      return false;
    if (candidate.pending_) {
      const auto &pending = *candidate.pending_;
      if (pending.unload) {
        if (mapped.size() < 2 || !mapped.contains(pending.unload) || pending.asset != AssetUuid{} ||
            pending.mode != GameSceneLoadMode::Replace || pending.persistent)
          return false;
      } else if (pending.mode == GameSceneLoadMode::Additive &&
                 std::ranges::any_of(candidate.instances_, [&](const auto &instance) {
                   return instance.asset == pending.asset;
                 }))
        return false;
    }
    if (magic == "NXW2") {
      float master{};
      std::size_t n{};
      if (!(in >> master >> n) || !std::isfinite(master) || n > total)
        return false;
      bindings.audio_.SetMasterGain(master);
      if (master != bindings.audio_.MasterGain())
        return false;
      for (std::size_t i = 0; i < n; ++i) {
        Id id{};
        AudioVoice voice{};
        bool playing{};
        if (!(in >> id >> voice.resource >> voice.gain >> voice.spatial >> playing) ||
            !std::isfinite(voice.gain) || voice.gain < 0 || bindings.entity_audio_.contains(id) ||
            !bindings.SetAudio(id, voice) || (playing && !bindings.PlayAudio(id)))
          return false;
      }
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
      auto vector = [&](SimulationVector &v) {
        return (in >> v.x >> v.y >> v.z) && std::isfinite(v.x) && std::isfinite(v.y) &&
               std::isfinite(v.z);
      };
      if (!(in >> n) || n > total)
        return false;
      for (std::size_t i = 0; i < n; ++i) {
        PhysicsBody b{};
        if (!(in >> b.id >> b.dynamic >> b.trigger) || !vector(b.minimum) || !vector(b.maximum) ||
            !vector(b.velocity) || bindings.physics_entities_.contains(b.id) ||
            !bindings.SetPhysics(b.id, b))
          return false;
      }
      if (!(in >> n) || n > total)
        return false;
      for (std::size_t i = 0; i < n; ++i) {
        Id id{};
        CharacterControllerConfig c{};
        if (!(in >> id >> c.radius >> c.standing_height >> c.crouching_height >>
              c.max_walkable_slope_degrees >> c.step_height >> c.ground_snap_distance) ||
            !std::isfinite(c.radius) || !std::isfinite(c.standing_height) ||
            !std::isfinite(c.crouching_height) || !std::isfinite(c.max_walkable_slope_degrees) ||
            !std::isfinite(c.step_height) || !std::isfinite(c.ground_snap_distance) ||
            bindings.characters_.contains(id) || !bindings.SetCharacter(id, c))
          return false;
        auto &binding = bindings.characters_.at(id);
        auto &state = binding.state;
        unsigned ground{};
        if (!vector(state.position) || !vector(state.velocity) || !vector(binding.local) ||
            !vector(binding.motor.external_velocity_) ||
            !(in >> ground >> state.crouched >> state.ground_body) ||
            ground > unsigned(CharacterGroundState::StreamingPending))
          return false;
        state.ground = CharacterGroundState(ground);
      }
#else
      if (!(in >> n) || n || !(in >> n) || n)
        return false;
#endif
    }
    auto &host = *s->game_;
    host.audio_ = std::move(bindings.audio_);
    host.entity_audio_.swap(bindings.entity_audio_);
    host.playing_audio_.swap(bindings.playing_audio_);
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
    host.physics_ = std::move(bindings.physics_);
    host.characters_.swap(bindings.characters_);
    host.physics_entities_.swap(bindings.physics_entities_);
#endif
    s->primary_ = candidate.primary_;
    s->next_request_ = candidate.next_request_;
    s->pending_ = candidate.pending_;
    s->status_ = candidate.status_;
    s->completed_ = candidate.completed_;
    s->error_ = candidate.error_;
    s->instances_.swap(candidate.instances_);
  }
  world = std::move(staged);
  return true;
}

bool GameSceneSession::Owner() const noexcept { return owner_ == std::this_thread::get_id(); }
std::optional<std::uint64_t> GameSceneSession::TransitionFingerprint() const {
  if (!Owner() || processing_ || stopped_)
    return {};
  detail::ReplayFingerprint hash;
  hash.Add(next_request_);
  hash.Add(primary_);
  for (const auto *entry : {&status_, &completed_}) {
    hash.Add(entry->request);
    hash.Add(entry->scene);
    hash.Add(entry->state);
    hash.Add(static_cast<std::uint32_t>(entry->result));
  }
  hash.Add(pending_.has_value());
  if (pending_) {
    hash.Add(pending_->id);
    hash.Add(pending_->asset.high);
    hash.Add(pending_->asset.low);
    hash.Add(pending_->unload);
    hash.Add(static_cast<std::uint32_t>(pending_->mode));
    hash.Add(pending_->persistent);
  }
  hash.Add(instances_.size());
  for (auto &instance : instances_) {
    hash.Add(instance.scene);
    hash.Add(instance.asset.high);
    hash.Add(instance.asset.low);
    std::vector<std::pair<Id, Id>> mapping(instance.entities.begin(), instance.entities.end());
    std::ranges::sort(mapping);
    hash.Add(mapping.size());
    for (auto [authored, live] : mapping) {
      hash.Add(authored);
      hash.Add(live);
    }
  }
  return hash.value;
}
std::unique_ptr<GameSceneSession> GameSceneSession::ForkForReload(game::GameWorld &world) const {
  if (!Owner() || processing_ || stopped_ || &world == game_ ||
      world.InternalWorld().Kind() != WorldKind::Play)
    return {};
  auto branch = std::make_unique<GameSceneSession>(world, project_);
  branch->instances_ = instances_;
  branch->pending_ = pending_;
  branch->status_ = status_;
  branch->completed_ = completed_;
  branch->error_ = error_;
  branch->next_request_ = next_request_;
  branch->primary_ = primary_;
  if (!branch->RebindForReload(world))
    return {};
  return branch;
}
bool GameSceneSession::RebindForReload(game::GameWorld &world) noexcept {
  if (!Owner() || processing_ || stopped_ || world.InternalWorld().Kind() != WorldKind::Play)
    return false;
  for (const auto &instance : instances_) {
    const auto *scene = world.InternalWorld().FindScene(instance.scene);
    if (!scene || scene->state != SceneState::Active)
      return false;
  }
  game_ = &world;
  return true;
}
void GameSceneSession::Error(std::string_view text) noexcept {
  core::WriteDiagnostic(core::LogLevel::Error, "Gameplay.scene", text);
  error_.fill('\0');
  if (!foundation::IsValidUtf8(text))
    text = "Scene transition failed.";
  auto bytes = std::min(text.size(), error_.size() - 1);
  while (bytes && !foundation::IsValidUtf8(text.substr(0, bytes)))
    --bytes;
  std::copy_n(text.begin(), bytes, error_.begin());
}
std::string_view GameSceneSession::ErrorText() const noexcept { return error_.data(); }
GameSceneError GameSceneSession::RequestLoad(AssetUuid asset, GameSceneLoadMode mode,
                                             bool persistent, std::uint64_t &request) {
  if (!Owner() || stopped_)
    return GameSceneError::Lifecycle;
  if (pending_ || processing_)
    return GameSceneError::Busy;
  if (mode != GameSceneLoadMode::Replace && mode != GameSceneLoadMode::Additive)
    return GameSceneError::InvalidArgument;
  if (!project_->ResolveScene(asset))
    return GameSceneError::NotFound;
  if (mode == GameSceneLoadMode::Additive &&
      std::ranges::any_of(instances_,
                          [asset](const auto &instance) { return instance.asset == asset; }))
    return GameSceneError::InvalidArgument;
  if (next_request_ == std::numeric_limits<std::uint64_t>::max())
    return GameSceneError::Capacity;
  pending_ = Request{next_request_++, asset, 0, mode, persistent};
  status_ = {sizeof(status_), kQueued, pending_->id, 0, 0, 0};
  error_.fill('\0');
  request = pending_->id;
  return GameSceneError::None;
}
GameSceneError GameSceneSession::RequestUnload(Id scene, std::uint64_t &request) {
  if (!Owner() || stopped_)
    return GameSceneError::Lifecycle;
  if (pending_ || processing_)
    return GameSceneError::Busy;
  const auto instance = std::ranges::find(instances_, scene, &GameSceneInstance::scene);
  const auto *live = game_->InternalWorld().FindScene(scene);
  if (instance == instances_.end() || !live || live->state != SceneState::Active)
    return GameSceneError::NotFound;
  if (live->persistent || instances_.size() == 1)
    return GameSceneError::InvalidArgument;
  if (next_request_ == std::numeric_limits<std::uint64_t>::max())
    return GameSceneError::Capacity;
  pending_ = Request{next_request_++, {}, scene, GameSceneLoadMode::Replace, false};
  status_ = {sizeof(status_), kQueued, pending_->id, 0, 0, 0};
  error_.fill('\0');
  request = pending_->id;
  return GameSceneError::None;
}
Id GameSceneSession::Camera(const World &world, Id scene) const noexcept {
  if (const auto *primary = world.FindScene(scene); primary && primary->state == SceneState::Active)
    for (const auto &entity : primary->entities)
      if (entity.camera)
        return entity.id;
  return 0;
}
GameSceneView GameSceneSession::View() const {
  return {game_->InternalWorld(), instances_, primary_, Camera(game_->InternalWorld(), primary_)};
}
GameSceneStats GameSceneSession::Stats() const noexcept {
  GameSceneStats result{game_->world_.scenes_.size(),
                        instances_.size(),
                        0,
                        game_->entity_audio_.size(),
                        game_->playing_audio_.size(),
                        0,
                        0};
  for (const auto &scene : game_->world_.scenes_)
    result.stored_entities += scene.entities.size();
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  result.physics_bindings = game_->physics_entities_.size();
  result.character_bindings = game_->characters_.size();
#endif
  return result;
}
GameSceneError GameSceneSession::Status(std::uint64_t request,
                                        NexoraSceneTransitionV1 &output) const noexcept {
  if (!Owner())
    return GameSceneError::Lifecycle;
  if (!request || (request != status_.request && request != completed_.request))
    return GameSceneError::NotFound;
  if (output.struct_size < sizeof(output))
    return GameSceneError::Unsupported;
  output = request == status_.request ? status_ : completed_;
  return GameSceneError::None;
}
void GameSceneSession::Stop() noexcept {
  if (!Owner())
    return;
  stopped_ = true;
  if (processing_)
    return;
  if (pending_) {
    status_.state = kCancelled;
    status_.result = Code(GameSceneError::Lifecycle);
    completed_ = status_;
    pending_.reset();
    Error("Scene session stopped; pending request cancelled.");
  }
}
bool GameSceneSession::Process(const Prepare &prepare) {
  if (!Owner() || stopped_ || processing_)
    return false;
  if (!pending_)
    return true;
  const auto request = *pending_;
  processing_ = true;
  struct Guard {
    bool &flag;
    ~Guard() { flag = false; }
  } guard{processing_};
  const auto fail = [&](GameSceneError code, std::string_view text) {
    status_.state = stopped_ ? kCancelled : kFailed;
    status_.result = Code(code);
    completed_ = status_;
    pending_.reset();
    Error(text);
    return false;
  };
  try {
    auto &live = game_->InternalWorld();
    for (const auto &instance : instances_) {
      const auto *scene = live.FindScene(instance.scene);
      if (!scene || scene->state != SceneState::Active)
        return fail(GameSceneError::Lifecycle, "A session scene was changed outside its owner.");
    }
    World candidate = live;
    std::vector<Id> retired;
    const bool replace = !request.unload && request.mode == GameSceneLoadMode::Replace;
    std::erase_if(candidate.scenes_, [&](const Scene &scene) {
      const bool remove = scene.state == SceneState::Unloaded ||
                          scene.state == SceneState::Unloading || scene.id == request.unload ||
                          (replace && !scene.persistent);
      if (remove)
        for (const auto &entity : scene.entities)
          retired.push_back(entity.id);
      return remove;
    });
    auto instances = instances_;
    std::erase_if(instances,
                  [&](const auto &instance) { return !candidate.FindScene(instance.scene); });
    Id selected = primary_, added = 0;
    if (!request.unload) {
      const auto source = project_->ResolveScene(request.asset);
      const auto *scene = source->WorldView().FindScene(source->SceneId());
      std::size_t entity_count = scene->entities.size();
      for (const auto &retained : candidate.scenes_) {
        if (retained.entities.size() > kCookedSceneMaximumEntities - entity_count)
          return fail(GameSceneError::Capacity, "Game scene live entity budget exceeded.");
        entity_count += retained.entities.size();
      }
      if (candidate.scenes_.size() >= kMaximumGameScenes)
        return fail(GameSceneError::Capacity, "Game scene instance budget exceeded.");
      added = candidate.LoadScene(scene->name, request.persistent);
      candidate.scenes_.back().entities.reserve(scene->entities.size());
      GameSceneInstance instance{added, request.asset, source, {}};
      instance.entities.reserve(scene->entities.size());
      for (const auto &entity : scene->entities) {
        auto &created = candidate.CreateEntity(added);
        const auto id = created.id;
        created = entity;
        created.id = id;
        created.parent = 0;
        instance.entities.emplace(entity.id, id);
      }
      auto &entities = candidate.scenes_.back().entities;
      for (std::size_t i = 0; i < entities.size(); ++i)
        if (scene->entities[i].parent)
          entities[i].parent = instance.entities.at(scene->entities[i].parent);
      if (!candidate.Activate(added))
        return fail(GameSceneError::Lifecycle, "Prepared scene could not be activated.");
      instances.push_back(std::move(instance));
      if (replace || !selected)
        selected = added;
    } else if (selected == request.unload) {
      selected = instances.empty() ? 0 : instances.front().scene;
    }
    const GameSceneView view{candidate, instances, selected, Camera(candidate, selected)};
    std::unique_ptr<GameScenePresentation> presentation;
    if (prepare) {
      std::string error;
      presentation = prepare(view, error);
      if (!presentation)
        return fail(GameSceneError::Lifecycle,
                    error.empty() ? "Scene presentation preparation failed." : error);
    }
    if (stopped_)
      return fail(GameSceneError::Lifecycle, "Scene session stopped before publication.");
    // All allocations, validation and native preparation precede this no-throw publication block.
    static_assert(std::is_nothrow_move_assignable_v<World>);
    for (const auto entity : retired)
      game_->RemoveBindings(entity);
    live = std::move(candidate);
    instances_.swap(instances);
    primary_ = selected;
    core::SetDiagnosticMetadata("game.primary_scene", primary_);
    if (presentation)
      presentation->Commit();
    status_ = {
        sizeof(status_), kApplied, request.id, request.unload ? request.unload : added, 0, 0};
    completed_ = status_;
    pending_.reset();
    error_.fill('\0');
    return true;
  } catch (const std::overflow_error &error) {
    return fail(GameSceneError::Capacity, error.what());
  } catch (const std::exception &error) {
    return fail(GameSceneError::Lifecycle, error.what());
  } catch (...) {
    return fail(GameSceneError::Lifecycle, "Scene preparation raised an unknown exception.");
  }
}

NexoraGameplaySceneApiV1 GameSceneSession::Api() noexcept {
  return {
      sizeof(NexoraGameplaySceneApiV1),
      1,
      this,
      [](void *context, const char *path, std::uint32_t length, std::uint64_t *high,
         std::uint64_t *low) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!path || !high || !low || high == low || !length || length > kMaximumGameScenePathBytes)
          return Code(GameSceneError::InvalidArgument);
        const std::string_view name(path, length);
        if (!foundation::IsValidUtf8(name) || name.find('\0') != name.npos)
          return Code(GameSceneError::InvalidArgument);
        const auto found = std::ranges::find(self->project_->Scenes(), name, &GameSceneEntry::path);
        if (found == self->project_->Scenes().end())
          return Code(GameSceneError::NotFound);
        *high = found->id.high;
        *low = found->id.low;
        return 0;
      },
      [](void *context, std::uint64_t high, std::uint64_t low, std::uint32_t mode,
         std::uint32_t flags, std::uint64_t *request) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!request || mode > 1 || flags > 1)
          return Code(GameSceneError::InvalidArgument);
        try {
          return Code(self->RequestLoad({high, low}, static_cast<GameSceneLoadMode>(mode),
                                        flags != 0, *request));
        } catch (...) {
          return Code(GameSceneError::Lifecycle);
        }
      },
      [](void *context, std::uint64_t scene, std::uint64_t *request) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!request)
          return Code(GameSceneError::InvalidArgument);
        try {
          return Code(self->RequestUnload(scene, *request));
        } catch (...) {
          return Code(GameSceneError::Lifecycle);
        }
      },
      [](void *context, std::uint64_t request, NexoraSceneTransitionV1 *status) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!status)
          return Code(GameSceneError::InvalidArgument);
        return Code(self->Status(request, *status));
      },
      [](void *context, std::uint64_t *scene) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!scene)
          return Code(GameSceneError::InvalidArgument);
        *scene = self->primary_;
        return 0;
      },
      [](void *context, std::uint64_t scene, NexoraSceneInstanceV1 *info) -> std::int32_t {
        auto *self = static_cast<GameSceneSession *>(context);
        if (!self || !self->Owner())
          return Code(GameSceneError::Lifecycle);
        if (!info)
          return Code(GameSceneError::InvalidArgument);
        if (info->struct_size < sizeof(*info))
          return Code(GameSceneError::Unsupported);
        const auto found = std::ranges::find(self->instances_, scene, &GameSceneInstance::scene);
        const auto *live = self->game_->InternalWorld().FindScene(scene);
        if (found == self->instances_.end() || !live || live->state != SceneState::Active)
          return Code(GameSceneError::NotFound);
        *info = {sizeof(*info),
                 (live->persistent ? NEXORA_SCENE_PERSISTENT : 0U) |
                     (self->primary_ == scene ? NEXORA_SCENE_PRIMARY : 0U),
                 scene,
                 found->asset.high,
                 found->asset.low,
                 self->primary_ == scene ? self->Camera(self->game_->InternalWorld(), scene) : 0};
        return 0;
      }};
}

std::optional<std::vector<StaticRenderItem>> CaptureGameSceneRenderItems(const GameSceneView &view,
                                                                         std::string *error) {
  if (error)
    error->clear();
  const auto fail = [&](const char *message) -> std::optional<std::vector<StaticRenderItem>> {
    if (error)
      *error = message;
    return std::nullopt;
  };
  std::vector<StaticRenderItem> result;
  for (const auto &instance : view.instances) {
    const auto *scene = view.world.FindScene(instance.scene);
    const auto poses = view.world.SceneWorldPoses(instance.scene);
    if (!scene || scene->state != SceneState::Active || !poses)
      return fail("Live scene/render pose is unavailable.");
    std::unordered_map<Id, const Entity *> entities;
    std::unordered_map<Id, TransformMatrix> matrices;
    std::unordered_map<Id, std::uint64_t> resources;
    for (const auto &entity : scene->entities)
      entities.emplace(entity.id, &entity);
    for (const auto &pose : *poses)
      matrices.emplace(pose.id, pose.matrix);
    for (const auto &binding : instance.source->SceneData().bindings)
      resources.emplace(binding.entity, binding.mesh_resource);
    for (const auto &source : instance.source->RenderItems()) {
      const auto remapped = instance.entities.find(source.entity);
      if (remapped == instance.entities.end())
        return fail("Live scene entity mapping is incomplete.");
      const auto entity = entities.find(remapped->second);
      if (entity == entities.end() || !entity->second->mesh_renderer)
        continue; // Runtime destruction/removal is allowed; source templates remain unchanged.
      if (entity->second->mesh_data.mesh != resources.at(source.entity))
        return fail("Runtime mesh replacement requires an unsupported resource binding.");
      auto item = source;
      item.entity = remapped->second;
      item.world_transform = matrices.at(item.entity);
      result.push_back(std::move(item));
    }
  }
  return result;
}
} // namespace nexora::runtime
