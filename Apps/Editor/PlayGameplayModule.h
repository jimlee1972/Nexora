#pragma once

#include "Nexora/Editor/MeshAssetCatalog.h"
#include "Nexora/Foundation/Types.h"
#include "Nexora/Game/GameplayHostBridge.h"
#include "Nexora/Runtime/GameplayModuleHost.h"
#include "Nexora/Runtime/GameplayServices.h"
#include "PlayApiProxy.h"
#include "PlayDebugLines.h"
#include "PlayInputState.h"
#include "PlaySceneServices.h"
#include "PlayTwoDServices.h"
#if defined(NEXORA_HAS_2D)
#include "Nexora/TwoD/GameSpriteSession.h"
#endif
#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <unordered_map>

namespace nexora::editor::preview {

// Owner-thread embedding of a component-oriented V3 gameplay library in the actual Play clone.
// Unload must precede PlaySession::Stop: destroy callbacks may still read/write that World.
class PlayGameplayModule final {
public:
  struct AllocationSnapshot final {
    std::uint64_t live_allocations{}, live_bytes{}, peak_allocations{}, peak_bytes{};
    std::uint64_t rejected_allocations{}, rejected_deallocations{};
    std::uint64_t reclaimed_allocations{}, reclaimed_bytes{};
  };
  using LogSink = std::function<void(std::uint32_t, std::string)>;
  using LogRejectionSink = std::function<void()>;
  static constexpr std::size_t kMaximumLogMessageBytes = 4096;
  explicit PlayGameplayModule(LogSink log = {}, LogRejectionSink rejected_log = {})
      : log_(std::move(log)), rejected_log_(std::move(rejected_log)) {}
  ~PlayGameplayModule() { Unload(); }
  PlayGameplayModule(const PlayGameplayModule &) = delete;
  PlayGameplayModule &operator=(const PlayGameplayModule &) = delete;

