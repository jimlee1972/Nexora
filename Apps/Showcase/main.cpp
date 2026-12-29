#include "Nexora/Core/Diagnostics.h"
#include "Nexora/Core/Engine.h"
#include "Nexora/Foundation/BuildInfo.h"
#include "Nexora/Foundation/GameplayABI.h"
#include "Nexora/Game/GameWorld.h"
#include "Nexora/Game/GameplayHostBridge.h"
#include "Nexora/Math/Math.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "Nexora/RHI/DeviceSession.h"
#include "Nexora/RHI/GpuResidency.h"
#include "Nexora/RHI/ShaderReflection.h"
#include "Nexora/Renderer/FramePipeline.h"
#include "Nexora/Renderer/PipelineCache.h"
#include "Nexora/Renderer/RenderGraph.h"
#include "Nexora/Renderer/SceneFrame.h"
#include "Nexora/Runtime/GameplayModuleHost.h"
#include "ShowcasePerformance.h"
#include "ShowcaseProbes.h"
#include "ShowcaseRooms.h"
#include <chrono>
#include <thread>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

extern "C" int32_t NexoraGameModuleLoad(uint32_t requested_abi, NexoraGameModuleV3 *module);
extern "C" uint32_t NexoraGameModuleUpdateCount();
extern "C" double NexoraGameModuleElapsedSeconds();
extern "C" uint32_t NexoraGameModuleFixedUpdateCount();
extern "C" uint32_t NexoraGameModuleStartCount();

namespace {

using namespace nexora;

constexpr double kFixedDeltaSeconds = 1.0 / 60.0;
constexpr std::uint64_t kPrimaryEntityToken = 0;

struct CommandLine final {
  bool headless{false};
  bool validate_v1{};
  bool clean_view{};
  bool gpu_timing{};
  bool reload{true};
  bool frames_explicit{};
  bool scene_explicit{};
  bool pause_animation{}, activate_device{};
  std::string quality{"standard"};
  std::size_t frames{4};
  std::string mode{"interactive"};
  std::string scene{"hub"};
  std::string backend{"auto"};
  std::string gameplay_module{"auto"};
  std::filesystem::path gameplay_library;
  std::filesystem::path plugin_library;
  std::string capabilities{"auto"};
  std::filesystem::path report;
  std::filesystem::path markdown;
  std::string tour;
  std::string probe;
  std::string vsync{"on"};
  std::vector<std::string> arguments;
  std::uint32_t resize_width{};
  std::uint32_t resize_height{};
};

struct ShowcaseHostContext final {
  game::GameWorld *world{};
  core::AsyncLogService *log{};
  runtime::Id primary_entity{};
  runtime::Id scene{};
  runtime::Id camera_entity{};
  runtime::Id selected_entity{};
  std::uint64_t frame{};
  std::size_t debug_lines{};
  std::size_t api_errors{};
  std::size_t raycasts{};
  std::size_t camera_moves{};
  std::size_t read_callbacks{};
  std::size_t write_callbacks{};
  bool received_zig_log{};
  Nexora::Presentation::SurfaceInputSnapshot input{};
};

struct ShowcaseRun final {
  bool engine_initialized{};
  bool module_loaded{};
  bool lifecycle_ok{};
  bool scene_ok{};
  bool render_ok{};
  bool reload_ok{};
  bool shutdown_ok{};
  std::size_t frames{};
  std::size_t scene_entities{};
  std::size_t visible_meshes{};
  runtime::Id scene_id{};
  runtime::Id primary_entity{};
  game::EntitySnapshot primary_snapshot{};
  runtime::SceneFrameResult render{};
  rhi::DeviceDiagnostics device{};
  runtime::GameplayModuleHost::ReloadStats reload{};
  std::size_t read_callbacks{};
  std::size_t write_callbacks{};
  bool received_zig_log{};
  std::size_t debug_lines{};
  std::size_t api_errors{};
  std::size_t raycasts{};
  std::size_t camera_moves{};
  runtime::Id selected_entity{};
  runtime::Transform camera_transform{};
  std::string presentation_recovery{"render"};
  unsigned device_rebuilds{};
  bool dynamic_gameplay{};
  std::uint32_t start_count{};
  std::uint32_t fixed_update_count{};
  std::uint32_t update_count{};
  double elapsed_seconds{};
  bool native_presentation{};
  bool backend_fallback{};
  std::string fallback_reason;
  Nexora::Presentation::SurfaceDiagnostics surface{};
  std::string windowed_backend{"none"};
  std::uint32_t resize_requests{};
  std::uint32_t composed_frames{};
  std::uint32_t viewport_width{}, viewport_height{};
  std::uint32_t scene_draws{};
  std::uint32_t overlay_frames{};
  std::uint32_t native_graph_frames{};
  std::size_t native_graph_passes{}, native_graph_transitions{};
  std::vector<std::string> native_graph_order;
  std::string runtime_rooms{"null"};
  std::string quality{"standard"};
  std::string performance{"null"};
  std::string markdown;
  bool rooms_ok{};
};

enum class CapabilityState { Implemented, ContractOnly, Unavailable };

struct GalleryRoom final {
  std::string_view id;
  std::string_view title;
  CapabilityState state;
  std::string_view fallback;
};

constexpr std::array<GalleryRoom, 5> GalleryRooms(bool minimal = false) {
  if (minimal) {
    return {{{"math", "Math Lab", CapabilityState::Implemented,
              "CPU transform and ray/AABB diagnostics"},
             {"scene", "Scene Lab", CapabilityState::Implemented,
              "public scene/entity/component callbacks"},
             {"gameplay", "Gameplay Lab", CapabilityState::ContractOnly,
              "physics/navigation capability was not advertised"},
             {"presentation", "Presentation Lab", CapabilityState::ContractOnly,
              "animation/audio/VFX capability was not advertised"},
             {"streaming", "Streaming Lab", CapabilityState::Unavailable,
              "large-world capability was not advertised"}}};
  }
  return {
      {{"math", "Math Lab", CapabilityState::Implemented, "CPU transform and ray/AABB diagnostics"},
       {"scene", "Scene Lab", CapabilityState::Implemented,
        "public scene/entity/component callbacks"},
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
       {"gameplay", "Gameplay Lab", CapabilityState::Implemented, "deterministic physics raycast"},
#else
       {"gameplay", "Gameplay Lab", CapabilityState::ContractOnly,
        "physics/navigation simulation is disabled"},
#endif
#if NEXORA_PRESENTATION_ENABLED
       {"presentation", "Presentation Lab", CapabilityState::Implemented,
        "portable animation, audio, VFX, and media simulation"},
#else
       {"presentation", "Presentation Lab", CapabilityState::ContractOnly,
        "presentation simulation is disabled"},
#endif
#if NEXORA_LARGE_WORLD_ENABLED
       {"streaming", "Streaming Lab", CapabilityState::Implemented,
        "cell residency, budgets, and HLOD fallback"}}};
#else
       {"streaming", "Streaming Lab", CapabilityState::Unavailable,
        "large-world streaming is disabled"}}};
#endif
}

