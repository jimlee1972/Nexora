#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <cmath>

namespace nexora::twod {
namespace {
struct Segment {
  double minimum, maximum, uvMinimum, uvMaximum, sampleMinimum, sampleMaximum;
};
std::optional<std::vector<Segment>> Axis(double pixels, double low, double high, double target,
                                         double ppu, bool tiled, std::size_t limit) {
  const double fixed = (low + high) / ppu;
  const double shrink = fixed > target ? target / fixed : 1;
  const double near = std::min(target, low / ppu * shrink);
  const double far = fixed >= target ? near : target - high / ppu;
  std::vector<Segment> segments;
  const auto append = [&](double a, double b, double u, double v) {
    // Quantization can collapse a subpixel remainder; it has no drawable float32 area.
    if (float(a) < float(b) && u < v)
      segments.push_back({a, b, u / pixels, v / pixels, u / pixels, v / pixels});
  };
  append(0, near, 0, low);
  if (near < far) {
    const double center = pixels - low - high;
    if (center <= 0)
      return {};
    if (!tiled)
      append(near, far, low, pixels - high);
    else {
      const double step = center / ppu, count = std::ceil((far - near) / step);
      if (!std::isfinite(count) || count > double(limit))
        return {};
      for (std::size_t i = 0; i < std::size_t(count); ++i) {
        const double begin = near + double(i) * step;
        const double end = std::min(far, near + double(i + 1) * step);
        const auto before = segments.size();
        append(begin, end, low, std::min(pixels - high, low + (end - begin) * ppu));
        if (segments.size() != before) {
          segments.back().sampleMinimum = low / pixels;
          segments.back().sampleMaximum = (pixels - high) / pixels;
        }
      }
    }
  }
  append(far, target, pixels - high, pixels);
  if (segments.empty() || segments.size() > limit)
    return {};
  return segments;
}
} // namespace
bool ValidateSpriteDraw(const SpriteDraw &draw) noexcept {
  return draw.instance &&
         (draw.mode == SpriteDrawMode::Sliced || draw.mode == SpriteDrawMode::Tiled) &&
         std::isfinite(draw.size.x) && std::isfinite(draw.size.y) && draw.size.x > 0 &&
         draw.size.y > 0 && draw.size.x <= 1000000 && draw.size.y <= 1000000;
}
std::optional<std::vector<SpritePatch>> BuildSpritePatches(const SpriteAsset &source,
                                                           const SpriteDraw &draw, bool flipX,
                                                           bool flipY, std::size_t maximumQuads) {
  if (!ValidateSpriteAsset(source) || !ValidateSpriteDraw(draw) || !maximumQuads ||
      maximumQuads > 4096 || source.trimX || source.trimY ||
      source.trimWidth != source.sourceWidth || source.trimHeight != source.sourceHeight)
    return {};
  const bool tiled = draw.mode == SpriteDrawMode::Tiled;
  auto x = Axis(source.sourceWidth, source.border[0], source.border[1], draw.size.x,
                source.pixelsPerUnit, tiled, maximumQuads);
  auto y = Axis(source.sourceHeight, source.border[3], source.border[2], draw.size.y,
                source.pixelsPerUnit, tiled, maximumQuads);
  if (!x || !y || x->size() > maximumQuads / y->size())
    return {};
  const double pivotX = double(source.pivotX) / source.sourceWidth * draw.size.x;
  const double pivotY = double(source.pivotY) / source.sourceHeight * draw.size.y;
  std::vector<SpritePatch> patches;
  patches.reserve(x->size() * y->size());
  for (const auto &vertical : *y)
    for (const auto &horizontal : *x) {
      const double left = horizontal.minimum - pivotX, right = horizontal.maximum - pivotX;
      const double bottom = vertical.minimum - pivotY, top = vertical.maximum - pivotY;
      SpritePatch patch;
      patch.quad = {{float(flipX ? -right : left), float(flipY ? -top : bottom)},
                    {float(flipX ? -left : right), float(flipY ? -bottom : top)}};
      for (float value :
           {patch.quad.minimum.x, patch.quad.minimum.y, patch.quad.maximum.x, patch.quad.maximum.y})
        if (!std::isfinite(value) || std::abs(value) > 1000000)
          return {};
      if (patch.quad.minimum.x >= patch.quad.maximum.x ||
          patch.quad.minimum.y >= patch.quad.maximum.y)
        continue;
      patch.uvMinimum = {float(horizontal.uvMinimum), float(1 - vertical.uvMaximum)};
      patch.uvMaximum = {float(horizontal.uvMaximum), float(1 - vertical.uvMinimum)};
      patch.sampleMinimum = {float(horizontal.sampleMinimum), float(1 - vertical.sampleMaximum)};
      patch.sampleMaximum = {float(horizontal.sampleMaximum), float(1 - vertical.sampleMinimum)};
      patches.push_back(patch);
    }
  return patches.empty() ? std::nullopt : std::optional(std::move(patches));
}
} // namespace nexora::twod
