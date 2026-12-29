#include "../../Apps/ProjectPlayer/SessionWire.h"
#include "GameSceneFixture.h"
#include "Nexora/Runtime/GameSceneSession.h"
#include "Nexora/Runtime/GameplayModuleHost.h"
#include "Nexora/Runtime/GameplayServices.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <new>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace {
using namespace nexora;
using Error = runtime::GameSceneError;
using Mode = runtime::GameSceneLoadMode;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
struct Marker final {
  int &live;
  explicit Marker(int &count) : live(count) { ++live; }
  ~Marker() { --live; }
};
struct Prepared final : runtime::GameScenePresentation {
  std::shared_ptr<Marker> candidate;
  std::shared_ptr<Marker> &active;
  runtime::Id id;
  runtime::Id &visible;
  Prepared(int &live, std::shared_ptr<Marker> &owner, runtime::Id scene, runtime::Id &current)
      : candidate(std::make_shared<Marker>(live)), active(owner), id(scene), visible(current) {}
  void Commit() noexcept override {
    active.swap(candidate);
    visible = id;
  }
};
void SessionWire() {
  using namespace player::session_wire;
  std::string expected(kChunkBytes * 2 + 13, '\0');
  for (std::size_t i = 0; i < expected.size(); ++i)
    expected[i] = static_cast<char>(i % 256);
  std::stringstream stream;
  const auto bytes = std::as_bytes(std::span(expected));
  WriteHex(stream, bytes.first(19));
  WriteHex(stream, bytes.subspan(19));
  stream << "\nnext\n";
  std::string output, next;
  Require(ReadHex(stream, expected.size(), output) && output == expected &&
              std::getline(stream, next) && next == "next",
          "session stream framing");
  for (auto text : {"0g\n", "07", "123\n", "\n"}) {
    std::istringstream broken(text);
    Require(!ReadHex(broken, 1, output) && output == expected, "malformed session published");
  }
  Require(!ReadHex(stream, 0, output) && !ReadHex(stream, kMaxBytes + 1, output),
          "session stream bounds");
}
void RotationCheckpoint() {
  using Session = runtime::GameSceneSession;
  game::GameWorld game(runtime::WorldKind::Play);
  const auto scene = game.LoadScene("Turn");
  Require(game.ActivateScene(scene), "rotation setup");
  game::EntitySpawnDescriptor descriptor;
  descriptor.transform.qz = 1.0;
  descriptor.transform.qw = 1.0;
  descriptor.transform.sy = -2.0;
  const auto id = game.SpawnEntity(scene, descriptor);
  const auto original = game.GetEntity(id)->transform;
  std::ostringstream first;
  Require(Session::SaveCheckpoint(first, game.InternalWorld(), nullptr), "capture rotation");
  auto record = first.str();
  for (int n = 0; n < 8; ++n) {
    std::istringstream input(record);
    runtime::World world(runtime::WorldKind::Play);
    std::ostringstream next;
    Require(Session::RestoreCheckpoint(input, world, nullptr) && world.FindEntity(id) &&
                world.FindEntity(id)->transform == original &&
                Session::SaveCheckpoint(next, world, nullptr) && next.str() == record,
            "repeated checkpoint changed stored unit rotation");
    record = next.str();
  }
  // Non-unit inputs must still follow normal validation and normalization.
  auto &extra = game.InternalWorld().CreateEntity(scene);
  extra.transform.qw = 4.0;
  std::stringstream nonunit;
  runtime::World checked(runtime::WorldKind::Play);
  Require(Session::SaveCheckpoint(nonunit, game.InternalWorld(), nullptr) &&
              Session::RestoreCheckpoint(nonunit, checked, nullptr) &&
              checked.FindEntity(extra.id) && checked.FindEntity(extra.id)->transform.qw == 1.0,
          "checkpoint preserved an unnormalized rotation");
}