constexpr std::string_view ToString(CapabilityState state) {
  switch (state) {
  case CapabilityState::Implemented:
    return "IMPLEMENTED";
  case CapabilityState::ContractOnly:
    return "CONTRACT ONLY";
  case CapabilityState::Unavailable:
    return "UNAVAILABLE";
  }
  return "UNAVAILABLE";
}

const GalleryRoom *FindGalleryRoom(std::string_view id) {
  static constexpr auto rooms = GalleryRooms();
  for (const auto &room : rooms) {
    if (room.id == id)
      return &room;
  }
  return nullptr;
}

bool ParseUnsigned(std::string_view text, std::size_t &value) {
  if (text.empty())
    return false;
  const auto *begin = text.data();
  const auto *end = begin + text.size();
  const auto result = std::from_chars(begin, end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

bool ParseExtent(std::string_view text, std::uint32_t &width, std::uint32_t &height) {
  const auto separator = text.find('x');
  std::size_t parsedWidth = 0;
  std::size_t parsedHeight = 0;
  if (separator == std::string_view::npos ||
      !ParseUnsigned(text.substr(0, separator), parsedWidth) ||
      !ParseUnsigned(text.substr(separator + 1), parsedHeight) || parsedWidth == 0 ||
      parsedHeight == 0 || parsedWidth > 8192 || parsedHeight > 8192)
    return false;
  width = static_cast<std::uint32_t>(parsedWidth);
  height = static_cast<std::uint32_t>(parsedHeight);
  return true;
}

bool ParseCommandLine(int argc, char **argv, CommandLine &command, std::string &error) {
#ifdef NEXORA_SHOWCASE_PLUGIN_FILENAME
  command.plugin_library =
      std::filesystem::absolute(argv[0]).parent_path() / NEXORA_SHOWCASE_PLUGIN_FILENAME;
#endif
  for (int index = 1; index < argc; ++index) {
    const std::string_view argument{argv[index]};
    command.arguments.emplace_back(argument);
    if (argument == "--headless") {
      command.headless = true;
      command.mode = "headless";
    } else if (argument.starts_with("--plugin-library=")) {
      command.plugin_library = argument.substr(17);
      if (command.plugin_library.empty()) {
        error = "--plugin-library requires a path";
        return false;
      }
    } else if (argument == "--validate-v1") {
      command.validate_v1 = true;
    } else if (argument == "--gpu-timing") {
      command.gpu_timing = true;
    } else if (argument == "--pause-animation") {
      command.pause_animation = true;
    } else if (argument == "--activate-device") {
      command.activate_device = true;
    } else if (argument.starts_with("--quality=")) {
      command.quality = argument.substr(10);
      if (command.quality != "basic" && command.quality != "standard" &&
          command.quality != "high") {
        error = "--quality must be basic, standard or high";
        return false;
      }
    } else if (argument == "--no-reload") {
      command.reload = false;
    } else if (argument == "--help" || argument == "-h") {
      error = "help";
      return false;
    } else if (argument.starts_with("--frames=")) {
      if (!ParseUnsigned(argument.substr(9), command.frames) || command.frames == 0 ||
          command.frames > 10000) {
        error = "--frames must be an integer from 1 to 10000";
        return false;
      }
      command.frames_explicit = true;
    } else if (argument.starts_with("--report=")) {
      command.report = std::filesystem::path(argument.substr(9));
      if (command.report.empty()) {
        error = "--report requires a path";
        return false;
      }
    } else if (argument.starts_with("--markdown=")) {
      command.markdown = argument.substr(11);
      if (command.markdown.empty()) {
        error = "--markdown requires a path";
        return false;
      }
    } else if (argument.starts_with("--tour=")) {
      command.tour = argument.substr(7);
      if (command.tour != "v1" && command.tour != "visual") {
        error = "--tour must be v1 or visual";
        return false;
      }
    } else if (argument.starts_with("--vsync=")) {
      command.vsync = argument.substr(8);
      if (command.vsync != "on" && command.vsync != "off") {
        error = "--vsync must be on or off";
        return false;
      }
    } else if (argument.starts_with("--probe=")) {
      command.probe = argument.substr(8);
      if (!showcase::ProbeRegistry::CreateV1Registry().Find(command.probe)) {
        error = "unknown V1 probe";
        return false;
      }
    } else if (argument.starts_with("--resize=")) {
      if (!ParseExtent(argument.substr(9), command.resize_width, command.resize_height)) {
        error = "--resize must be WIDTHxHEIGHT with dimensions from 1 to 8192";
        return false;
      }
    } else if (argument == "--clean-view") {
      command.clean_view = true;
    } else if (argument.starts_with("--mode=")) {
      command.mode = std::string(argument.substr(7));
      if (command.mode != "headless" && command.mode != "interactive" && command.mode != "tour") {
        error = "--mode must be headless, interactive, or tour";
        return false;
      }
      command.headless = command.mode == "headless";
    } else if (argument.starts_with("--scene=")) {
      command.scene_explicit = true;
      command.scene = std::string(argument.substr(8));
      if (command.scene != "hub" && command.scene != "tour" && command.scene != "rendering" &&
          command.scene != "input" && command.scene != "shipping" && command.scene != "platform" &&
          command.scene != "world" && command.scene != "courtyard" &&
          FindGalleryRoom(command.scene) == nullptr) {
        error = "--scene must be courtyard, hub, tour, rendering, math, scene, gameplay, "
                "presentation, or "
                "streaming";
        return false;
      }
    } else if (argument.starts_with("--backend=")) {
      command.backend = std::string(argument.substr(10));
      if (command.backend != "auto" && command.backend != "validation" &&
          command.backend != "dx12" && command.backend != "vulkan" && command.backend != "metal") {
        error = "supported backends are auto, validation, dx12, vulkan, and metal";
        return false;
      }
    } else if (argument.starts_with("--gameplay-module=")) {
      command.gameplay_module = std::string(argument.substr(18));
      if (command.gameplay_module != "auto" && command.gameplay_module != "static" &&
          command.gameplay_module != "dynamic") {
        error = "--gameplay-module must be auto, static, or dynamic";
        return false;
      }
    } else if (argument.starts_with("--gameplay-library=")) {
      command.gameplay_library = std::filesystem::path(argument.substr(19));
      if (command.gameplay_library.empty()) {
        error = "--gameplay-library requires a path";
        return false;
      }
    } else if (argument.starts_with("--capabilities=")) {
      command.capabilities = std::string(argument.substr(15));
      if (command.capabilities != "auto" && command.capabilities != "minimal") {
        error = "--capabilities must be auto or minimal";
        return false;
      }
    } else {
      error = "unknown argument: " + std::string(argument);
      return false;
    }
  }
  if (command.tour == "visual") {
    command.scene = "courtyard";
    if (!command.headless)
      command.mode = "tour";
  } else if (!command.headless && !command.scene_explicit && command.tour.empty() &&
             command.mode != "tour")
    command.scene = "courtyard";

  return true;
}

void PrintUsage() {
  std::cout << "NexoraShowcase - C++ engine-owned Zig gameplay showcase\n"
               "Usage: NexoraShowcase.exe [options]\n\n"
               "Options:\n"
               "  --headless                 run the deterministic offscreen showcase\n"
               "  --validate-v1              include the V1 validation label in the report\n"
               "  --frames=N                 run N fixed/update frames (1..10000)\n"
               "  --report=PATH              write the JSON report to PATH\n"
               "  --resize=WIDTHxHEIGHT      request one native resize after startup\n"
               "  --no-reload                skip the transactional Zig state reload\n"
               "  --mode=headless|interactive|tour select deterministic, native, or guided tour\n"
               "  --scene=ROOM               select hub, tour, rendering, math, scene, gameplay, "
               "presentation, or streaming\n"
               "  --backend=auto|validation|dx12|vulkan|metal select the presentation backend\n"
               "  --gameplay-module=auto|static|dynamic select Zig artifact ownership\n"
               "  --gameplay-library=PATH     override the dynamic Zig artifact path\n"
               "  --capabilities=auto|minimal override the gallery capability probe\n"
               "  --tour=visual|v1           100-second courtyard / 210-second engineering tour\n"
               "  --probe=v1.M0..v1.M12      rerun one live integration probe\n"
               "  --markdown=PATH            export the live probe results as Markdown\n"
               "  --quality=basic|standard|high actual bounded rendering tiers\n"
               "  --pause-animation          freeze effects for fixed comparisons\n"
               "  --activate-device          enable the rune/particle effect\n"
               "  --gpu-timing               opt into completed native GPU timestamp diagnostics\n"
               "  --clean-view               start without diagnostic UI\n  --vsync=on|off         "
               "    request synchronized or immediate presentation\n";
}

void Log(void *opaque_context, std::uint32_t level, const char *message,
         std::uint32_t message_length) {
  if (opaque_context == nullptr || message == nullptr)
    return;
  auto &context = *static_cast<ShowcaseHostContext *>(opaque_context);
  if (context.log == nullptr || level > static_cast<std::uint32_t>(core::LogLevel::Fatal))
    return;
  const std::string text(message, message_length);
  if (text == "Zig gameplay initialized")
    context.received_zig_log = true;
  context.log->Write(static_cast<core::LogLevel>(level), "Gameplay", text);
}

int32_t ReadComponent(void *opaque_context, std::uint64_t entity, std::uint64_t component_type,
                      void *data, std::uint32_t data_size) {
  if (opaque_context == nullptr || data == nullptr)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  auto &context = *static_cast<ShowcaseHostContext *>(opaque_context);
  if (context.world == nullptr)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  const auto resolved_entity = entity == kPrimaryEntityToken ? context.primary_entity : entity;
  const auto result =
      game::ReadGameplayComponent(*context.world, resolved_entity, component_type, data, data_size);
  if (result == NEXORA_GAMEPLAY_OK)
    ++context.read_callbacks;
  return result;
}

int32_t WriteComponent(void *opaque_context, std::uint64_t entity, std::uint64_t component_type,
                       const void *data, std::uint32_t data_size) {
  if (opaque_context == nullptr || data == nullptr)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  auto &context = *static_cast<ShowcaseHostContext *>(opaque_context);
  if (context.world == nullptr)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  const auto resolved_entity = entity == kPrimaryEntityToken ? context.primary_entity : entity;
  // The shared path keeps the entity's rotation and scale on a position-only Transform write.
  const auto result = game::WriteGameplayComponent(*context.world, resolved_entity, component_type,
                                                   data, data_size);
  if (result == NEXORA_GAMEPLAY_OK)
    ++context.write_callbacks;
  return result;
}

void *Allocate(void *, std::uint64_t, std::uint64_t size, std::uint64_t alignment) {
  if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0)
    return nullptr;
  try {
    return ::operator new(static_cast<std::size_t>(size),
                          std::align_val_t{static_cast<std::size_t>(alignment)});
  } catch (const std::bad_alloc &) {
    return nullptr;
  }
}

void Deallocate(void *, std::uint64_t, void *allocation, std::uint64_t, std::uint64_t alignment) {
  if (allocation != nullptr)
    ::operator delete(allocation, std::align_val_t{static_cast<std::size_t>(alignment)});
}

int32_t LoadScene(void *opaque, const char *name, std::uint32_t length, std::uint32_t persistent,
                  std::uint64_t *scene) {
  if (!opaque || !name || !scene || length == 0)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  auto &context = *static_cast<ShowcaseHostContext *>(opaque);
  try {
    *scene = context.world->LoadScene(std::string(name, length), persistent != 0);
    context.scene = *scene;
    return NEXORA_GAMEPLAY_OK;
  } catch (...) {
    ++context.api_errors;
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  }
}
int32_t ActivateScene(void *opaque, std::uint64_t scene) {
  if (!opaque)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  return static_cast<ShowcaseHostContext *>(opaque)->world->ActivateScene(scene)
             ? NEXORA_GAMEPLAY_OK
             : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
}
int32_t SpawnEntity(void *opaque, std::uint64_t scene, const NexoraEntitySpawnDescriptor *wire,
                    std::uint64_t *entity) {
  if (!opaque || !wire || !entity || wire->struct_size < sizeof(*wire))
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  auto &context = *static_cast<ShowcaseHostContext *>(opaque);
  game::EntitySpawnDescriptor descriptor;
  descriptor.transform = {wire->position.x, wire->position.y, wire->position.z};
  if (wire->components & NEXORA_SPAWN_CAMERA)
    descriptor.camera = runtime::CameraComponent{wire->camera_fov_degrees, 0.1, 100.0};
  if (wire->components & NEXORA_SPAWN_LIGHT)
    descriptor.light = runtime::LightComponent{wire->light_intensity};
  if (wire->components & NEXORA_SPAWN_MESH)
    descriptor.mesh_renderer =
        runtime::MeshComponent{wire->mesh.value, runtime::MaterialComponent{wire->material.value}};
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  if (wire->components & NEXORA_SPAWN_PHYSICS)
    descriptor.physics = runtime::PhysicsBody{
        0,
        {wire->bounds_minimum.x, wire->bounds_minimum.y, wire->bounds_minimum.z},
        {wire->bounds_maximum.x, wire->bounds_maximum.y, wire->bounds_maximum.z}};
#endif
  try {
    *entity = context.world->SpawnEntity(scene, descriptor);
    if (wire->components & NEXORA_SPAWN_CAMERA)
      context.camera_entity = *entity;
    if (context.primary_entity == 0 && (wire->components & NEXORA_SPAWN_MESH))
      context.primary_entity = *entity;
    return NEXORA_GAMEPLAY_OK;
  } catch (...) {
    ++context.api_errors;
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  }
}
int32_t DespawnEntity(void *opaque, std::uint64_t entity) {
  if (!opaque)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  return static_cast<ShowcaseHostContext *>(opaque)->world->DestroyEntity(entity)
             ? NEXORA_GAMEPLAY_OK
             : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
}
int32_t CaptureInput(void *opaque, std::uint32_t user, NexoraInputSnapshot *snapshot) {
  if (!opaque || !snapshot || user != 0)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  const auto &context = *static_cast<ShowcaseHostContext *>(opaque);
  *snapshot = {context.input.sequence, static_cast<double>(context.input.pointerX),
               static_cast<double>(context.input.pointerY),
               context.input.lastKeyDown ? static_cast<std::uint32_t>(context.input.lastKey) : 0,
               context.input.focused ? 1U : 0U};
  return NEXORA_GAMEPLAY_OK;
}
int32_t ResolveAsset(void *, std::uint64_t high, std::uint64_t low, NexoraAssetHandle *asset) {
  if (!asset || (high == 0 && low == 0))
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  asset->value = low ^ (high * 1099511628211ULL);
  return asset->value != 0 ? NEXORA_GAMEPLAY_OK : NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
}
int32_t Raycast(void *opaque, const NexoraRaycastRequest *request, NexoraRaycastHit *hit) {
  if (!opaque || !request || !hit)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
  auto &context = *static_cast<ShowcaseHostContext *>(opaque);
  const auto entity = context.world->RaycastEntity(
      {{request->origin.x, request->origin.y, request->origin.z},
       {request->direction.x, request->direction.y, request->direction.z},
       request->distance});
  if (!entity)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  *hit = {*entity, 4.5, {request->origin.x, request->origin.y, 0.5}};
  context.selected_entity = *entity;
  ++context.raycasts;
  return NEXORA_GAMEPLAY_OK;
#else
  return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
#endif
}
int32_t DebugDrawLine(void *opaque, const NexoraDebugLine *line) {
  if (!opaque || !line || !std::isfinite(line->start.x) || !std::isfinite(line->end.x))
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  ++static_cast<ShowcaseHostContext *>(opaque)->debug_lines;
  return NEXORA_GAMEPLAY_OK;
}
int32_t GetDiagnostics(void *opaque, NexoraFrameDiagnostics *diagnostics) {
  if (!opaque || !diagnostics)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  const auto &context = *static_cast<ShowcaseHostContext *>(opaque);
  *diagnostics = {context.frame, context.scene ? context.world->Query(context.scene).size() : 0,
                  context.debug_lines, context.api_errors};
  return NEXORA_GAMEPLAY_OK;
}

NexoraGameplayHostV3 MakeHost(ShowcaseHostContext &context) {
  return {sizeof(NexoraGameplayHostV3),
          NEXORA_GAMEPLAY_ABI_VERSION,
          NEXORA_GAMEPLAY_CAPABILITY_HOST_ALLOCATOR | NEXORA_GAMEPLAY_CAPABILITY_SCENE_API,
          &context,
          &Log,
          &ReadComponent,
          &WriteComponent,
          &Allocate,
          &Deallocate,
          &LoadScene,
          &ActivateScene,
          &SpawnEntity,
          &DespawnEntity,
          &CaptureInput,
          &ResolveAsset,
          &Raycast,
          &DebugDrawLine,
          &GetDiagnostics,
          nullptr,
          nullptr,
          nullptr};
}

bool NearlyEqual(double left, double right) { return std::abs(left - right) < 0.000001; }

void UpdateInteractiveCamera(ShowcaseHostContext &context) {
  if (!context.input.lastKeyDown || context.camera_entity == 0)
    return;
  const auto camera = context.world->GetEntity(context.camera_entity);
  if (!camera)
    return;
  auto transform = camera->transform;
  constexpr double step = 0.25;
  switch (static_cast<Nexora::Window::Key>(context.input.lastKey)) {
  case Nexora::Window::Key::W:
    transform.z -= step;
    break;
  case Nexora::Window::Key::S:
    transform.z += step;
    break;
  case Nexora::Window::Key::A:
    transform.x -= step;
    break;
  case Nexora::Window::Key::D:
    transform.x += step;
    break;
  default:
    return;
  }
  if (context.world->SetTransform(context.camera_entity, transform))
    ++context.camera_moves;
}

bool RunShowcase(const CommandLine &command, core::Engine &engine, ShowcaseRun &result,
                 std::string &error) {
  game::GameWorld world;
  ShowcaseHostContext context{&world, engine.Services().log};
  runtime::GameplayModuleHost module(MakeHost(context));
  const bool use_dynamic =
      command.gameplay_module == "dynamic" || (command.gameplay_module == "auto" &&
#if defined(NEXORA_BUILD_DEVELOPMENT)
                                               true
#else
                                               false
#endif
                                              );
  const std::filesystem::path dynamic_library =
      command.gameplay_library.empty() ? NEXORA_ZIG_SHARED_LIBRARY_PATH : command.gameplay_library;
  if (!(use_dynamic ? module.Load(dynamic_library) : module.Load(NexoraGameModuleLoad))) {
    error = "Zig gameplay module failed to load or start";
    return false;
  }
  result.dynamic_gameplay = use_dynamic;
  result.module_loaded = module.IsLoaded();

  std::unique_ptr<Nexora::Presentation::RenderSurface> nativeSurface;
  if (!command.headless && command.backend != "validation") {
    auto backend = Nexora::Presentation::SurfaceBackend::Automatic;
    if (command.backend == "dx12")
      backend = Nexora::Presentation::SurfaceBackend::Dx12;
    else if (command.backend == "vulkan")
      backend = Nexora::Presentation::SurfaceBackend::Vulkan;
    else if (command.backend == "metal")
      backend = Nexora::Presentation::SurfaceBackend::Metal;
    Nexora::Presentation::RenderSurfaceDescriptor surfaceDescriptor{
        "Nexora Showcase",
        1280,
        720,
        true,
        backend,
        command.vsync == "off" ? Nexora::Presentation::PresentMode::Immediate
                               : Nexora::Presentation::PresentMode::VSync};
    surfaceDescriptor.enableGpuTiming = command.gpu_timing;
    surfaceDescriptor.gpuMemory.automatic = true;
    surfaceDescriptor.streamSceneTextures = true;
    surfaceDescriptor.budgetRecovery = Nexora::Presentation::SurfaceBudgetRecovery::Resize;
    auto created = Nexora::Presentation::CreateRenderSurface(surfaceDescriptor);
    if (created) {
      nativeSurface = std::move(created.surface);
      result.native_presentation = true;
#if defined(__linux__)
      result.windowed_backend = "vulkan";
#elif defined(_WIN32)
      result.windowed_backend =
          backend == Nexora::Presentation::SurfaceBackend::Vulkan ? "vulkan" : "dx12";
#elif defined(__APPLE__)
      result.windowed_backend = "metal";
#endif
    } else if (command.backend == "auto") {
      result.backend_fallback = true;
      result.fallback_reason = created.reason;
      std::cerr << "NexoraShowcase: backend fallback auto -> validation: " << created.reason
                << '\n';
    } else {
      error = command.backend + " presentation failed: " + created.reason;
      module.Unload();
      return false;
    }
  } else if (!command.headless) {
    result.backend_fallback = true;
    result.fallback_reason =
        "validation backend is offscreen and cannot provide an interactive window";
    std::cerr << "NexoraShowcase: interactive fallback to headless: " << result.fallback_reason
              << '\n';
  }

  const auto layout = rhi::TrianglePipelineLayout();
  const rhi::TextureDescriptor output_descriptor{640, 360, rhi::TextureFormat::Rgba8Unorm,
                                                 rhi::ResourceState::Present,
                                                 "Zig Showcase offscreen output"};
  struct Offscreen {
    std::unique_ptr<renderer::PipelineCache> pipelines;
    rhi::PipelineHandle pipeline;
    std::unique_ptr<rhi::GpuResidency> resources;
  };
  rhi::ResidencyPlan outputs;
  outputs.assets.push_back({rhi::ResidencyPlan::Reload{[output_descriptor](rhi::Device &device) {
    return device.CreateTexture(output_descriptor);
  }}});
  const auto restoreOutputs = rhi::GpuResidency::Builder(std::move(outputs));
  rhi::DeviceSession<Offscreen> offscreenSession(rhi::Backend::Null, {}, [&](rhi::Device &device) {
    auto state = std::make_unique<Offscreen>();
    state->pipelines = std::make_unique<renderer::PipelineCache>(device, *engine.Services().jobs);
    const auto future = state->pipelines->Request(
        {layout.layout_hash, 0x1234, rhi::TextureFormat::Rgba8Unorm, "Zig Showcase"});
    future.Wait();
    state->pipeline = future.Get();
    state->resources = restoreOutputs(device);
    return state;
  });

  const auto frameLimit = nativeSurface && !command.frames_explicit
                              ? std::numeric_limits<std::size_t>::max()
                              : command.frames;
  std::size_t executedFrames = 0;
  showcase::RoomSession rooms(command.scene, command.mode == "tour" || !command.tour.empty(),
                              command.capabilities == "minimal", command.plugin_library.string());
  rooms.SetScreenshotMode(command.clean_view);
  rooms.SetQuality(command.quality);
  rooms.SetAnimationPaused(command.pause_animation);
  if (command.activate_device)
    rooms.SetDeviceActive(true);
  showcase::FrameProfiler profiler(command.gpu_timing);
  const auto rebuild = [&] {
    if (result.device_rebuilds >= 2 ||
        nativeSurface->RecreateDevice(false) != Nexora::Presentation::SurfaceStatus::Ready)
      return false;
    ++result.device_rebuilds;
    profiler = showcase::FrameProfiler(command.gpu_timing);
    return true;
  };
  auto previousTime = std::chrono::steady_clock::now();
  for (std::size_t frame = 0; frame < frameLimit; ++frame) {
    if (nativeSurface) {
      profiler.Begin();
      const auto status = nativeSurface->BeginFrame();
      if (nativeSurface->CloseRequested())
        break;
      if (status == Nexora::Presentation::SurfaceStatus::DeviceLost && rebuild())
        continue;
      if (status == Nexora::Presentation::SurfaceStatus::BudgetExceeded) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        continue;
      }
      if (status == Nexora::Presentation::SurfaceStatus::ZeroExtent ||
          status == Nexora::Presentation::SurfaceStatus::Occluded)
        continue;
      if (status != Nexora::Presentation::SurfaceStatus::Ready) {
        result.presentation_recovery =
            Nexora::Presentation::ToString(Nexora::Presentation::RecoveryAction(status));
        error =
            "presentation acquire failed: " + std::string(Nexora::Presentation::ToString(status));
        return false;
      }
      context.input = nativeSurface->Input();
      UpdateInteractiveCamera(context);
      for (const auto &event : nativeSurface->Events())
        rooms.Event(event, nativeSurface->FrameInfo().width, nativeSurface->FrameInfo().height);
      if (frame == 0 && command.resize_width != 0) {
        if (nativeSurface->Resize(command.resize_width, command.resize_height) !=
            Nexora::Window::WindowError::None) {
          error = "native window resize request failed";
          return false;
        }
        ++result.resize_requests;
      }
    }
    const auto now = std::chrono::steady_clock::now();
    const double frameSeconds = std::chrono::duration<double>(now - previousTime).count();
    previousTime = now;
    // Courtyard camera/effect animation uses wall time even below ten frames per second.
    // Keep the existing engineering-room cap; gameplay fixed updates remain independent.
    const double roomDeltaCap = rooms.Selected() == "courtyard" ? 1.0 : 0.1;
    rooms.Tick(nativeSurface ? std::clamp(frameSeconds, 0.0001, roomDeltaCap) : kFixedDeltaSeconds);
    context.frame = frame + 1;
    engine.BeginFrame();
    if (!module.FixedUpdate(kFixedDeltaSeconds) || !module.Update(kFixedDeltaSeconds)) {
      error = "Zig gameplay callback failed during the fixed/update loop";
      return false;
    }
    world.EndFrame();
    ++executedFrames;
    if (nativeSurface) {
      const auto frameInfo = nativeSurface->FrameInfo();
      result.viewport_width = frameInfo.width;
      result.viewport_height = frameInfo.height;
      renderer::RenderGraph graph;
      std::vector<std::string> completedNames;
      auto sceneDraw = rooms.Scene(frameInfo.width, frameInfo.height);
      sceneDraw.offscreen = true;
      const auto offscreen = graph.ImportExternalTexture(
          {frameInfo.width, frameInfo.height,
           sceneDraw.hdr ? rhi::TextureFormat::Rgba16Float : rhi::TextureFormat::Rgba8Unorm,
           rhi::ResourceState::Undefined, "NativeSceneColor"});
      const auto presentation = graph.ImportExternalTexture(
          {frameInfo.width, frameInfo.height, rhi::TextureFormat::Rgba8Unorm,
           rhi::ResourceState::RenderTarget, "AcquiredPresentationColor"});
      bool lost = false;
      const auto requireReady = [&](Nexora::Presentation::SurfaceStatus status, const char *pass) {
        lost = status == Nexora::Presentation::SurfaceStatus::DeviceLost;
        if (status != Nexora::Presentation::SurfaceStatus::Ready)
          throw std::runtime_error(std::string("native graph ") + pass + " failed: " +
                                   std::string(Nexora::Presentation::ToString(status)));
      };
      (void)graph.AddExternalPass("Offscreen", {}, {{offscreen, rhi::ResourceState::RenderTarget}},
                                  [&](const renderer::ExternalPassContext &passInfo) {
                                    requireReady(nativeSurface->DrawScene(sceneDraw), "Offscreen");
                                    ++result.scene_draws;
                                    completedNames.emplace_back(passInfo.name);
                                  });
      (void)graph.AddExternalPass("Main",
                                  {{offscreen, sceneDraw.hdr ? rhi::ResourceState::ShaderRead
                                                             : rhi::ResourceState::CopySource}},
                                  {{presentation, rhi::ResourceState::RenderTarget}},
                                  [&](const renderer::ExternalPassContext &passInfo) {
                                    requireReady(nativeSurface->CompositeScene(), "Main");
                                    completedNames.emplace_back(passInfo.name);
                                  });
      (void)graph.AddExternalPass("UI", {}, {{presentation, rhi::ResourceState::RenderTarget}},
                                  [&](const renderer::ExternalPassContext &passInfo) {
                                    const auto overlay = rooms.Overlay(
                                        frameInfo.width, frameInfo.height, result.windowed_backend,
                                        nativeSurface->Diagnostics(), frameSeconds * 1000);
                                    if (!overlay.vertices.empty()) {
                                      requireReady(nativeSurface->RenderUi(overlay), "UI");
                                      ++result.overlay_frames;
                                    }
                                    completedNames.emplace_back(passInfo.name);
                                  });
      (void)graph.AddExternalPass("Present", {{presentation, rhi::ResourceState::Present}}, {},
                                  [&](const renderer::ExternalPassContext &passInfo) {
                                    const auto status = nativeSurface->EndFrame();
                                    if (status != Nexora::Presentation::SurfaceStatus::Occluded) {
                                      result.presentation_recovery = Nexora::Presentation::ToString(
                                          Nexora::Presentation::RecoveryAction(status));
                                      // OutOfDate at present time is a recoverable swapchain
                                      // replacement (RecreateSurface): the surface rebuilds on the
                                      // next BeginFrame, so drop this frame instead of failing.
                                      if (status != Nexora::Presentation::SurfaceStatus::OutOfDate)
                                        requireReady(status, "Present");
                                    }
                                    completedNames.emplace_back(passInfo.name);
                                  });
      try {
        graph.Compile();
        graph.ExecuteExternal();
        result.native_graph_order = std::move(completedNames);
        ++result.native_graph_frames;
        result.native_graph_passes = graph.GetStatistics().completed_pass_count;
        result.native_graph_transitions = graph.GetStatistics().external_transition_count;
        profiler.End();
        if (command.gpu_timing) {
          const auto timing = nativeSurface->Diagnostics().gpuTiming;
          if (timing.source != Nexora::Presentation::GpuTimingSource::Unavailable)
            profiler.RecordCompletedGpu(timing.completedSubmission, timing.milliseconds);
        }
      } catch (const std::exception &failure) {
        if (lost && rebuild())
          continue;
        error = failure.what();
        return false;
      }
    }
    if (command.tour == "visual" && rooms.TourComplete())
      break;
  }

  if (!command.probe.empty()) {
    const auto milestone = static_cast<std::size_t>(std::stoi(command.probe.substr(4)));
    rooms.RerunProbe(milestone);
  }
  result.runtime_rooms = rooms.Report();
  result.quality = rooms.QualityName();
  result.performance = profiler.Report();
  result.markdown = rooms.Markdown();
  result.rooms_ok = rooms.Healthy();
  const auto scene = context.scene;
  const auto primary_entity = context.primary_entity;
  const auto snapshot_before_reload = world.GetEntity(primary_entity);
  if (!snapshot_before_reload) {
    error = "the Zig-controlled entity disappeared from the showcase world";
    return false;
  }

  bool reload_ok = true;
  if (command.reload)
    reload_ok = use_dynamic ? module.Reload(dynamic_library) : module.Reload(NexoraGameModuleLoad);
  const auto reload = module.GetReloadStats();
  std::optional<runtime::SceneFrameResult> render;
  rhi::DeviceDiagnostics diagnostics;
  offscreenSession.Execute([&](rhi::Device &device, const Offscreen &state) {
    render = runtime::RenderSceneFrame(world.InternalWorld(), device, state.resources->Texture(0),
                                       output_descriptor, state.pipeline);
    device.WaitIdle();
    state.resources->Seal(device.CompletedSubmissionValue());
    diagnostics = device.Diagnostics();
  });

  const auto snapshot = world.GetEntity(primary_entity);
  const auto visible_meshes = world.Query(scene, game::GameWorld::kQueryMeshRenderer).size();
  const bool lifecycle_ok = context.received_zig_log && module.IsLoaded() &&
                            context.read_callbacks == executedFrames &&
                            context.write_callbacks == executedFrames;
  const bool scene_ok = snapshot.has_value() && visible_meshes == 3 &&
                        NearlyEqual(snapshot->transform.x, executedFrames * kFixedDeltaSeconds) &&
                        context.debug_lines == executedFrames && context.api_errors == 0;
  const bool render_ok = render.has_value() && render->visible_meshes == visible_meshes &&
                         render->passes == 5 && render->barriers == 6 &&
                         diagnostics.validation_errors == 0;
  const bool migration_ok =
      !command.reload || (reload_ok && reload.successful_reloads == 1 && reload.migrated_bytes > 0);
  module.Unload();
  if (nativeSurface) {
    result.surface = nativeSurface->Diagnostics();
    if (nativeSurface->DrainAndDestroy() != Nexora::Presentation::SurfaceStatus::Ready) {
      error = "native presentation teardown failed";
      return false;
    }
  }
  const bool shutdown_ok = !module.IsLoaded();

  result.engine_initialized = engine.IsInitialized();
  result.lifecycle_ok = lifecycle_ok;
  result.scene_ok = scene_ok;
  result.render_ok = render_ok;
  result.reload_ok = migration_ok;
  result.shutdown_ok = shutdown_ok;
  result.frames = executedFrames;
  result.scene_entities = world.Query(scene).size();
  result.visible_meshes = visible_meshes;
  result.scene_id = scene;
  result.primary_entity = primary_entity;
  result.primary_snapshot = snapshot.value_or(game::EntitySnapshot{});
  result.render = render.value_or(runtime::SceneFrameResult{});
  result.device = diagnostics;
  result.reload = reload;
  result.read_callbacks = context.read_callbacks;
  result.write_callbacks = context.write_callbacks;
  result.received_zig_log = context.received_zig_log;
  result.debug_lines = context.debug_lines;
  result.api_errors = context.api_errors;
  result.raycasts = context.raycasts;
  result.camera_moves = context.camera_moves;
  result.selected_entity = context.selected_entity;
  if (const auto camera = world.GetEntity(context.camera_entity))
    result.camera_transform = camera->transform;
  result.start_count = 1;
  result.fixed_update_count = static_cast<std::uint32_t>(executedFrames);
  result.update_count = static_cast<std::uint32_t>(executedFrames);
  result.elapsed_seconds = executedFrames * kFixedDeltaSeconds;
  result.module_loaded = !module.IsLoaded();

  if (!lifecycle_ok)
    error = "gameplay lifecycle evidence did not match the executed frames";
  else if (!scene_ok)
    error = "Zig scene mutation evidence did not match the executed frames";
  else if (!render_ok)
    error = "offscreen render evidence did not match the scene (rendered=" +
            std::to_string(render ? render->visible_meshes : 0) +
            ", expected=" + std::to_string(visible_meshes) +
            ", passes=" + std::to_string(render ? render->passes : 0) +
            ", barriers=" + std::to_string(render ? render->barriers : 0) +
            ", validation_errors=" + std::to_string(diagnostics.validation_errors) + ")";
  else if (!migration_ok)
    error = "gameplay state migration did not complete";
  else if (!result.rooms_ok)
    error = "a live Runtime room integration probe failed";
  else if (!shutdown_ok)
    error = "gameplay module remained loaded after shutdown";
  return lifecycle_ok && scene_ok && render_ok && migration_ok && shutdown_ok && result.rooms_ok;
}

