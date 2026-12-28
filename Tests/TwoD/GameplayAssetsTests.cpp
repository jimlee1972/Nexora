#include "Nexora/Core/ProcessMemory.h"
#include "Nexora/Runtime/GameplayServices.h"
#include "Nexora/TwoD/EmissionAssets.h"
#include "Nexora/TwoD/GameplayAssets.h"
#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace nexora;
namespace {
twod::Bytes Cook(twod::AssetId id, bool large = false, bool nearest = true) {
  twod::Atlas a{id, large ? 2048U : 8U, large ? 2048U : 8U, 1, nearest, {{1, 1, 1, 2, 2}}, {}};
  a.rgba.resize(std::size_t(a.width) * a.height * 4, std::byte{255});
  runtime::DerivedDataCache cache;
  const auto cooked = runtime::AssetCooker{}.Cook({id, "sprite_atlas", {}, twod::EncodeAtlas(a)},
                                                  "test", "", cache);
  assert(cooked);
  return runtime::AssetCooker::Serialize(*cooked);
}
NexoraGameplayAssetsApiV1 Api(twod::GameplayAssets &assets) {
  NexoraGameplayAssetsApiV1 api{};
  api.struct_size = sizeof(api);
  api.abi_version = 1;
  assert(assets.GetApi(&api) == 0);
  return api;
}
NexoraAssetLoadStateV1 Wait(twod::GameplayAssets &assets, NexoraGameplayAssetsApiV1 api,
                            std::uint64_t ticket) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  NexoraAssetLoadStateV1 state{};
  state.struct_size = sizeof(state);
  do {
    assets.Tick();
    assert(api.poll(api.context, ticket, &state) == 0);
    if (state.phase >= NEXORA_ASSET_READY)
      return state;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  } while (std::chrono::steady_clock::now() < deadline);
  assert(false && "bounded asset request deadline");
  return state;
}
NexoraAssetUsageV1 Usage(NexoraGameplayAssetsApiV1 api) {
  NexoraAssetUsageV1 u{};
  u.struct_size = sizeof(u);
  assert(api.get_usage(api.context, &u) == 0);
  return u;
}
void Prefixes(NexoraGameplayAssetsApiV1 assets) {
  runtime::GameplayServices host;
  host.assets = assets;
  constexpr auto sp01 = offsetof(NexoraGameplayServicesApiV1, get_ui_draw_api);
  constexpr auto sp02 = offsetof(NexoraGameplayServicesApiV1, get_assets_api);
  alignas(NexoraGameplayServicesApiV1)
      std::array<std::byte, sizeof(NexoraGameplayServicesApiV1) + 16>
          storage;
  for (auto prefix : {std::size_t(NEXORA_GAMEPLAY_SERVICES_V1_BASE_SIZE), sp01, sp02,
                      offsetof(NexoraGameplayServicesApiV1, get_audio_state_api),
                      sizeof(NexoraGameplayServicesApiV1)}) {
    storage.fill(std::byte{0x5a});
    const std::uint32_t header[]{static_cast<std::uint32_t>(prefix), 1};
    std::memcpy(storage.data(), header, sizeof(header));
    auto *api = reinterpret_cast<NexoraGameplayServicesApiV1 *>(storage.data());
    assert(host.GetApi(api) == 0 && api->struct_size == prefix);
    for (auto i = prefix; i < storage.size(); ++i)
      assert(storage[i] == std::byte{0x5a});
  }
  NexoraGameplayServicesApiV1 services{};
  services.struct_size = sizeof(services);
  services.abi_version = 1;
  assert(host.GetApi(&services) == 0);
  auto out = assets;
  assert(services.get_assets_api(services.context, &out) == 0 && out.context == assets.context);
}
void Portable() {
  const auto cooked = Cook({11, 22});
  auto corrupted = cooked;
  corrupted.back() ^= std::byte{1};
  std::array<twod::Bytes, 3> data{cooked, corrupted, twod::Bytes(13, std::byte{77})};
  std::vector<twod::GameplayAssetFile> files{{1, data[0].size(), "0"},
                                             {1, data[1].size(), "1"},
                                             {3, data[2].size(), "2"},
                                             {3, 0, "missing", true}};
  twod::GameplayContent content;
  const auto thread = std::this_thread::get_id();
  twod::GameplayAssets assets(content, files, [&](const auto &f) {
    assert(std::this_thread::get_id() != thread);
    return data[static_cast<unsigned>(f.path[0] - '0')];
  });
  auto api = Api(assets);
  Prefixes(api);
  std::uint64_t ticket = 999;
  NexoraAssetCatalogEntryV1 missing{};
  missing.struct_size = sizeof(missing);
  assert(api.describe_catalog(api.context, 3, &missing) == 0 && missing.file_bytes == 0);
  assert(api.request(api.context, 3, &ticket) == -2 && ticket == 999 && Usage(api).requests == 0);
  assert(api.request(api.context, 99, &ticket) == -2 && ticket == 999);
  assert(api.request(api.context, 0, &ticket) == 0);
  auto state = Wait(assets, api, ticket);
  assert(state.phase == NEXORA_ASSET_READY && state.high == 11 && state.low == 22);
  auto retained = content.ResolveAtlas({11, 22});
  assert(retained && retained->atlas->rgba[0] == std::byte{255});
  assert(api.release_request(api.context, ticket) == 0);
  assert(api.poll(api.context, ticket, &state) == -2);
  assert(api.remove_asset(api.context, 11, 22) == 0);
  assert(!content.ResolveAtlas({11, 22}) && content.CollectRetiredTextures().empty());
  assert(Usage(api).retired_bytes > 0);
  retained = {};
  assert(content.CollectRetiredTextures().size() == 1);
  assert(Usage(api).active_bytes == 0 && Usage(api).retired_bytes == 0);
  assert(api.request(api.context, 1, &ticket) == 0);
  state = Wait(assets, api, ticket);
  assert(state.phase == NEXORA_ASSET_FAILED && state.result == -1);
  assert(api.release_request(api.context, ticket) == 0 && Usage(api).staging_bytes == 0);
  assert(api.request(api.context, 2, &ticket) == 0);
  assert(Wait(assets, api, ticket).phase == NEXORA_ASSET_READY);
  std::uint64_t length = 99;
  std::array<std::byte, 13> buffer{};
  assert(api.copy_bytes(api.context, ticket, nullptr, 0, &length) == 0 && length == 13);
  assert(api.copy_bytes(api.context, ticket, buffer.data(), 12, &length) == -2 &&
         buffer[0] == std::byte{0});
  assert(api.copy_bytes(api.context, ticket, buffer.data(), 13, &length) == 0 &&
         buffer[12] == std::byte{77});
  int wrong{};
  std::thread worker([&] { wrong = api.release_request(api.context, ticket); });
  worker.join();
  assert(wrong == -3 && api.release_request(api.context, ticket) == 0);
  assert(Usage(api).staging_bytes == 0 && Usage(api).requests == 0);
  // An abandoned in-flight read must drain before its reservation can be reused.
  std::promise<void> release;
  const auto ready = release.get_future().share();
  twod::GameplayAssets blocked(
      content, {{3, 13, "raw"}},
      [ready](const auto &) {
        ready.wait();
        return twod::Bytes(13, std::byte{1});
      },
      13);
  auto blockedApi = Api(blocked);
  assert(blockedApi.request(blockedApi.context, 0, &ticket) == 0);
  blocked.Tick();
  assert(blockedApi.release_request(blockedApi.context, ticket) == 0);
  assert(Usage(blockedApi).staging_bytes == 13);
  assert(blockedApi.request(blockedApi.context, 0, &ticket) == -2);
  release.set_value();
  for (unsigned i = 0; i < 1000 && Usage(blockedApi).staging_bytes; ++i) {
    blocked.Tick();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  assert(Usage(blockedApi).staging_bytes == 0);
}
void EmissionResidency() {
  const twod::AssetId baseId{101, 102}, maskId{103, 104};
  const twod::EmissionAsset links{{105, 106}, baseId, maskId, {{1, 1}}};
  const std::array<twod::Bytes, 3> data{Cook(baseId), Cook(maskId, false, false),
                                        twod::EncodeEmissionAsset(links)};
  twod::GameplayContent content;
  twod::GameplayAssets assets(
      content, {{1, data[0].size(), "0"}, {1, data[1].size(), "1"}, {3, data[2].size(), "2"}},
      [&](const auto &file) { return data[unsigned(file.path[0] - '0')]; });
  auto api = Api(assets);
  uint64_t previousMask{};
  for (unsigned transition = 0; transition < 6; ++transition) {
    for (unsigned index = 0; index < 3; ++index) {
      uint64_t ticket{};
      assert(api.request(api.context, index, &ticket) == 0);
      assert(Wait(assets, api, ticket).phase == NEXORA_ASSET_READY);
      if (index == 2) {
        twod::Bytes copied(data[index].size());
        uint64_t size{};
        assert(api.copy_bytes(api.context, ticket, copied.data(), copied.size(), &size) == 0);
        const auto decoded = twod::DecodeEmissionAsset(copied);
        assert(decoded && decoded->maskAtlas == maskId);
      }
      assert(api.release_request(api.context, ticket) == 0);
    }
    const twod::AtlasResolver resolver = [&](auto id) { return content.ResolveAtlas(id); };
    twod::SpriteInstance instance{};
    instance.id = 1;
    instance.sprite.atlas = baseId;
    instance.sprite.region = 1;
    instance.matrix = runtime::ToMatrix(runtime::Transform{});
    instance.emission = twod::EmissionSource{maskId, 1, {1, 1, 1}, 4};
    auto frame = twod::ExtractSprites(std::span(&instance, 1), {{}, 10, 0, 200, 100}, resolver);
    assert(frame && frame->statistics.visible == 1 && frame->retainedAtlases.size() == 2);
    const auto texture = frame->lightingStyles[0].emissionTexture;
    assert(texture && texture != previousMask);
    previousMask = texture;
    assert(api.remove_asset(api.context, baseId.high, baseId.low) == 0);
    assert(api.remove_asset(api.context, maskId.high, maskId.low) == 0);
    assert(content.CollectRetiredTextures().empty() && Usage(api).retired_bytes > 0);
    assert(frame->Uploads().size() == 2); // A frozen old frame still owns its exact mask pixels.
    frame = {};
    assert(content.CollectRetiredTextures().size() == 2);
    const auto usage = Usage(api);
    assert(!usage.active_bytes && !usage.retired_bytes && !usage.staging_bytes && !usage.requests);
  }
}
twod::SpriteAsset Source(twod::AssetId id = {201, 1}, twod::AssetId atlas = {200, 1}) {
  twod::SpriteAsset source;
  source.id = id;
  source.atlas = atlas;
  source.region = 1;
  source.sourceWidth = source.sourceHeight = 4;
  source.trimX = source.trimY = 1;
  source.trimWidth = source.trimHeight = 2;
  source.pivotX = 2;
  source.pixelsPerUnit = 2;
  return source;
}
twod::Bytes CookSource(const twod::SpriteAsset &source, twod::AssetId id,
                       std::vector<twod::AssetId> dependencies,
                       std::string type = "sprite_source") {
  runtime::DerivedDataCache cache;
  const auto blob = runtime::AssetCooker{}.Cook(
      {id, std::move(type), std::move(dependencies), twod::EncodeSpriteAsset(source)}, "test", "",
      cache);
  assert(blob);
  return runtime::AssetCooker::Serialize(*blob);
}
twod::Bytes CookSource(const twod::SpriteAsset &source) {
  return CookSource(source, source.id, {source.atlas});
}
void ParallelBatch() {
  const auto source = Source();
  const twod::Clip clip{{202, 1}, {}, true, {{0, 0.25, "start", source.id}}};
  runtime::DerivedDataCache cache;
  const auto cooked = runtime::AssetCooker{}.Cook(
      {clip.id, "sprite_clip", {source.id}, twod::EncodeClip(clip)}, "test", "", cache);
  assert(cooked);
  const std::array data{runtime::AssetCooker::Serialize(*cooked), CookSource(source),
                        Cook(source.atlas), Cook({200, 2})};
  std::promise<void> atlasStarted, sourceStarted, release;
  auto gate = release.get_future().share();
  twod::GameplayContent content;
  twod::GameplayAssets assets(content,
                              {{2, data[0].size(), "0"},
                               {4, data[1].size(), "1"},
                               {1, data[2].size(), "2"},
                               {1, data[3].size(), "3"}},
                              [&](const auto &file) {
                                if (file.path == "2") {
                                  atlasStarted.set_value();
                                  gate.wait();
                                } else if (file.path == "1")
                                  sourceStarted.set_value();
                                return data[std::stoul(file.path)];
                              });
  auto api = Api(assets);
  std::uint64_t animation{}, sprite{}, atlas{}, later{};
  assert(api.request(api.context, 0, &animation) == 0);
  assert(api.request(api.context, 1, &sprite) == 0);
  assert(api.request(api.context, 2, &atlas) == 0);
  assets.Tick();
  assert(atlasStarted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
  assert(sourceStarted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
  assert(api.request(api.context, 3, &later) == 0);
  assets.Tick();
  NexoraAssetLoadStateV1 state{};
  state.struct_size = sizeof(state);
  assert(api.poll(api.context, animation, &state) == 0 && state.phase == NEXORA_ASSET_QUEUED);
  assert(api.poll(api.context, sprite, &state) == 0 && state.phase == NEXORA_ASSET_LOADING);
  assert(Usage(api).active_assets == 0);
  release.set_value();
  unsigned count = 0;
  for (auto ticket : {atlas, sprite, animation, later}) {
    assert(Wait(assets, api, ticket).phase == NEXORA_ASSET_READY);
    ++count;
    assert(Usage(api).active_assets == count);
    assert(api.release_request(api.context, ticket) == 0);
  }
  assert(content.ResolveClip(clip.id) && Usage(api).staging_bytes == 0);
  for (const auto id : {clip.id, source.id, source.atlas, twod::AssetId{200, 2}})
    assert(api.remove_asset(api.context, id.high, id.low) == 0);
  assert(content.CollectRetiredTextures(0).empty());
  const auto one = content.CollectRetiredTextures(1);
  assert(one.size() == 1 && Usage(api).retired_generations == 1);
  const auto two = content.CollectRetiredTextures(1);
  assert(two.size() == 1 && one != two && Usage(api).retired_generations == 0);
}

void IndexedDependencies() {
  const auto source = Source();
  const twod::Clip clip{{202, 1}, {}, true, {{0, 0.25, "start", source.id}}};
  runtime::DerivedDataCache cache;
  const auto cooked = runtime::AssetCooker{}.Cook(
      {clip.id, "sprite_clip", {source.id}, twod::EncodeClip(clip)}, "test", "", cache);
  assert(cooked);
  const std::array data{runtime::AssetCooker::Serialize(*cooked), CookSource(source),
                        Cook(source.atlas)};
  const std::vector<twod::GameplayAssetFile> files{
      {2, data[0].size(), "0"}, {4, data[1].size(), "1"}, {1, data[2].size(), "2"}};
  std::vector<twod::GameplayAssetMetadata> index{
      {clip.id, {source.id}}, {source.id, {source.atlas}}, {source.atlas, {}}};
  const auto limit = std::max({data[0].size(), data[1].size(), data[2].size()});
  const auto read = [&](const auto &f) { return data[std::stoul(f.path)]; };
  twod::GameplayContent content;
  twod::GameplayAssets assets(content, files, read, limit, index);
  auto api = Api(assets);
  std::uint64_t ticket{};
  assert(api.request(api.context, 0, &ticket) == 0 && Usage(api).staging_bytes == limit);
  const auto state = Wait(assets, api, ticket);
  assert(state.phase == NEXORA_ASSET_READY && state.high == clip.id.high &&
         state.low == clip.id.low);
  assert(content.ResolveAtlas(source.atlas) && content.ResolveSprite(source.id) &&
         content.ResolveClip(clip.id));
  assert(Usage(api).active_assets == 3 && Usage(api).staging_bytes == 0);
  assert(api.release_request(api.context, ticket) == 0);
  twod::GameplayContent other;
  twod::GameplayAssets small(other, files, read, limit - 1, index);
  auto bounded = Api(small);
  assert(bounded.request(bounded.context, 0, &ticket) == -2 && Usage(bounded).requests == 0);
  index[2].id = {9, 9};
  index[1].dependencies = {index[2].id};
  twod::GameplayAssets mismatch(other, files, read, limit, index);
  auto invalid = Api(mismatch);
  assert(invalid.request(invalid.context, 0, &ticket) == 0);
  const auto failed = Wait(mismatch, invalid, ticket);
  assert(failed.phase == NEXORA_ASSET_FAILED && failed.result == -1 && !failed.high && !failed.low);
  assert(!Usage(invalid).active_assets && !Usage(invalid).staging_bytes);
  index[1].dependencies = {clip.id};
  bool rejected = false;
  try {
    twod::GameplayAssets cycle(other, files, read, limit, index);
  } catch (const std::invalid_argument &) {
    rejected = true;
  }
  assert(rejected);
}
void ParallelCancellation() {
  std::promise<void> release;
  const auto gate = release.get_future().share();
  twod::GameplayContent content;
  twod::GameplayAssets assets(
      content, {{3, 4, "slow"}, {3, 4, "fast"}, {3, 4, "error"}},
      [gate](const auto &file) {
        if (file.path == "slow")
          gate.wait();
        if (file.path == "error")
          throw std::runtime_error("reader failure");
        return twod::Bytes(4);
      },
      8);
  auto api = Api(assets);
  std::uint64_t slow{}, fast{}, error{};
  assert(api.request(api.context, 0, &slow) == 0);
  assert(api.request(api.context, 1, &fast) == 0);
  assets.Tick();
  assert(api.release_request(api.context, slow) == 0);
  assert(Wait(assets, api, fast).phase == NEXORA_ASSET_READY);
  assert(Usage(api).staging_bytes == 8 && api.request(api.context, 2, &error) == -2);
  assert(api.release_request(api.context, fast) == 0);
  assert(api.request(api.context, 2, &error) == 0);
  const auto failed = Wait(assets, api, error);
  assert(failed.phase == NEXORA_ASSET_FAILED && failed.result == -3);
  assert(Usage(api).staging_bytes == 4);
  release.set_value();
  assets.Shutdown();
  assets.Shutdown();
  assert(api.request(api.context, 0, &slow) == -3);
}

void SpriteCatalog() {
  const auto source = Source();
  auto badRegion = source;
  badRegion.region = 2;
  auto badTrim = source;
  badTrim.trimWidth = 1;
  auto corrupt = CookSource(source);
  corrupt.back() ^= std::byte{1};
  std::vector<twod::Bytes> data{
      CookSource(source),
      Cook(source.atlas),
      corrupt,
      CookSource(source, {201, 2}, {source.atlas}), // Container/payload identity mismatch.
      CookSource(source, source.id, {}),
      CookSource(source, source.id, {{200, 2}}),
      CookSource(source, source.id, {source.atlas, source.atlas}),
      CookSource(source, source.id, {source.atlas}, "sprite_clip"),
      CookSource(badRegion),
      CookSource(badTrim),
      twod::EncodeSpriteAsset(source),
      CookSource(source)};
  std::vector<twod::GameplayAssetFile> files;
  for (unsigned i = 0; i < data.size(); ++i) {
    const auto kind = i == 1                 ? NEXORA_ASSET_CATALOG_ATLAS
                      : i == data.size() - 1 ? NEXORA_ASSET_CATALOG_OPAQUE
                                             : NEXORA_ASSET_CATALOG_SPRITE_SOURCE;
    files.push_back({static_cast<uint32_t>(kind), data[i].size(), std::to_string(i)});
  }
  twod::GameplayContent content;
  const auto thread = std::this_thread::get_id();
  twod::GameplayAssets assets(content, files, [&](const auto &file) {
    assert(std::this_thread::get_id() != thread);
    return data[std::stoul(file.path)];
  });
  auto api = Api(assets);
  const auto load = [&](std::uint32_t index, unsigned phase, int result) {
    NexoraAssetCatalogEntryV1 entry{};
    entry.struct_size = sizeof(entry);
    assert(api.describe_catalog(api.context, index, &entry) == 0 &&
           entry.kind == files[index].kind && entry.file_bytes == data[index].size());
    std::uint64_t ticket{};
    assert(api.request(api.context, index, &ticket) == 0);
    const auto state = Wait(assets, api, ticket);
    assert(state.phase == phase && state.result == result);
    if (phase == NEXORA_ASSET_FAILED)
      assert(state.high == 0 && state.low == 0 && !content.ResolveSprite(source.id));
    else if (index == 0)
      assert(state.high == source.id.high && state.low == source.id.low);
    if (index == data.size() - 1) {
      twod::Bytes bytes(data[index].size());
      std::uint64_t length{};
      assert(api.copy_bytes(api.context, ticket, bytes.data(), bytes.size(), &length) == 0 &&
             bytes == data[index] && length == bytes.size());
    } else {
      std::uint64_t length = 999;
      assert(api.copy_bytes(api.context, ticket, nullptr, 0, &length) == -3 && length == 999);
    }
    assert(api.release_request(api.context, ticket) == 0 && Usage(api).staging_bytes == 0);
  };
  load(0, NEXORA_ASSET_FAILED, -2); // No implicit Atlas load or partial source publication.
  assert(!content.Statistics().active_assets);
  load(1, NEXORA_ASSET_READY, 0);
  const auto atlas = content.ResolveAtlas(source.atlas);
  for (unsigned i = 2; i + 1 < data.size(); ++i) {
    load(i, NEXORA_ASSET_FAILED, -1);
    assert(content.ResolveAtlas(source.atlas)->atlas == atlas->atlas &&
           content.Statistics().active_assets == 1);
  }
  load(0, NEXORA_ASSET_READY, 0);
  const auto retained = content.ResolveSprite(source.id);
  assert(retained && *retained == source && content.Statistics().active_assets == 2);
  // A catalog cannot replace a preloaded/manual/previously loaded active UUID.
  std::uint64_t duplicate{};
  assert(api.request(api.context, 0, &duplicate) == 0);
  const auto failed = Wait(assets, api, duplicate);
  assert(failed.phase == NEXORA_ASSET_FAILED && failed.result == -2 && !failed.high &&
         !failed.low && content.ResolveSprite(source.id) == retained);
  assert(api.release_request(api.context, duplicate) == 0);
  // The catalog is bounded to 4096 entries; its ABI indices are uint32_t.
  load(static_cast<std::uint32_t>(data.size() - 1), NEXORA_ASSET_READY, 0);
  // Kind 3 stays opaque even for a cooked source.
  assert(api.remove_asset(api.context, source.atlas.high, source.atlas.low) == -3 &&
         content.ResolveSprite(source.id) == retained);
  assert(api.remove_asset(api.context, source.id.high, source.id.low) == 0);
  assert(api.remove_asset(api.context, source.atlas.high, source.atlas.low) == 0);
  assert(!content.ResolveSprite(source.id) && !content.ResolveAtlas(source.atlas) &&
         *retained == source && atlas->atlas->rgba[0] == std::byte{255} &&
         content.CollectRetiredTextures().empty());
}
void LiveBudget() {
  twod::GameplayContent content({2, 1000, 1000});
  NexoraGameplayContentApiV1 api{};
  api.struct_size = sizeof(api);
  assert(content.GetApi(&api) == 0);
  const auto blob = runtime::AssetCooker::Deserialize(Cook({4, 5}));
  assert(blob);
  auto atlas = twod::DecodeAtlas(blob->payload);
  assert(atlas);
  std::vector<std::shared_ptr<const twod::Atlas>> held;
  std::uint64_t high{}, low{}, last{};
  for (unsigned generation = 0; generation < 3; ++generation) {
    atlas->rgba[0] = std::byte(generation);
    const auto bytes = twod::EncodeAtlas(*atlas);
    assert(api.register_atlas(api.context, bytes.data(), bytes.size(), &high, &low) == 0);
    const auto resolved = content.ResolveAtlas({4, 5});
    assert(resolved && resolved->texture != last);
    last = resolved->texture;
    held.push_back(resolved->atlas);
  }
  atlas->rgba[0] = std::byte{99};
  const auto fourth = twod::EncodeAtlas(*atlas);
  high = 123;
  low = 456;
  assert(api.register_atlas(api.context, fourth.data(), fourth.size(), &high, &low) == -2 &&
         high == 123 && low == 456 && content.ResolveAtlas({4, 5})->texture == last);
  assert(content.Remove({4, 5}) == 0 && content.CollectRetiredTextures().empty());
  assert(api.register_atlas(api.context, fourth.data(), fourth.size(), &high, &low) == -2);
  held.clear();
  assert(content.CollectRetiredTextures().size() == 3);
  assert(api.register_atlas(api.context, fourth.data(), fourth.size(), &high, &low) == 0);
}

void Stress() {
  constexpr std::uint64_t MiB = 1024 * 1024;
  std::array<twod::Bytes, 5> data;
  std::vector<twod::GameplayAssetFile> files;
  for (unsigned i = 0; i < data.size(); ++i) {
    data[i] = Cook({88, i + 1}, true);
    files.push_back({1, data[i].size(), std::to_string(i)});
  }
  twod::GameplayContent content({256, 96 * MiB, 128 * MiB});
  twod::GameplayAssets assets(content, files,
                              [&](const auto &f) { return data[std::stoul(f.path)]; });
  auto api = Api(assets);
  std::array<std::uint64_t, 8> rss{};
  for (unsigned round = 0; round < 8; ++round) {
    for (unsigned i = 0; i < data.size(); ++i) {
      std::uint64_t ticket{};
      assert(api.request(api.context, i, &ticket) == 0);
      assert(Wait(assets, api, ticket).phase == NEXORA_ASSET_READY);
      assert(api.release_request(api.context, ticket) == 0);
    }
    const auto u = Usage(api);
    assert(u.active_assets == 5 && u.active_bytes > 80 * MiB && u.active_bytes < 81 * MiB);
    auto held = content.ResolveAtlas({88, 1});
    for (unsigned i = 0; i < data.size(); ++i)
      assert(api.remove_asset(api.context, 88, i + 1) == 0);
    assert(content.CollectRetiredTextures().size() == 4);
    assert(held && held->atlas->rgba.size() == 16 * MiB && Usage(api).retired_bytes > 16 * MiB);
    held = {};
    assert(content.CollectRetiredTextures().size() == 1);
    const auto empty = Usage(api);
    assert(empty.active_assets == 0 && empty.retired_generations == 0 && empty.active_bytes == 0 &&
           empty.retired_bytes == 0 && empty.staging_bytes == 0);
    assert(empty.peak_content_bytes < 81 * MiB);
    const auto resident = core::CurrentProcessResidentBytes();
    rss[round] = resident.value_or(0);
    std::cout << "SP-03 round=" << round << " active=" << empty.active_bytes
              << " retired=" << empty.retired_bytes << " staging=" << empty.staging_bytes
              << " rss_bytes=" << (resident ? std::to_string(*resident) : "unavailable") << '\n';
  }
  if (std::all_of(rss.begin(), rss.end(), [](auto value) { return value != 0; })) {
    const auto warm = *std::max_element(rss.begin(), rss.begin() + 4);
    const auto tail = *std::max_element(rss.begin() + 4, rss.end());
    assert(tail <= warm + 32 * MiB && "resident-set growth after warm-up exceeds 32 MiB");
  }
}
int RunTests(int argc, const std::filesystem::path &option, const std::filesystem::path &root) {
  if (argc == 3 && option == "--sprite-fixture") {
    std::filesystem::create_directories(root);
    const auto write = [&](const std::string &name, const twod::Bytes &bytes) {
      std::ofstream file(root / name, std::ios::binary);
      file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
      assert(file);
    };
    write("atlas.nxcook", Cook({200, 1}));
    write("deferred-atlas.nxcook", Cook({200, 2}));
    write("source.nx2sprite", twod::EncodeSpriteAsset(Source()));
    write("deferred-source.nx2sprite", twod::EncodeSpriteAsset(Source({201, 2}, {200, 2})));
    write("source.nxcook", CookSource(Source()));
    write("bad-id.nxcook", CookSource(Source(), {201, 9}, {{200, 1}}));
    write("bad-dependency.nxcook", CookSource(Source(), {201, 1}, {{200, 9}}));
    auto mismatch = Source();
    mismatch.trimWidth = 1;
    write("bad-region.nxcook", CookSource(mismatch));
    write("raw.bin", {std::byte{'S'}, std::byte{'P'}, std::byte{'3'}});
  } else if (argc == 3 && option == "--fixture") {
    std::filesystem::create_directories(root);
    const auto write = [&](const std::string &name, const twod::Bytes &bytes) {
      std::ofstream file(root / name, std::ios::binary);
      file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
      assert(file);
    };
    for (unsigned i = 0; i < 5; ++i) {
      write("atlas" + std::to_string(i) + ".nxcook", Cook({88, i + 1}, true));
      const twod::Clip clip{{89, i + 1}, {88, i + 1}, true, {{1, 0.1, "step"}, {1, 0.1, "step"}}};
      runtime::DerivedDataCache cache;
      const auto blob = runtime::AssetCooker{}.Cook(
          {clip.id, "sprite_clip", {clip.atlas}, twod::EncodeClip(clip)}, "test", "", cache);
      assert(blob);
      write("clip" + std::to_string(i) + ".nxcook", runtime::AssetCooker::Serialize(*blob));
    }
    write("raw.bin", {std::byte{'S'}, std::byte{'P'}, std::byte{'3'}});
  } else if (argc > 1)
    Stress();
  else {
    Portable();
    ParallelBatch();
    IndexedDependencies();
    ParallelCancellation();
    EmissionResidency();
    SpriteCatalog();
    LiveBudget();
  }
  return 0;
}
} // namespace
#if defined(_WIN32)
int wmain(int argc, wchar_t **argv) {
#else
int main(int argc, char **argv) {
#endif
  try {
    return RunTests(argc, argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{},
                    argc > 2 ? std::filesystem::path(argv[2]) : std::filesystem::path{});
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
