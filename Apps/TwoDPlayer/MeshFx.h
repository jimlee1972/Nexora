#pragma once
#include "MeshFxPose.h"
#include "nexora/nexora.h"
#include <cmath>

namespace nexora::player::detail {
class MeshFxFrame final {
public:
  void Begin(const twod::AtlasResolver &resolver) {
    draws_.clear();
    resolver_ = &resolver;
  }
  void End() noexcept { resolver_ = nullptr; }
  void Append(std::vector<twod::SpriteInstance> &instances, uint64_t &identity) const {
    // A full scene takes precedence over transient geometry. Never append a partial list.
    if (instances.size() + draws_.size() > 100000)
      return;
    for (const auto &draw : draws_) {
      instances.push_back(draw);
      instances.back().id = ++identity;
    }
  }
  template <bool SharedDepth = false> NexoraMeshFxApiV1 Api() noexcept {
    return {sizeof(NexoraMeshFxApiV1), 1, this,
            [](void *context, const NexoraMeshFxDrawV1 *draws, uint32_t count) -> int32_t {
              return static_cast<MeshFxFrame *>(context)->Submit(draws, nullptr, count,
                                                                 SharedDepth);
            }};
  }

  NexoraMeshFxInstanceApiV1 Instances() noexcept {
    return {sizeof(NexoraMeshFxInstanceApiV1), 1, this,
            [](void *context, const NexoraMeshFxInstanceV1 *instances, uint32_t count) -> int32_t {
              return static_cast<MeshFxFrame *>(context)->Submit(nullptr, instances, count, true);
            }};
  }

private:
  const twod::AtlasResolver *resolver_{};
  std::vector<twod::SpriteInstance> draws_;
  int32_t Submit(const NexoraMeshFxDrawV1 *draws, const NexoraMeshFxInstanceV1 *instances,
                 uint32_t count, bool sharedDepth) {
    if (!resolver_)
      return NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
    if (count > NEXORA_MESH_FX_MAX_DRAWS || (count && !draws && !instances))
      return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
    std::vector<twod::SpriteInstance> next;
    next.reserve(count);
    uint32_t remaining = NEXORA_MESH_FX_MAX_VERTICES;
    for (uint32_t i = 0; i < count; ++i) {
      const auto *instance = instances ? &instances[i] : nullptr;
      const auto &d = instance ? instance->draw : draws[i];
      if (!d.vertices || !d.vertex_count || d.vertex_count % 3 || d.vertex_count > remaining ||
          !std::isfinite(d.sort_y) || std::abs(d.sort_y) > 1e12)
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      remaining -= d.vertex_count;
      auto &item = next.emplace_back();
      item.sprite.atlas = {d.atlas_high, d.atlas_low};
      item.sprite.region = d.region;
      item.sprite.layer = d.layer;
      item.sprite.order = d.order;
      item.sprite.sortY = true;
      if (sharedDepth && !(instance && (instance->flags & NEXORA_MESH_FX_INDEPENDENT))) {
        const bool continues =
            i && next[i - 1].meshDepthGroup && d.layer == next[i - 1].sprite.layer &&
            d.order == next[i - 1].sprite.order && d.sort_y == next[i - 1].matrix[13];
        item.meshDepthGroup = continues ? next[i - 1].meshDepthGroup : i + 1;
      }
      item.matrix = runtime::ToMatrix(runtime::WithPosition({}, 0, d.sort_y, 0));
      if (!twod::ValidateSprite(item.sprite))
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      auto binding = (*resolver_)(item.sprite.atlas);
      if (!binding || !binding->atlas || !binding->atlas->Find(d.region))
        return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
      auto triangles = std::make_shared<twod::MeshFxTriangles>(d.vertex_count / 3);
      for (uint32_t j = 0; j < d.vertex_count; ++j) {
        const auto &v = d.vertices[j];
        if (!twod::ValidMeshVertex(v))
          return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
        (*triangles)[j / 3][j % 3] = v;
      }
      if (instance) {
        if (instance->normal_count != (instance->normals ? d.vertex_count : 0u))
          return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
        const auto pose = MeshFxPose::Prepare(*instance);
        if (!pose || !pose->Transform(*triangles, instance->normals))
          return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
        if (instance->flags & NEXORA_MESH_FX_UNLIT)
          item.lighting.receiveLight = item.lighting.receiveShadow = 0;
        if (instance->emission[3] > 0) {
          if (binding->atlas->nearest)
            return NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT;
          std::copy_n(instance->emission, 4, item.lighting.emission.begin());
        }
      }
      item.mesh = std::move(triangles);
    }
    draws_.swap(next);
    return NEXORA_GAMEPLAY_OK;
  }
};
} // namespace nexora::player::detail
