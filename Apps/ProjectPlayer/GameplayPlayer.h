#pragma once
#include "Nexora/Core/Diagnostics.h"

#include "Nexora/Game/GameplayHostBridge.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "Nexora/Runtime/GameplayAudio.h"
#include "Nexora/Runtime/GameplayGamepad.h"
#include "Nexora/Runtime/GameplayInput.h"
#include "Nexora/Runtime/GameplayModuleHost.h"
#include "Nexora/Runtime/GameplayServices.h"
#include "Nexora/Runtime/GameplayStorage.h"
#include "Nexora/Runtime/ProjectPackage.h"

#include <functional>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <type_traits>

namespace nexora::player {

// Owner-thread host. The module is destroyed before this context and its copied World.
// StaticView's immutable asset palette is not a dynamic mesh/2D renderer.
struct PlayerGameplay final {
  game::GameWorld world{runtime::WorldKind::Play};
  NexoraInputSnapshot input{};
  std::array<bool, 256> held_keys{};
  bool focused{};
  double pointer_x{}, pointer_y{};
  runtime::GameplayServices services;
  runtime::GameplayInput actions;
  runtime::NativeGameplayGamepad gamepad;
  runtime::GameplayAudio audio;
  std::unique_ptr<runtime::GameplayStorage> storage;
  runtime::Id scene{};
  std::uint64_t updates{}, fixed_updates{};
  // Optional application-owned adapter. Its stable context outlives every module callback;
  // source-free/StaticView hosts leave this empty and retain the original capability table.
  std::function<std::int32_t(NexoraTwoDApiV1 *)> get_twod;
  struct SpriteSignature {
    std::uint64_t geometry{}, bindings{};
  };
  std::function<std::optional<SpriteSignature>()> sprite_check;
  bool sprite_api_borrowed{};
  std::function<std::optional<std::vector<std::byte>>()> save_sprites;
  std::function<bool(std::span<const std::byte>)> restore_sprites;

  // A module can cache the service tables before a probe. Keep the check at
  // the callable boundary, including when the module ignores a denied write.
  NexoraGameplayInputApiV1 inputApi{};
  NexoraStorageApiV1 storageApi{};
  NexoraGameplayAudioApiV1 mixerApi{};
  NexoraGameplaySceneApiV1 sceneApi{};
  template <auto Table, auto Method, bool ReadOnly = false, class... Args>
  static std::int32_t Forward(void *context, Args... args) {
    if (!context)
      return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    if (!ReadOnly && RejectDuringProbe(context)) {
      if constexpr (std::is_same_v<decltype(Table), decltype(&PlayerGameplay::storageApi)>)
        return NEXORA_STORAGE_IO_ERROR;
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    }
    auto &source = static_cast<PlayerGameplay *>(context)->*Table;
    return (source.*Method)(source.context, args...);
  }
  void InstallInputApi() {
    using Api = NexoraGameplayInputApiV1;
    inputApi = actions.Api();
    auto &api = services.input;
    api = inputApi;
    api.context = this;
    api.read_action = Forward<&PlayerGameplay::inputApi, &Api::read_action, true>;
    api.bind = Forward<&PlayerGameplay::inputApi, &Api::bind>;
    api.clear_bindings = Forward<&PlayerGameplay::inputApi, &Api::clear_bindings>;
    api.read_device = Forward<&PlayerGameplay::inputApi, &Api::read_device, true>;
    api.read_pointer = Forward<&PlayerGameplay::inputApi, &Api::read_pointer, true>;
  }
  void InstallStorageApi(NexoraStorageApiV1 source) {
    using Api = NexoraStorageApiV1;
    storageApi = source;
    auto &api = services.storage;
    api = source;
    api.context = this;
    api.save = Forward<&PlayerGameplay::storageApi, &Api::save>;
    api.load = Forward<&PlayerGameplay::storageApi, &Api::load, true>;
    api.remove = Forward<&PlayerGameplay::storageApi, &Api::remove>;
    api.exists = Forward<&PlayerGameplay::storageApi, &Api::exists, true>;
  }
  void InstallAudioApi() {
    using Api = NexoraGameplayAudioApiV1;
    mixerApi = audio.Api();
    auto &api = services.audio;
    api = mixerApi;
    api.context = this;
    api.play = Forward<&PlayerGameplay::mixerApi, &Api::play>;
    api.stop = Forward<&PlayerGameplay::mixerApi, &Api::stop>;
    api.set_paused = Forward<&PlayerGameplay::mixerApi, &Api::set_paused>;
    api.set_gain = Forward<&PlayerGameplay::mixerApi, &Api::set_gain>;
    api.set_bus_gain = Forward<&PlayerGameplay::mixerApi, &Api::set_bus_gain>;
    api.is_playing = Forward<&PlayerGameplay::mixerApi, &Api::is_playing, true>;
    api.output_available = Forward<&PlayerGameplay::mixerApi, &Api::output_available, true>;
    api.stop_all = Forward<&PlayerGameplay::mixerApi, &Api::stop_all>;
    api.register_wave = Forward<&PlayerGameplay::mixerApi, &Api::register_wave>;
    api.remove_asset = Forward<&PlayerGameplay::mixerApi, &Api::remove_asset>;
  }
  void InstallSceneApi(NexoraGameplaySceneApiV1 source) {
    using Api = NexoraGameplaySceneApiV1;
    sceneApi = source;
    auto &api = services.scene;
    api = source;
    api.context = this;
    api.resolve_scene = Forward<&PlayerGameplay::sceneApi, &Api::resolve_scene, true>;
    api.request_load = Forward<&PlayerGameplay::sceneApi, &Api::request_load>;
    api.request_unload = Forward<&PlayerGameplay::sceneApi, &Api::request_unload>;
    api.get_status = Forward<&PlayerGameplay::sceneApi, &Api::get_status, true>;
    api.get_active_scene = Forward<&PlayerGameplay::sceneApi, &Api::get_active_scene, true>;
    api.get_scene_info = Forward<&PlayerGameplay::sceneApi, &Api::get_scene_info, true>;
  }

