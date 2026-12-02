#include "RenderState.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace nexora::twod {
namespace detail {
std::optional<SceneSorting>
CollectSceneSorting(const runtime::World &world, runtime::Id sceneId,
                    const std::map<runtime::Id, Sprite> &sprites,
                    const std::map<runtime::Id, SortingGroupSettings> &settings) {
  SceneSorting result;
  if (settings.size() > 4096)
    return {};
  if (settings.empty()) {
    if (std::ranges::any_of(
            sprites, [](const auto &entry) { return entry.second.render.sortingGroup != 0; }))
      return {};
    return result;
  }
  const auto *scene = world.FindScene(sceneId);
  const auto poses = world.SceneWorldPoses(sceneId);
  if (!scene || !poses)
    return {};
  std::unordered_map<runtime::Id, runtime::Id> parents, nearest;
  std::unordered_map<runtime::Id, double> anchors;
  for (const auto &entity : scene->entities)
    parents.emplace(entity.id, entity.parent);
  for (const auto &pose : *poses)
    if (settings.contains(pose.id))
      anchors.emplace(pose.id, pose.matrix[13]);
  const auto inherit = [&](runtime::Id id) -> runtime::Id {
    std::vector<runtime::Id> path;
    while (id && !settings.contains(id) && !nearest.contains(id)) {
      const auto found = parents.find(id);
      if (found == parents.end())
        return 0;
      path.push_back(id);
      id = found->second;
    }
    const auto group = id && nearest.contains(id) ? nearest.at(id) : id;
    for (const auto entity : path)
      nearest.emplace(entity, group);
    return group;
  };
  std::unordered_map<runtime::Id, runtime::Id> groupParents;
  for (const auto &[id, value] : settings) {
    if (!parents.contains(id) || !anchors.contains(id) || !std::isfinite(anchors.at(id)) ||
        std::abs(anchors.at(id)) > 1e12)
      return {};
    const auto parent = inherit(parents.at(id));
    groupParents.emplace(id, parent);
    result.groups.push_back({id, parent, value.layer, value.order, anchors.at(id), value.sortY});
  }
  for (const auto &group : result.groups) {
    auto parent = group.parent;
    std::size_t depth = 1;
    while (parent) {
      if (++depth > 32 || !groupParents.contains(parent))
        return {};
      parent = groupParents.at(parent);
    }
  }
  for (const auto &[id, sprite] : sprites) {
    if (!parents.contains(id))
      return {};
    const auto group = sprite.render.sortingGroup ? sprite.render.sortingGroup : inherit(id);
    if (group) {
      if (!settings.contains(group))
        return {};
      result.members.push_back({id, group});
    }
  }
  return result;
}
} // namespace detail
bool SpriteScene::SetSortingGroup(runtime::Id id, SortingGroupSettings settings) {
  const auto *scene = world_->FindScene(scene_);
  if (!scene || scene->state == runtime::SceneState::Unloading ||
      scene->state == runtime::SceneState::Unloaded ||
      std::ranges::none_of(scene->entities, [&](const auto &entity) { return entity.id == id; }))
    return false;
  auto candidate = groups_;
  candidate.insert_or_assign(id, settings);
  if (!detail::CollectSceneSorting(*world_, scene_, sprites_, candidate))
    return false;
  groups_.swap(candidate);
  return true;
}
bool SpriteScene::RemoveSortingGroup(runtime::Id id) {
  if (!groups_.contains(id))
    return false;
  auto candidate = groups_;
  candidate.erase(id);
  if (!detail::CollectSceneSorting(*world_, scene_, sprites_, candidate))
    return false;
  groups_.swap(candidate);
  return true;
}
const SortingGroupSettings *SpriteScene::FindSortingGroup(runtime::Id id) const noexcept {
  const auto found = groups_.find(id);
  return found == groups_.end() ? nullptr : &found->second;
}
std::optional<SceneSorting> SpriteScene::CollectSorting(const runtime::World &world) const {
  return detail::CollectSceneSorting(world, scene_, sprites_, groups_);
}
void SpriteScene::ForgetEntity(runtime::Id entity) {
  animators_.erase(entity);
  if (masks_.erase(entity))
    for (auto &[id, sprite] : sprites_) {
      static_cast<void>(id);
      if (sprite.mask.root == entity)
        sprite.mask.root = 0;
    }
  sprites_.erase(entity);
  colliders_.erase(entity);
#if defined(NEXORA_HAS_PHYSICS_2D)
  bodies_.erase(entity);
#endif
  if (!groups_.erase(entity))
    return;
  for (auto &[id, sprite] : sprites_) {
    static_cast<void>(id);
    if (sprite.render.sortingGroup == entity)
      sprite.render.sortingGroup = 0;
  }
}

std::optional<SceneSorting> CollectFrameSorting(std::span<const SpriteScene *const> scenes,
                                                const runtime::World &world,
                                                std::span<const SpriteIdentity> identities) {
  SceneSorting result;
  std::unordered_map<runtime::Id, std::uint64_t> remap;
  for (const auto &identity : identities)
    if (!identity.entity || !identity.instance ||
        !remap.emplace(identity.entity, identity.instance).second)
      return {};
  for (const auto *scene : scenes) {
    if (!scene)
      return {};
    const auto sorting = scene->CollectSorting(world);
    if (!sorting || sorting->groups.size() > 4096 - result.groups.size())
      return {};
    result.groups.insert(result.groups.end(), sorting->groups.begin(), sorting->groups.end());
    for (auto member : sorting->members) {
      const auto found = remap.find(member.instance);
      if (found == remap.end())
        return {};
      member.instance = found->second;
      result.members.push_back(member);
    }
  }
  return result;
}
} // namespace nexora::twod