std::string EscapeJson(std::string_view value) {
  std::ostringstream out;
  for (const unsigned char c : value) {
    if (c == '\\' || c == '"')
      out << '\\' << c;
    else if (c < 32)
      out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(c)
          << std::dec;
    else
      out << c;
  }
  return out.str();
}

constexpr std::string_view GpuTimingSourceName(Nexora::Presentation::GpuTimingSource source) {
  using Nexora::Presentation::GpuTimingSource;
  switch (source) {
  case GpuTimingSource::VulkanTimestamps:
    return "vulkan-timestamps";
  case GpuTimingSource::Dx12Timestamps:
    return "dx12-timestamps";
  case GpuTimingSource::MetalCommandBuffer:
    return "metal-command-buffer";
  case GpuTimingSource::Unavailable:
    return "unavailable";
  }
  return "unavailable";
}

std::string DeviceIdentityJson(const Nexora::Presentation::SurfaceDeviceInfo &device) {
  using Nexora::Presentation::DriverVersionFormat;
  std::ostringstream out;
  out << "{\"name\":";
  if (device.name[0])
    out << '"'
        << EscapeJson(std::string_view(device.name.data(),
                                       std::find(device.name.begin(), device.name.end(), '\0') -
                                           device.name.begin()))
        << '"';
  else
    out << "null";
  out << ",\"vendor_id\":" << (device.deviceIdsAvailable ? std::to_string(device.vendorId) : "null")
      << ",\"device_id\":" << (device.deviceIdsAvailable ? std::to_string(device.deviceId) : "null")
      << ",\"driver_version\":";
  if (device.driverVersionFormat == DriverVersionFormat::Unavailable)
    out << "null,\"driver_version_format\":null";
  else
    // Keep the full DXGI 64-bit value exact in JSON consumers; Vulkan encoding is vendor-specific.
    out << '"' << device.driverVersion << "\",\"driver_version_format\":\""
        << (device.driverVersionFormat == DriverVersionFormat::VulkanRaw ? "vulkan.raw"
                                                                         : "dxgi.umd")
        << '"';
  out << '}';
  return out.str();
}