void DespawnCheckpoint() {
  const auto project = testscene::Project();
  game::GameWorld game(runtime::WorldKind::Play);
  runtime::GameSceneSession session(game, project);
  std::uint64_t request{};
  Require(session.RequestLoad(testscene::kLevel, Mode::Replace, false, request) == Error::None &&
              session.Process() &&
              session.RequestLoad(testscene::kTitle, Mode::Additive, false, request) ==
                  Error::None &&
              session.Process(),
          "checkpoint additive setup");
  const auto instance = session.View().instances.front();
  const auto extra = session.View().instances.back().scene;
  const auto child = instance.entities.at(instance.source->RenderItems().front().entity);
  const auto parent = game.InternalWorld().Parent(child);
  const auto camera = session.View().camera;
  Require(parent && *parent && game.DestroyEntity(*parent) && game.DestroyEntity(camera) &&
              !game.GetEntity(child) && !session.View().camera,
          "remove authored subtree and camera");
  const auto replacement = game.SpawnEntity(instance.scene);
  Require(replacement > camera && session.RequestUnload(extra, request) == Error::None,
          "queued unload after runtime spawn");
  std::stringstream saved;
  game::GameWorld resumed(runtime::WorldKind::Play);
  runtime::GameSceneSession restored(resumed, project);
  Require(
      runtime::GameSceneSession::SaveCheckpoint(saved, game.InternalWorld(), &session) &&
          runtime::GameSceneSession::RestoreCheckpoint(saved, resumed.InternalWorld(), &restored) &&
          restored.TransitionFingerprint() == session.TransitionFingerprint() &&
          restored.View().instances.front().entities == instance.entities &&
          resumed.GetEntity(replacement) && !resumed.GetEntity(*parent) &&
          !resumed.GetEntity(child) && !restored.View().camera,
      "deleted entity remap lost");
  const auto before = restored.TransitionFingerprint();
  auto forged = saved.str();
  const auto first =
      std::ranges::min_element(instance.entities, {}, [](const auto &v) { return v.first; });
  std::ostringstream prefix;
  prefix << ' ' << instance.scene << ' ' << instance.asset.high << ' ' << instance.asset.low << ' '
         << instance.entities.size() << ' ' << first->first << ' ';
  const auto at = forged.find(prefix.str());
  Require(at != std::string::npos, "missing checkpoint mapping");
  forged.replace(at + prefix.str().size(), std::to_string(first->second).size(),
                 std::to_string(replacement));
  std::istringstream input(forged);
  Require(
      !runtime::GameSceneSession::RestoreCheckpoint(input, resumed.InternalWorld(), &restored) &&
          restored.TransitionFingerprint() == before && resumed.GetEntity(replacement),
      "forged authored mapping replaced a runtime spawn");
  Require(restored.Process() && restored.View().instances.size() == 1 &&
              !resumed.InternalWorld().FindScene(extra) &&
              resumed.SpawnEntity(instance.scene) > replacement,
          "pending unload or monotonic ID allocation lost");
  const auto frame = runtime::CaptureGameSceneRenderItems(restored.View());
  Require(frame && frame->empty(), "deleted mesh revived by scene restore");
}
void DeferredUnloadCheckpoint() {
  using Session = runtime::GameSceneSession;
  using State = runtime::SceneState;
  const auto project = testscene::Project();
  game::GameWorld game(runtime::WorldKind::Play);
  Session session(game, project);
  std::uint64_t request{};
  Require(session.RequestLoad(testscene::kLevel, Mode::Replace, false, request) == Error::None &&
              session.Process(),
          "unload setup");
  // Gameplay can own a separate logical scene outside the package mappings.
  const auto scene = game.LoadScene("Deferred");
  Require(game.ActivateScene(scene), "activate logical scene");
  const auto entity = game.SpawnEntity(scene);
  Require(game.SetAudio(entity, runtime::AudioVoice{91}) && game.PlayAudio(entity),
          "unload audio binding");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  Require(
      game.SetPhysics(entity, runtime::PhysicsBody{0, {-1, 0, -1}, {1, 2, 1}, false, false, {}}) &&
          game.SetCharacter(entity, runtime::CharacterControllerConfig{}),
      "unload simulation bindings");
#endif
  Require(game.RequestUnloadScene(scene) && !game.InternalWorld().SaveScene(scene),
          "public export accepted pending unload");
  std::stringstream saved;
  game::GameWorld resumed(runtime::WorldKind::Play);
  Session restored(resumed, project);
  Require(Session::SaveCheckpoint(saved, game.InternalWorld(), &session) &&
              Session::RestoreCheckpoint(saved, resumed.InternalWorld(), &restored) &&
              resumed.IsAlive(entity) && resumed.InternalWorld().FindScene(scene) &&
              resumed.InternalWorld().FindScene(scene)->state == State::Unloading &&
              !resumed.InternalWorld().SaveScene(scene) && restored.Stats().playing_audio == 1 &&
              restored.View().primary == session.View().primary &&
              resumed.InternalWorld().IdWatermark() == game.InternalWorld().IdWatermark(),
          "deferred scene was discarded or reactivated");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  Require(resumed.GetCharacter(entity) && restored.Stats().physics_bindings == 1,
          "premature native release");
#endif
  auto invalid = saved.str();
  const auto at = invalid.find("\"Deferred\" 0 ");
  Require(at != std::string::npos, "missing staged scene");
  invalid[at + std::string_view("\"Deferred\" ").size()] = '1';
  std::istringstream forged(invalid);
  Require(!Session::RestoreCheckpoint(forged, resumed.InternalWorld(), &restored) &&
              resumed.IsAlive(entity) && restored.Stats().playing_audio == 1,
          "accepted persistent unload or replaced live state on error");
  invalid = saved.str();
  const auto marker = " " + std::to_string(scene) + " " +
                      std::to_string(static_cast<unsigned>(State::Unloading)) + " ";
  const auto header = invalid.rfind(marker, at);
  Require(header != std::string::npos, "missing lifecycle record");
  invalid[header + marker.size() - 2] =
      static_cast<char>('0' + static_cast<unsigned>(State::Unloaded));
  std::istringstream tombstone(invalid);
  Require(!Session::RestoreCheckpoint(tombstone, resumed.InternalWorld(), &restored) &&
              resumed.IsAlive(entity),
          "accepted a nonempty unloaded scene");
  resumed.EndFrame();
  resumed.EndFrame();
  const auto stats = restored.Stats();
  Require(!resumed.IsAlive(entity) && resumed.InternalWorld().FindScene(scene) &&
              resumed.InternalWorld().FindScene(scene)->state == State::Unloaded &&
              !stats.playing_audio && !stats.audio_bindings && !stats.physics_bindings &&
              !stats.character_bindings,
          "deferred unload retained a native binding");
  std::stringstream again;
  Require(Session::SaveCheckpoint(again, resumed.InternalWorld(), &restored) &&
              Session::RestoreCheckpoint(again, game.InternalWorld(), &session) &&
              game.InternalWorld().FindScene(scene) &&
              game.InternalWorld().FindScene(scene)->state == State::Unloaded &&
              !game.IsAlive(entity) && !session.Stats().playing_audio,
          "second checkpoint revived an unloaded entity");
  const auto next = game.SpawnEntity(session.View().primary);
  Require(next > entity && game.SetAudio(next, runtime::AudioVoice{91}) && game.PlayAudio(next),
          "unload leaked voice or recycled identity");
}

