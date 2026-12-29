#include "nexora/nexora.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

namespace {
struct State {
  NexoraGameplayHostV3 host;
  NexoraGameplayAudioApiV1 mixer{};
  NexoraGameplayInputApiV1 actions{};
  std::uint64_t scene{}, entity{}, fixed{}, updates{};
};
constexpr std::uint64_t TransformType() {
  std::uint64_t result = 14695981039346656037ULL;
  for (const char value : "Nexora.Transform")
    if (value)
      result = (result ^ static_cast<unsigned char>(value)) * 1099511628211ULL;
  return result;
}
int32_t Create(void **output, const NexoraGameplayHostV3 *host) {
  if (!host || !host->allocate || !host->load_scene || !host->spawn_entity || host->get_twod_api ||
      (host->capabilities & NEXORA_GAMEPLAY_CAPABILITY_2D_API))
    return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
  void *memory = host->allocate(host->context, 1, sizeof(State), alignof(State));
  if (!memory)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  *output = new (memory) State{*host};
  return NEXORA_GAMEPLAY_OK;
}
int32_t Start(void *opaque) {
  auto &state = *static_cast<State *>(opaque);
  auto &host = state.host;
  NexoraEntitySpawnDescriptor descriptor{};
  descriptor.struct_size = sizeof(descriptor);
  descriptor.position = {1, 2, 3};
  if (host.load_scene(host.context, "logic", 5, 0, &state.scene) ||
      host.activate_scene(host.context, state.scene) ||
      host.spawn_entity(host.context, state.scene, &descriptor, &state.entity))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  NexoraVec3 position{};
  if (host.read_component(host.context, state.entity, TransformType(), &position,
                          sizeof(position)) ||
      position.x != 1 || position.y != 2 || position.z != 3)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  position.x = 4;
  if (host.write_component(host.context, state.entity, TransformType(), &position,
                           sizeof(position)))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  // Existing authored ID 4 is the first visible mesh of the native package fixture.
  if (host.read_component(host.context, 4, TransformType(), &position, sizeof(position)))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  position.x += 0.25;
  if (host.write_component(host.context, 4, TransformType(), &position, sizeof(position)))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  NexoraGameplayServicesApiV1 services{};
  services.struct_size = sizeof(services);
  services.abi_version = 1;
  auto &input = state.actions;
  input.struct_size = sizeof(input);
  input.abi_version = 1;
  if (NexoraGetGameplayServicesV1(&host, &services) ||
      services.get_input_api(services.context, &input))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  state.mixer.struct_size = sizeof(state.mixer);
  state.mixer.abi_version = 1;
  if (services.get_audio_api(services.context, &state.mixer))
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  NexoraStorageApiV1 storage{};
  storage.struct_size = sizeof(storage);
  storage.abi_version = 1;
  const auto storage_result = services.get_storage_api(services.context, &storage);
  if (storage_result == 0) {
    constexpr char payload[] = "roundtrip";
    char loaded[sizeof(payload)]{};
    NexoraStorageInfoV1 info{sizeof(info), 1, 0, 0};
    if (storage.save(storage.context, "fixture", 7, 7, payload, sizeof(payload)) ||
        storage.load(storage.context, "fixture", 7, loaded, sizeof(loaded), &info) ||
        info.schema_version != 7 || info.payload_size != sizeof(payload) || loaded[0] != 'r' ||
        storage.remove(storage.context, "fixture", 7))
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    std::fprintf(stderr, "player storage roundtrip: schema=7 removed=1\n");
  } else if (storage_result != NEXORA_GAMEPLAY_ERROR_UNSUPPORTED)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  std::fprintf(stderr, "player gameplay start: world=1 spawn=1 component=1 authored_pose=1\n");
  return NEXORA_GAMEPLAY_OK;
}
int32_t Fixed(void *opaque, double delta) {
  if (delta != 1.0 / 60.0)
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  ++static_cast<State *>(opaque)->fixed;
  return NEXORA_GAMEPLAY_OK;
}
int32_t Update(void *opaque, double delta) {
  auto &state = *static_cast<State *>(opaque);
  NexoraInputSnapshot input{};
  NexoraFrameDiagnostics diagnostics{};
  if (delta < 0 || delta > 0.25 || state.host.capture_input(state.host.context, 0, &input) ||
      state.host.get_diagnostics(state.host.context, &diagnostics) || !diagnostics.scene_entities)
    return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  // Only a running generation installs this binding. Restart alone cannot recreate it.
  if (!state.updates) {
    const NexoraGameplayInputBindingV1 binding{
        sizeof(binding), 1, NEXORA_INPUT_DEVICE_KEYBOARD, 0, NEXORA_INPUT_KEY_D, 1, 0, 0};
    if (state.actions.bind(state.actions.context, 0, 1, &binding))
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  }
  // A module-owned asset registered after startup has no CLI media handle.
  // Replacing it on resumed updates requires restoration before the first tick.
  if (state.updates == 0 || state.updates == 3 || state.updates == 4) {
    constexpr unsigned char wave[]{'R',  'I',  'F', 'F', 40, 0,    0, 0, 'W', 'A', 'V', 'E',
                                   'f',  'm',  't', ' ', 16, 0,    0, 0, 1,   0,   1,   0,
                                   0x80, 0xbb, 0,   0,   0,  0x77, 1, 0, 2,   0,   16,  0,
                                   'd',  'a',  't', 'a', 4,  0,    0, 0, 0,   0,   0,   0};
    if ((state.updates && state.mixer.remove_asset(state.mixer.context, 42)) ||
        state.mixer.register_wave(state.mixer.context, 42, wave, sizeof(wave)))
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
  }
  ++state.updates;
  return NEXORA_GAMEPLAY_OK;
}
// Keep the migration payload deterministic. Never copy the host table or its pointers.
uint32_t Save(void *opaque, void *data, uint32_t capacity) {
  const auto &state = *static_cast<State *>(opaque);
  // Fault injection at tick seven. A cached service write must fail the
  // probe even though the callback ignores the denial and returns valid bytes.
  if (state.fixed == 7 && !data)
    (void)state.mixer.set_bus_gain(state.mixer.context, NEXORA_AUDIO_BUS_MUSIC, .25F);
  const std::uint64_t counters[]{state.fixed, state.updates, state.scene, state.entity};
  if (data) {
    if (capacity < sizeof(counters))
      return 0;
    std::memcpy(data, counters, sizeof(counters));
  }
  return sizeof(counters);
}
int32_t Restore(void *opaque, const void *data, uint32_t size) {
  auto &state = *static_cast<State *>(opaque);
  std::uint64_t counters[4]{};
  if (!data || size != sizeof(counters))
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  std::memcpy(counters, data, sizeof(counters));
  // Hot reload invokes load_state before on_start. Direct import runs after on_start.
  if (state.actions.read_action) {
    state.scene = counters[2];
    state.entity = counters[3];
    NexoraVec3 saved{};
    if (state.host.read_component(state.host.context, state.entity, TransformType(), &saved,
                                  sizeof(saved)) ||
        saved.x != 4)
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    NexoraGameplayActionStateV1 action{};
    action.struct_size = sizeof(action);
    action.abi_version = 1;
    NexoraInputSnapshot snapshot{};
    if (state.actions.read_action(state.actions.context, 0, 1, &action) ||
        state.host.capture_input(state.host.context, 0, &snapshot) ||
        action.sequence != snapshot.sequence)
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    std::fprintf(stderr, "player input import: sequence=%llu held=%u pressed=%u legacy=%.0f\n",
                 static_cast<unsigned long long>(action.sequence), action.held, action.pressed,
                 snapshot.move_x);
  } else {
    std::fprintf(stderr, "player migration handoff: fixed=%llu updates=%llu\n",
                 static_cast<unsigned long long>(counters[0]),
                 static_cast<unsigned long long>(counters[1]));
  }
  state.fixed = counters[0];
  state.updates = counters[1];
  return NEXORA_GAMEPLAY_OK;
}
void Stop(void *opaque) {
  auto &state = *static_cast<State *>(opaque);
  const auto removed = state.host.despawn_entity(state.host.context, state.entity);
  std::fprintf(stderr, "player gameplay stop: updates=%llu fixed=%llu despawn=%d\n",
               static_cast<unsigned long long>(state.updates),
               static_cast<unsigned long long>(state.fixed), removed == 0);
}
void Destroy(void *opaque) {
  auto *state = static_cast<State *>(opaque);
  const auto host = state->host;
  state->~State();
  host.deallocate(host.context, 1, state, sizeof(State), alignof(State));
  std::fprintf(stderr, "player gameplay destroy: released=1\n");
}
} // namespace
#if defined(_WIN32)
#define PLAYER_EXPORT __declspec(dllexport)
#else
#define PLAYER_EXPORT __attribute__((visibility("default")))
#endif
extern "C" PLAYER_EXPORT int32_t NexoraGameModuleLoad(uint32_t abi, NexoraGameModuleV3 *module) {
  if (abi != NEXORA_GAMEPLAY_ABI_VERSION || !module || module->struct_size < sizeof(*module))
    return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
  *module = {sizeof(*module),
             abi,
             NEXORA_GAMEPLAY_CAPABILITY_FIXED_UPDATE | NEXORA_GAMEPLAY_CAPABILITY_STATE_MIGRATION,
             nullptr,
             Create,
             Start,
             Fixed,
             Update,
             Stop,
             Destroy,
             Save,
             Restore};
  return NEXORA_GAMEPLAY_OK;
}