std::string BuildReport(const CommandLine &command, const ShowcaseRun &run) {
  const auto build = foundation::GetBuildInfo();
  const auto probes = showcase::ProbeRegistry::CreateV1Registry().RunAll();
  const auto roomStates = showcase::BuildRoomStates({true,
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
                                                     true,
#else
                                                     false,
#endif
#if NEXORA_PRESENTATION_ENABLED
                                                     true,
#else
                                                     false,
#endif
#if NEXORA_LARGE_WORLD_ENABLED
                                                     true
#else
                                                     false
#endif
  });
  auto validationLab = showcase::SerializeJson(probes, roomStates);
  const auto validationLabView = showcase::BuildValidationLab(probes);
  if (!validationLab.empty() && validationLab.back() == '\n')
    validationLab.pop_back();
  std::ostringstream report;
  report << std::boolalpha << std::setprecision(17);
  report << "{\n"
         << "  \"schema\": \"nexora.zig_showcase.v1\",\n"
         << "  \"status\": \""
         << (run.lifecycle_ok && run.scene_ok && run.render_ok && run.reload_ok &&
                     run.shutdown_ok && run.rooms_ok
                 ? "PASS"
                 : "FAIL")
         << "\",\n"
         << "  \"mode\": \"" << command.mode << "\",\n"
         << "  \"scene\": \"" << command.scene << "\",\n"
         << "  \"backend\": \"" << command.backend << "\",\n"
         << "  \"validate_v1\": " << command.validate_v1 << ",\n"
         << "  \"startup_arguments\": [";
  for (std::size_t i = 0; i < command.arguments.size(); ++i) {
    if (i)
      report << ",";
    report << "\"" << EscapeJson(command.arguments[i]) << "\"";
  }
  report << "],\n"
         << "  \"build\": {\n"
         << "    \"engine_version\": \"" << build.engine_version << "\",\n"
         << "    \"build_id\": \"" << foundation::GetBuildId() << "\",\n"
         << "    \"abi_version\": " << build.abi_version << ",\n"
         << "    \"configuration\": \"" << build.build_configuration << "\",\n"
         << "    \"link_mode\": \"" << build.link_mode << "\"\n"
         << "  },\n"
         << "  \"capabilities\": {\n"
         << "    \"engine_owned_main\": \"IMPLEMENTED\",\n"
         << "    \"zig_static_gameplay\": \"IMPLEMENTED\",\n"
         << "    \"zig_dynamic_gameplay\": \""
         << (run.dynamic_gameplay ? "IMPLEMENTED" : "AVAILABLE") << "\",\n"
         << "    \"headless_validation\": \"IMPLEMENTED\",\n"
         << "    \"transactional_reload\": \"" << (run.reload_ok ? "IMPLEMENTED" : "FAIL")
         << "\",\n"
         << "    \"windowed_native_backend\": \""
         << (run.native_presentation ? "IMPLEMENTED" : "NOT EXECUTED") << "\",\n"
         << "    \"camera_input\": \"IMPLEMENTED\",\n"
         << "    \"selection_raycast\": \"IMPLEMENTED\",\n"
         << "    \"capability_overlays\": \"IMPLEMENTED\"\n"
         << "  },\n"
         << "  \"gallery\": {\n"
         << "    \"selected\": \"" << command.scene << "\",\n"
         << "    \"rooms\": [\n";
  const auto rooms = GalleryRooms(command.capabilities == "minimal");
  for (std::size_t index = 0; index < rooms.size(); ++index) {
    const auto &room = rooms[index];
    report << "      {\"id\": \"" << room.id << "\", \"title\": \"" << room.title
           << "\", \"status\": \"" << ToString(room.state) << "\", \"fallback\": \""
           << room.fallback << "\"}" << (index + 1 == rooms.size() ? "\n" : ",\n");
  }
  report << "    ]\n"
         << "  },\n"
         << "  \"lifecycle\": {\n"
         << "    \"engine_initialized\": " << run.engine_initialized << ",\n"
         << "    \"module_callbacks\": " << run.lifecycle_ok << ",\n"
         << "    \"module_unloaded_before_engine_shutdown\": " << run.shutdown_ok << ",\n"
         << "    \"frames\": " << run.frames << ",\n"
         << "    \"start_count\": " << run.start_count << ",\n"
         << "    \"fixed_update_count\": " << run.fixed_update_count << ",\n"
         << "    \"update_count\": " << run.update_count << ",\n"
         << "    \"elapsed_seconds\": " << run.elapsed_seconds << "\n"
         << "  },\n"
         << "  \"scene_evidence\": {\n"
         << "    \"scene_id\": " << run.scene_id << ",\n"
         << "    \"entity_count\": " << run.scene_entities << ",\n"
         << "    \"primary_entity\": " << run.primary_entity << ",\n"
         << "    \"primary_transform\": {\n"
         << "      \"x\": " << run.primary_snapshot.transform.x << ",\n"
         << "      \"y\": " << run.primary_snapshot.transform.y << ",\n"
         << "      \"z\": " << run.primary_snapshot.transform.z << "\n"
         << "    },\n"
         << "    \"zig_read_callbacks\": " << run.read_callbacks << ",\n"
         << "    \"zig_write_callbacks\": " << run.write_callbacks << ",\n"
         << "    \"zig_log_received\": " << run.received_zig_log << ",\n"
         << "    \"high_level_debug_lines\": " << run.debug_lines << ",\n"
         << "    \"public_api_errors\": " << run.api_errors << "\n"
         << "  },\n"
         << "  \"interaction_overlay\": {\n"
         << "    \"camera_controls\": \"WASD\",\n"
         << "    \"camera_moves\": " << run.camera_moves << ",\n"
         << "    \"camera_position\": [" << run.camera_transform.x << ", " << run.camera_transform.y
         << ", " << run.camera_transform.z << "],\n"
         << "    \"raycasts\": " << run.raycasts << ",\n"
         << "    \"selected_entity\": " << run.selected_entity << "\n"
         << "  },\n"
         << "  \"render_settings\": {\"width\":" << run.viewport_width
         << ",\"height\":" << run.viewport_height << ",\"vsync_requested\":\"" << command.vsync
         << "\",\"present_mode\":\""
         << (run.surface.negotiatedPresentMode == Nexora::Presentation::PresentMode::Immediate
                 ? "immediate"
                 : "vsync")
         << "\",\"quality\":\"" << run.quality << "\",\"refresh_rate_hz\":null},\n"
         << "  \"performance\": " << run.performance << ",\n"
         << "  \"headless_evidence\": {\n"
         << "    \"executed\": " << command.headless << ",\n"
         << "    \"backend\": \"Validation\",\n"
         << "    \"visible_meshes\": " << run.visible_meshes << ",\n"
         << "    \"passes\": " << run.render.passes << ",\n"
         << "    \"barriers\": " << run.render.barriers << ",\n"
         << "    \"submitted_command_lists\": " << run.device.submitted_command_lists << ",\n"
         << "    \"draw_calls\": " << run.device.draw_calls << ",\n"
         << "    \"presents\": " << run.device.presents << ",\n"
         << "    \"validation_errors\": " << run.device.validation_errors << "\n"
         << "  },\n"
         << "  \"windowed_evidence\": {\n"
         << "    \"executed\": " << run.native_presentation << ",\n"
         << "    \"backend\": \"" << run.windowed_backend << "\",\n"
         << "    \"backend_fallback\": " << run.backend_fallback << ",\n"
         << "    \"fallback_reason\": \"" << EscapeJson(run.fallback_reason) << "\",\n"
         << "    \"gpu_creation_retries\": " << run.surface.creationBudgetRetries << ",\n"
         << "    \"gpu_creation_resizes\": " << run.surface.creationBudgetResizes << ",\n"
         << "    \"device_rebuilds\": " << run.device_rebuilds << ",\n"
         << "    \"recovery_action\": \"" << run.presentation_recovery << "\",\n"
         << "    \"surface_acquires\": " << run.surface.acquiredFrames << ",\n"
         << "    \"surface_presents\": " << run.surface.presentedFrames << ",\n"
         << "    \"surface_recoverable_presents\": " << run.surface.recoverablePresentFrames
         << ",\n"
         << "    \"resize_requests\": " << run.resize_requests << ",\n"
         << "    \"resize_generations\": " << run.surface.resizeGenerations << ",\n"
         << "    \"composed_frames\": " << run.composed_frames << ",\n"
         << "    \"scene_draws\": " << run.scene_draws << ",\n"
         << "    \"native_scene_draws\": " << run.surface.sceneDrawCalls << ",\n"
         << "    \"native_scene_instances\": " << run.surface.sceneInstances << ",\n"
         << "    \"native_scene_texture_uploads\": " << run.surface.sceneTextureUploads << ",\n"
         << "    \"native_offscreen_draws\": " << run.surface.sceneOffscreenDrawCalls << ",\n"
         << "    \"native_shadow_passes\": " << run.surface.sceneShadowPasses << ",\n"
         << "    \"native_shadow_instances\": " << run.surface.sceneShadowInstances << ",\n"
         << "    \"native_scene_composites\": " << run.surface.sceneComposites << ",\n"
         << "    \"software_rasterizer\": " << run.surface.softwareRasterizer << ",\n"
         << "    \"gpu_timing_source\": \"" << GpuTimingSourceName(run.surface.gpuTiming.source)
         << "\",\n"
         << "    \"device_identity\": " << DeviceIdentityJson(run.surface.device) << ",\n"
         << "    \"native_graph_frames\": " << run.native_graph_frames << ",\n"
         << "    \"native_graph_passes\": " << run.native_graph_passes << ",\n"
         << "    \"native_graph_resource_transitions\": " << run.native_graph_transitions << ",\n"
         << "    \"native_graph_order\": [";
  for (std::size_t i = 0; i < run.native_graph_order.size(); ++i)
    report << (i ? "," : "") << "\"" << EscapeJson(run.native_graph_order[i]) << "\"";
  report << "],\n"
         << "    \"native_ui_draws\": " << run.surface.nativeUiDrawCalls << ",\n"
         << "    \"overlay_frames\": " << run.overlay_frames << ",\n"
         << "    \"rendering_mode\": \"" << (run.scene_draws > 0 ? "gpu_scene" : "cpu_composite")
         << "\",\n"
         << "    \"clear_color\": true,\n"
         << "    \"triangle\": " << (run.composed_frames > 0) << ",\n"
         << "    \"diagnostics_overlay\": " << (run.overlay_frames > 0) << "\n"
         << "  },\n"
         << "  \"runtime_rooms\": " << run.runtime_rooms << ",\n"
         << "  \"validation_lab\": " << validationLab << ",\n"
         << "  \"validation_lab_presentation\": "
         << showcase::SerializeValidationLabView(validationLabView) << ",\n"
         << "  \"reload\": {\n"
         << "    \"requested\": " << command.reload << ",\n"
         << "    \"successful_reloads\": " << run.reload.successful_reloads << ",\n"
         << "    \"migrated_bytes\": " << run.reload.migrated_bytes << "\n"
         << "  }\n"
         << "}\n";
  return report.str();
}

