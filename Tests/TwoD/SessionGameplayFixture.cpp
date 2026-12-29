#include "nexora/nexora.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>

// The masks and source IDs are supplied by GameSpriteSessionTests --write-game.
// Keep table pointers process-local. Only the tick, entity and pool handle cross a reload.
namespace {
struct Snapshot {
  std::uint64_t tick{}, entity{};
  NexoraTwoDInstanceHandle instance{};
};
static_assert(sizeof(Snapshot) == 32);
struct State {
  NexoraGameplayHostV3 host;
  Snapshot saved{};
  NexoraTwoDApiV1 api{};
  NexoraTwoDSourceApiV1 sources{};
  bool started{};
};
constexpr auto failure = NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
int32_t Create(void **output, const NexoraGameplayHostV3 *host) {
  if (!host || host->struct_size < sizeof(*host) || !host->get_twod_api ||
      !(host->capabilities & NEXORA_GAMEPLAY_CAPABILITY_2D_API))
    return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
  auto *memory = host->allocate(host->context, 1, sizeof(State), alignof(State));
  if (!memory)
    return failure;
  *output = new (memory) State{*host};
  return 0;
}
int32_t Start(void *opaque) {
  static_cast<State *>(opaque)->started = true;
  // Do not acquire the bridge until Update, including on a replacement process.
  return 0;
}
int32_t Update(void *opaque, double) {
  auto &state = *static_cast<State *>(opaque);
  auto &api = state.api;
  auto &sources = state.sources;
  auto &saved = state.saved;
  if (!api.context) {
    api.struct_size = sizeof(api);
    sources.struct_size = sizeof(sources);
    if (state.host.get_twod_api(state.host.context, &api) ||
        api.get_source_api(api.context, &sources))
      return failure;
  }
  NexoraTwoDSourceSpriteV1 sprite{};
  NexoraTwoDCamera camera{{9, 0}, 8, 0};
  if (!saved.tick) {
    // Startup contains a parent, a source Sprite and a camera. Locate the
    // remapped entity once and require its exact ID to survive every import.
    for (std::uint64_t id = 1; id <= 16; ++id) {
      if (!sources.get_sprite(sources.context, id, &sprite) && sprite.source_high == 102 &&
          sprite.source_low == 1) {
        saved.entity = id;
        break;
      }
    }
    sprite.sprite.color[0] = .25F;
    if (!saved.entity || sources.set_sprite(sources.context, saved.entity, &sprite) ||
        api.set_camera(api.context, &camera))
      return failure;
  } else {
    NexoraTwoDCamera actual{};
    if (sources.get_sprite(sources.context, saved.entity, &sprite) ||
        sprite.sprite.color[0] != .25F || api.get_camera(api.context, &actual) ||
        actual.center.x != camera.center.x || actual.vertical_size != camera.vertical_size)
      return failure;
    NexoraTwoDSourceInstanceV1 pooled{};
    if (saved.tick == 1) {
      pooled.transform.position.x = 6;
      pooled.transform.rotation.w = 1;
      pooled.transform.scale = {1, 1, 1};
      pooled.sprite = sprite;
      if (sources.create_instances(sources.context, &pooled, 1, &saved.instance) ||
          !saved.instance.owner)
        return failure;
    } else {
      if (sources.read_instances(sources.context, &saved.instance, 1, &pooled) ||
          pooled.sprite.source_high != 102 || pooled.sprite.source_low != 1 ||
          pooled.transform.position.x != 6 ||
          pooled.sprite.sprite.color[0] != (saved.tick == 2 ? .25F : .75F))
        return failure;
      if (saved.tick == 2) {
        pooled.sprite.sprite.color[0] = .75F;
        if (sources.write_instances(sources.context, &saved.instance, 1, &pooled))
          return failure;
      }
      std::fprintf(stderr, "Sprite handle restored at tick %llu\n",
                   static_cast<unsigned long long>(saved.tick));
    }
  }
  ++saved.tick;
  return 0;
}
std::uint32_t Save(void *opaque, void *data, std::uint32_t capacity) {
  const auto &saved = static_cast<State *>(opaque)->saved;
  if (data) {
    if (capacity < sizeof(saved))
      return 0;
    std::memcpy(data, &saved, sizeof(saved));
  }
  return sizeof(saved);
}
int32_t Restore(void *opaque, const void *data, std::uint32_t size) {
  auto &state = *static_cast<State *>(opaque);
  if (!data || size != sizeof(Snapshot))
    return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
  std::memcpy(&state.saved, data, size);
  std::fprintf(stderr, "Sprite %s tick %llu\n", state.started ? "import" : "handoff",
               static_cast<unsigned long long>(state.saved.tick));
  return 0;
}
void Stop(void *) {}
void Destroy(void *opaque) {
  auto *state = static_cast<State *>(opaque);
  const auto host = state->host;
  state->~State();
  host.deallocate(host.context, 1, state, sizeof(State), alignof(State));
}
} // namespace

extern "C" __attribute__((visibility("default"))) int32_t
NexoraGameModuleLoad(std::uint32_t abi, NexoraGameModuleV3 *module) {
  if (abi != NEXORA_GAMEPLAY_ABI_VERSION || !module || module->struct_size < sizeof(*module))
    return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
  *module = {sizeof(*module), abi,    NEXORA_GAMEPLAY_CAPABILITY_STATE_MIGRATION,
             nullptr,         Create, Start,
             nullptr,         Update, Stop,
             Destroy,         Save,   Restore};
  return 0;
}