  bool LoadRelative(runtime::World &world, const std::filesystem::path &root,
                    std::string_view relative, std::string &error,
                    std::shared_ptr<const MeshAssetCatalog> assets = {},
                    const PlayTwoDBinding &two_d = {},
                    NexoraGameplaySceneApiV1 packaged_scene = {}) try {
    Unload();
    if (assets && !assets->Generation()) {
      error = "Play mesh snapshot is unavailable.";
      return false;
    }
    const std::filesystem::path name{std::u8string(relative.begin(), relative.end())};
    if (name.empty() || name.is_absolute() || name.has_root_name()) {
      error = "Choose a gameplay library relative to the project root.";
      return false;
    }
    std::error_code ec;
    const auto directory = std::filesystem::canonical(root, ec);
    if (ec) {
      error = "Project root is unavailable.";
      return false;
    }
    const auto library = std::filesystem::canonical(directory / name, ec);
    const auto local = library.lexically_relative(directory);
    if (ec || local.empty() || local.is_absolute() || *local.begin() == ".." ||
        !std::filesystem::is_regular_file(library, ec) || ec) {
      error = "Gameplay library must be a file inside this project.";
      return false;
    }
    if (!scenes_.Bind(world)) {
      error = "Gameplay requires an isolated Play World.";
      return false;
    }
    world_ = &world;
    mesh_assets_ = std::move(assets);
    if (!BindPackagedScene(packaged_scene, two_d.scene)) {
      Unload();
      error = "Packaged scene service is incomplete or conflicts with custom 2D Play.";
      return false;
    }
    if (!BindTwoD(world, two_d, true)) {
      Unload();
      error = "Play 2D services require a frozen asset snapshot and an active Play scene.";
      return false;
    }
    module_.emplace(Host());
    if (!module_->Load(library)) {
      Unload();
      error = "Gameplay library could not start (path, ABI, or lifecycle failure).";
      return false;
    }
    return true;
  } catch (const std::exception &) {
    Unload();
    error = "Gameplay library path or load failed.";
    return false;
  }
  // Static loader overload is useful for embedding tests; it has the same owning lifetime.
  bool Load(runtime::World &world, NexoraGameModuleLoadV3Fn loader,
            std::shared_ptr<const MeshAssetCatalog> assets = {}, const PlayTwoDBinding &two_d = {},
            NexoraGameplaySceneApiV1 packaged_scene = {}) try {
    Unload();
    if (assets && !assets->Generation())
      return false;
    if (!scenes_.Bind(world))
      return false;
    world_ = &world;
    mesh_assets_ = std::move(assets);
    if (!BindPackagedScene(packaged_scene, two_d.scene)) {
      Unload();
      return false;
    }
    if (!BindTwoD(world, two_d)) {
      Unload();
      return false;
    }
    module_.emplace(Host());
    if (module_->Load(loader))
      return true;
    Unload();
    return false;
  } catch (...) {
    Unload();
    return false;
  }
  // Own the authored Sprite preview in the actual clone without loading a library or opening
  // native audio. The same Unload-before-Stop order drains textures and the borrowed World.
  bool BindAuthoredPreview(runtime::World &world, const PlayTwoDBinding &binding) try {
    Unload();
#if defined(NEXORA_HAS_2D)
    if (!binding.authoring)
      return false;
    std::string error;
    const auto references = CapturePlaySourceReferences(*binding.authoring, error);
    if (!references || references->empty() || !BindTwoD(world, binding)) {
      Unload();
      return false;
    }
    world_ = &world;
    return true;
#else
    static_cast<void>(world);
    static_cast<void>(binding);
    return false;
#endif
  } catch (...) {
    Unload();
    return false;
  }
  // One keyboard/mouse source has exactly one logical owner. Switching revokes held state;
  // the next focused batch is discarded by the existing acquisition handshake.
  bool SetInputUser(std::uint32_t user) noexcept {
    if (user >= PlayInputBindings::kMaximumUsers)
      return false;
    if (input_user_ != user) {
      SetInputFocus(false);
      input_user_ = user;
    }
    return true;
  }
  [[nodiscard]] std::uint32_t InputUser() const noexcept { return input_user_; }
  void SetInputFocus(bool focused) noexcept {
    input_.SetFocused(focused);
#if defined(NEXORA_HAS_2D)
    if (!focused && two_d_)
      two_d_->RevokeInput();
#endif
  }
#if defined(NEXORA_HAS_2D)
  [[nodiscard]] std::optional<PlayTwoDFrame> TwoDFrame(Nexora::Presentation::SceneViewport viewport,
                                                       bool includeSprites = true) {
    return two_d_ ? two_d_->ExtractFrame(viewport, includeSprites) : std::optional<PlayTwoDFrame>{};
  }
  void SetGameViewport(Nexora::Presentation::SceneViewport viewport) noexcept {
    if (two_d_)
      two_d_->SetViewport(viewport);
  }
  [[nodiscard]] std::vector<std::uint64_t> TakeRetiredTwoDTextures() noexcept {
    std::vector<std::uint64_t> result;
    result.swap(retired_two_d_textures_);
    return result;
  }
#endif
  bool SetInputBindings(const PlayInputBindings &bindings) noexcept {
    return input_.SetBindings(bindings);
  }
  void ProcessInput(std::span<const Nexora::Window::WindowEvent> events) noexcept {
    const bool accepted = input_.Process(events);
#if defined(NEXORA_HAS_2D)
    if (two_d_)
      two_d_->ProcessInput(events, accepted, input_user_);
#else
    static_cast<void>(accepted);
#endif
  }
  [[nodiscard]] bool IsLoaded() const noexcept { return module_ && module_->IsLoaded(); }
#if defined(NEXORA_HAS_2D)
  [[nodiscard]] std::shared_ptr<const TwoDPlayAssets> TwoDAssets() const noexcept {
    return two_d_ ? two_d_->Assets() : nullptr;
  }
  [[nodiscard]] std::optional<twod::SpriteFrame>
  ExtractTwoDFrame(std::uint32_t width, std::uint32_t height,
                   const PlayTwoDServices::TextureResolver &textures) {
    return two_d_ ? two_d_->ExtractFrame(width, height, textures) : std::nullopt;
  }
#endif
  // Owning payload-only observations; no native/allocator overhead, RSS or GPU inference.
  [[nodiscard]] AllocationSnapshot Allocations() const noexcept { return allocation_stats_; }
  [[nodiscard]] AllocationSnapshot LastTeardownAllocations() const noexcept {
    return last_allocation_stats_;
  }
  [[nodiscard]] std::uint64_t AllocationTeardownSequence() const noexcept {
    return allocation_teardown_sequence_;
  }
  [[nodiscard]] bool IsBoundTo(const runtime::World *world) const noexcept {
    return world && world_ == world;
  }
  bool FixedUpdate(double seconds) {
    if (IsLoaded() && module_->SupportsFixedUpdate() && !module_->FixedUpdate(seconds))
      return false;
    return AdvanceAuthoredPhysics(seconds);
  }
  bool AdvanceAuthoredPhysics(double seconds) {
#if defined(NEXORA_HAS_2D)
    if (two_d_) {
      world_->EndFrame();
      return two_d_->AdvanceSimulation(seconds);
    }
#else
    static_cast<void>(seconds);
#endif
    return true;
  }
  bool Update(double seconds) {
    if (!IsLoaded())
      return true;
    if (!std::isfinite(seconds) || seconds < 0)
      return false;
    Increment(diagnostics_frame_);
    if (!module_->Update(seconds))
      return false;
#if defined(NEXORA_HAS_2D)
    if (two_d_)
      two_d_->UpdateAudio(seconds);
#endif
    return true;
  }
  // The owner calls once before fixed ticks and Update in a playing frame. Paused Steps and
  // rendering never advance time; invalid deltas leave the owning queue unchanged.
  bool AdvanceDebugLines(double seconds) noexcept {
    if (!std::isfinite(seconds) || seconds < 0)
      return false;
    debug_lines_.Advance(seconds);
    return true;
  }
  [[nodiscard]] std::span<const NexoraDebugLine> DebugLines() const noexcept {
    return debug_lines_.Lines();
  }
  void Unload() noexcept {
    SetInputFocus(false);
    input_user_ = 0;
    module_.reset();
    // Keep the revoked top-level proxy alive while this host owner lives. Observers may test
    // World/allocator revocation after Unload; its provider sees world_ == nullptr below.
    static_cast<void>(gate_.SetPhase(PlayServiceGate::Phase::Live));
    packaged_services_.scene = {};
    scene_proxy_.reset();
#if defined(NEXORA_HAS_2D)
    if (two_d_) {
      try {
        two_d_->RetireTextures(retired_two_d_textures_);
      } catch (...) {
      }
    }
    two_d_.reset();
    game_two_d_.reset();
    game_sprites_ = nullptr;
#endif
    const bool had_session = world_ != nullptr;
    scenes_.Clear();
    world_ = nullptr;
    mesh_assets_.reset();
    debug_lines_.Clear();
    for (const auto &[pointer, allocation] : allocations_)
      ::operator delete(pointer, std::align_val_t(allocation.alignment));
    allocations_.clear();
    bytes_ = 0;
    const auto retained = allocation_stats_;
    allocation_stats_ = {};
    if (had_session) {
      Increment(allocation_teardown_sequence_);
      last_allocation_stats_ = retained;
      last_allocation_stats_.reclaimed_allocations = retained.live_allocations;
      last_allocation_stats_.reclaimed_bytes = retained.live_bytes;
      last_allocation_stats_.live_allocations = last_allocation_stats_.live_bytes = 0;
      // Call the existing bounded Console sink only after reclamation and revocation. A failing
      // sink must never interrupt Unload, and repeated Unload must not duplicate this warning.
      if (retained.live_allocations && log_) {
        try {
          log_(static_cast<std::uint32_t>(core::LogLevel::Warning),
               "Play teardown reclaimed " + std::to_string(retained.live_allocations) +
                   " host allocations (" + std::to_string(retained.live_bytes) +
                   " payload bytes) left after module callbacks.");
        } catch (...) {
        }
      }
    }
    diagnostics_frame_ = diagnostics_errors_ = 0;
  }

private:
  friend struct PlayGameplayDiagnosticsTestAccess;
  friend class ReloadablePlayGameplayModule;
  static void Increment(std::uint64_t &value) noexcept {
    if (value != std::numeric_limits<std::uint64_t>::max())
      ++value;
  }
  int32_t RecordResult(int32_t result) noexcept {
    if (result != NEXORA_GAMEPLAY_OK)
      Increment(diagnostics_errors_);
    return result;
  }
  struct Allocation final {
    std::uint64_t owner;
    std::size_t size, alignment;
  };
  bool BindPackagedScene(NexoraGameplaySceneApiV1 api, runtime::Id two_d_scene) noexcept {
    if (!api.struct_size)
      return true;
    if (two_d_scene || api.struct_size < sizeof(api) || api.abi_version != 1 ||
        !api.resolve_scene || !api.request_load || !api.request_unload || !api.get_status ||
        !api.get_active_scene || !api.get_scene_info)
      return false;
    api.struct_size = sizeof(api);
    scene_proxy_.emplace(gate_, api);
#define NX_SCENE_PROXY(field, writes)                                                              \
  scene_proxy_                                                                                     \
      ->Bind<&NexoraGameplaySceneApiV1::field,                                                     \
             offsetof(NexoraGameplaySceneApiV1, field) + sizeof(NexoraGameplaySceneApiV1::field),  \
             writes>()
    NX_SCENE_PROXY(resolve_scene, false);
    NX_SCENE_PROXY(request_load, true);
    NX_SCENE_PROXY(request_unload, true);
    NX_SCENE_PROXY(get_status, false);
    NX_SCENE_PROXY(get_active_scene, false);
    NX_SCENE_PROXY(get_scene_info, false);
#undef NX_SCENE_PROXY
    packaged_services_.scene = scene_proxy_->Get();
    return true;
  }
  bool BindTwoD(runtime::World &world, const PlayTwoDBinding &binding, bool native = false) {
#if defined(NEXORA_HAS_2D)
    if (binding.game) {
      if (binding.scene || binding.assets || binding.authoring || !gate_.Check(true, true))
        return false;
      return BindGameSprites(world, binding.game);
    }
    if (!binding.scene && !binding.assets)
      return true;
    two_d_ = PlayTwoDServices::Bind(world, binding, native, &gate_);
    return bool(two_d_);
#else
    static_cast<void>(world);
    static_cast<void>(native);
    return !binding.scene;
#endif
  }
#if defined(NEXORA_HAS_2D)
  // Internal candidate preparation also calls this over its already forked owner.
  bool BindGameSprites(runtime::World &world, twod::GameSpriteSession *sprites) {
    if (!sprites || &sprites->WorldOwner() != &world || !sprites->Available() ||
        !sprites->Bridge().PrepareAnimations())
      return false;
    game_two_d_.emplace(gate_, sprites->Bridge());
    game_sprites_ = sprites;
    return true;
  }
#endif
  static PlayGameplayModule &Self(void *context) {
    return *static_cast<PlayGameplayModule *>(context);
  }
  NexoraGameplayHostV3 Host() {
    NexoraGameplayHostV3 host{};
    host.struct_size = sizeof(host);
    host.abi_version = NEXORA_GAMEPLAY_ABI_VERSION;
    host.capabilities = NEXORA_GAMEPLAY_CAPABILITY_HOST_ALLOCATOR |
                        NEXORA_GAMEPLAY_CAPABILITY_SCENE_API |
                        NEXORA_GAMEPLAY_CAPABILITY_POINTER_INPUT;
#if defined(NEXORA_HAS_2D)
    if (game_two_d_)
      host.capabilities |= NEXORA_GAMEPLAY_CAPABILITY_2D_API;
    if (two_d_) {
      host.capabilities |=
          NEXORA_GAMEPLAY_CAPABILITY_2D_API | NEXORA_GAMEPLAY_CAPABILITY_SERVICES_API;
      host.get_services_api = [](void *context, NexoraGameplayServicesApiV1 *output) -> int32_t {
        auto &self = Self(context);
        return self.RecordResult(self.two_d_ ? self.two_d_->GetServices(output)
                                             : NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      };
    }
    if (two_d_ || game_two_d_)
      host.get_twod_api = [](void *context, NexoraTwoDApiV1 *output) -> int32_t {
        auto &self = Self(context);
        return self.RecordResult(self.game_two_d_ ? self.game_two_d_->GetApi(output)
                                 : self.two_d_    ? self.two_d_->GetApi(output)
                                                  : NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      };
#endif
    if (packaged_services_.scene.struct_size) {
      host.capabilities |= NEXORA_GAMEPLAY_CAPABILITY_SERVICES_API;
      host.get_services_api = [](void *context, NexoraGameplayServicesApiV1 *output) -> int32_t {
        auto &self = Self(context);
        return self.RecordResult(self.packaged_services_.GetApi(output));
      };
    }
    host.context = this;
    host.log = [](void *context, std::uint32_t level, const char *message, std::uint32_t length) {
      try {
        auto &self = Self(context);
        // Reject before reading oversized/invalid pointer-length data; never truncate UTF-8.
        if (level > static_cast<std::uint32_t>(core::LogLevel::Fatal) ||
            length > kMaximumLogMessageBytes || (!message && length)) {
          if (self.rejected_log_)
            self.rejected_log_();
          return;
        }
        const std::string_view text =
            length ? std::string_view(message, length) : std::string_view{};
        if (text.find('\0') != std::string_view::npos || !foundation::IsValidUtf8(text)) {
          if (self.rejected_log_)
            self.rejected_log_();
          return;
        }
        if (self.log_)
          self.log_(level, std::string(text));
      } catch (...) {
      }
    };
    host.read_component = [](void *context, std::uint64_t entity, std::uint64_t type, void *data,
                             std::uint32_t size) -> int32_t {
      try {
        const auto *world = Self(context).world_;
        return Self(context).RecordResult(
            world ? game::ReadGameplayComponent(*world, entity, type, data, size)
                  : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      } catch (...) {
        return Self(context).RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      }
    };
    host.write_component = [](void *context, std::uint64_t entity, std::uint64_t type,
                              const void *data, std::uint32_t size) -> int32_t {
      try {
        auto *world = Self(context).world_;
        return Self(context).RecordResult(
            world ? game::WriteGameplayComponent(*world, entity, type, data, size)
                  : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      } catch (...) {
        return Self(context).RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      }
    };
    host.allocate = [](void *context, std::uint64_t owner, std::uint64_t size,
                       std::uint64_t alignment) -> void * {
      auto &self = Self(context);
      if (!self.world_)
        return nullptr;
      if (!size || size > 16 * 1024 * 1024 || !std::has_single_bit(alignment) ||
          alignment < alignof(void *) || alignment > 4096 ||
          size > 64 * 1024 * 1024 - self.bytes_) {
        Increment(self.allocation_stats_.rejected_allocations);
        return nullptr;
      }
      auto *pointer =
          ::operator new(static_cast<std::size_t>(size), std::align_val_t(alignment), std::nothrow);
      if (!pointer) {
        Increment(self.allocation_stats_.rejected_allocations);
        return nullptr;
      }
      try {
        self.allocations_.emplace(pointer, Allocation{owner, static_cast<std::size_t>(size),
                                                      static_cast<std::size_t>(alignment)});
        self.bytes_ += size;
        auto &stats = self.allocation_stats_;
        ++stats.live_allocations;
        stats.live_bytes = self.bytes_;
        stats.peak_allocations = std::max(stats.peak_allocations, stats.live_allocations);
        stats.peak_bytes = std::max(stats.peak_bytes, stats.live_bytes);
        return pointer;
      } catch (...) {
        ::operator delete(pointer, std::align_val_t(alignment));
        Increment(self.allocation_stats_.rejected_allocations);
        return nullptr;
      }
    };
    host.deallocate = [](void *context, std::uint64_t owner, void *pointer, std::uint64_t size,
                         std::uint64_t alignment) {
      auto &self = Self(context);
      if (!self.world_)
        return;
      const auto found = self.allocations_.find(pointer);
      if (found == self.allocations_.end() || found->second.owner != owner ||
          found->second.size != size || found->second.alignment != alignment) {
        Increment(self.allocation_stats_.rejected_deallocations);
        return;
      }
      self.bytes_ -= found->second.size;
      --self.allocation_stats_.live_allocations;
      self.allocation_stats_.live_bytes = self.bytes_;
      ::operator delete(pointer, std::align_val_t(found->second.alignment));
      self.allocations_.erase(found);
    };
    host.capture_input = [](void *context, std::uint32_t user,
                            NexoraInputSnapshot *snapshot) -> int32_t {
      if (!snapshot || user >= PlayInputBindings::kMaximumUsers)
        return Self(context).RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      const auto &self = Self(context);
      auto copied = self.input_.Snapshot();
      if (user != self.input_user_) {
        copied.move_x = copied.move_y = 0;
        copied.buttons = 0;
      }
      *snapshot = copied;
      return NEXORA_GAMEPLAY_OK;
    };
    host.capture_pointer_input = [](void *context, std::uint32_t user,
                                    NexoraPointerInputSnapshotV1 *snapshot) -> int32_t {
      auto &self = Self(context);
      if (!snapshot || user >= PlayInputBindings::kMaximumUsers)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      if (snapshot->struct_size < sizeof(*snapshot))
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_UNSUPPORTED);
      if (!self.world_)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      auto copied = self.input_.PointerSnapshot();
      if (user != self.input_user_) {
        copied.delta_x = copied.delta_y = copied.wheel_x = copied.wheel_y = 0;
        copied.buttons = 0;
      }
      *snapshot = copied;
      return NEXORA_GAMEPLAY_OK;
    };
    host.resolve_asset = [](void *context, std::uint64_t high, std::uint64_t low,
                            NexoraAssetHandle *output) -> int32_t {
      auto &self = Self(context);
      if (!output || (!high && !low))
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      if (!self.world_)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      if (!self.mesh_assets_)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_UNSUPPORTED);
      const auto asset =
          self.mesh_assets_->ResolveAsset({high, low}, self.mesh_assets_->Generation());
      if (!asset)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      *output = {asset->resource};
      return self.RecordResult(NEXORA_GAMEPLAY_OK);
    };
    host.load_scene = [](void *context, const char *name, std::uint32_t length,
                         std::uint32_t persistent, std::uint64_t *scene) -> int32_t {
      return Self(context).RecordResult(
          Self(context).scenes_.Load(name, length, persistent, scene));
    };
    host.activate_scene = [](void *context, std::uint64_t scene) -> int32_t {
      return Self(context).RecordResult(Self(context).scenes_.Activate(scene));
    };
    host.spawn_entity = [](void *context, std::uint64_t scene,
                           const NexoraEntitySpawnDescriptor *descriptor,
                           std::uint64_t *entity) -> int32_t {
      return Self(context).RecordResult(Self(context).scenes_.Spawn(scene, descriptor, entity));
    };
    host.despawn_entity = [](void *context, std::uint64_t entity) -> int32_t {
      auto &self = Self(context);
#if defined(NEXORA_HAS_2D)
      return self.RecordResult(self.scenes_.Despawn(
          entity,
          [](void *opaque, runtime::Id id) {
            auto &owner = Self(opaque);
            if (owner.two_d_)
              owner.two_d_->ForgetEntity(id);
            if (owner.game_sprites_)
              owner.game_sprites_->Bridge().ForgetEntity(id);
          },
          context));
#else
      return self.RecordResult(self.scenes_.Despawn(entity));
#endif
    };
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
    host.raycast = [](void *context, const NexoraRaycastRequest *request,
                      NexoraRaycastHit *hit) -> int32_t {
      return Self(context).RecordResult(Self(context).scenes_.Raycast(request, hit));
    };
#endif
    host.get_diagnostics = [](void *context, NexoraFrameDiagnostics *output) -> int32_t {
      auto &self = Self(context);
      if (!output)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      if (!self.world_)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      // No host mutex reentry, allocation or retained World/entity borrow.
      *output = {self.diagnostics_frame_, self.world_->ActiveEntityCount(),
                 self.DebugLines().size(), self.diagnostics_errors_};
      return NEXORA_GAMEPLAY_OK;
    };
    host.debug_draw_line = [](void *context, const NexoraDebugLine *line) -> int32_t {
      auto &self = Self(context);
      if (!line)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT);
      if (!self.world_)
        return self.RecordResult(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      return self.RecordResult(self.debug_lines_.Add(*line));
    };
    host_proxy_.emplace(gate_, host);
#define NX_HOST_PROXY(field, writes)                                                               \
  host_proxy_->Bind<&NexoraGameplayHostV3::field,                                                  \
                    offsetof(NexoraGameplayHostV3, field) + sizeof(NexoraGameplayHostV3::field),   \
                    writes>()
    NX_HOST_PROXY(log, false);
    NX_HOST_PROXY(read_component, false);
    NX_HOST_PROXY(write_component, true);
    NX_HOST_PROXY(allocate, true);
    NX_HOST_PROXY(deallocate, true);
    NX_HOST_PROXY(load_scene, true);
    NX_HOST_PROXY(activate_scene, true);
    NX_HOST_PROXY(spawn_entity, true);
    NX_HOST_PROXY(despawn_entity, true);
    NX_HOST_PROXY(capture_input, false);
    NX_HOST_PROXY(resolve_asset, false);
    NX_HOST_PROXY(raycast, true); // The provider prunes its mutable collider cache.
    NX_HOST_PROXY(debug_draw_line, true);
    NX_HOST_PROXY(get_diagnostics, false);
    NX_HOST_PROXY(get_twod_api, false);
    NX_HOST_PROXY(capture_pointer_input, false);
    NX_HOST_PROXY(get_services_api, false);
#undef NX_HOST_PROXY
    return host_proxy_->Get();
  }
  PlayServiceGate gate_;
  runtime::World *world_{};
  // Borrowed through module Stop/Destroy. The packaged owner supplies the canonical session API;
  // custom single-scene services and a main Game Sprite router are mutually exclusive.
  runtime::GameplayServices packaged_services_;
  std::shared_ptr<const MeshAssetCatalog> mesh_assets_;
  LogSink log_;
  LogRejectionSink rejected_log_;
  PlayInputState input_;
  std::uint32_t input_user_{};
  PlaySceneServices scenes_;
  PlayDebugLines debug_lines_;
  std::unordered_map<void *, Allocation> allocations_;
  std::uint64_t bytes_{};
  AllocationSnapshot allocation_stats_{}, last_allocation_stats_{};
  std::uint64_t allocation_teardown_sequence_{};
  std::uint64_t diagnostics_frame_{}, diagnostics_errors_{};
#if defined(NEXORA_HAS_2D)
  std::unique_ptr<PlayTwoDServices> two_d_;
  twod::GameSpriteSession *game_sprites_{};
  std::optional<PlayTwoDApiProxy> game_two_d_;
  std::vector<std::uint64_t> retired_two_d_textures_;
#endif
  std::optional<PlayApiProxy<NexoraGameplayHostV3>> host_proxy_;
  std::optional<PlayApiProxy<NexoraGameplaySceneApiV1>> scene_proxy_;
  std::optional<runtime::GameplayModuleHost> module_;
};
} // namespace nexora::editor::preview
