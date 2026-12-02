#include "Nexora/TwoD/Scene.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace nexora;
using namespace twod;
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b) { Check(std::abs(a - b) < 1e-5, "independent patch geometry"); }
SpriteAsset Source() { return {{2, 2}, {1, 1}, 7, 8, 8, 0, 0, 8, 8, 2, 3, 2, {2, 2, 2, 2}}; }
std::shared_ptr<const Atlas> Texture(bool nearest = true, unsigned width = 16) {
  Image image{7, 8, 8, Bytes(256, std::byte{255})};
  return std::make_shared<const Atlas>(
      *PackAtlas({1, 1}, std::span(&image, 1), width, 16, nearest));
}
SpriteInstance Instance(std::uint64_t id = 1) {
  SpriteInstance result{id, {}, runtime::ToMatrix({})};
  result.sprite.source = Source().id;
  return result;
}
void Geometry() {
  auto source = Source();
  SpriteDraw draw{1, SpriteDrawMode::Sliced, {8, 7}};
  const auto sliced = BuildSpritePatches(source, draw);
  Check(sliced && sliced->size() == 9, "nine patches");
  Near((*sliced)[0].quad.minimum.x, -2);
  Near((*sliced)[0].quad.minimum.y, -2.625);
  Near((*sliced)[0].quad.maximum.x, -1);
  Near((*sliced)[0].quad.maximum.y, -1.625);
  Near((*sliced)[4].quad.minimum.x, -1);
  Near((*sliced)[4].quad.maximum.x, 5);
  Near((*sliced)[4].quad.minimum.y, -1.625);
  Near((*sliced)[4].quad.maximum.y, 3.375);
  Near((*sliced)[4].uvMinimum.x, 0.25);
  Near((*sliced)[4].uvMinimum.y, 0.25);
  Near((*sliced)[4].uvMaximum.x, 0.75);
  Near((*sliced)[4].uvMaximum.y, 0.75);
  const auto flipped = BuildSpritePatches(source, draw, true, true);
  Check(flipped && flipped->size() == 9, "flipped patches");
  Near((*flipped)[0].quad.minimum.x, 1);
  Near((*flipped)[0].quad.maximum.x, 2);
  Near((*flipped)[0].quad.minimum.y, 1.625);
  Near((*flipped)[0].quad.maximum.y, 2.625);
  draw.size = {1, 1};
  const auto small = BuildSpritePatches(source, draw);
  Check(small && small->size() == 4, "proportional border shrink");
  double area{};
  for (const auto &patch : *small)
    area += (patch.quad.maximum.x - patch.quad.minimum.x) *
            (patch.quad.maximum.y - patch.quad.minimum.y);
  Near(area, 1);
  draw = {1, SpriteDrawMode::Tiled, {8, 7}};
  const auto tiled = BuildSpritePatches(source, draw);
  Check(tiled && tiled->size() == 25, "center and edge tiles");
  // Bottom-to-top: border, two full center tiles, one half tile, top border.
  Near((*tiled)[16].quad.maximum.y - (*tiled)[16].quad.minimum.y, 1);
  Near((*tiled)[16].uvMinimum.y, 0.5);
  Near((*tiled)[16].uvMaximum.y, 0.75);
  source.border = {};
  source.pivotX = source.pivotY = 0;
  const auto cropped = BuildSpritePatches(source, {1, SpriteDrawMode::Tiled, {2.5, 1.5}});
  Check(cropped && cropped->size() == 1, "partial whole-image tile");
  Near(cropped->front().uvMaximum.x, 0.625);
  Near(cropped->front().uvMinimum.y, 0.625);
  source.pixelsPerUnit = .3F;
  const auto fractional = BuildSpritePatches(source, {1, SpriteDrawMode::Tiled, {100, 100}});
  Check(fractional && fractional->size() == 16, "fractional PPU tiling");
  for (unsigned row = 0; row < 4; ++row)
    for (unsigned column = 1; column < 4; ++column)
      Check((*fractional)[row * 4 + column - 1].quad.maximum.x ==
                (*fractional)[row * 4 + column].quad.minimum.x,
            "tile edges must be watertight after float32 quantization");
  source.pixelsPerUnit = 8;
  Check(BuildSpritePatches(source, {1, SpriteDrawMode::Tiled, {64, 64}})->size() == 4096,
        "exact patch budget");
  Check(!BuildSpritePatches(source, {1, SpriteDrawMode::Tiled, {65, 64}}), "patch budget");
  Check(!BuildSpritePatches(source, draw, false, false, 0), "zero caller budget");
  Check(!BuildSpritePatches(source, draw, false, false, 4097), "oversized caller budget");
  source = Source();
  source.border = {4, 4, 4, 4};
  Check(!BuildSpritePatches(source, draw), "cannot stretch a missing center");
  Check(bool(BuildSpritePatches(source, {1, SpriteDrawMode::Sliced, {.1F, .1F}})),
        "fully bordered fractional shrink");
  source = Source();
  source.border = {};
  source.trimWidth = 4;
  Check(ValidateSpriteAsset(source) && !BuildSpritePatches(source, draw), "trimmed resize");
  for (float bad : {0.0F, -1.0F, std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::quiet_NaN(), 1000001.0F}) {
    auto invalid = draw;
    invalid.size.x = bad;
    Check(!ValidateSpriteDraw(invalid) && !BuildSpritePatches(Source(), invalid), "invalid size");
  }
}
void Extraction() {
  auto source = std::make_shared<const SpriteAsset>(Source());
  auto texture = Texture();
  std::vector<SpriteInstance> instances{Instance()};
  std::vector<SpriteDraw> draws{{1, SpriteDrawMode::Sliced, {8, 7}}};
  Camera camera{{}, 20, 0, 200, 200};
  unsigned atlasCalls{}, sourceCalls{};
  std::uint64_t textureGeneration = 1;
  const auto atlas = [&](AssetId) -> std::optional<AtlasBinding> {
    ++atlasCalls;
    return AtlasBinding{texture, textureGeneration};
  };
  const auto sources = [&](AssetId) {
    ++sourceCalls;
    return source;
  };
  const auto plain = ExtractSprites(instances, camera, atlas, sources);
  const auto frame = ExtractSprites(instances, camera, atlas, sources, {}, draws);
  Check(plain && frame && plain->vertices.size() == 4 && frame->vertices.size() == 36 &&
            frame->statistics.visible == 1 && frame->batches.size() == 1,
        "sliced compact extraction");
  Near(frame->vertices[0].position[0], 80);
  Near(frame->vertices[0].position[1], 126.25);
  Near(frame->vertices[0].uv[0], 1.0 / 16);
  const auto uploads = frame->Uploads();
  const auto gpu = Nexora::Presentation::PrepareSpriteDraws(
      {frame->vertices, std::as_bytes(std::span(frame->indices)), frame->batches, uploads, true},
      {}, camera.width, camera.height, true);
  Check(gpu && gpu->spriteInstances.size() == 9, "real compact GPU patch instances");
  instances[0].matrix[12] = 14;
  const auto culledSimple = ExtractSprites(instances, camera, atlas, sources);
  const std::array largeDraw{SpriteDraw{1, SpriteDrawMode::Sliced, {20, 7}}};
  const auto resizedVisible = ExtractSprites(instances, camera, atlas, sources, {}, largeDraw);
  Check(culledSimple && culledSimple->statistics.culled == 1 && resizedVisible &&
            resizedVisible->statistics.visible == 1 && resizedVisible->vertices.size() == 12,
        "resized bounds and per-patch culling");
  Near(resizedVisible->vertices[0].position[0], 190);
  instances = {Instance()};
  texture = Texture(true, 32);
  ++textureGeneration;
  const auto repacked = ExtractSprites(instances, camera, atlas, sources, {}, draws);
  Check(repacked && repacked->vertices.size() == 36, "repacked extraction");
  Near(repacked->vertices[0].uv[0], 1.0 / 32);
  Near(repacked->vertices[0].position[0], frame->vertices[0].position[0]);
  Check(frame->retainedAtlases[0].atlas->width == 16, "retained Atlas generation");
  instances = {Instance(1), Instance(2)};
  instances[0].sprite.order = 100;
  instances[0].sprite.color = {1, 0, 0, 1};
  instances[1].sprite.color = {0, 0, 1, 1};
  const std::array groups{SortingGroup{10, 0, 0, -1}};
  const std::array members{SortingGroupMember{1, 10}};
  const auto grouped = ExtractSprites(instances, camera, atlas, sources, {groups, members}, draws);
  Check(grouped && grouped->vertices.size() == 40 && grouped->statistics.visible == 2,
        "grouped sliced extraction");
  for (unsigned i = 0; i < 36; ++i)
    Check((grouped->vertices[i].color & 0xFFFFFF) == 255, "patches escaped group order");
  Check((grouped->vertices[36].color & 0xFFFFFF) == 0xFF0000, "external Sprite order");
  instances = {Instance()};
  auto mask = std::make_shared<Atlas>(*Texture(false));
  mask->id = {3, 3};
  instances[0].emission = EmissionSource{mask->id, 7, {1, 1, 1}, 2};
  const auto emission = ExtractSprites(
      instances, camera,
      [&](auto id) -> std::optional<AtlasBinding> {
        return id == mask->id ? AtlasBinding{mask, 10} : AtlasBinding{texture, textureGeneration};
      },
      sources, {}, draws);
  Check(emission && emission->retainedAtlases.size() == 2 &&
            emission->lightingStyles[0].emissionTexture == 10,
        "patch emission ownership");
  const auto &style = emission->lightingStyles[0];
  Near(emission->vertices[16].uv[0] * style.emissionUv[0] + style.emissionUv[2], 3.0 / 16);
  instances = {Instance()};
  auto captured = ExtractSprites(
      instances, camera, atlas,
      [&](auto) {
        draws.clear();
        instances[0].matrix[12] = 10000;
        return source;
      },
      {}, draws);
  Check(captured && captured->statistics.visible == 1 && captured->vertices.size() == 36,
        "draw settings and matrix snapshot");
  instances = {Instance()};
  draws = {{1, SpriteDrawMode::Tiled, {8, 7}}};
  Check(ExtractSprites(instances, camera, atlas, sources, {}, draws)->vertices.size() == 100,
        "tiled extraction");
  texture = Texture(false);
  ++textureGeneration;
  const auto filtered = ExtractSprites(instances, camera, atlas, sources, {}, draws);
  Check(filtered && filtered->vertices.size() == 100 && filtered->batches.size() > 1,
        "filtered tiled extraction");
  for (const auto &command : filtered->batches) {
    const auto &bounds = command.sampleBounds;
    Check(bounds[0] <= bounds[2] && bounds[1] <= bounds[3], "filtered sample bounds");
  }
  const auto cropped = BuildSpritePatches(*source, {1, SpriteDrawMode::Tiled, {8, 7}});
  Check(cropped && cropped->at(16).sampleMinimum.y < cropped->at(16).uvMinimum.y,
        "partial tile clamp cropped the source sample rectangle");
  draws[0].mode = SpriteDrawMode::Sliced;
  Check(bool(ExtractSprites(instances, camera, atlas, sources, {}, draws)),
        "linear sliced sampling");
  const auto reject = [&](std::vector<SpriteDraw> invalid) {
    atlasCalls = sourceCalls = 0;
    Check(!ExtractSprites(instances, camera, atlas, sources, {}, invalid) && !atlasCalls &&
              !sourceCalls,
          "invalid override reached asset callbacks");
  };
  reject({{2}});
  reject({{0}});
  reject({{1, SpriteDrawMode(3)}});
  reject({{1}, {1}});
  instances.push_back(Instance(2));
  reject({{1}, {1}});
  instances.pop_back();
  instances[0].sprite.visible = false;
  reject({{2}});
  instances[0].sprite.source.reset();
  instances[0].sprite.atlas = texture->id;
  instances[0].sprite.region = 7;
  reject({{1}});
  auto budgetSource = Source();
  budgetSource.border = {};
  budgetSource.pixelsPerUnit = 8;
  source = std::make_shared<const SpriteAsset>(budgetSource);
  texture = Texture();
  ++textureGeneration;
  instances.clear();
  draws.clear();
  for (unsigned i = 1; i <= 25; ++i) {
    instances.push_back(Instance(i));
    draws.push_back({i, SpriteDrawMode::Tiled, {64, 64}});
  }
  Check(!ExtractSprites(instances, camera, atlas, sources, {}, draws), "frame expansion budget");
}
} // namespace
int main() {
  try {
    Geometry();
    Extraction();
    std::cout << "Sprite sliced/tiled geometry, extraction and budgets passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