void WriteReport(const std::filesystem::path &path, const std::string &report) {
  if (path.has_parent_path())
    std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path, std::ios::binary);
  if (!output)
    throw std::runtime_error("could not open showcase report: " + path.string());
  output << report;
  if (!output)
    throw std::runtime_error("could not write showcase report: " + path.string());
}

} // namespace

int RunShowcase(int argc, char **argv) {
  CommandLine command;
  std::string error;
  if (!ParseCommandLine(argc, argv, command, error)) {
    if (error == "help") {
      PrintUsage();
      return 0;
    }
    std::cerr << "NexoraShowcase: " << error << "\nUse --help for usage.\n";
    return 2;
  }

  try {
    std::cerr << "NexoraShowcase build=" << foundation::GetBuildId();
    for (const auto &argument : command.arguments)
      std::cerr << ' ' << argument;
    std::cerr << '\n';
    core::Engine engine;
    core::EngineConfiguration configuration;
    configuration.content_root = std::filesystem::current_path();
    engine.Initialize(configuration);

    ShowcaseRun run;
    const bool success = RunShowcase(command, engine, run, error);
    const auto report = BuildReport(command, run);
    if (!command.markdown.empty())
      WriteReport(command.markdown, run.markdown);
    std::cout << report;
    if (!command.report.empty())
      WriteReport(command.report, report);
    engine.Shutdown();
    if (!success) {
      std::cerr << "NexoraShowcase validation failed: " << error << "\n";
      return 1;
    }
    return 0;
  } catch (const std::exception &exception) {
    std::cerr << "NexoraShowcase fatal error: " << exception.what() << "\n";
    return 1;
  }
}

int main(int argc, char **argv) {
  return nexora::core::RunDiagnosed("NexoraShowcase", [&] { return RunShowcase(argc, argv); });
}
