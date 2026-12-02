#include "Nexora/TwoD/Scene.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace nexora;
namespace {
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
void Run() {
  runtime::World world;
  const auto id = world.LoadScene("Mask scope");
  Check(world.Activate(id), "activate");
  const auto root = world.CreateEntity(id).id, inner = world.CreateEntity(id).id,
             receiver = world.CreateEntity(id).id;
  runtime::WorldCommandBuffer hierarchy;
  hierarchy.SetParent(inner, root, false);
  hierarchy.SetParent(receiver, inner, false);
  Check(hierarchy.Apply(world), "hierarchy");
  twod::Image image{1, 4, 4, twod::Bytes(64, std::byte{255})};
  auto atlas = std::make_shared<const twod::Atlas>(
      *twod::PackAtlas({1, 2}, std::span(&image, 1), 8, 8, false));
  auto source = std::make_shared<twod::SpriteAsset>();
  source->id = {3, 4};
  source->atlas = atlas->id;
  source->region = 1;
  source->sourceWidth = source->sourceHeight = source->trimWidth = source->trimHeight = 4;
  source->pivotX = source->pivotY = 2;
  source->pixelsPerUnit = 1;
  twod::SpriteScene scene(world, id);
  twod::Sprite sprite;
  sprite.source = source->id;
  Check(scene.Set(receiver, sprite), "receiver Sprite");
  twod::SpriteMaskSettings mask;
  mask.source = source->id;
  Check(scene.SetMask(root, mask) && scene.SetMask(inner, mask), "mask components");
  sprite.mask.interaction = twod::SpriteMaskInteraction::Inside;
  Check(scene.Set(receiver, sprite), "hierarchical receiver");
  const auto bytes = scene.Snapshot();
  runtime::World reopenedWorld;
  auto reopened = bytes ? twod::SpriteScene::Load(reopenedWorld, *bytes) : std::nullopt;
  Check(bytes && (*bytes)[4] == std::byte{7} && reopened && reopened->Snapshot() == bytes &&
            reopened->Masks().size() == 2,
        "mask schema7 roundtrip");
  unsigned atlasCalls{}, sourceCalls{};
  const twod::Camera camera{{}, 10, 0, 320, 240};
  const auto resolve = [&](auto) -> std::optional<twod::AtlasBinding> {
    ++atlasCalls;
    return twod::AtlasBinding{atlas, 1};
  };
  const auto sources = [&](auto) {
    ++sourceCalls;
    return source;
  };
  auto frame = scene.Extract(camera, resolve, sources);
  Check(frame && frame->batches.size() == 1 && frame->batches[0].spriteMask &&
            frame->batches[0].spriteMask->count == 2 && atlasCalls == 1 && sourceCalls == 1,
        "nested masks or shared asset snapshot");
  const auto before = frame->batches[0].spriteMask;
  frame->OffsetViewport(13, 17);
  const auto after = frame->batches[0].spriteMask;
  for (unsigned i = 0; i < 2; ++i)
    Check(std::abs((before->layers[i].u[0] * 160 + before->layers[i].u[1] * 120 +
                    before->layers[i].u[2]) -
                   (after->layers[i].u[0] * 173 + after->layers[i].u[1] * 137 +
                    after->layers[i].u[2])) < 1e-6,
          "viewport offset changed mask coverage");
  Check(scene.Extract(camera, resolve, {}) == std::nullopt,
        "missing mask source silently unmasked receiver");
  sprite.mask.root = root;
  Check(scene.Set(receiver, sprite) && !scene.RemoveMask(root), "explicit root lifetime");
  scene.ForgetEntity(root);
  Check(scene.Find(receiver)->mask.root == 0 && scene.Masks().size() == 1,
        "destroyed root left dangling receiver");
  scene.ForgetEntity(inner);
  auto empty = scene.Extract(camera, resolve, sources);
  Check(empty && empty->batches[0].spriteMask->count == 0 &&
            empty->batches[0].spriteMask->interaction == 1,
        "inside without active masks must have zero coverage");
  twod::SpriteInstance input{1, sprite, runtime::ToMatrix({})};
  input.sprite.mask = {};
  std::array<twod::SpriteMaskInstance, 2> invalid{{{10, 11, mask}, {11, 10, mask}}};
  const twod::SpriteMaskMember member{1, 10, twod::SpriteMaskInteraction::Inside};
  atlasCalls = sourceCalls = 0;
  Check(!twod::ExtractSprites(std::span(&input, 1), camera, resolve, sources, {}, {},
                              {invalid, std::span(&member, 1)}) &&
            !atlasCalls && !sourceCalls,
        "cyclic masks reached asset callbacks");
  invalid[0].parent = 0;
  invalid[1].parent = 10;
  const auto frozen = twod::ExtractSprites(std::span(&input, 1), camera, resolve,
                                           [&](auto) {
                                             invalid[0].matrix[12] = 100;
                                             invalid[0].settings.opacity = 0;
                                             return source;
                                           },
                                           {}, {}, {invalid, std::span(&member, 1)});
  Check(frozen && frozen->batches[0].spriteMask->layers[0].parameters[1] == 1 &&
            std::abs(frozen->batches[0].spriteMask->layers[0].u[2]) < 1,
        "asset callback mutated frozen mask scope");
}
} // namespace
int main() {
  try {
    Run();
    std::cout
        << "PASS Sprite-mask hierarchy, persistence, lifetime, assets and frozen frame metadata\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
