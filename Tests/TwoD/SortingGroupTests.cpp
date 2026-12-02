#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace {
using namespace nexora;
using namespace twod;
void Check(bool value, const char *reason) {
  if (!value)
    throw std::runtime_error(reason);
}
SpriteInstance Instance(std::uint64_t id, int order = 0, double y = 0) {
  SpriteInstance result{id, {}, runtime::ToMatrix({})};
  result.sprite.atlas = {1, 1};
  result.sprite.region = 1;
  result.sprite.order = order;
  result.sprite.color = {float(id) / 255, 0, 0, 1};
  result.sprite.sortY = true;
  result.matrix[13] = y;
  return result;
}
Camera camera{{}, 20, 0, 200, 200};
std::shared_ptr<const Atlas> AtlasFixture(AssetId id) {
  Image image{1, 2, 2, Bytes(16, std::byte{255})};
  return std::make_shared<const Atlas>(*PackAtlas(id, std::span(&image, 1), 8, 8));
}
const auto atlas = AtlasFixture({1, 1}), other = AtlasFixture({2, 2});
AtlasResolver resolve = [](AssetId id) -> std::optional<AtlasBinding> {
  if (id == atlas->id)
    return AtlasBinding{atlas, 1};
  if (id == other->id)
    return AtlasBinding{other, 2};
  return {};
};
std::vector<unsigned> Trace(const SpriteFrame &frame) {
  std::vector<unsigned> trace;
  for (std::size_t i = 0; i < frame.vertices.size(); i += 4)
    trace.push_back(frame.vertices[i].color & 255);
  return trace;
}
void Ordering() {
  // Ungrouped keys would interleave these parts as 1,3,4,2.
  std::vector<SpriteInstance> sprites{Instance(1, -50), Instance(2, 50), Instance(3), Instance(4)};
  sprites[1].sprite.atlas = other->id;
  std::vector<SortingGroup> groups{{10, 0, 0, -1}, {11, 10, 0, -100}};
  std::vector<SortingGroupMember> members{{1, 11}, {2, 10}};
  const auto legacy = ExtractSprites(sprites, camera, resolve);
  Check(legacy && Trace(*legacy) == std::vector<unsigned>{1, 3, 4, 2}, "legacy order");
  auto frame = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{1, 2, 3, 4}, "atomic nested group");
  Check(frame->batches.size() == 3 && frame->batches[0].textureId == 1 &&
            frame->batches[1].textureId == 2 && frame->batches[2].textureId == 1,
        "cross-Atlas transparent order");
  const auto uploads = frame->Uploads();
  const auto packet = Nexora::Presentation::PrepareSpriteDraws(
      {frame->vertices, std::as_bytes(std::span(frame->indices)), frame->batches, uploads, true},
      {}, camera.width, camera.height, true);
  Check(packet && packet->spriteInstances.size() == 4, "compact GPU instancing");
  for (unsigned i = 0; i < 4; ++i)
    Check((packet->spriteInstances[i].color & 255) == i + 1, "GPU packet changed grouped order");
  // Groups compare with external Sprites by the group's world-Y anchor, never a part's Y.
  groups[0].order = 0;
  groups[0].sortY = true;
  groups[0].worldY = -1;
  frame = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{3, 4, 1, 2}, "group Y anchor");
  groups[0].worldY = 1;
  frame = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{1, 2, 3, 4}, "group Y crossing");
  // All IDs and nested local tie breaks are independent of caller iteration order.
  std::mt19937 random(42);
  for (unsigned i = 0; i < 128; ++i) {
    std::shuffle(sprites.begin(), sprites.end(), random);
    std::shuffle(groups.begin(), groups.end(), random);
    std::shuffle(members.begin(), members.end(), random);
    frame = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
    Check(frame && Trace(*frame) == std::vector<unsigned>{1, 2, 3, 4}, "permutation order");
    const auto plain = ExtractSprites(sprites, camera, resolve, {}, {});
    Check(plain && Trace(*plain) == Trace(*legacy), "empty groups changed legacy order");
  }
  // Equal group/Sprite IDs are legal in separate namespaces; group wins the exact tie.
  sprites = {Instance(1), Instance(2)};
  groups = {{1}};
  members = {{2, 1}};
  frame = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{2, 1}, "namespace tie");
}
void Rejections() {
  const std::array sprites{Instance(1), Instance(2)};
  unsigned callbacks{};
  AtlasResolver probe = [&](auto id) {
    ++callbacks;
    return resolve(id);
  };
  const auto reject = [&](std::vector<SortingGroup> groups,
                          std::vector<SortingGroupMember> members = {}) {
    callbacks = 0;
    Check(!ExtractSprites(sprites, camera, probe, {}, {groups, members}) && !callbacks,
          "invalid graph reached resolver");
  };
  reject({{0}});
  reject({{1}, {1}});
  reject({{1, 2}});
  reject({{1, 1}});
  reject({{1, 2}, {2, 1}});
  reject({{1, 2}, {2, 3}, {3, 1}});
  reject({{1, 0, 0, 0, std::numeric_limits<double>::quiet_NaN()}});
  reject({{1, 0, 0, 0, std::numeric_limits<double>::infinity()}});
  reject({{1, 0, 0, 0, 1e13}});
  reject({}, {{1, 1}});
  reject({{1}}, {{0, 1}});
  reject({{1}}, {{3, 1}});
  reject({{1}}, {{1, 0}});
  reject({{1}}, {{1, 1}, {1, 1}});
  std::vector<SortingGroup> deep;
  for (unsigned i = 1; i <= 32; ++i)
    deep.push_back({i, i - 1});
  auto frame = ExtractSprites(sprites, camera, probe, {}, {deep, {}});
  Check(bool(frame), "32 levels rejected");
  deep.push_back({33, 32});
  reject(deep);
  std::vector<SortingGroup> wide;
  for (unsigned i = 1; i <= 4096; ++i)
    wide.push_back({i});
  Check(bool(ExtractSprites(sprites, camera, probe, {}, {wide, {}})), "4096 groups rejected");
  wide.push_back({4097});
  reject(wide);
  auto hidden = sprites;
  hidden[0].sprite.visible = false;
  const std::array groups{SortingGroup{1}};
  const std::array duplicate{SortingGroupMember{1, 1}, SortingGroupMember{1, 1}};
  callbacks = 0;
  Check(!ExtractSprites(hidden, camera, probe, {}, {groups, duplicate}) && !callbacks,
        "hidden duplicate membership admitted");
}
void SnapshotAndSources() {
  std::vector<SpriteInstance> sprites{Instance(1, 100), Instance(2)};
  std::vector<SortingGroup> groups{{10, 0, 0, -1}};
  std::vector<SortingGroupMember> members{{1, 10}};
  sprites[0].sprite.source = AssetId{3, 3};
  auto source = std::make_shared<const SpriteAsset>(
      SpriteAsset{{3, 3}, atlas->id, 1, 2, 2, 0, 0, 2, 2, 1, 1, 2, {}});
  const auto frame = ExtractSprites(sprites, camera, resolve,
                                    [&](auto) {
                                      groups.clear();
                                      members.clear();
                                      sprites[0].sprite.order = -100;
                                      sprites[1].sprite.visible = false;
                                      return source;
                                    },
                                    {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{1, 2}, "resolver changed captured order");
  Check(frame->retainedAtlases.size() == 1, "Atlas ownership");
  groups = {{10}};
  members = {{1, 10}};
  auto missing = ExtractSprites(sprites, camera, resolve, {}, {groups, members});
  Check(missing && missing->statistics.unavailable == 1 && missing->statistics.visible == 0,
        "missing source not counted");
  sprites[0].sprite.visible = false;
  unsigned lookups{};
  missing = ExtractSprites(sprites, camera, resolve,
                           [&](auto) {
                             ++lookups;
                             return source;
                           },
                           {groups, members});
  Check(missing && !lookups && missing->vertices.empty(), "hidden source resolved");
  Check(Trace(*frame) == std::vector<unsigned>{1, 2}, "retained frame mutated");
}
void SceneAndVisibility() {
  runtime::World world;
  const auto sceneId = world.LoadScene("grouped extraction");
  SpriteScene scene(world, sceneId);
  const auto a = world.CreateEntity(sceneId).id, b = world.CreateEntity(sceneId).id;
  auto first = Instance(1, 100).sprite, second = Instance(2).sprite;
  Check(scene.Set(a, first) && scene.Set(b, second), "scene Sprites");
  const auto before = scene.Snapshot();
  const std::array groups{SortingGroup{7, 0, 0, -1}};
  const std::array members{SortingGroupMember{a, 7}};
  auto frame = scene.Extract(camera, resolve, {}, {groups, members});
  Check(frame && Trace(*frame) == std::vector<unsigned>{1, 2}, "scene extraction grouping");
  Check(before == scene.Snapshot(), "frame-local groups changed scene bytes");
  first.visible = false;
  Check(scene.Set(a, first), "hide group member");
  frame = scene.Extract(camera, resolve, {}, {groups, members});
  Check(frame && frame->statistics.input == 2 && Trace(*frame) == std::vector<unsigned>{2},
        "hidden group member");
  first.visible = true;
  Check(scene.Set(a, first), "show group member");
  runtime::WorldCommandBuffer commands;
  commands.SetTransform(a, {1000, 1000, 0});
  Check(commands.Apply(world), "offscreen group member");
  frame = scene.Extract(camera, resolve, {}, {groups, members});
  Check(frame && frame->statistics.culled == 1 && Trace(*frame) == std::vector<unsigned>{2},
        "per-member culling");
  auto instances = std::vector<SpriteInstance>(100001, Instance(1));
  unsigned callbacks{};
  Check(!ExtractSprites(instances, camera,
                        [&](auto id) {
                          ++callbacks;
                          return resolve(id);
                        },
                        {}, {groups, {}}) &&
            !callbacks,
        "instance budget before resolver");
}
} // namespace
int main() {
  try {
    Ordering();
    Rejections();
    SnapshotAndSources();
    SceneAndVisibility();
    std::cout << "SortingGroup ordering, graph validation and ownership passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