  bool InitializeServices(runtime::AssetUuid project_id,
                          const std::filesystem::path &save_directory) {
    InstallInputApi();
    InstallAudioApi();
    std::string audio_error;
    if (!audio.OpenDefaultOutput(audio_error))
      std::cerr << "ProjectPlayer audio output unavailable: " << audio_error << '\n';
    if (!save_directory.empty()) {
      storage = std::make_unique<runtime::GameplayStorage>(save_directory, project_id.ToString());
      NexoraStorageApiV1 api{};
      api.struct_size = sizeof(api);
      api.abi_version = NEXORA_STORAGE_ABI_VERSION;
      if (storage->GetApi(api) != NEXORA_GAMEPLAY_OK)
        return false;
      InstallStorageApi(api);
    }
    return true;
  }

  bool Initialize(const runtime::LoadedStaticProject &project,
                  const std::filesystem::path &save_directory) {
    if (!InitializeServices(project.ProjectId(), save_directory))
      return false;
    const auto snapshot = project.WorldView().SaveScene(project.SceneId());
    if (!snapshot)
      return false;
    const auto loaded = world.InternalWorld().LoadSceneSnapshot(*snapshot);
    if (!loaded || !world.ActivateScene(*loaded))
      return false;
    scene = *loaded;
    return true;
  }

  // Legacy V3 input retains its WASD/Space meaning; pointer coordinates belong to extensions.
  void CaptureEvents(std::span<const Nexora::Window::WindowEvent> events, bool native_focused,
                     std::uint64_t sequence) {
    focused = native_focused;
    if (!focused)
      held_keys.fill(false);
    (void)actions.BeginFrame();
    (void)actions.SetFocused(focused);
    for (const auto &event : events) {
      using Nexora::Window::WindowEventType;
      if (event.type == WindowEventType::FocusChanged) {
        focused = event.value0 != 0;
        if (!focused)
          held_keys.fill(false);
        (void)actions.SetFocused(focused);
      } else if (event.type == WindowEventType::Key) {
        if (focused && event.value0 >= 0 &&
            static_cast<std::size_t>(event.value0) < held_keys.size()) {
          held_keys[static_cast<std::size_t>(event.value0)] = event.value1 != 0;
          (void)actions.Submit(0, NEXORA_INPUT_DEVICE_KEYBOARD, 0,
                               static_cast<std::uint32_t>(event.value0),
                               event.value1 ? 1.0F : 0.0F);
        }
      } else if (event.type == WindowEventType::Pointer) {
        pointer_x = event.value0;
        pointer_y = event.value1;
        (void)actions.SubmitPointer(0, pointer_x, pointer_y);
      } else if (event.type == WindowEventType::Wheel) {
        (void)actions.SubmitPointer(0, pointer_x, pointer_y, event.value0, event.value1);
      } else if (event.type == WindowEventType::PointerButton) {
        (void)actions.Submit(0, NEXORA_INPUT_DEVICE_MOUSE, 0,
                             static_cast<std::uint32_t>(event.value0), event.value1 ? 1.0F : 0.0F);
      }
    }
    (void)gamepad.Poll(actions);
    const auto held = [&](Nexora::Window::Key key) {
      return held_keys[static_cast<std::size_t>(key)] ? 1.0 : 0.0;
    };
    using Nexora::Window::Key;
    input = {sequence, held(Key::D) - held(Key::A), held(Key::W) - held(Key::S),
             held(Key::Space) != 0 ? 1U : 0U, 0};
  }

