#pragma once
#include "GameplayPlayer.h"
#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <bit>

namespace nexora::player {
// The package identity already covers the pixels. Resolve frame-local texture
// numbers to the asset actually sampled at each draw, including mask layers.
inline std::optional<PlayerGameplay::SpriteSignature>
SpriteFingerprint(const twod::SpriteFrame &frame) {
  if (frame.statistics.unavailable || frame.lightingStyles.size() != frame.batches.size())
    return {};
  std::uint64_t hash = 14695981039346656037ULL;
  const auto add = [&](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
  const auto floats = [&](const auto &row) {
    for (auto value : row)
      add(std::bit_cast<std::uint32_t>(value));
  };
  // Preserve the original SP1 fingerprint word for word.
  add(frame.statistics.input);
  add(frame.statistics.visible);
  add(frame.statistics.culled);
  for (const auto &vertex : frame.vertices) {
    floats(vertex.position);
    floats(vertex.uv);
    add(vertex.color);
  }
  for (auto index : frame.indices)
    add(index);
  for (const auto &batch : frame.batches) {
    add(batch.elementCount);
    add(batch.indexOffset);
    add(static_cast<std::uint32_t>(batch.vertexOffset));
  }
  const auto geometry = hash;
  const auto texture = [&](std::uint64_t id) {
    const auto it = std::ranges::find(frame.retainedAtlases, id, &twod::AtlasBinding::texture);
    if (!id || it == frame.retainedAtlases.end() || !it->atlas)
      return false;
    add(it->atlas->id.high);
    add(it->atlas->id.low);
    add(it->atlas->width);
    add(it->atlas->height);
    add(it->atlas->nearest);
    return true;
  };
  add(frame.vertices.size());
  add(frame.indices.size());
  add(frame.batches.size());
  add(frame.hasMesh);
  for (std::size_t i = 0; i < frame.batches.size(); ++i) {
    const auto &cmd = frame.batches[i];
    if (!texture(cmd.textureId))
      return {};
    add(static_cast<std::uint32_t>(cmd.clipX));
    add(static_cast<std::uint32_t>(cmd.clipY));
    add(cmd.clipWidth);
    add(cmd.clipHeight);
    add(cmd.indexedMesh);
    floats(cmd.sampleBounds);
    add(bool(cmd.spriteMask));
    if (cmd.spriteMask) {
      const auto &mask = *cmd.spriteMask;
      if (!Nexora::Presentation::ValidateSpriteMask(mask))
        return {};
      add(mask.count);
      add(mask.interaction);
      for (unsigned j = 0; j < mask.count; ++j) {
        if (!texture(mask.textures[j]))
          return {};
        const auto &layer = mask.layers[j];
        floats(layer.u);
        floats(layer.v);
        floats(layer.rectangle);
        floats(layer.parameters);
      }
    }
    const auto &style = frame.lightingStyles[i];
    add(style.groups);
    add(style.receiveLight);
    add(style.receiveShadow);
    add(bool(style.emissionTexture));
    if (style.emissionTexture && !texture(style.emissionTexture))
      return {};
    floats(style.emission);
    floats(style.emissionUv);
  }
  return PlayerGameplay::SpriteSignature{geometry, hash};
}
} // namespace nexora::player
