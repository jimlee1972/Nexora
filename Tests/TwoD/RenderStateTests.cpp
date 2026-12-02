#include "Nexora/TwoD/Scene.h"
#include <iostream>
#include <stdexcept>

namespace {
using namespace nexora;
using namespace twod;
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::uint32_t Color(const SpriteFrame &frame, std::size_t quad) {
  return frame.vertices.at(quad * 4).color;
}
void Run() {
  runtime::World world;
  const auto id = world.LoadScene("Persisted render settings");
  const auto anchor = world.CreateEntity(id).id;
  const auto nested = world.CreateEntity(id).id;
  const auto a = world.CreateEntity(id).id, b = world.CreateEntity(id).id;
  const auto outside = world.CreateEntity(id).id;
  runtime::WorldCommandBuffer hierarchy;
  hierarchy.SetParent(nested, anchor, false);
  hierarchy.SetParent(a, nested, false);
  hierarchy.SetParent(b, anchor, false);
  Check(hierarchy.Apply(world), "hierarchy");
  const Image image{1, 4, 4, Bytes(64, std::byte{255})};
  auto atlas = std::make_shared<const Atlas>(*PackAtlas({1, 1}, std::span(&image, 1), 8, 8, true));
  const AtlasResolver resolve = [&](AssetId asset) -> std::optional<AtlasBinding> {
    return asset == atlas->id ? std::optional{AtlasBinding{atlas, 1}} : std::nullopt;
  };
  SpriteScene scene(world, id);
  Sprite sprite;
  sprite.atlas = atlas->id;
  sprite.region = 1;
  sprite.order = 100;
  sprite.color = {1, 0, 0, 1};
  Check(scene.Set(a, sprite), "part a");
  sprite.order = -100;
  sprite.color = {0, 1, 0, 1};
  Check(scene.Set(b, sprite), "part b");
  sprite.order = 10;
  sprite.color = {0, 0, 1, 1};
  Check(scene.Set(outside, sprite), "outside Sprite");
  const auto legacy = scene.Snapshot();
  Check(legacy && (*legacy)[4] == std::byte{2}, "legacy scene bytes");
  Check(scene.SetSortingGroup(anchor, {0, 0, false}) &&
            scene.SetSortingGroup(nested, {0, 1, false}),
        "persisted group components");
  const Camera camera{{}, 20, 0, 320, 240};
  const auto frame = scene.Extract(camera, resolve);
  Check(frame && Color(*frame, 0) == 0xFF00FF00 && Color(*frame, 1) == 0xFF0000FF &&
            Color(*frame, 2) == 0xFFFF0000,
        "automatic nested membership escaped its anchor order");
  const auto sorting = scene.CollectSorting(world);
  Check(sorting && sorting->groups.size() == 2 && sorting->groups[1].parent == anchor &&
            sorting->members.size() == 2,
        "resolved hierarchy group ownership");
  const auto saved = scene.Snapshot();
  Check(saved && (*saved)[4] == std::byte{4}, "render state schema");
  runtime::World loaded;
  auto restored = SpriteScene::Load(loaded, *saved);
  Check(restored && restored->Snapshot() == saved && restored->FindSortingGroup(nested)->order == 1,
        "group scene roundtrip");
  auto corrupt = *saved;
  corrupt.pop_back();
  Check(!scene.Restore(corrupt) && scene.Snapshot() == saved,
        "invalid render scene changed live World/metadata");
  Check(scene.RemoveSortingGroup(nested) && scene.RemoveSortingGroup(anchor) &&
            scene.Snapshot() == legacy,
        "unused extensions changed legacy bytes");
  SpriteAsset source;
  source.id = {2, 2};
  source.atlas = atlas->id;
  source.region = 1;
  source.sourceWidth = source.sourceHeight = source.trimWidth = source.trimHeight = 4;
  source.pixelsPerUnit = 1;
  source.border = {1, 1, 1, 1};
  auto value = *scene.Find(a);
  value.source = source.id;
  value.render.mode = SpriteDrawMode::Sliced;
  value.render.size = {8, 7};
  Check(scene.Set(a, value), "stored sliced Sprite");
  const SpriteAssetResolver sources = [&](AssetId asset) {
    return asset == source.id ? std::make_shared<const SpriteAsset>(source) : nullptr;
  };
  const auto sliced = scene.Extract(camera, resolve, sources);
  Check(sliced && sliced->statistics.visible == 3 && sliced->vertices.size() == 11 * 4,
        "stored sliced draw mode was not applied");
  const auto source_saved = scene.Snapshot();
  runtime::World source_world;
  const auto source_loaded = SpriteScene::Load(source_world, *source_saved);
  Check(source_loaded && source_loaded->Find(a)->render == value.render &&
            source_loaded->Snapshot() == source_saved,
        "Sprite draw settings roundtrip");
  value.render.sortingGroup = anchor;
  Check(scene.SetSortingGroup(anchor, {}) && scene.Set(a, value) &&
            !scene.RemoveSortingGroup(anchor),
        "explicit group reference was orphaned");
  scene.ForgetEntity(anchor);
  Check(scene.Find(a)->render.sortingGroup == 0 && !scene.FindSortingGroup(anchor),
        "retired group anchor retained explicit references");
#if defined(NEXORA_HAS_PHYSICS_2D)
  physics2d::BodyDef body;
  body.fixtures[0].kind = physics2d::ShapeKind::Circle;
  body.fixtures[0].radius = 2;
  Check(scene.SetBody(outside, body), "scene rigid-body component");
  const auto physical = scene.Snapshot();
  Check(physical && (*physical)[4] == std::byte{5}, "rigid-body scene schema");
  runtime::World physicalWorld;
  const auto physicalScene = SpriteScene::Load(physicalWorld, *physical);
  Check(physicalScene && physicalScene->FindBody(outside) &&
            physics2d::EncodeBody(*physicalScene->FindBody(outside)) ==
                physics2d::EncodeBody(body) &&
            physicalScene->Snapshot() == physical,
        "rigid-body scene persistence");
#endif
}
} // namespace
int main() {
  try {
    Run();
    std::cout << "PASS stored Sprite rendering, group hierarchy and scene rollback\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