  void CaptureNativeInput(const Nexora::Presentation::RenderSurface &surface) {
    CaptureEvents(surface.Events(), surface.Input().focused, surface.Input().sequence);
  }

  // Only the owner thread calls module callbacks in the controlled Player.
  // Reject direct writes and new service access even if save_state ignores errors.
  bool probing{}, rejected{};
  static bool RejectDuringProbe(void *context) noexcept {
    auto &self = *static_cast<PlayerGameplay *>(context);
    if (!self.probing)
      return false;
    self.rejected = true;
    return true;
  }
  struct CheckpointScope {
    PlayerGameplay &owner;
    explicit CheckpointScope(PlayerGameplay &player) noexcept : owner(player) {
      owner.probing = true;
      owner.rejected = false;
    }
    ~CheckpointScope() { owner.probing = false; }
    CheckpointScope(const CheckpointScope &) = delete;
    CheckpointScope &operator=(const CheckpointScope &) = delete;
  };
  bool ReloadModule(runtime::GameplayModuleHost &module, const std::filesystem::path &library,
                    std::vector<std::byte> &handoff) {
    if (probing)
      return false;
    runtime::GameplayModuleHost::ReloadTransaction guard{};
    guard.context = this;
    guard.capture_begin = [](void *context) noexcept {
      auto &self = *static_cast<PlayerGameplay *>(context);
      self.probing = true;
      self.rejected = false;
      return true;
    };
    guard.capture_valid = [](void *context) noexcept {
      return !static_cast<PlayerGameplay *>(context)->rejected;
    };
    guard.capture_end = [](void *context) noexcept {
      static_cast<PlayerGameplay *>(context)->probing = false;
    };
    return module.ReloadForCheckpoint(library, guard, handoff);
  }
  bool RestoreModule(runtime::GameplayModuleHost &module, const std::vector<std::byte> &state) {
    CheckpointScope scope(*this);
    return module.RestoreCheckpoint(state) && !rejected;
  }
  runtime::GameplayModuleHost::StateProbe Probe(runtime::GameplayModuleHost &module,
                                                std::vector<std::byte> *output = nullptr) {
    CheckpointScope scope(*this);
    auto result = module.CaptureCheckpoint(output);
    return rejected ? runtime::GameplayModuleHost::StateProbe{} : result;
  }

