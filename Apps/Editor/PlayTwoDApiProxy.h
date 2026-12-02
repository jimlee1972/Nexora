#pragma once
#include "Nexora/TwoD/GameplayBridge.h"
#include "PlayApiProxy.h"
#include <cstring>
#include <stdexcept>

namespace nexora::editor::preview {
// Stable generation-owned parent/source tables for either a custom scene or main Game router.
// The gate and bridge outlive cached callbacks through module Stop/Destroy/library finalizers.
class PlayTwoDApiProxy final {
public:
  PlayTwoDApiProxy(PlayServiceGate &gate, twod::GameplayBridge &bridge)
      : gate_(gate), bridge_(bridge), sources_(gate, SourceTable(bridge)),
        render_(gate, RenderTable(bridge)), animator_(gate, AnimatorTable(bridge)),
        masks_(gate, MaskTable(bridge)),
#if defined(NEXORA_HAS_PHYSICS_2D)
        physics_(gate, PhysicsTable(bridge)),
#endif
        parent_(gate, ParentTable(bridge), *this) {
#define NX_RENDER(field, writes)                                                                   \
  render_.Bind<&NexoraTwoDRenderApiV1::field,                                                      \
               offsetof(NexoraTwoDRenderApiV1, field) + sizeof(NexoraTwoDRenderApiV1::field),      \
               writes>()
    NX_RENDER(set_sprite, true);
    NX_RENDER(get_sprite, false);
    NX_RENDER(set_group, true);
    NX_RENDER(get_group, false);
    NX_RENDER(read_instances, false);
    NX_RENDER(write_instances, true);
#undef NX_RENDER
#define NX_MASK(field, writes)                                                                     \
  masks_.Bind<&NexoraTwoDMaskApiV1::field,                                                         \
              offsetof(NexoraTwoDMaskApiV1, field) + sizeof(NexoraTwoDMaskApiV1::field), writes>()
    NX_MASK(set_mask, true);
    NX_MASK(get_mask, false);
    NX_MASK(set_receiver, true);
    NX_MASK(get_receiver, false);
    NX_MASK(read_instances, false);
    NX_MASK(write_instances, true);
#undef NX_MASK
#define NX_ANIMATOR(field, writes)                                                                 \
  animator_.Bind<                                                                                  \
      &NexoraTwoDAnimatorApiV1::field,                                                             \
      offsetof(NexoraTwoDAnimatorApiV1, field) + sizeof(NexoraTwoDAnimatorApiV1::field), writes>()
    NX_ANIMATOR(bind, true);
    NX_ANIMATOR(set_parameter, true);
    NX_ANIMATOR(get_parameter, false);
    NX_ANIMATOR(set_playback, true);
    NX_ANIMATOR(get_playback, false);
    NX_ANIMATOR(advance, true);
    NX_ANIMATOR(read_state, false);
    NX_ANIMATOR(save, false);
    NX_ANIMATOR(restore, true);
    NX_ANIMATOR(read_events, false);
#undef NX_ANIMATOR
#if defined(NEXORA_HAS_PHYSICS_2D)
#define NX_PHYSICS(field, writes)                                                                  \
  physics_                                                                                         \
      .Bind<&NexoraPhysics2DApiV1::field,                                                          \
            offsetof(NexoraPhysics2DApiV1, field) + sizeof(NexoraPhysics2DApiV1::field), writes>()
    NX_PHYSICS(set_entity_body, true);
    NX_PHYSICS(get_entity_body, false);
    NX_PHYSICS(set_instance_body, true);
    NX_PHYSICS(get_instance_body, false);
    NX_PHYSICS(read_body, false);
    NX_PHYSICS(write_body, true);
    NX_PHYSICS(set_mass, true);
    NX_PHYSICS(apply_force, true);
    NX_PHYSICS(apply_torque, true);
    NX_PHYSICS(create_joint, true);
    NX_PHYSICS(destroy_joint, true);
    NX_PHYSICS(read_joint, false);
    NX_PHYSICS(get_settings, false);
    NX_PHYSICS(set_settings, true);
    NX_PHYSICS(raycast, false);
    NX_PHYSICS(overlap, false);
    NX_PHYSICS(sweep, false);
    NX_PHYSICS(read_events, false);
    NX_PHYSICS(describe_body, false);
#undef NX_PHYSICS
#endif

#define NX_TWOD(field, writes)                                                                     \
  parent_.Bind<&NexoraTwoDApiV1::field,                                                            \
               offsetof(NexoraTwoDApiV1, field) + sizeof(NexoraTwoDApiV1::field), writes>()
    NX_TWOD(set_sprite, true);
    NX_TWOD(get_sprite, false);
    NX_TWOD(set_collider, true);
    NX_TWOD(get_collider, false);
    NX_TWOD(set_camera, true);
    NX_TWOD(get_camera, false);
    NX_TWOD(play_animation, true);
    NX_TWOD(pause_animation, true);
    NX_TWOD(advance_animation, true);
    NX_TWOD(rebuild_queries, true);
    NX_TWOD(overlap, false);
    NX_TWOD(sweep, false);
    NX_TWOD(paint_tiles, true);
    NX_TWOD(set_chunk_loaded, true);
    NX_TWOD(get_tile, false);
    NX_TWOD(create_instances, true);
    NX_TWOD(destroy_instances, true);
    NX_TWOD(read_instances, false);
    NX_TWOD(write_instances, true);
#undef NX_TWOD
#define NX_SOURCE(field, writes)                                                                   \
  sources_.Bind<&NexoraTwoDSourceApiV1::field,                                                     \
                offsetof(NexoraTwoDSourceApiV1, field) + sizeof(NexoraTwoDSourceApiV1::field),     \
                writes>()
    NX_SOURCE(set_sprite, true);
    NX_SOURCE(get_sprite, false);
    NX_SOURCE(create_instances, true);
    NX_SOURCE(read_instances, false);
    NX_SOURCE(write_instances, true);
#undef NX_SOURCE
  }
  int32_t GetApi(NexoraTwoDApiV1 *output) noexcept {
    if (!output)
      return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    NexoraTwoDApiV1 admitted{};
    admitted.struct_size = output->struct_size;
    const auto result = bridge_.GetApi(&admitted);
    if (result == NEXORA_GAMEPLAY_OK) {
      auto api = parent_.Get();
      api.struct_size = admitted.struct_size;
      std::memcpy(output, &api, admitted.struct_size);
    }
    return result;
  }

private:
  struct Parent final : PlayApiProxy<NexoraTwoDApiV1> {
    using Base = PlayApiProxy<NexoraTwoDApiV1>;
    Parent(PlayServiceGate &gate, NexoraTwoDApiV1 provider, PlayTwoDApiProxy &owner)
        : Base(gate, provider), owner_(owner) {}
    [[nodiscard]] NexoraTwoDApiV1 Get() const noexcept {
      auto api = Base::Get();
      api.get_source_api = [](void *context, NexoraTwoDSourceApiV1 *output) noexcept -> int32_t {
        if (!context)
          return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
        auto *base = static_cast<Base *>(context);
        return static_cast<Parent *>(base)->owner_.GetSourceApi(output);
      };
      api.get_extension_api = [](void *context, uint64_t kind, uint32_t version, void *output,
                                 uint32_t capacity) noexcept -> int32_t {
        if (!context)
          return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
        auto *base = static_cast<Base *>(context);
        return static_cast<Parent *>(base)->owner_.GetExtensionApi(kind, version, output, capacity);
      };
      return api;
    }
    PlayTwoDApiProxy &owner_;
  };
  static NexoraTwoDApiV1 ParentTable(twod::GameplayBridge &bridge) {
    NexoraTwoDApiV1 value{};
    value.struct_size = sizeof(value);
    if (bridge.GetApi(&value) != NEXORA_GAMEPLAY_OK)
      throw std::runtime_error("Play 2D proxy unavailable");
    return value;
  }
  static NexoraTwoDSourceApiV1 SourceTable(twod::GameplayBridge &bridge) {
    NexoraTwoDSourceApiV1 value{};
    value.struct_size = sizeof(value);
    if (bridge.GetSourceApi(&value) != NEXORA_GAMEPLAY_OK)
      throw std::runtime_error("Play source proxy unavailable");
    return value;
  }
  static NexoraTwoDMaskApiV1 MaskTable(twod::GameplayBridge &bridge) {
    NexoraTwoDMaskApiV1 value{};
    if (bridge.GetExtensionApi(NEXORA_2D_EXTENSION_MASK, 1, &value, sizeof(value)) != 0)
      throw std::runtime_error("Play mask proxy unavailable");
    return value;
  }
  static NexoraTwoDAnimatorApiV1 AnimatorTable(twod::GameplayBridge &bridge) {
    NexoraTwoDAnimatorApiV1 value{};
    if (bridge.GetExtensionApi(NEXORA_2D_EXTENSION_ANIMATOR, 1, &value, sizeof(value)) != 0)
      throw std::runtime_error("Play animator proxy unavailable");
    return value;
  }
  static NexoraTwoDRenderApiV1 RenderTable(twod::GameplayBridge &bridge) {
    NexoraTwoDRenderApiV1 value{};
    if (bridge.GetExtensionApi(NEXORA_2D_EXTENSION_RENDER, 1, &value, sizeof(value)) != 0)
      throw std::runtime_error("Play render proxy unavailable");
    return value;
  }
#if defined(NEXORA_HAS_PHYSICS_2D)
  static NexoraPhysics2DApiV1 PhysicsTable(twod::GameplayBridge &bridge) {
    NexoraPhysics2DApiV1 value{};
    static_cast<void>(
        bridge.GetExtensionApi(NEXORA_2D_EXTENSION_PHYSICS, 1, &value, sizeof(value)));
    return value;
  }
#endif
  int32_t GetExtensionApi(uint64_t kind, uint32_t version, void *output,
                          uint32_t capacity) noexcept {
    if (!gate_.Check(false, false))
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    if (version != 1)
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    if (kind == NEXORA_2D_EXTENSION_MASK) {
      if (!output)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      if (capacity < sizeof(NexoraTwoDMaskApiV1))
        return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
      const auto api = masks_.Get();
      std::memcpy(output, &api, sizeof(api));
      return NEXORA_GAMEPLAY_OK;
    }
    if (kind == NEXORA_2D_EXTENSION_ANIMATOR) {
      if (!output)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      if (capacity < sizeof(NexoraTwoDAnimatorApiV1))
        return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
      const auto api = animator_.Get();
      std::memcpy(output, &api, sizeof(api));
      return NEXORA_GAMEPLAY_OK;
    }
#if defined(NEXORA_HAS_PHYSICS_2D)
    if (kind == NEXORA_2D_EXTENSION_PHYSICS) {
      if (!output)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      if (capacity < sizeof(NexoraPhysics2DApiV1))
        return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
      NexoraPhysics2DApiV1 admitted{};
      const auto result = bridge_.GetExtensionApi(kind, version, &admitted, sizeof(admitted));
      if (result == 0) {
        const auto api = physics_.Get();
        std::memcpy(output, &api, sizeof(api));
      }
      return result;
    }
#endif
    if (kind != NEXORA_2D_EXTENSION_RENDER)
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    if (!output)
      return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    if (capacity < sizeof(NexoraTwoDRenderApiV1))
      return NEXORA_GAMEPLAY_ERROR_UNSUPPORTED;
    NexoraTwoDRenderApiV1 admitted{};
    const auto result = bridge_.GetExtensionApi(kind, version, &admitted, sizeof(admitted));
    if (result == 0) {
      const auto api = render_.Get();
      std::memcpy(output, &api, sizeof(api));
    }
    return result;
  }
  int32_t GetSourceApi(NexoraTwoDSourceApiV1 *output) noexcept {
    if (!gate_.Check(false, false))
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    if (!output)
      return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    NexoraTwoDSourceApiV1 admitted{};
    admitted.struct_size = output->struct_size;
    const auto result = bridge_.GetSourceApi(&admitted);
    if (result == NEXORA_GAMEPLAY_OK) {
      auto api = sources_.Get();
      api.struct_size = admitted.struct_size;
      std::memcpy(output, &api, admitted.struct_size);
    }
    return result;
  }
  PlayServiceGate &gate_;
  twod::GameplayBridge &bridge_;
  PlayApiProxy<NexoraTwoDSourceApiV1> sources_;
  PlayApiProxy<NexoraTwoDRenderApiV1> render_;
  PlayApiProxy<NexoraTwoDAnimatorApiV1> animator_;
  PlayApiProxy<NexoraTwoDMaskApiV1> masks_;
#if defined(NEXORA_HAS_PHYSICS_2D)
  PlayApiProxy<NexoraPhysics2DApiV1> physics_;
#endif
  Parent parent_;
};
} // namespace nexora::editor::preview
