#include "MaskPlan.h"
#include "Nexora/Runtime/GameMaskComponents.h"
#include "SpriteGeometry.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
namespace nexora::twod {
bool ValidateSpriteMaskSettings(const SpriteMaskSettings &settings) noexcept {
  return settings.source != AssetId{} && std::isfinite(settings.cutoff) && settings.cutoff >= 0 &&
         settings.cutoff <= 1 && std::isfinite(settings.opacity) && settings.opacity >= 0 &&
         settings.opacity <= 1;
}
Bytes EncodeMaskComponent(const SpriteMaskSettings &mask) {
  if (!ValidateSpriteMaskSettings(mask))
    return {};
  return runtime::EncodeGameSpriteMask(
      {mask.source, mask.cutoff, mask.opacity,
       unsigned(mask.soft) | (unsigned(mask.exclude) << 1) | (unsigned(mask.enabled) << 2) |
           (unsigned(mask.flipX) << 3) | (unsigned(mask.flipY) << 4)});
}
std::optional<SpriteMaskSettings> DecodeMaskComponent(std::uint64_t type, std::string_view name,
                                                      std::span<const std::byte> bytes) {
  const auto value = runtime::ReadGameSpriteMask(type, name, bytes);
  if (!value)
    return {};
  return SpriteMaskSettings{value->source,           value->cutoff,
                            value->opacity,          (value->flags & 1) != 0,
                            (value->flags & 2) != 0, (value->flags & 4) != 0,
                            (value->flags & 8) != 0, (value->flags & 16) != 0};
}
Bytes EncodeMaskReceiverComponent(const SpriteMaskReceiver &receiver) {
  return runtime::EncodeGameMaskReceiver({receiver.root, std::uint32_t(receiver.interaction)});
}
std::optional<SpriteMaskReceiver> DecodeMaskReceiverComponent(std::uint64_t type,
                                                              std::string_view name,
                                                              std::span<const std::byte> bytes) {
  const auto value = runtime::ReadGameMaskReceiver(type, name, bytes);
  return value ? std::optional(SpriteMaskReceiver{
                     static_cast<SpriteMaskInteraction>(value->interaction), value->root})
               : std::nullopt;
}
namespace detail {
std::optional<SceneSpriteMasks>
CollectSceneMasks(const runtime::World &world, runtime::Id sceneId,
                  const std::map<runtime::Id, Sprite> &sprites,
                  const std::map<runtime::Id, SpriteMaskSettings> &masks) {
  SceneSpriteMasks result;
  if (masks.empty() && std::ranges::none_of(sprites, [](const auto &entry) {
        return entry.second.mask.interaction != SpriteMaskInteraction::None;
      }))
    return result;
  if (masks.size() > 4096)
    return {};
  const auto *scene = world.FindScene(sceneId);
  const auto poses = world.SceneWorldPoses(sceneId);
  if (!scene || !poses)
    return {};
  std::unordered_map<runtime::Id, runtime::Id> parents;
  std::unordered_map<runtime::Id, const runtime::TransformMatrix *> matrices;
  std::unordered_map<runtime::Id, runtime::Id> nearest;
  nearest.emplace(0, 0);
  for (const auto &entity : scene->entities)
    parents.emplace(entity.id, entity.parent);
  for (const auto &pose : *poses)
    matrices.emplace(pose.id, &pose.matrix);
  for (const auto &[id, settings] : masks) {
    if (!parents.contains(id) || !matrices.contains(id) || !ValidateSpriteMaskSettings(settings))
      return {};
    nearest.emplace(id, id);
  }
  const auto inherited = [&](runtime::Id id) -> std::optional<runtime::Id> {
    std::vector<runtime::Id> path;
    while (!nearest.contains(id)) {
      const auto parent = parents.find(id);
      if (parent == parents.end() || path.size() >= parents.size())
        return {};
      path.push_back(id);
      id = parent->second;
    }
    const auto value = nearest.at(id);
    for (auto member : path)
      nearest.emplace(member, value);
    return value;
  };
  for (const auto &[id, settings] : masks) {
    const auto parent = inherited(parents.at(id));
    if (!parent)
      return {};
    result.masks.push_back({id, *parent, settings, *matrices.at(id)});
  }
  std::vector<SpriteInstance> witnesses;
  for (const auto &[id, sprite] : sprites) {
    witnesses.push_back({id, sprite, runtime::ToMatrix({})});
    if (sprite.mask.interaction == SpriteMaskInteraction::None)
      continue;
    if (!parents.contains(id) || std::uint32_t(sprite.mask.interaction) > 2)
      return {};
    const auto root = sprite.mask.root ? std::optional(sprite.mask.root) : inherited(id);
    if (!root || (*root && !masks.contains(*root)))
      return {};
    result.members.push_back({id, *root, sprite.mask.interaction});
  }
  return PrepareSpriteMasks(result.View(), witnesses) ? std::optional(std::move(result))
                                                      : std::nullopt;
}

std::optional<MaskPlan> PrepareSpriteMasks(const SpriteMasks &input,
                                           std::span<const SpriteInstance> instances) {
  if (input.masks.size() > 4096 || input.members.size() > instances.size())
    return {};
  MaskPlan plan;
  if (input.masks.empty() && input.members.empty() &&
      std::ranges::none_of(instances, [](const auto &instance) {
        return instance.sprite.mask.interaction != SpriteMaskInteraction::None;
      }))
    return plan;
  for (const auto &mask : input.masks) {
    if (!mask.id || !ValidateSpriteMaskSettings(mask.settings) || mask.matrix[3] != 0 ||
        mask.matrix[7] != 0 || mask.matrix[11] != 0 || mask.matrix[15] != 1)
      return {};
    for (auto value : mask.matrix)
      if (!std::isfinite(value) || std::abs(value) > 1e12)
        return {};
    if (!plan.masks.emplace(mask.id, mask).second)
      return {};
  }
  for (const auto &[id, mask] : plan.masks) {
    auto parent = mask.parent;
    std::set<runtime::Id> seen{id};
    while (parent) {
      const auto next = plan.masks.find(parent);
      if (next == plan.masks.end() || !seen.insert(parent).second || seen.size() > 32)
        return {};
      parent = next->second.parent;
    }
  }
  std::set<std::uint64_t> known;
  for (const auto &instance : instances)
    if (!instance.id || !known.insert(instance.id).second)
      return {};
  std::vector<SpriteMaskMember> members(input.members.begin(), input.members.end());
  std::set<std::uint64_t> covered;
  for (const auto &member : members)
    covered.insert(member.instance);
  for (const auto &instance : instances)
    if (instance.sprite.mask.interaction != SpriteMaskInteraction::None &&
        !covered.contains(instance.id))
      members.push_back({instance.id, instance.sprite.mask.root, instance.sprite.mask.interaction});
  std::map<std::pair<runtime::Id, SpriteMaskInteraction>, std::size_t> stacks;
  for (const auto &member : members) {
    if (!known.contains(member.instance) || std::uint32_t(member.interaction) > 2 ||
        (!std::uint32_t(member.interaction) && member.root) ||
        (member.root && !plan.masks.contains(member.root)) ||
        plan.members.contains(member.instance))
      return {};
    if (member.interaction == SpriteMaskInteraction::None) {
      plan.members.emplace(member.instance, SIZE_MAX);
      continue;
    }
    const auto key = std::pair{member.root, member.interaction};
    auto stack = stacks.find(key);
    if (stack == stacks.end()) {
      if (plan.stacks.size() >= Nexora::Presentation::kMaximumSpriteMaskStacks)
        return {};
      MaskPlan::Stack value{member.interaction, {}};
      auto root = member.root;
      while (root) {
        const auto &mask = plan.masks.at(root);
        if (mask.settings.enabled)
          value.chain.push_back(root);
        if (value.chain.size() > Nexora::Presentation::kMaximumSpriteMaskLayers)
          return {};
        root = mask.parent;
      }
      stack = stacks.emplace(key, plan.stacks.size()).first;
      plan.stacks.push_back(std::move(value));
    }
    plan.members.emplace(member.instance, stack->second);
  }
  return plan;
}
std::optional<std::vector<std::shared_ptr<const Nexora::Presentation::SpriteMaskStack>>>
ResolveSpriteMasks(const MaskPlan &plan, const Camera &camera,
                   const std::function<const AtlasBinding *(AssetId)> &bind,
                   const SpriteAssetResolver &sources) {
  using namespace Nexora::Presentation;
  struct Layer {
    SpriteMaskLayer constants;
    std::uint64_t texture;
  };
  std::map<runtime::Id, Layer> resolved;
  std::vector<std::shared_ptr<const SpriteMaskStack>> result;
  result.reserve(plan.stacks.size());
  const double zoom = double(camera.height) / camera.verticalSize;
  const double c = std::cos(double(camera.rotationRadians)),
               s = std::sin(double(camera.rotationRadians));
  for (const auto &stack : plan.stacks) {
    auto value = std::make_shared<SpriteMaskStack>();
    value->interaction = std::uint32_t(stack.interaction);
    value->count = static_cast<std::uint32_t>(stack.chain.size());
    for (std::size_t i = 0; i < stack.chain.size(); ++i) {
      const auto id = stack.chain[i];
      auto cached = resolved.find(id);
      if (cached == resolved.end()) {
        const auto &mask = plan.masks.at(id);
        const auto source = sources ? sources(mask.settings.source) : nullptr;
        if (!source || source->id != mask.settings.source || !ValidateSpriteAsset(*source))
          return {};
        const auto *binding = bind(source->atlas);
        if (!binding || !binding->atlas)
          return {};
        const auto &atlas = *binding->atlas;
        SpriteInstance witness;
        witness.id = id;
        witness.matrix = mask.matrix;
        witness.sprite.flipX = mask.settings.flipX;
        witness.sprite.flipY = mask.settings.flipY;
        const auto geometry = ResolveSpriteAssetWithValidatedAtlas(*source, atlas, witness);
        const auto *region = atlas.Find(source->region);
        if (!geometry || !geometry->localQuad || !region)
          return {};
        const auto &matrix = mask.matrix;
        const double ax = zoom * (c * matrix[0] + s * matrix[1]);
        const double ay = zoom * (s * matrix[0] - c * matrix[1]);
        const double bx = zoom * (c * matrix[4] + s * matrix[5]);
        const double by = zoom * (s * matrix[4] - c * matrix[5]);
        const double tx = camera.width / 2.0 + zoom * (c * (matrix[12] - camera.center.x) +
                                                       s * (matrix[13] - camera.center.y));
        const double ty = camera.height / 2.0 + zoom * (s * (matrix[12] - camera.center.x) -
                                                        c * (matrix[13] - camera.center.y));
        const double determinant = ax * by - ay * bx;
        if (!std::isfinite(determinant) || determinant == 0)
          return {};
        const auto &quad = *geometry->localQuad;
        const double u0 = double(region->x) / atlas.width,
                     u1 = double(region->x + region->width) / atlas.width;
        const double v0 = double(region->y) / atlas.height,
                     v1 = double(region->y + region->height) / atlas.height;
        const double us =
            (u1 - u0) / (quad.maximum.x - quad.minimum.x) * (mask.settings.flipX ? -1 : 1);
        const double vs =
            (v0 - v1) / (quad.maximum.y - quad.minimum.y) * (mask.settings.flipY ? -1 : 1);
        const double ub = (mask.settings.flipX ? u1 : u0) - us * quad.minimum.x;
        const double vb = (mask.settings.flipY ? v0 : v1) - vs * quad.minimum.y;
        SpriteMaskLayer layer;
        layer.u = {float(us * by / determinant), float(-us * bx / determinant),
                   float(ub + us * (-by * tx + bx * ty) / determinant), .5F / atlas.width};
        layer.v = {float(-vs * ay / determinant), float(vs * ax / determinant),
                   float(vb + vs * (ay * tx - ax * ty) / determinant), .5F / atlas.height};
        layer.rectangle = {float(u0), float(v0), float(u1), float(v1)};
        layer.parameters = {mask.settings.cutoff, mask.settings.opacity,
                            float(unsigned(mask.settings.exclude) |
                                  (unsigned(mask.settings.soft) << 1) |
                                  (unsigned(atlas.nearest) << 2)),
                            0};
        cached = resolved.emplace(id, Layer{layer, binding->texture}).first;
      }
      value->layers[i] = cached->second.constants;
      value->textures[i] = cached->second.texture;
    }
    if (!ValidateSpriteMask(*value))
      return {};
    result.push_back(std::move(value));
  }
  return result;
}
} // namespace detail
std::optional<SceneSpriteMasks> CollectFrameMasks(std::span<const SpriteScene *const> scenes,
                                                  const runtime::World &world,
                                                  std::span<const SpriteIdentity> identities,
                                                  std::span<const SpriteInstance> inputs) {
  SceneSpriteMasks result;
  std::map<runtime::Id, SpriteMaskMember> entities;
  std::set<runtime::Id> seenScenes, masks;
  for (const auto *scene : scenes) {
    if (!scene || !seenScenes.insert(scene->SceneId()).second)
      return {};
    const auto captured =
        detail::CollectSceneMasks(world, scene->SceneId(), scene->Sprites(), scene->Masks());
    if (!captured || captured->masks.size() > 4096 - result.masks.size())
      return {};
    for (const auto &mask : captured->masks) {
      if (!masks.insert(mask.id).second)
        return {};
      result.masks.push_back(mask);
    }
    for (const auto &member : captured->members)
      if (!entities.emplace(member.instance, member).second)
        return {};
  }
  std::set<std::uint64_t> assigned;
  for (const auto &identity : identities) {
    const auto receiver = entities.find(identity.entity);
    if (receiver == entities.end())
      continue;
    auto member = receiver->second;
    member.instance = identity.instance;
    if (!assigned.insert(member.instance).second)
      return {};
    result.members.push_back(member);
  }
  for (const auto &input : inputs)
    if (!assigned.contains(input.id) &&
        input.sprite.mask.interaction != SpriteMaskInteraction::None) {
      if (input.sprite.mask.root && !masks.contains(input.sprite.mask.root))
        return {};
      result.members.push_back({input.id, input.sprite.mask.root, input.sprite.mask.interaction});
    }
  return detail::PrepareSpriteMasks(result.View(), inputs) ? std::optional(std::move(result))
                                                           : std::nullopt;
}
bool SpriteScene::SetMask(runtime::Id entity, SpriteMaskSettings settings,
                          std::span<const SpriteMaskReceiver> externalReceivers) {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || scene->state == runtime::SceneState::Unloading ||
      scene->state == runtime::SceneState::Unloaded ||
      !std::ranges::any_of(scene->entities,
                           [&](const auto &value) { return value.id == entity; }) ||
      !ValidateSpriteMaskSettings(settings) || (!masks_.contains(entity) && masks_.size() >= 4096))
    return false;
  auto trial = masks_;
  trial.insert_or_assign(entity, settings);
  if (!detail::CollectSceneMasks(*world_, scene_, sprites_, trial))
    return false;
  if (!externalReceivers.empty()) {
    const auto captured = detail::CollectSceneMasks(*world_, scene_, {}, trial);
    if (!captured || externalReceivers.size() > 100000)
      return false;
    std::vector<SpriteInstance> witnesses;
    for (const auto &receiver : externalReceivers) {
      SpriteInstance value;
      value.id = witnesses.size() + 1;
      value.sprite.mask = receiver;
      witnesses.push_back(value);
    }
    if (!detail::PrepareSpriteMasks({captured->masks, {}}, witnesses))
      return false;
  }
  masks_.swap(trial);
  return true;
}
bool SpriteScene::RemoveMask(runtime::Id entity) {
  if (std::ranges::any_of(sprites_,
                          [&](const auto &entry) { return entry.second.mask.root == entity; }))
    return false;
  return masks_.erase(entity) != 0;
}
} // namespace nexora::twod