void Core() {
  const auto project = testscene::Project();
  game::GameWorld game(runtime::WorldKind::Play);
  const auto persistent = game.LoadScene("Persistent runtime", true);
  Require(game.ActivateScene(persistent), "persistent scene activation");
  const auto keeper = game.SpawnEntity(persistent);
  Require(game.SetAudio(keeper, runtime::AudioVoice{50}) && game.PlayAudio(keeper),
          "persistent binding");
  runtime::GameSceneSession session(game, project);
  int resources = 0;
  std::shared_ptr<Marker> presentation;
  runtime::Id visible = 0;
  bool reject = false, throws = false, cancel = false;
  auto prepare = [&](const runtime::GameSceneView &view,
                     std::string &error) -> std::unique_ptr<runtime::GameScenePresentation> {
    Require(view.primary && view.camera && runtime::CaptureGameSceneRenderItems(view).has_value(),
            "invalid prepared world/render view");
    std::uint64_t unchanged = 91;
    Require(session.RequestLoad(testscene::kTitle, Mode::Replace, false, unchanged) ==
                    Error::Busy &&
                unchanged == 91,
            "prepare reentrancy was admitted");
    auto staged = std::make_unique<Prepared>(resources, presentation, view.primary, visible);
    if (cancel)
      session.Stop();
    if (throws)
      throw std::runtime_error("injected prepare exception");
    if (reject) {
      error = "injected native admission failure";
      return {};
    }
    return staged;
  };
  std::uint64_t request = 0;
  Require(session.RequestLoad(project->StartupScene(), Mode::Replace, false, request) ==
                  Error::None &&
              game.InternalWorld().ActiveSceneCount() == 1 && session.View().instances.empty(),
          "load mutated the live world during a callback");
  Require(session.Process(prepare), "non-Main startup preparation");
  const auto first = session.View().primary;
  Require(visible == first && resources == 1 && game.GetEntity(keeper) &&
              game.InternalWorld().FindScene(first)->name == "Level01",
          "startup/persistent/commit ownership");
  const auto old_completed = request;
  const auto source_mesh = project->ResolveScene(testscene::kLevel)->RenderItems()[0].entity;
  const auto &initial = session.View().instances[0];
  const auto mesh_entity = initial.entities.at(source_mesh);
  const auto source_parent =
      *project->ResolveScene(testscene::kLevel)->WorldView().Parent(source_mesh);
  const auto parent = initial.entities.at(source_parent);
  Require(game.InternalWorld().Parent(mesh_entity) == parent && parent != source_parent,
          "authored hierarchy IDs collided with persistent runtime IDs");
  auto frame = runtime::CaptureGameSceneRenderItems(session.View());
  Require(frame && frame->size() == 1 && (*frame)[0].world_transform[12] == 9,
          "remapped parent transform");
  Require(game.SetAudio(mesh_entity, runtime::AudioVoice{51}) && game.PlayAudio(mesh_entity),
          "transient binding");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  Require(
      game.SetPhysics(
          parent, runtime::PhysicsBody{0, {-0.5, 0., -0.5}, {0.5, 2., 0.5}, false, false, {}}) &&
          game.SetCharacter(parent, runtime::CharacterControllerConfig{}),
      "transient simulation bindings");
#endif
  const auto old_snapshot = game.InternalWorld().SaveScene(first);
  const auto idle = session.TransitionFingerprint();
  Require(idle && session.TransitionFingerprint() == idle, "unstable transition fingerprint");
  reject = true;
  Require(session.RequestLoad(testscene::kTitle, Mode::Replace, false, request) == Error::None,
          "request replacement");
  const auto queued = session.TransitionFingerprint();
  Require(queued && queued != idle, "queued replacement missed by replay");
  {
    std::stringstream saved;
    game::GameWorld resumed(runtime::WorldKind::Play);
    runtime::GameSceneSession restored(resumed, project);
    Require(runtime::GameSceneSession::SaveCheckpoint(saved, game.InternalWorld(), &session) &&
                runtime::GameSceneSession::RestoreCheckpoint(saved, resumed.InternalWorld(),
                                                             &restored) &&
                restored.TransitionFingerprint() == queued &&
                resumed.InternalWorld().IdWatermark() == game.InternalWorld().IdWatermark() &&
                resumed.InternalWorld().FindEntity(keeper) &&
                restored.View().camera == session.View().camera,
            "queued multi-scene checkpoint did not round trip");
    Require(restored.Stats().audio_bindings == session.Stats().audio_bindings &&
                restored.Stats().playing_audio == session.Stats().playing_audio &&
                resumed.StopAudio(mesh_entity) && resumed.PlayAudio(mesh_entity),
            "active audio binding was not restored");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
    Require(restored.Stats().physics_bindings == session.Stats().physics_bindings &&
                resumed.GetCharacter(parent) &&
                resumed.GetCharacter(parent)->position == game.GetCharacter(parent)->position,
            "native query or character binding was lost");
#endif
    std::stringstream again;
    Require(runtime::GameSceneSession::SaveCheckpoint(again, resumed.InternalWorld(), &restored) &&
                again.str() == saved.str(),
            "native checkpoint changed after restore");
    std::istringstream truncated(saved.str().substr(0, saved.str().size() - 1));
    Require(!runtime::GameSceneSession::RestoreCheckpoint(truncated, resumed.InternalWorld(),
                                                          &restored) &&
                restored.TransitionFingerprint() == queued && restored.Process(),
            "checkpoint failure mutated pending state");
  }
  std::thread probe([&] { Require(!session.TransitionFingerprint(), "foreign replay probe"); });
  probe.join();
  NexoraSceneTransitionV1 status{};
  status.struct_size = sizeof(status);
  Require(session.Status(old_completed, status) == Error::None && status.state == 2,
          "queued request lost last completed status");
  Require(!session.Process(prepare) && visible == first && resources == 1 &&
              game.InternalWorld().SaveScene(first) == old_snapshot &&
              session.Stats().audio_bindings == 2,
          "failed prepare changed old scene/native owners/bindings");
  Require(session.Status(request, status) == Error::None && status.state == 3 &&
              status.result == -3,
          "failed request status");
  Require(session.TransitionFingerprint() != queued && session.TransitionFingerprint() != idle,
          "failed transition missed by replay");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  Require(session.Stats().physics_bindings == 1 && session.Stats().character_bindings == 1 &&
              game.GetCharacter(parent).has_value(),
          "failure lost simulation bindings");
#endif
  reject = false;
  throws = true;
  Require(session.RequestLoad(testscene::kTitle, Mode::Replace, false, request) == Error::None &&
              !session.Process(prepare) && resources == 1 && visible == first,
          "prepare exception escaped conservation");
  throws = false;
  Require(session.RequestLoad(testscene::kTitle, Mode::Replace, false, request) == Error::None &&
              session.Process(prepare),
          "successful replacement");
  Require(!game.GetEntity(mesh_entity) && !game.InternalWorld().FindScene(first) &&
              game.GetEntity(keeper) && session.Stats().audio_bindings == 1 &&
              session.Stats().playing_audio == 1,
          "retired scene bindings/records leaked or persistent state lost");
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  Require(session.Stats().physics_bindings == 0 && session.Stats().character_bindings == 0 &&
              !game.GetCharacter(parent),
          "retired simulation bindings leaked");
#endif
  auto api = session.Api();
  std::uint64_t sentinel_request = 733;
  NexoraSceneTransitionV1 short_status{0, 99, 98, 97, 96, 95};
  NexoraSceneInstanceV1 short_info{0, 99, 98, 97, 96, 95};
  Require(api.request_load(api.context, 1, 1, 2, 0, &sentinel_request) == -1 &&
              api.request_load(api.context, 1, 1, 0, 2, &sentinel_request) == -1 &&
              api.request_unload(api.context, session.View().primary, &sentinel_request) == -1 &&
              sentinel_request == 733 &&
              api.get_status(api.context, request, &short_status) == -2 &&
              short_status.state == 99 && short_status.request == 98 &&
              api.get_scene_info(api.context, session.View().primary, &short_info) == -2 &&
              short_info.flags == 99 && short_info.scene == 98,
          "invalid/short C requests changed output or unloaded the last scene");
  NexoraSceneInstanceV1 primary_info{};
  primary_info.struct_size = sizeof(primary_info);
  Require(api.get_scene_info(api.context, session.View().primary, &primary_info) == 0 &&
              primary_info.flags == NEXORA_SCENE_PRIMARY && primary_info.camera &&
              primary_info.asset_high == 1 && primary_info.asset_low == 1,
          "primary scene C info");
  std::uint64_t high = 99, low = 98;
  Require(api.resolve_scene(api.context, "Level01.scene", 13, &high, &low) == 0 &&
              runtime::AssetUuid{high, low} == testscene::kLevel,
          "C catalog resolution");
  const auto title = session.View().primary;
  Require(session.RequestLoad(testscene::kLevel, Mode::Additive, false, request) == Error::None &&
              session.Process(prepare),
          "additive load failed");
  Require(session.View().primary == title && session.View().instances.size() == 2 &&
              runtime::CaptureGameSceneRenderItems(session.View())->size() == 2,
          "additive stole camera or omitted scene");
  std::uint64_t untouched = 123;
  Require(session.RequestLoad(testscene::kLevel, Mode::Additive, false, untouched) ==
                  Error::InvalidArgument &&
              untouched == 123,
          "duplicate additive scene admitted");
  const auto extra = session.View().instances.back().scene;
  Require(session.RequestUnload(extra, request) == Error::None && session.Process(prepare) &&
              session.RequestUnload(extra, untouched) == Error::NotFound && untouched == 123,
          "unload/stale instance policy");
  for (unsigned i = 0; i < 120; ++i) {
    Require(session.RequestLoad(i % 2 ? testscene::kTitle : testscene::kLevel, Mode::Replace, false,
                                request) == Error::None &&
                session.Process(prepare),
            "repeated A/B transition");
    const auto stats = session.Stats();
    Require(stats.scene_records == 2 && stats.instances == 1 && stats.stored_entities == 4 &&
                stats.audio_bindings == 1 && resources == 1 && game.GetEntity(keeper),
            "repeated transitions grew scene/binding/presentation ownership");
  }
  high = 91;
  low = 92;
  Require(api.resolve_scene(api.context, "Missing.scene", 13, &high, &low) == -5 && high == 91 &&
              low == 92,
          "missing C scene changed outputs");
  bool thread_rejected = false;
  std::thread wrong_thread([&] {
    std::uint64_t value = 42;
    thread_rejected = api.get_active_scene(api.context, &value) == -3 && value == 42;
  });
  wrong_thread.join();
  Require(thread_rejected, "wrong-thread scene service");
  runtime::GameplayServices services;
  services.scene = api;
  NexoraGameplayServicesApiV1 negotiated{};
  negotiated.struct_size = sizeof(negotiated);
  negotiated.abi_version = 1;
  Require(services.GetApi(&negotiated) == 0 && negotiated.get_scene_api,
          "scene service negotiation");
  NexoraGameplaySceneApiV1 copied{};
  copied.struct_size = sizeof(copied);
  copied.abi_version = 1;
  Require(negotiated.get_scene_api(negotiated.context, &copied) == 0 &&
              copied.context == api.context,
          "copied scene table");
  negotiated.struct_size = offsetof(NexoraGameplayServicesApiV1, get_scene_api);
  const auto sentinel = negotiated.get_scene_api;
  Require(services.GetApi(&negotiated) == 0 &&
              negotiated.struct_size == offsetof(NexoraGameplayServicesApiV1, get_scene_api) &&
              negotiated.get_scene_api == sentinel,
          "old services prefix overwritten by suffix");
  Require(session.RequestLoad(testscene::kLevel, Mode::Additive, true, request) == Error::None &&
              session.Process(prepare),
          "persistent authored scene load");
  const auto retained = session.View().instances.back().scene;
  Require(session.RequestUnload(retained, untouched) == Error::InvalidArgument &&
              session.RequestLoad(testscene::kTitle, Mode::Replace, false, request) ==
                  Error::None &&
              session.Process(prepare) && game.InternalWorld().FindScene(retained),
          "persistent scene was unloaded by Replace");
  const auto primary_to_unload = session.View().primary;
  Require(session.RequestUnload(primary_to_unload, request) == Error::None &&
              session.Process(prepare) && session.View().primary == retained &&
              session.View().camera && visible == retained,
          "unloading primary did not select retained camera");
  Require(session.RequestLoad(testscene::kLevel, Mode::Replace, false, request) == Error::None,
          "stop fixture request");
  cancel = true;
  const auto last_visible = visible;
  Require(!session.Process(prepare) && visible == last_visible && resources == 1,
          "Stop during prepare published candidate resources");
  session.Stop();
  Require(session.Status(request, status) == Error::None && status.state == 4 &&
              session.RequestLoad(testscene::kTitle, Mode::Replace, false, untouched) ==
                  Error::Lifecycle,
          "Stop did not cancel/block pending work");
  presentation.reset();
  Require(resources == 0 && frame->front().mesh->vertices.size() == 3,
          "final presentation/source resource lifetime");
}

