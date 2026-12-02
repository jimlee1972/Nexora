#include "Nexora/Editor/SpriteSourceCatalog.h"
#include "Nexora/Editor/ProjectContent.h"
#include "Nexora/TwoD/Scene.h"
#include <set>

namespace nexora::editor {
namespace {
SpriteSourceContentVersion ContentVersion(const ContentBrowserModel &content) {
  return {content.ProjectGeneration(), content.Revision()};
}
// Validate a private hierarchy before publishing the single authoring/Undo transaction.
bool ValidateMaskEdit(const SceneDocument &document, runtime::Id owner, std::uint64_t type,
                      const twod::Bytes &replacement) {
  const auto capture = document.CaptureRuntimeScene();
  if (!capture)
    return false;
  runtime::World world;
  const auto id = world.LoadSceneSnapshot(capture->runtime_snapshot);
  if (!id)
    return false;
  twod::SpriteScene scene(world, *id);
  std::vector<std::pair<runtime::Id, twod::SpriteMaskReceiver>> receivers;
  for (const auto &node : capture->nodes) {
    bool replaced{};
    const auto read = [&](std::uint64_t componentType, std::string_view name,
                          std::span<const std::byte> bytes) {
      if (componentType == runtime::kGameSpriteMaskType || name == runtime::kGameSpriteMaskName) {
        const auto mask = twod::DecodeMaskComponent(componentType, name, bytes);
        return mask && scene.SetMask(node.key.id, *mask);
      }
      if (componentType == runtime::kGameMaskReceiverType ||
          name == runtime::kGameMaskReceiverName) {
        const auto receiver = twod::DecodeMaskReceiverComponent(componentType, name, bytes);
        if (!receiver)
          return false;
        receivers.emplace_back(node.key.id, *receiver);
      }
      return true;
    };
    for (const auto &component : node.opaque) {
      if (node.key.id == owner && component.type == type) {
        replaced = true;
        if (!replacement.empty() && !read(type, component.type_name, replacement))
          return false;
      } else if (!read(component.type, component.type_name,
                       std::as_bytes(std::span(component.data))))
        return false;
    }
    if (node.key.id == owner && !replaced && !replacement.empty() &&
        !read(type,
              type == runtime::kGameSpriteMaskType ? runtime::kGameSpriteMaskName
                                                   : runtime::kGameMaskReceiverName,
              replacement))
      return false;
  }
  for (const auto &[entity, receiver] : receivers) {
    twod::Sprite sprite;
    sprite.atlas = {1, 1};
    sprite.region = 1;
    sprite.mask = receiver;
    if (!scene.Set(entity, sprite))
      return false;
  }
  return true;
}
} // namespace

bool SpriteSourceCatalog::PublishContent(const ContentBrowserModel &content, std::string *error) {
  return Publish(content, false, error);
}
bool SpriteSourceCatalog::PublishAvailableContent(const ContentBrowserModel &content,
                                                  std::string *error) {
  return Publish(content, true, error);
}
bool SpriteSourceCatalog::Publish(const ContentBrowserModel &content, bool available_only,
                                  std::string *error) {
  const auto fail = [&](const char *message) {
    if (error)
      *error = message;
    return false;
  };
  if (!content.ProjectGeneration())
    return fail("Sprite source catalog requires a nonzero project generation.");
  // Imported immutable payloads cannot be fabricated by public constructors. Avoid decoding or
  // fully validating an Atlas again for every source; build one stable-region index per Atlas.
  struct AtlasEntry final {
    std::shared_ptr<const twod::Atlas> atlas;
    std::unordered_map<std::uint32_t, const twod::Region *> regions;
  };
  std::unordered_map<runtime::AssetUuid, AtlasEntry, runtime::AssetUuidHash> atlases;
  decltype(sources_) candidate;
  std::size_t bytes{}, count{};
  for (const auto &item : content.Items()) {
    if (!item.twod || (!item.twod->Atlas() && !item.twod->SpriteSource()))
      continue;
    if (available_only && item.thumbnail != ThumbnailState::Ready)
      continue;
    const auto &payload = *item.twod;
    if (++count > kMaximumWorkspaceTwoDAssets || item.id == runtime::AssetUuid{} ||
        item.id != payload.Id() || item.type != payload.Type() ||
        payload.RetainedBytes() > kMaximumWorkspaceTwoDBytes - bytes || atlases.contains(item.id) ||
        candidate.contains(item.id))
      return fail(
          "Sprite source catalog rejected a typed identity, duplicate or workspace budget.");
    bytes += payload.RetainedBytes();
    if (auto atlas = payload.Atlas()) {
      AtlasEntry entry{atlas, {}};
      entry.regions.reserve(atlas->regions.size());
      for (const auto &region : atlas->regions)
        entry.regions.emplace(region.id, &region);
      atlases.emplace(item.id, std::move(entry));
    } else {
      candidate.emplace(item.id, SpriteSourceSnapshot{payload.SpriteSource(), {}});
    }
  }
  for (auto it = candidate.begin(); it != candidate.end();) {
    auto &snapshot = it->second;
    const auto &source = *snapshot.source;
    const auto atlas = atlases.find(source.atlas);
    if (atlas == atlases.end()) {
      if (available_only) {
        it = candidate.erase(it);
        continue;
      }
      return fail("A Sprite source dependency is not an imported Atlas.");
    }
    const auto region = atlas->second.regions.find(source.region);
    if (region == atlas->second.regions.end() || region->second->width != source.trimWidth ||
        region->second->height != source.trimHeight) {
      if (available_only) {
        it = candidate.erase(it);
        continue;
      }
      return fail("A Sprite source region is missing or its dimensions differ from the trim.");
    }
    snapshot.atlas = atlas->second.atlas;
    ++it;
  }
  sources_.swap(candidate);
  version_ = ContentVersion(content);
  if (error)
    error->clear();
  return true;
}

void SpriteSourceCatalog::Clear() noexcept {
  sources_.clear();
  version_ = {};
}

std::optional<SpriteSourceSnapshot>
SpriteSourceCatalog::ResolveAsset(runtime::AssetUuid asset,
                                  SpriteSourceContentVersion version) const {
  if (!version.project_generation || version != version_)
    return std::nullopt;
  const auto found = sources_.find(asset);
  return found == sources_.end() ? std::nullopt : std::optional{found->second};
}

OpaqueComponent SpriteSourceReference(runtime::AssetUuid asset) {
  OpaqueComponent component{
      kSpriteSourceReferenceType, std::string(kSpriteSourceReferenceName), {1}};
  for (const auto word : {asset.high, asset.low})
    for (unsigned byte = 0; byte < 8; ++byte)
      component.data.push_back(static_cast<std::uint8_t>(word >> (byte * 8)));
  return component;
}

std::optional<runtime::AssetUuid> ReadSpriteSourceReference(const OpaqueComponentInfo &info) {
  if (info.type != kSpriteSourceReferenceType || info.type_name != kSpriteSourceReferenceName ||
      info.byte_count != 17 || info.preview.size() != 17 || info.preview[0] != 1)
    return std::nullopt;
  runtime::AssetUuid asset;
  for (unsigned byte = 0; byte < 8; ++byte) {
    asset.high |= static_cast<std::uint64_t>(info.preview[1 + byte]) << (byte * 8);
    asset.low |= static_cast<std::uint64_t>(info.preview[9 + byte]) << (byte * 8);
  }
  return asset == runtime::AssetUuid{} ? std::nullopt : std::optional{asset};
}

std::optional<runtime::AssetUuid> ReadSpriteSourceReference(const SceneDocument &scene,
                                                            SceneDocument::NodeKey key) {
  const auto components = scene.InspectOpaqueComponents(key);
  if (!components)
    return std::nullopt;
  for (const auto &component : *components)
    if (component.type == kSpriteSourceReferenceType)
      return ReadSpriteSourceReference(component);
  return std::nullopt;
}

namespace {
bool ValidateTargets(const SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                     SpriteSourceContentVersion version, const ProjectContentSession &content,
                     bool editable) {
  const auto selected = scene.Selection();
  if (!editable || !content.Writable() || keys.empty() || selected.size() != keys.size() ||
      keys.size() > UnknownComponentStore::kMaximumComponents || !version.project_generation ||
      version != ContentVersion(content.Browser()))
    return false;
  for (std::size_t index = 0; index < keys.size(); ++index) {
    const auto key = keys[index];
    if (selected[index] != key.id)
      return false;
    const auto components = scene.InspectOpaqueComponents(key);
    if (!components)
      return false;
    for (const auto &component : *components)
      if ((component.type == kSpriteSourceReferenceType ||
           component.type_name == kSpriteSourceReferenceName) &&
          !ReadSpriteSourceReference(component))
        return false;
  }
  return true;
}
} // namespace

bool AssignSpriteSources(SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                         runtime::AssetUuid asset, SpriteSourceContentVersion version,
                         const ProjectContentSession &content, const SpriteSourceCatalog &catalog,
                         bool editable) {
  const auto resolved = catalog.ResolveAsset(asset, version);
  const auto *item = content.Browser().Find(asset);
  const auto *atlas = resolved ? content.Browser().Find(resolved->source->atlas) : nullptr;
  if (!resolved || !item || !item->twod || item->twod->SpriteSource() != resolved->source ||
      !atlas || !atlas->twod || atlas->twod->Atlas() != resolved->atlas ||
      !ValidateTargets(scene, keys, version, content, editable))
    return false;
  for (const auto key : keys) {
    const auto components = scene.InspectOpaqueComponents(key);
    if (!components)
      return false;
    for (const auto &component : *components)
      if (const auto render = ReadSpriteRender(component);
          render && render->mode &&
          !twod::BuildSpritePatches(*resolved->source,
                                    {key.id,
                                     static_cast<twod::SpriteDrawMode>(render->mode),
                                     {render->width, render->height}}))
        return false;
  }
  return scene.SetOpaqueComponents(keys, SpriteSourceReference(asset));
}

bool ClearSpriteSources(SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                        SpriteSourceContentVersion version, const ProjectContentSession &content,
                        bool editable) {
  if (!ValidateTargets(scene, keys, version, content, editable))
    return false;
  for (const auto key : keys) {
    const auto components = scene.InspectOpaqueComponents(key);
    if (!components || std::ranges::any_of(*components, [](const auto &component) {
          return component.type == runtime::kGameSpriteRenderType ||
                 component.type_name == runtime::kGameSpriteRenderName ||
                 component.type == runtime::kGameAnimator2DType ||
                 component.type_name == runtime::kGameAnimator2DName ||
                 component.type == runtime::kGameMaskReceiverType ||
                 component.type_name == runtime::kGameMaskReceiverName;
        }))
      return false;
  }
  return scene.RemoveOpaqueComponents(keys, kSpriteSourceReferenceType);
}

std::optional<runtime::GameSpriteRender> ReadSpriteRender(const OpaqueComponentInfo &info) {
  if (info.byte_count != info.preview.size())
    return {};
  return runtime::ReadGameSpriteRender(info.type, info.type_name,
                                       std::as_bytes(std::span(info.preview)));
}
std::optional<runtime::GameSortingGroup> ReadSortingGroup(const OpaqueComponentInfo &info) {
  if (info.byte_count != info.preview.size())
    return {};
  return runtime::ReadGameSortingGroup(info.type, info.type_name,
                                       std::as_bytes(std::span(info.preview)));
}
namespace {
OpaqueComponent RenderComponent(runtime::TypeId type, std::string_view name,
                                const runtime::ByteBuffer &bytes) {
  OpaqueComponent result{type, std::string(name), {}};
  for (auto byte : bytes)
    result.data.push_back(std::to_integer<std::uint8_t>(byte));
  return result;
}
bool RenderTargets(const SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                   SpriteSourceContentVersion version, const ProjectContentSession &content,
                   bool editable) {
  if (!ValidateTargets(scene, keys, version, content, editable))
    return false;
  for (const auto key : keys) {
    const auto components = scene.InspectOpaqueComponents(key);
    if (!components)
      return false;
    for (const auto &component : *components) {
      if ((component.type == runtime::kGameSpriteRenderType ||
           component.type_name == runtime::kGameSpriteRenderName) &&
          !ReadSpriteRender(component))
        return false;
      if ((component.type == runtime::kGameSortingGroupType ||
           component.type_name == runtime::kGameSortingGroupName) &&
          !ReadSortingGroup(component))
        return false;
    }
  }
  return true;
}
} // namespace
bool AssignSpriteRender(SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                        std::optional<runtime::GameSpriteRender> value,
                        SpriteSourceContentVersion version, const ProjectContentSession &content,
                        bool editable) {
  if (!RenderTargets(scene, keys, version, content, editable))
    return false;
  if (!value)
    return scene.RemoveOpaqueComponents(keys, runtime::kGameSpriteRenderType);
  if (!runtime::ValidateGameSpriteRender(*value))
    return false;
  if (value->group) {
    const auto key = scene.Key(value->group);
    const auto components = key ? scene.InspectOpaqueComponents(*key) : std::nullopt;
    if (!components || !std::ranges::any_of(*components, [](const auto &c) {
          return ReadSortingGroup(c).has_value();
        }))
      return false;
  }
  for (const auto key : keys) {
    const auto id = ReadSpriteSourceReference(scene, key);
    if (!id)
      return false;
    if (value->mode) {
      const auto *item = content.Browser().Find(*id);
      const auto source = item && item->twod ? item->twod->SpriteSource() : nullptr;
      if (!source || item->thumbnail != ThumbnailState::Ready ||
          !twod::BuildSpritePatches(*source, {key.id,
                                              static_cast<twod::SpriteDrawMode>(value->mode),
                                              {value->width, value->height}}))
        return false;
    }
  }
  return scene.SetOpaqueComponents(keys, RenderComponent(runtime::kGameSpriteRenderType,
                                                         runtime::kGameSpriteRenderName,
                                                         runtime::EncodeGameSpriteRender(*value)));
}
bool AssignSortingGroup(SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                        std::optional<runtime::GameSortingGroup> value,
                        SpriteSourceContentVersion version, const ProjectContentSession &content,
                        bool editable) {
  if (!RenderTargets(scene, keys, version, content, editable))
    return false;
  if (!value) {
    const auto components = scene.InspectOpaqueComponents(runtime::kGameSpriteRenderType,
                                                          runtime::kGameSpriteRenderName);
    if (!components)
      return false;
    for (const auto &component : *components) {
      const auto render = ReadSpriteRender(component);
      if (!render || std::ranges::any_of(keys, [&](auto key) { return render->group == key.id; }))
        return false;
    }
    return scene.RemoveOpaqueComponents(keys, runtime::kGameSortingGroupType);
  }
  return scene.SetOpaqueComponents(keys, RenderComponent(runtime::kGameSortingGroupType,
                                                         runtime::kGameSortingGroupName,
                                                         runtime::EncodeGameSortingGroup(*value)));
}

std::optional<twod::Tilemap> ReadSceneTilemap(const SceneDocument &scene,
                                              SceneDocument::NodeKey key) {
  const auto components = scene.OpaqueComponents(key);
  if (!components)
    return {};
  for (const auto &component : *components)
    if (component.type == runtime::kGameTilemapType ||
        component.type_name == runtime::kGameTilemapName) {
      const auto bytes = std::as_bytes(std::span(component.data));
      if (!runtime::ReadGameTilemapReference(component.type, component.type_name, bytes))
        return {};
      return twod::Tilemap::Decode(bytes);
    }
  return {};
}
bool AssignSceneTilemap(SceneDocument &scene, SceneDocument::NodeKey key,
                        std::optional<twod::Tilemap> value, SpriteSourceContentVersion version,
                        const ProjectContentSession &content, bool editable) {
  if (!RenderTargets(scene, std::span(&key, 1), version, content, editable))
    return false;
  const auto existing =
      scene.InspectOpaqueComponents(runtime::kGameTilemapType, runtime::kGameTilemapName);
  if (!existing || existing->size() > 1)
    return false;
  if (!existing->empty() && (existing->front().entity != key.id || !ReadSceneTilemap(scene, key)))
    return false;
  if (!value)
    return scene.RemoveOpaqueComponents(std::span(&key, 1), runtime::kGameTilemapType);
  const auto *item = content.Browser().Find(value->atlas);
  const auto atlas = item && item->twod ? item->twod->Atlas() : nullptr;
  if (!atlas || item->thumbnail != ThumbnailState::Ready || item->id != atlas->id ||
      item->type != item->twod->Type())
    return false;
  for (const auto &[coordinate, tile] : value->Tiles()) {
    static_cast<void>(coordinate);
    if (!atlas->Find(tile.region))
      return false;
  }
  const auto bytes = value->Encode();
  if (!runtime::ReadGameTilemapReference(runtime::kGameTilemapType, runtime::kGameTilemapName,
                                         bytes))
    return false;
  return scene.SetOpaqueComponent(
      key, RenderComponent(runtime::kGameTilemapType, runtime::kGameTilemapName, bytes));
}

std::optional<twod::SpriteMaskSettings> ReadSceneSpriteMask(const SceneDocument &scene,
                                                            SceneDocument::NodeKey key) {
  const auto components = scene.OpaqueComponents(key);
  if (!components)
    return {};
  for (const auto &component : *components)
    if (component.type == runtime::kGameSpriteMaskType ||
        component.type_name == runtime::kGameSpriteMaskName)
      return twod::DecodeMaskComponent(component.type, component.type_name,
                                       std::as_bytes(std::span(component.data)));
  return {};
}
std::optional<twod::SpriteMaskReceiver> ReadSceneMaskReceiver(const SceneDocument &scene,
                                                              SceneDocument::NodeKey key) {
  const auto components = scene.OpaqueComponents(key);
  if (!components)
    return {};
  for (const auto &component : *components)
    if (component.type == runtime::kGameMaskReceiverType ||
        component.type_name == runtime::kGameMaskReceiverName)
      return twod::DecodeMaskReceiverComponent(component.type, component.type_name,
                                               std::as_bytes(std::span(component.data)));
  return {};
}
bool AssignSceneSpriteMask(SceneDocument &scene, SceneDocument::NodeKey key,
                           std::optional<twod::SpriteMaskSettings> mask,
                           SpriteSourceContentVersion version, const ProjectContentSession &content,
                           bool editable) {
  if (!RenderTargets(scene, std::span(&key, 1), version, content, editable))
    return false;
  const auto existing =
      scene.InspectOpaqueComponents(runtime::kGameSpriteMaskType, runtime::kGameSpriteMaskName);
  if (!existing ||
      (std::ranges::any_of(*existing, [&](const auto &entry) { return entry.entity == key.id; }) &&
       !ReadSceneSpriteMask(scene, key)))
    return false;
  if (!mask) {
    const auto receivers = scene.InspectOpaqueComponents(runtime::kGameMaskReceiverType,
                                                         runtime::kGameMaskReceiverName);
    if (!receivers)
      return false;
    for (const auto &entry : *receivers) {
      const auto receiver = twod::DecodeMaskReceiverComponent(
          entry.type, entry.type_name, std::as_bytes(std::span(entry.preview)));
      if (!receiver || receiver->root == key.id)
        return false;
    }
    return scene.RemoveOpaqueComponents(std::span(&key, 1), runtime::kGameSpriteMaskType);
  }
  if (!twod::ValidateSpriteMaskSettings(*mask) ||
      (existing->size() >= 4096 &&
       !std::ranges::any_of(*existing, [&](const auto &entry) { return entry.entity == key.id; })))
    return false;
  SpriteSourceCatalog catalog;
  if (!catalog.PublishAvailableContent(content.Browser()) ||
      !catalog.ResolveAsset(mask->source, version))
    return false;
  const auto bytes = twod::EncodeMaskComponent(*mask);
  return !bytes.empty() && ValidateMaskEdit(scene, key.id, runtime::kGameSpriteMaskType, bytes) &&
         scene.SetOpaqueComponent(key, RenderComponent(runtime::kGameSpriteMaskType,
                                                       runtime::kGameSpriteMaskName, bytes));
}
bool AssignSceneMaskReceiver(SceneDocument &scene, SceneDocument::NodeKey key,
                             std::optional<twod::SpriteMaskReceiver> receiver,
                             SpriteSourceContentVersion version,
                             const ProjectContentSession &content, bool editable) {
  if (!RenderTargets(scene, std::span(&key, 1), version, content, editable))
    return false;
  const auto components = scene.InspectOpaqueComponents(key);
  if (!components)
    return false;
  for (const auto &entry : *components)
    if ((entry.type == runtime::kGameMaskReceiverType ||
         entry.type_name == runtime::kGameMaskReceiverName) &&
        !twod::DecodeMaskReceiverComponent(entry.type, entry.type_name,
                                           std::as_bytes(std::span(entry.preview))))
      return false;
  if (!receiver)
    return scene.RemoveOpaqueComponents(std::span(&key, 1), runtime::kGameMaskReceiverType);
  if (!std::ranges::any_of(*components, [](const auto &entry) {
        return ReadSpriteSourceReference(entry).has_value();
      }))
    return false;
  if (receiver->root) {
    const auto root = scene.Key(receiver->root);
    if (!root || !ReadSceneSpriteMask(scene, *root))
      return false;
  }
  const auto bytes = twod::EncodeMaskReceiverComponent(*receiver);
  return !bytes.empty() && ValidateMaskEdit(scene, key.id, runtime::kGameMaskReceiverType, bytes) &&
         scene.SetOpaqueComponent(key, RenderComponent(runtime::kGameMaskReceiverType,
                                                       runtime::kGameMaskReceiverName, bytes));
}

std::optional<twod::AnimationGraph> ReadSceneAnimator2D(const SceneDocument &scene,
                                                        SceneDocument::NodeKey key) {
  const auto components = scene.OpaqueComponents(key);
  if (!components)
    return {};
  for (const auto &component : *components)
    if (component.type == runtime::kGameAnimator2DType ||
        component.type_name == runtime::kGameAnimator2DName)
      return twod::DecodeAnimatorComponent(component.type, component.type_name,
                                           std::as_bytes(std::span(component.data)));
  return {};
}
bool AssignSceneAnimator2D(SceneDocument &scene, SceneDocument::NodeKey key,
                           std::optional<twod::AnimationGraph> graph,
                           SpriteSourceContentVersion version, const ProjectContentSession &content,
                           bool editable) {
  if (!RenderTargets(scene, std::span(&key, 1), version, content, editable))
    return false;
  const auto existing =
      scene.InspectOpaqueComponents(runtime::kGameAnimator2DType, runtime::kGameAnimator2DName);
  if (!existing ||
      (std::ranges::any_of(*existing, [&](const auto &c) { return c.entity == key.id; }) &&
       !ReadSceneAnimator2D(scene, key)))
    return false;
  if (!graph)
    return scene.RemoveOpaqueComponents(std::span(&key, 1), runtime::kGameAnimator2DType);
  if (!twod::ValidateAnimationGraph(*graph) ||
      (existing->size() >= 4096 &&
       !std::ranges::any_of(*existing, [&](const auto &c) { return c.entity == key.id; })))
    return false;
  const auto source =
      scene.InspectOpaqueComponents(kSpriteSourceReferenceType, kSpriteSourceReferenceName);
  if (!source || !std::ranges::any_of(*source, [&](const auto &c) {
        return c.entity == key.id && ReadSpriteSourceReference(c).has_value();
      }))
    return false;
  SpriteSourceCatalog catalog;
  if (!catalog.PublishContent(content.Browser()))
    return false;
  for (auto &state : graph->states) {
    const auto *item = content.Browser().Find(state.clip.id);
    const auto clip = item && item->twod ? item->twod->Clip() : nullptr;
    if (!clip)
      return false;
    state.clip = *clip;
    for (const auto &frame : clip->frames) {
      if (frame.source) {
        if (!catalog.ResolveAsset(*frame.source, version))
          return false;
      } else {
        const auto *atlasItem = content.Browser().Find(clip->atlas);
        const auto atlas = atlasItem && atlasItem->twod ? atlasItem->twod->Atlas() : nullptr;
        if (!atlas || !atlas->Find(frame.region))
          return false;
      }
    }
  }
  const auto bytes = twod::EncodeAnimatorComponent(*graph);
  return !bytes.empty() &&
         scene.SetOpaqueComponent(key, RenderComponent(runtime::kGameAnimator2DType,
                                                       runtime::kGameAnimator2DName, bytes));
}

#if defined(NEXORA_HAS_PHYSICS_2D)
std::optional<physics2d::BodyDef> ReadSceneBody2D(const SceneDocument &scene,
                                                  SceneDocument::NodeKey key) {
  const auto components = scene.OpaqueComponents(key);
  if (!components)
    return {};
  for (const auto &component : *components)
    if (component.type == runtime::kGameBody2DType ||
        component.type_name == runtime::kGameBody2DName) {
      const auto bytes = std::as_bytes(std::span(component.data));
      if (!runtime::IsGameBody2DComponent(component.type, component.type_name, bytes))
        return {};
      return physics2d::DecodeBody(bytes);
    }
  return {};
}
bool AssignSceneBodies2D(SceneDocument &scene, std::span<const SceneDocument::NodeKey> keys,
                         std::optional<physics2d::BodyDef> body, SpriteSourceContentVersion version,
                         const ProjectContentSession &content, bool editable) {
  if (!RenderTargets(scene, keys, version, content, editable) ||
      (body && !physics2d::ValidateBody(*body)))
    return false;
  const auto existing =
      scene.InspectOpaqueComponents(runtime::kGameBody2DType, runtime::kGameBody2DName);
  if (!existing)
    return false;
  std::set<runtime::Id> present;
  for (const auto &record : *existing)
    present.insert(record.entity);
  for (const auto key : keys) {
    if (present.contains(key.id) && !ReadSceneBody2D(scene, key))
      return false;
    present.insert(key.id);
  }
  if (body && present.size() > 4096)
    return false;
  if (!body)
    return scene.RemoveOpaqueComponents(keys, runtime::kGameBody2DType);
  const auto bytes = physics2d::EncodeBody(*body);
  if (bytes.empty())
    return false;
  return scene.SetOpaqueComponents(
      keys, RenderComponent(runtime::kGameBody2DType, runtime::kGameBody2DName, bytes));
}
#endif
} // namespace nexora::editor