  NexoraGameplayHostV3 Host() {
    NexoraGameplayHostV3 host{};
    host.struct_size = sizeof(host);
    host.abi_version = NEXORA_GAMEPLAY_ABI_VERSION;
    host.capabilities =
        NEXORA_GAMEPLAY_CAPABILITY_HOST_ALLOCATOR | NEXORA_GAMEPLAY_CAPABILITY_SCENE_API;
    host.capabilities |= NEXORA_GAMEPLAY_CAPABILITY_SERVICES_API;
    host.context = this;
    if (get_twod) {
      host.capabilities |= NEXORA_GAMEPLAY_CAPABILITY_2D_API;
      host.get_twod_api = [](void *context, NexoraTwoDApiV1 *api) -> std::int32_t {
        if (RejectDuringProbe(context))
          return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
        try {
          return static_cast<PlayerGameplay *>(context)->get_twod(api);
        } catch (...) {
          return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
        }
      };
    }
    host.get_services_api = [](void *context, NexoraGameplayServicesApiV1 *api) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      return static_cast<PlayerGameplay *>(context)->services.GetApi(api);
    };
    host.log = [](void *, std::uint32_t level, const char *message, std::uint32_t length) {
      core::WriteGameplayDiagnostic(level, message, length);
      if (message && length <= 16 * 1024)
        std::cerr.write(message, length) << '\n';
    };
    host.read_component = [](void *context, std::uint64_t entity, std::uint64_t type, void *data,
                             std::uint32_t size) -> int32_t {
      try {
        return game::ReadGameplayComponent(static_cast<PlayerGameplay *>(context)->world, entity,
                                           type, data, size);
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    host.write_component = [](void *context, std::uint64_t entity, std::uint64_t type,
                              const void *data, std::uint32_t size) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      // Changing meshes/materials needs palette/resource admission beyond this static adapter.
      if (type == game::MeshRendererComponentType())
        return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
      try {
        return game::WriteGameplayComponent(static_cast<PlayerGameplay *>(context)->world, entity,
                                            type, data, size);
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    host.allocate = [](void *, std::uint64_t, std::uint64_t size,
                       std::uint64_t alignment) -> void * {
      if (!size || size > std::numeric_limits<std::size_t>::max() || !alignment ||
          alignment > std::numeric_limits<std::size_t>::max() || (alignment & (alignment - 1)))
        return nullptr;
      try {
        return ::operator new(static_cast<std::size_t>(size), std::align_val_t(alignment));
      } catch (...) {
        return nullptr;
      }
    };
    host.deallocate = [](void *, std::uint64_t, void *allocation, std::uint64_t,
                         std::uint64_t alignment) {
      if (allocation && alignment && !(alignment & (alignment - 1)))
        ::operator delete(allocation, std::align_val_t(alignment));
    };
    host.load_scene = [](void *context, const char *name, std::uint32_t length,
                         std::uint32_t persistent, std::uint64_t *scene) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      if (!name || !length || length > 4096 || !scene || persistent > 1)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      try {
        *scene = static_cast<PlayerGameplay *>(context)->world.LoadScene(std::string(name, length),
                                                                         persistent != 0);
        return NEXORA_GAMEPLAY_OK;
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    host.activate_scene = [](void *context, std::uint64_t scene) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      return static_cast<PlayerGameplay *>(context)->world.ActivateScene(scene)
                 ? NEXORA_GAMEPLAY_OK
                 : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    };
    host.spawn_entity = [](void *context, std::uint64_t scene,
                           const NexoraEntitySpawnDescriptor *wire,
                           std::uint64_t *entity) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      if (!wire || !entity || wire->struct_size < sizeof(*wire))
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      // Non-rendered logical entities are supported. New rendering/physics bindings are not.
      if (wire->components)
        return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
      try {
        game::EntitySpawnDescriptor descriptor;
        descriptor.transform = {wire->position.x, wire->position.y, wire->position.z};
        *entity = static_cast<PlayerGameplay *>(context)->world.SpawnEntity(scene, descriptor);
        return NEXORA_GAMEPLAY_OK;
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    host.despawn_entity = [](void *context, std::uint64_t entity) -> int32_t {
      if (RejectDuringProbe(context))
        return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
      try {
        return static_cast<PlayerGameplay *>(context)->world.DestroyEntity(entity)
                   ? NEXORA_GAMEPLAY_OK
                   : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    host.capture_input = [](void *context, std::uint32_t user,
                            NexoraInputSnapshot *snapshot) -> int32_t {
      if (user || !snapshot)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      *snapshot = static_cast<PlayerGameplay *>(context)->input;
      return NEXORA_GAMEPLAY_OK;
    };
    host.resolve_asset = [](void *, std::uint64_t, std::uint64_t, NexoraAssetHandle *) -> int32_t {
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    };
    host.raycast = [](void *, const NexoraRaycastRequest *, NexoraRaycastHit *) -> int32_t {
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    };
    host.debug_draw_line = [](void *, const NexoraDebugLine *) -> int32_t {
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    };
    host.get_diagnostics = [](void *context, NexoraFrameDiagnostics *diagnostics) -> int32_t {
      if (!diagnostics)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      try {
        const auto &self = *static_cast<PlayerGameplay *>(context);
        *diagnostics = {self.updates, self.world.Query(self.scene).size(), 0, 0};
        return NEXORA_GAMEPLAY_OK;
      } catch (...) {
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      }
    };
    return host;
  }
};
} // namespace nexora::player