struct ScriptHost final {
  runtime::GameplayServices services;
  std::size_t allocations{}, applied{}, ready{}, stopped{};
  NexoraGameplayHostV3 Host() {
    NexoraGameplayHostV3 host{};
    host.struct_size = sizeof(host);
    host.abi_version = 3;
    host.capabilities = 1ULL << 6;
    host.context = this;
    host.allocate = [](void *p, std::uint64_t, std::uint64_t size,
                       std::uint64_t alignment) -> void * {
      if (!size || size > 1024 * 1024 || alignment < 8 || alignment > 64 ||
          (alignment & (alignment - 1)))
        return nullptr;
      auto *value =
          ::operator new(static_cast<std::size_t>(size), std::align_val_t(alignment), std::nothrow);
      if (value)
        ++static_cast<ScriptHost *>(p)->allocations;
      return value;
    };
    host.deallocate = [](void *p, std::uint64_t, void *allocation, std::uint64_t,
                         std::uint64_t alignment) {
      ::operator delete(allocation, std::align_val_t(alignment));
      --static_cast<ScriptHost *>(p)->allocations;
    };
    host.log = [](void *p, std::uint32_t, const char *text, std::uint32_t length) {
      auto &self = *static_cast<ScriptHost *>(p);
      const std::string_view message(text, length);
      self.ready += message == "scene fixture ready";
      self.applied += message == "scene fixture applied";
      self.stopped += message == "scene fixture stopped";
    };
    host.get_services_api = [](void *p, NexoraGameplayServicesApiV1 *output) {
      return static_cast<ScriptHost *>(p)->services.GetApi(output);
    };
    return host;
  }
};
void Script(const std::filesystem::path &library) {
  const auto project = testscene::Project();
  game::GameWorld world(runtime::WorldKind::Play);
  runtime::GameSceneSession session(world, project);
  std::uint64_t request{};
  Require(session.RequestLoad(project->StartupScene(), Mode::Replace, false, request) ==
                  Error::None &&
              session.Process(),
          "script startup");
  const auto initial = session.View().primary;
  ScriptHost provider;
  provider.services.scene = session.Api();
  runtime::GameplayModuleHost module(provider.Host());
  Require(std::filesystem::is_regular_file(library), "SDK Zig module output path is missing");
  Require(module.Load(library) && provider.allocations == 1 && provider.ready == 1,
          "SDK Zig module did not negotiate scene service/startup");
  std::size_t transitions{};
  auto previous = initial;
  for (unsigned frame = 0; frame < 120; ++frame) {
    Require(module.Update(1.0 / 60.0), "actual Zig module callback failed");
    Require(session.View().primary == previous, "script request changed scene inside callback");
    world.EndFrame();
    Require(session.Process(), "script scene request failed at frame boundary");
    if (session.View().primary != previous) {
      previous = session.View().primary;
      ++transitions;
    }
  }
  Require(transitions == 2 && provider.applied == 2 &&
              session.View().instances.front().asset == testscene::kLevel,
          "actual Zig module did not complete Level01 to Title to Level01");
  session.Stop();
  module.Unload();
  Require(provider.allocations == 0 && provider.stopped == 1,
          "Zig module Stop/service/allocator lifetime failed");
  std::cout << "Actual SDK Zig module: non-Main startup, two deferred transitions and Stop/Destroy "
               "passed\n";
}
} // namespace
int Dispatch(int argc, const std::filesystem::path &first, const std::filesystem::path &second) {
  try {
    if (argc == 3 && (first == "--write-game" || first == "--write-game-bad-camera" ||
                      first == "--write-game-empty")) {
      auto package = nexora::testscene::Package(first == "--write-game-bad-camera");
      if (first == "--write-game-empty") {
        nexora::runtime::World empty;
        const auto scene = empty.LoadScene("Empty startup");
        const auto encoded = nexora::runtime::EncodeCookedScene({*empty.SaveScene(scene), {}, {}});
        Require(encoded.HasValue(), "empty scene encoding failed");
        package.scenes = {{nexora::testscene::kLevel, "Empty.scene"}};
        package.assets = {nexora::testscene::Cook(
            nexora::testscene::kLevel, nexora::runtime::kCookedSceneType, encoded.Value())};
      }
      const auto bytes = nexora::runtime::EncodeGameProjectPackage(package);
      Require(bytes.has_value(), "game fixture encoding failed");
      std::ofstream output(second, std::ios::binary | std::ios::trunc);
      output.write(reinterpret_cast<const char *>(bytes->data()),
                   static_cast<std::streamsize>(bytes->size()));
      output.close();
      Require(static_cast<bool>(output), "game fixture writing failed");
      return 0;
    }
    if (argc != 1 && argc != 2)
      return 2;
    SessionWire();
    RotationCheckpoint();
    DespawnCheckpoint();
    DeferredUnloadCheckpoint();
    Core();
    if (argc == 2)
      Script(first);
    std::cout << "Queued scene transitions, 120 A/B cycles, failure conservation, C service and "
                 "prefix passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
#if defined(_WIN32)
int wmain(int argc, wchar_t **argv) {
  return Dispatch(argc, argc > 1 ? argv[1] : L"", argc > 2 ? argv[2] : L"");
}
#else
int main(int argc, char **argv) {
  const auto path = [](const char *value) {
    const std::string_view text(value);
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
  };
  return Dispatch(argc, argc > 1 ? path(argv[1]) : std::filesystem::path{},
                  argc > 2 ? path(argv[2]) : std::filesystem::path{});
}
#endif
