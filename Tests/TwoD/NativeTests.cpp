#include "Nexora/TwoD/GameplayContent.h"
#include "Nexora/TwoD/GameplayUi.h"
#include "Nexora/TwoD/Scene.h"
#include "Nexora/TwoD/Tilemap.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef None
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace nexora;
using namespace Nexora::Presentation;
namespace {
void Check(bool v, const char *m) {
  if (!v)
    throw std::runtime_error(m);
}
unsigned Channel(unsigned long p, unsigned long mask) {
  while (!(mask & 1)) {
    mask >>= 1;
    p >>= 1;
  }
  return unsigned((p & mask) * 255 / mask);
}
std::shared_ptr<const twod::Atlas> Solid(twod::AssetId id, std::array<unsigned, 4> color,
                                         bool nearest) {
  twod::Image image{1, 2, 2, {}};
  for (unsigned i = 0; i < 4; ++i)
    for (auto c : color)
      image.rgba.push_back(std::byte(c));
  auto a = twod::PackAtlas(id, std::span(&image, 1), 8, 8, nearest);
  Check(bool(a), "atlas fixture");
  return std::make_shared<const twod::Atlas>(std::move(*a));
}
void WaitPixels(Display *display, ::Window window, const std::function<bool(XImage *)> &predicate,
                const char *reason) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  do {
    XSync(display, False);
    auto *image = XGetImage(display, window, 0, 0, 320, 240, AllPlanes, ZPixmap);
    Check(image != nullptr, "X11 readback");
    const bool valid = predicate(image);
    XDestroyImage(image);
    if (valid)
      return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  } while (std::chrono::steady_clock::now() < deadline);
  throw std::runtime_error(reason);
}
void Pixels(Display *display, ::Window window, const char *path) {
  for (unsigned retry = 0; retry < 100; ++retry) {
    XSync(display, False);
    auto *image = XGetImage(display, window, 0, 0, 320, 240, AllPlanes, ZPixmap);
    Check(image != nullptr, "X11 readback");
    const auto p = XGetPixel(image, 160, 120);
    const auto r = Channel(p, image->red_mask), g = Channel(p, image->green_mask),
               b = Channel(p, image->blue_mask);
    // Opaque red -> half-alpha green texture -> half-alpha red tint: linear (0.75,0.25,0).
    // Swapchain attachments can encode sRGB or retain UNORM.
    const auto hud = XGetPixel(image, 10, 10);
    const bool linear = r >= 190 && r <= 192 && g >= 63 && g <= 65;
    const bool encoded = r >= 224 && r <= 226 && g >= 136 && g <= 138;
    const bool valid = (linear || encoded) && b < 3 && Channel(hud, image->blue_mask) > 250;
    if (valid) {
      std::ofstream f(path, std::ios::binary);
      f << "P6\n320 240\n255\n";
      for (unsigned y = 0; y < 240; ++y)
        for (unsigned x = 0; x < 320; ++x) {
          auto px = XGetPixel(image, x, y);
          const char rgb[]{char(Channel(px, image->red_mask)), char(Channel(px, image->green_mask)),
                           char(Channel(px, image->blue_mask))};
          f.write(rgb, 3);
        }
      XDestroyImage(image);
      Check(bool(f), "capture write");
      return;
    }
    XDestroyImage(image);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("native sprite alpha/order/HUD pixel mismatch");
}
void MaskPixels(ISurface &surface, Display *display, ::Window native) {
  auto colorAtlas = Solid({601, 1}, {0, 255, 0, 255}, true);
  const twod::Camera camera{{}, 10, 0, 320, 240};
  for (const bool nearest : {true, false}) {
    twod::Image image{1, 4, 4, {}};
    for (unsigned y = 0; y < 4; ++y)
      for (unsigned x = 0; x < 4; ++x) {
        const unsigned alpha = ((x + y * 3) % 4) * 85;
        for (auto value : {0U, 0U, 255U, alpha})
          image.rgba.push_back(std::byte(value));
      }
    auto maskAtlas = std::make_shared<const twod::Atlas>(
        *twod::PackAtlas({602, nearest ? 1U : 2U}, std::span(&image, 1), 8, 8, nearest));
    auto source = std::make_shared<twod::SpriteAsset>();
    source->id = {603, 1};
    source->atlas = maskAtlas->id;
    source->region = 1;
    source->sourceWidth = source->sourceHeight = 8;
    source->trimX = 2;
    source->trimY = 1;
    source->trimWidth = source->trimHeight = 4;
    source->pivotX = 3;
    source->pivotY = 2;
    source->pixelsPerUnit = 1;
    for (unsigned variant = 0; variant < 8; ++variant) {
      twod::SpriteInstance receiver;
      receiver.id = 1;
      receiver.sprite.atlas = colorAtlas->id;
      receiver.sprite.region = 1;
      receiver.sprite.size = {6, 6};
      receiver.sprite.color[3] = .5F;
      receiver.matrix = runtime::ToMatrix({});
      std::array<twod::SpriteMaskInstance, 2> masks;
      for (unsigned i = 0; i < 2; ++i) {
        auto &mask = masks[i];
        mask.id = 10 + i;
        mask.parent = i ? 10 : 0;
        mask.settings.source = source->id;
        mask.settings.opacity = i ? .6F : .8F;
        mask.settings.soft = variant != 0;
        mask.settings.exclude = variant == 4 && i;
        mask.settings.enabled = variant != 7;
        mask.settings.flipX = (variant & 1) && !i;
        mask.settings.flipY = (variant & 2) && i;
        runtime::Transform pose;
        pose.sx = i ? .65 : (variant & 1) ? -.9 : 1;
        pose.sy = i ? .75 : 1.1;
        pose.qz = std::sin(i ? -.14 : .11);
        pose.qw = std::cos(i ? -.14 : .11);
        mask.matrix = runtime::ToMatrix(pose);
        const double cx = mask.settings.flipX ? -1 : 1, cy = mask.settings.flipY ? -3 : 3;
        mask.matrix[12] = (i ? .4 : -.2) - mask.matrix[0] * cx - mask.matrix[4] * cy;
        mask.matrix[13] = (i ? .2 : -.1) - mask.matrix[1] * cx - mask.matrix[5] * cy;
      }
      const bool outside = variant == 2 || variant == 6;
      const bool nested = variant == 3 || variant == 4;
      const twod::SpriteMaskMember member{1,
                                          variant == 5 || variant == 6 ? 0U
                                          : nested                     ? 11U
                                                                       : 10U,
                                          outside ? twod::SpriteMaskInteraction::Outside
                                                  : twod::SpriteMaskInteraction::Inside};
      const auto frame = twod::ExtractSprites(
          std::span(&receiver, 1), camera,
          [&](auto id) -> std::optional<twod::AtlasBinding> {
            return id == colorAtlas->id ? twod::AtlasBinding{colorAtlas, 6001}
                                        : twod::AtlasBinding{maskAtlas, nearest ? 6002U : 6003U};
          },
          [&](auto) { return source; }, {}, {}, {masks, std::span(&member, 1)});
      Check(frame && frame->batches.size() == 1 && frame->batches[0].spriteMask,
            "mask extraction/partition");
      auto uploads = frame->Uploads();
      const auto packet =
          PrepareSpriteDraws({frame->vertices, std::as_bytes(std::span(frame->indices)),
                              frame->batches, uploads, true},
                             {}, 320, 240, true, 0xFF0000FF);
      Check(bool(packet), "masked instancing packet");
      for (unsigned repeat = 0; repeat < 3; ++repeat)
        Check(surface.Acquire() == SurfaceStatus::Ready &&
                  surface.RenderUi(packet->View()) == SurfaceStatus::Ready &&
                  surface.Present() == SurfaceStatus::Ready,
              "mask native draw");
      const auto alphaAt = [&](const twod::SpriteMaskInstance &mask, double wx,
                               double wy) -> std::optional<double> {
        const auto &m = mask.matrix;
        const double det = m[0] * m[5] - m[1] * m[4];
        double x = (m[5] * (wx - m[12]) - m[4] * (wy - m[13])) / det;
        double y = (-m[1] * (wx - m[12]) + m[0] * (wy - m[13])) / det;
        if (mask.settings.flipX)
          x = -x;
        if (mask.settings.flipY)
          y = -y;
        for (const auto edge : {std::abs(x + 1), std::abs(x - 3), std::abs(y - 1), std::abs(y - 5)})
          if (edge < .025)
            return {};
        double coverage{};
        if (x >= -1 && x <= 3 && y >= 1 && y <= 5) {
          const double u = x + .5, v = 4.5 - y;
          const auto sample = [&](int px, int py) {
            px = std::clamp(px, 0, 3);
            py = std::clamp(py, 0, 3);
            return double(((px + py * 3) % 4) * 85) / 255;
          };
          double alpha{};
          if (nearest)
            alpha = sample(int(std::floor(u + .5)), int(std::floor(v + .5)));
          else {
            const auto ix = int(std::floor(u)), iy = int(std::floor(v));
            const double fx = u - ix, fy = v - iy;
            alpha = (sample(ix, iy) * (1 - fx) + sample(ix + 1, iy) * fx) * (1 - fy) +
                    (sample(ix, iy + 1) * (1 - fx) + sample(ix + 1, iy + 1) * fx) * fy;
          }
          if (!mask.settings.soft && std::abs(alpha - .5) < .02)
            return {};
          coverage = (mask.settings.soft ? alpha : alpha >= .5 ? 1.0 : 0.0) * mask.settings.opacity;
        }
        return mask.settings.exclude ? 1 - coverage : coverage;
      };
      bool reported{};
      WaitPixels(
          display, native,
          [&](XImage *pixels) {
            std::size_t checked{};
            for (unsigned py = 61; py < 180; py += 5)
              for (unsigned px = 101; px < 220; px += 5) {
                double coverage{};
                if (variant != 5 && variant != 6 && variant != 7) {
                  const auto first =
                      alphaAt(masks[0], (px + .5 - 160) / 24, (120.0 - py - .5) / 24);
                  if (!first)
                    continue;
                  coverage = *first;
                  if (nested) {
                    const auto second =
                        alphaAt(masks[1], (px + .5 - 160) / 24, (120.0 - py - .5) / 24);
                    if (!second)
                      continue;
                    coverage *= *second;
                  }
                }
                if (outside)
                  coverage = 1 - coverage;
                const double alpha = coverage * (128.0 / 255);
                const auto encode = [](double value) {
                  return int(
                      std::lround((value <= .0031308 ? 12.92 * value
                                                     : 1.055 * std::pow(value, 1 / 2.4) - .055) *
                                  255));
                };
                const auto pixel = XGetPixel(pixels, px, py);
                if (std::abs(int(Channel(pixel, pixels->red_mask)) - encode(1 - alpha)) > 3 ||
                    std::abs(int(Channel(pixel, pixels->green_mask)) - encode(alpha)) > 3 ||
                    Channel(pixel, pixels->blue_mask) > 2) {
                  if (!reported) {
                    std::cerr << "mask case nearest=" << nearest << " variant=" << variant
                              << " x=" << px << " y=" << py
                              << " actual=" << Channel(pixel, pixels->red_mask) << ','
                              << Channel(pixel, pixels->green_mask)
                              << " expected=" << encode(1 - alpha) << ',' << encode(alpha)
                              << " coverage=" << coverage << '\n';
                    reported = true;
                  }
                  return false;
                }
                ++checked;
              }
            return checked > 300;
          },
          "independent nested Sprite-mask alpha/inside/outside/flip pixels");
    }
  }
  std::cout << "Sprite masks sixteen nearest/linear native nested/soft/transparent cases passed\n";
}

} // namespace
int main(int argc, char **argv) {
  try {
    Check(argc == 2, "capture path required");
    auto windows = Nexora::Window::CreateWindowSystem();
    Check(bool(windows), "window system");
    auto created = windows->Create({"Nexora 2D acceptance", 320, 240, true, true});
    Check(bool(created), "window create");
    SurfaceDescriptor descriptor;
    descriptor.window = created.handle;
    descriptor.width = 320;
    descriptor.height = 240;
    descriptor.backend = SurfaceBackend::Vulkan;
    descriptor.enableGpuTiming = true;
    descriptor.srgbUiOutput = true;
    auto surface = CreateSurface(descriptor, *windows);
    Check(bool(surface), "native Vulkan surface");
    auto red = Solid({1, 1}, {255, 0, 0, 255}, true),
         green = Solid({2, 2}, {0, 255, 0, 128}, false),
         blue = Solid({3, 3}, {0, 0, 255, 255}, true);
    runtime::World world;
    auto scene = world.LoadScene("2D pixels");
    twod::SpriteScene sprites(world, scene);
    twod::Sprite s;
    s.atlas = red->id;
    s.region = 1;
    s.size = {4, 4};
    Check(sprites.Set(world.CreateEntity(scene).id, s), "red");
    // A real multi-instance batch before two cross-atlas transparent batches.
    for (unsigned i = 1; i < 256; ++i) {
      const auto id = world.CreateEntity(scene).id;
      Check(sprites.Set(id, s), "opaque instance");
      if (i == 255) {
        runtime::WorldCommandBuffer commands;
        commands.SetTransform(id, {4.5, 0, 0});
        Check(commands.Apply(world), "last instance transform");
      }
    }
    s.atlas = green->id;
    Check(sprites.Set(world.CreateEntity(scene).id, s), "green");
    s.atlas = red->id;
    s.color[3] = 0.5F;
    Check(sprites.Set(world.CreateEntity(scene).id, s), "alpha red");
    twod::Camera camera;
    camera.width = 320;
    camera.height = 240;
    camera.verticalSize = 10;
    auto frame = sprites.Extract(camera, [&](auto id) -> std::optional<twod::AtlasBinding> {
      return id == red->id ? twod::AtlasBinding{red, 101} : twod::AtlasBinding{green, 102};
    });
    Check(frame && frame->batches.size() == 3, "transparent cross-atlas batches");
    auto uploads = frame->Uploads();
    const std::array<UiVertex, 4> hv{{{{0, 0}, {0, 0}, UINT32_MAX},
                                      {{30, 0}, {1, 0}, UINT32_MAX},
                                      {{30, 30}, {1, 1}, UINT32_MAX},
                                      {{0, 30}, {0, 1}, UINT32_MAX}}};
    const std::array<std::uint16_t, 6> hi{0, 1, 2, 0, 2, 3};
    const UiDrawCommand hc{0, 0, 320, 240, 103, 6, 0, 0};
    const UiTextureUpload hu{103,        blue->width, blue->height, blue->width * 4,
                             blue->rgba, true,        true};
    auto packet = PrepareSpriteDraws(
        {frame->vertices, std::as_bytes(std::span(frame->indices)), frame->batches, uploads, true},
        {hv, std::as_bytes(std::span(hi)), std::span(&hc, 1), std::span(&hu, 1), false}, 320, 240,
        true);
    Check(bool(packet) && packet->spriteInstances.size() == 258 && packet->vertices.size() == 8 &&
              packet->indices.size() == 12 && packet->commands[1].instanceCount == 256 &&
              packet->commands[2].firstInstance == 256,
          "compact instance packet plus legacy HUD");
    auto malformed = *packet;
    malformed.commands[1].instanceCount = UINT32_MAX;
    Check(surface->RenderUi(malformed.View()) == SurfaceStatus::InvalidDescriptor,
          "malformed instances before acquire");
    const auto render = [&] {
      static_cast<void>(windows->PumpEvents());
      Check(surface->Acquire() == SurfaceStatus::Ready, "acquire");
      const auto uploadsBefore = surface->Diagnostics().nativeUiTextureUploads;
      Check(surface->RenderUi(malformed.View()) == SurfaceStatus::InvalidDescriptor &&
                surface->Diagnostics().nativeUiTextureUploads == uploadsBefore,
            "invalid instance range must not upload or consume an acquired frame");
      Check(surface->ReleaseSpriteTextures(std::span<const std::uint64_t>{}) ==
                SurfaceStatus::InvalidDescriptor,
            "retirement during frame");
      Check(surface->RenderUi(packet->View()) == SurfaceStatus::Ready, "sprite native triangles");
      Check(surface->Present() == SurfaceStatus::Ready, "present");
    };
    for (unsigned i = 0; i < 8; ++i)
      render();
    auto diagnostics = surface->Diagnostics();
    Check(diagnostics.nativeUiTextureUploads == 4 && diagnostics.nativeUiRejectedTextures == 0 &&
              diagnostics.nativeUiDrawCalls == 40,
          "immutable atlas upload/batches");
    Check(diagnostics.spriteInstancedDrawCalls == 24 && diagnostics.spriteGpuInstances == 8 * 258 &&
              diagnostics.spriteInstanceUploadBytes == 8 * 258 * sizeof(SpriteGpuInstance),
          "native instanced draws and exact compact upload bytes");
    auto *display = XOpenDisplay(nullptr);
    Check(display != nullptr, "display");
    const auto native = reinterpret_cast<::Window>(windows->NativeHandle(created.handle));
    Pixels(display, native, argv[1]);
    WaitPixels(
        display, native,
        [&](XImage *image) {
          const auto last = XGetPixel(image, 268, 120);
          return Channel(last, image->red_mask) > 250 && Channel(last, image->green_mask) < 3 &&
                 Channel(last, image->blue_mask) < 3;
        },
        "last GPU instance in the batch must use its own transform");
    const std::uint64_t release = 101;
    Check(surface->ReleaseSpriteTextures(std::span(&release, 1)) == SurfaceStatus::Ready,
          "retire generation");
    render();
    Check(surface->Diagnostics().nativeUiTextureUploads == 5, "generation reload");
    auto invalid = packet->textureUploads;
    invalid[1].nearest = !invalid[1].nearest;
    auto view = packet->View();
    view.textureUploads = invalid;
    Check(surface->Acquire() == SurfaceStatus::Ready, "invalid fixture acquire");
    Check(surface->RenderUi(view) == SurfaceStatus::InvalidDescriptor,
          "resident sampler alias accepted");
    Check(surface->Present() == SurfaceStatus::Ready, "invalid fixture present");
    twod::Image checker{1, 2, 2, {}};
    for (const auto &color : std::array<std::array<unsigned, 4>, 4>{
             {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}}})
      for (auto channel : color)
        checker.rgba.push_back(std::byte(channel));
    auto checkerAtlas = twod::PackAtlas({4, 4}, std::span(&checker, 1), 8, 8, true);
    Check(bool(checkerAtlas), "checker atlas");
    auto checkerOwner = std::make_shared<const twod::Atlas>(*checkerAtlas);
    runtime::World checkerWorld;
    auto checkerSceneId = checkerWorld.LoadScene("UV pivot flip");
    twod::SpriteScene checkerScene(checkerWorld, checkerSceneId);
    const auto checkerEntity = checkerWorld.CreateEntity(checkerSceneId).id;
    twod::Sprite checkerSprite;
    checkerSprite.atlas = checkerAtlas->id;
    checkerSprite.region = 1;
    checkerSprite.size = {4, 4};
    checkerSprite.pivot = {0, 0};
    for (unsigned flips = 0; flips < 4; ++flips) {
      checkerSprite.flipX = (flips & 1) != 0;
      checkerSprite.flipY = (flips & 2) != 0;
      Check(checkerScene.Set(checkerEntity, checkerSprite), "checker sprite");
      auto cf = checkerScene.Extract(camera, [&](auto) -> std::optional<twod::AtlasBinding> {
        return twod::AtlasBinding{checkerOwner, 104};
      });
      Check(bool(cf), "checker extraction");
      auto cu = cf->Uploads();
      auto cp = PrepareSpriteDraws(
          {cf->vertices, std::as_bytes(std::span(cf->indices)), cf->batches, cu, true}, {}, 320,
          240, true);
      Check(bool(cp), "checker packet");
      for (unsigned i = 0; i < 3; ++i) {
        Check(surface->Acquire() == SurfaceStatus::Ready, "checker acquire");
        Check(surface->RenderUi(cp->View()) == SurfaceStatus::Ready, "checker render");
        Check(surface->Present() == SurfaceStatus::Ready, "checker present");
      }
      WaitPixels(
          display, native,
          [&](XImage *image) {
            const auto pixel = XGetPixel(image, 200, 40), outside = XGetPixel(image, 136, 96);
            const std::array<unsigned, 3> actual{Channel(pixel, image->red_mask),
                                                 Channel(pixel, image->green_mask),
                                                 Channel(pixel, image->blue_mask)};
            const std::array<std::array<unsigned, 3>, 4> expected{
                {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};
            bool correct = true;
            for (unsigned c = 0; c < 3; ++c)
              correct &= std::abs(int(actual[c]) - int(expected[flips][c])) <= 2;
            correct &= Channel(outside, image->red_mask) < 150 &&
                       Channel(outside, image->green_mask) < 150;
            return correct;
          },
          "native UV, nearest, pivot or flip mismatch");
    }
    Check(surface->Diagnostics().nativeUiTextureUploads == 6, "nearest generation resident");
    auto linearAtlas = *checkerAtlas;
    linearAtlas.id = {5, 5};
    linearAtlas.nearest = false;
    auto linearOwner = std::make_shared<const twod::Atlas>(linearAtlas);
    checkerSprite.atlas = linearAtlas.id;
    checkerSprite.flipX = checkerSprite.flipY = false;
    Check(checkerScene.Set(checkerEntity, checkerSprite), "linear sprite");
    auto lf = checkerScene.Extract(camera, [&](auto) -> std::optional<twod::AtlasBinding> {
      return twod::AtlasBinding{linearOwner, 105};
    });
    Check(bool(lf), "linear extraction");
    auto lu = lf->Uploads();
    auto lp = PrepareSpriteDraws(
        {lf->vertices, std::as_bytes(std::span(lf->indices)), lf->batches, lu, true}, {}, 320, 240,
        true);
    Check(bool(lp), "linear packet");
    for (unsigned i = 0; i < 3; ++i) {
      Check(surface->Acquire() == SurfaceStatus::Ready, "linear acquire");
      Check(surface->RenderUi(lp->View()) == SurfaceStatus::Ready, "linear render");
      Check(surface->Present() == SurfaceStatus::Ready, "linear present");
    }
    WaitPixels(
        display, native,
        [](XImage *image) {
          const auto pixel = XGetPixel(image, 200, 40);
          const auto red = Channel(pixel, image->red_mask),
                     green = Channel(pixel, image->green_mask),
                     blue = Channel(pixel, image->blue_mask);
          return red > 100 && red < 240 && green > 60 && green < 200 && blue < 3;
        },
        "linear sampling or atlas gutter bleed");
    twod::Tilemap tiles;
    tiles.atlas = checkerAtlas->id;
    const std::array cells{twod::Tile{-1, 0, 0, 1, true}, twod::Tile{0, 0, 0, 1, true}};
    Check(tiles.Paint(cells), "native tiles");
    for (bool loaded : {true, false, true}) {
      Check(tiles.SetChunkLoaded({-1, 0}, loaded), "tile chunk state");
      auto reopened = twod::Tilemap::Decode(tiles.Encode());
      Check(bool(reopened), "tile state reopen");
      auto tf = reopened->Extract(camera, [&](auto) -> std::optional<twod::AtlasBinding> {
        return twod::AtlasBinding{checkerOwner, 104};
      });
      Check(tf && tf->statistics.visible == (loaded ? 2U : 1U), "tile visible count");
      auto tu = tf->Uploads();
      auto tp = PrepareSpriteDraws(
          {tf->vertices, std::as_bytes(std::span(tf->indices)), tf->batches, tu, true}, {}, 320,
          240, true);
      Check(bool(tp), "tile packet");
      for (unsigned i = 0; i < 3; ++i) {
        Check(surface->Acquire() == SurfaceStatus::Ready, "tile acquire");
        Check(surface->RenderUi(tp->View()) == SurfaceStatus::Ready, "tile draw");
        Check(surface->Present() == SurfaceStatus::Ready, "tile present");
      }
      WaitPixels(
          display, native,
          [&](XImage *image) {
            const auto left = XGetPixel(image, 143, 103), right = XGetPixel(image, 167, 103);
            return (Channel(left, image->red_mask) > 250) == loaded &&
                   Channel(right, image->red_mask) > 250;
          },
          "tile chunk boundary render");
      auto shapes = reopened->CollisionShapes();
      twod::SpatialIndex index;
      Check(shapes && index.Build(*shapes), "tile query build");
      twod::Shape query;
      query.center = {-0.5F, 0.5F};
      query.radius = 0.1F;
      Check(index.Query(query).size() == (loaded ? 1U : 0U), "tile chunk boundary query");
    }
    // Exercise the public image service through the real native UI texture pipeline.
    twod::GameplayUi imageUi;
    NexoraGameplayUiApiV1 uiApi{};
    uiApi.struct_size = sizeof(uiApi);
    NexoraGameplayUiDrawApiV1 drawApi{};
    drawApi.struct_size = sizeof(drawApi);
    drawApi.abi_version = 1;
    Check(imageUi.GetApi(&uiApi) == 0 && imageUi.GetDrawApi(&drawApi) == 0, "image UI tables");
    std::array<std::uint8_t, 8 * 8 * 4> imagePixels{};
    for (unsigned y = 0; y < 8; ++y)
      for (unsigned x = 0; x < 8; ++x) {
        const bool border = x < 2 || y < 2 || x >= 6 || y >= 6;
        const auto offset = (y * 8 + x) * 4;
        imagePixels[offset] = border ? 0 : 255;
        imagePixels[offset + 2] = border ? 255 : 0;
        imagePixels[offset + 3] = 255;
      }
    NexoraUiImageV1 imageDescriptor{sizeof(imageDescriptor), 8, 8, 0, 500, imagePixels.data(),
                                    imagePixels.size()};
    std::uint64_t imageHandle{};
    Check(drawApi.register_image(drawApi.context, &imageDescriptor, &imageHandle) == 0,
          "native image register");
    imageUi.BeginInput({});
    Check(uiApi.begin_frame(uiApi.context, 320, 240) == 0, "native image begin");
    NexoraUiImageDrawV1 imageDraw{sizeof(imageDraw), UINT32_MAX,         imageHandle,
                                  {0, 0, 8, 8},      {20, 20, 120, 100}, {24, 24, 100, 80}};
    Check(drawApi.nine_slice(drawApi.context, &imageDraw, {2, 2, 2, 2}, {8, 8, 8, 8}) == 0,
          "native nine-slice");
    Check(uiApi.end_frame(uiApi.context) == 0, "native image end");
    auto imageFrame = imageUi.Frame();
    for (unsigned i = 0; i < 3; ++i) {
      Check(surface->Acquire() == SurfaceStatus::Ready, "native image acquire");
      Check(surface->RenderUi(imageFrame.DrawData()) == SurfaceStatus::Ready, "native image draw");
      Check(surface->Present() == SurfaceStatus::Ready, "native image present");
    }
    WaitPixels(
        display, native,
        [](XImage *image) {
          const auto corner = XGetPixel(image, 25, 25), center = XGetPixel(image, 70, 60),
                     outside = XGetPixel(image, 21, 21);
          const std::array<unsigned, 3> background{Channel(outside, image->red_mask),
                                                   Channel(outside, image->green_mask),
                                                   Channel(outside, image->blue_mask)};
          const auto matches = [&](std::array<unsigned, 3> expected) {
            for (unsigned c = 0; c < 3; ++c)
              if (std::abs(int(background[c]) - int(expected[c])) > 2)
                return false;
            return true;
          };
          // RenderUi clears to linear (0.04, 0.08, 0.16); native attachments may encode sRGB.
          return Channel(corner, image->blue_mask) > 240 && Channel(corner, image->red_mask) < 3 &&
                 Channel(corner, image->green_mask) < 3 && Channel(center, image->red_mask) > 250 &&
                 Channel(center, image->green_mask) < 3 && Channel(center, image->blue_mask) < 3 &&
                 (matches({10, 20, 41}) || matches({56, 80, 111}));
        },
        "native image nine-slice UV or clip mismatch");
    Check(drawApi.remove_image(drawApi.context, imageHandle) == 0, "native image remove");
    imageUi.BeginInput({});
    Check(imageUi.CollectRetiredTextures().empty(), "retained frame blocks native retirement");
    imageFrame = {};
    const auto imageRetired = imageUi.CollectRetiredTextures();
    Check(imageRetired.size() == 1 &&
              surface->ReleaseSpriteTextures(imageRetired) == SurfaceStatus::Ready,
          "native image GPU retirement");
    // SP-03: actual 2048-square GPU generations survive a retained extracted frame,
    // retire after it expires, and upload again under a fresh ID on chapter re-entry.
    twod::GameplayContent streamed;
    NexoraGameplayContentApiV1 contentApi{};
    contentApi.struct_size = sizeof(contentApi);
    Check(streamed.GetApi(&contentApi) == 0, "native content negotiation");
    runtime::World streamedWorld(runtime::WorldKind::Play);
    const auto streamedSceneId = streamedWorld.LoadScene("streamed atlas pixels");
    twod::SpriteScene streamedScene(streamedWorld, streamedSceneId);
    const auto streamedEntity = streamedWorld.CreateEntity(streamedSceneId).id;
    twod::Sprite streamedSprite;
    streamedSprite.atlas = {77, 88};
    streamedSprite.region = 1;
    streamedSprite.size = {4, 4};
    Check(streamedScene.Set(streamedEntity, streamedSprite), "streamed sprite");
    std::uint64_t previousGeneration{};
    for (unsigned round = 0; round < 4; ++round) {
      twod::Atlas large{{77, 88}, 2048, 2048, 1, true, {{1, 1, 1, 2046, 2046}}, {}};
      large.rgba.resize(2048 * 2048 * 4);
      for (std::size_t pixel = 0; pixel < large.rgba.size(); pixel += 4) {
        large.rgba[pixel + (round % 2 ? 2 : 0)] = std::byte{255};
        large.rgba[pixel + 3] = std::byte{255};
      }
      const auto cooked = twod::EncodeAtlas(large);
      std::uint64_t high{}, low{};
      Check(contentApi.register_atlas(contentApi.context, cooked.data(), cooked.size(), &high,
                                      &low) == 0,
            "native 2048 atlas registration");
      auto held = streamedScene.Extract(camera, [&](auto id) { return streamed.ResolveAtlas(id); });
      Check(held && held->batches.size() == 1, "streamed extraction");
      const auto generation = held->batches[0].textureId;
      Check(generation != previousGeneration, "re-entry must not alias old GPU generation");
      previousGeneration = generation;
      auto heldUploads = held->Uploads();
      const UiDrawData data{held->vertices, std::as_bytes(std::span(held->indices)), held->batches,
                            heldUploads, true};
      const auto uploadsBefore = surface->Diagnostics().nativeUiTextureUploads;
      Check(surface->Acquire() == SurfaceStatus::Ready &&
                surface->RenderUi(data) == SurfaceStatus::Ready &&
                surface->Present() == SurfaceStatus::Ready,
            "native streamed present");
      Check(surface->Diagnostics().nativeUiTextureUploads > uploadsBefore,
            "fresh native texture upload");
      WaitPixels(
          display, native,
          [round](XImage *image) {
            const auto pixel = XGetPixel(image, 160, 120);
            return Channel(pixel, round % 2 ? image->blue_mask : image->red_mask) > 250 &&
                   Channel(pixel, image->green_mask) < 3 &&
                   Channel(pixel, round % 2 ? image->red_mask : image->blue_mask) < 3;
          },
          "streamed 2048 texture pixels differ");
      Check(streamed.Remove({77, 88}) == 0 && streamed.CollectRetiredTextures().empty(),
            "retained native frame blocks content retirement");
      Check(surface->Acquire() == SurfaceStatus::Ready &&
                surface->RenderUi(data) == SurfaceStatus::Ready &&
                surface->Present() == SurfaceStatus::Ready,
            "retired content snapshot remains drawable");
      held = {};
      heldUploads.clear();
      const auto retired = streamed.CollectRetiredTextures();
      Check(retired.size() == 1 && retired[0] == generation &&
                surface->ReleaseSpriteTextures(retired) == SurfaceStatus::Ready,
            "native content generation release");
      Check(streamed.Statistics().active_bytes == 0 && streamed.Statistics().retired_bytes == 0,
            "native content returns to baseline");
    }
    std::cout << "SP-03 native 2048 texture generation unload/re-entry/retained pixels passed\n";
    // Explicit sRGB import yields gray linear byte 55; straight alpha is independent coverage.
    // Require a single consistent attachment encoding across swatches and their composite.
    const auto gray = Solid({44, 40}, {55, 55, 55, 255}, true);
    const auto translucent = Solid({44, 41}, {255, 0, 0, 128}, true);
    runtime::World colorWorld;
    const auto colorSceneId = colorWorld.LoadScene("SP-04 transfer and occlusion");
    twod::SpriteScene colorScene(colorWorld, colorSceneId);
    const auto groundId = colorWorld.CreateEntity(colorSceneId).id;
    const auto actorId = colorWorld.CreateEntity(colorSceneId).id;
    const auto roofId = colorWorld.CreateEntity(colorSceneId).id;
    twod::Sprite graySprite;
    graySprite.atlas = gray->id;
    graySprite.region = 1;
    graySprite.size = {12, 10};
    graySprite.layer = -10;
    Check(colorScene.Set(groundId, graySprite), "color ground");
    graySprite.layer = 0;
    graySprite.sortY = true;
    graySprite.size = {6, 6};
    Check(colorScene.Set(roofId, graySprite), "color roof");
    twod::Sprite actorSprite = graySprite;
    actorSprite.atlas = translucent->id;
    Check(colorScene.Set(actorId, actorSprite), "color actor");
    for (bool faded : {false, true, false}) {
      runtime::WorldCommandBuffer positions;
      positions.SetTransform(actorId, {0, faded ? 2.0 : 0.0, 0});
      positions.SetTransform(roofId, {0, 1, 0});
      Check(positions.Apply(colorWorld), "color Y crossing");
      graySprite.color[3] = faded ? 0.25F : 1.0F;
      Check(colorScene.Set(roofId, graySprite), "color roof fade");
      auto colors = colorScene.Extract(camera, [&](auto id) -> std::optional<twod::AtlasBinding> {
        return id == gray->id ? twod::AtlasBinding{gray, 4400}
                              : twod::AtlasBinding{translucent, 4401};
      });
      Check(bool(colors), "color extraction");
      const auto colorUploads = colors->Uploads();
      const auto colorPacket =
          PrepareSpriteDraws({colors->vertices, std::as_bytes(std::span(colors->indices)),
                              colors->batches, colorUploads, true},
                             {}, 320, 240, true);
      Check(bool(colorPacket), "color packet");
      for (unsigned repeat = 0; repeat < 3; ++repeat) {
        static_cast<void>(windows->PumpEvents());
        Check(surface->Acquire() == SurfaceStatus::Ready &&
                  surface->RenderUi(colorPacket->View()) == SurfaceStatus::Ready &&
                  surface->Present() == SurfaceStatus::Ready,
              "color render");
      }
      WaitPixels(
          display, native,
          [&](XImage *image) {
            const auto swatch = XGetPixel(image, 20, 120);
            const auto sample = XGetPixel(image, 160, 120);
            const auto mid = Channel(swatch, image->red_mask);
            const bool encoded = std::abs(int(mid) - 128) <= 2;
            if (!encoded)
              return false;
            // Blend in linear space: red*128/255 over gray55/255, then optional quarter-gray roof.
            const std::array<int, 3> expected =
                faded ? std::array<int, 3>{189, 103, 103} : std::array<int, 3>{205, 92, 92};
            const std::array<unsigned, 3> actual{Channel(sample, image->red_mask),
                                                 Channel(sample, image->green_mask),
                                                 Channel(sample, image->blue_mask)};
            for (unsigned channel = 0; channel < 3; ++channel)
              if (std::abs(int(actual[channel]) - expected[channel]) > 2)
                return false;
            return true;
          },
          "SP-04 linear swatch/straight-alpha/Y-order/foreground-fade pixels");
    }
    std::cout << "SP-04 native linear swatch, straight-alpha composite, Y crossing and roof fade "
                 "passed\n";
    // Persistent source geometry reaches the real compact instanced Vulkan path.
    runtime::World sourceWorld;
    const auto sourceSceneId = sourceWorld.LoadScene("persistent source pixels");
    twod::SpriteScene sourceScene(sourceWorld, sourceSceneId);
    const auto sourceEntity = sourceWorld.CreateEntity(sourceSceneId).id;
    const auto sourceAsset = std::make_shared<const twod::SpriteAsset>(
        twod::SpriteAsset{{99, 1}, red->id, 1, 4, 4, 1, 1, 2, 2, 0, 0, 1, {}});
    twod::Sprite sourceStyle;
    sourceStyle.source = sourceAsset->id;
    Check(sourceScene.Set(sourceEntity, sourceStyle), "source native scene");
    const auto sourceBytes = sourceScene.Snapshot();
    Check(sourceBytes && sourceScene.Restore(*sourceBytes), "source native snapshot restore");
    for (unsigned variant = 0; variant < 5; ++variant) {
      sourceStyle.flipX = variant == 4 || (variant & 1) != 0;
      sourceStyle.flipY = variant < 4 && (variant & 2) != 0;
      Check(sourceScene.Set(sourceEntity, sourceStyle), "source native flip");
      runtime::Transform transform;
      transform.sx = variant == 4 ? -1 : 1;
      runtime::WorldCommandBuffer commands;
      commands.SetTransform(sourceEntity, transform);
      Check(commands.Apply(sourceWorld), "source negative scale");
      auto sourceFrame = sourceScene.Extract(
          camera,
          [&](auto) -> std::optional<twod::AtlasBinding> { return twod::AtlasBinding{red, 9901}; },
          [&](auto) { return sourceAsset; });
      Check(sourceFrame && sourceFrame->statistics.visible == 1, "source native extraction");
      const auto sourceUploads = sourceFrame->Uploads();
      const auto sourcePacket =
          PrepareSpriteDraws({sourceFrame->vertices, std::as_bytes(std::span(sourceFrame->indices)),
                              sourceFrame->batches, sourceUploads, true},
                             {}, 320, 240, true, 0xFF000000);
      Check(bool(sourcePacket), "source compact instancing packet");
      for (unsigned repeat = 0; repeat < 3; ++repeat) {
        static_cast<void>(windows->PumpEvents());
        Check(surface->Acquire() == SurfaceStatus::Ready &&
                  surface->RenderUi(sourcePacket->View()) == SurfaceStatus::Ready &&
                  surface->Present() == SurfaceStatus::Ready,
              "source native draw");
      }
      // Trimmed canvas occupies [1,3] in each source axis; its Pivot remains at world origin.
      const unsigned x = sourceStyle.flipX && variant != 4 ? 112 : 208;
      const unsigned y = sourceStyle.flipY ? 168 : 72;
      WaitPixels(
          display, native,
          [&](XImage *image) {
            const auto inside = XGetPixel(image, x, y);
            const auto outside = XGetPixel(image, 160, 120);
            return Channel(inside, image->red_mask) > 250 &&
                   Channel(inside, image->green_mask) < 3 && Channel(outside, image->red_mask) < 3;
          },
          "persistent source trim/Pivot/flip/negative-scale native pixels");
    }
    std::cout
        << "Persistent Sprite source snapshot, trim/Pivot/flips and negative-scale pixels passed\n";
    // Independent center-pixel oracle: the two parts must remain contiguous across Atlases.
    // A group before the external opaque blue ends blue; after it, red plus half-green
    // ends linear (127/255,128/255,0), encoded exactly once to sRGB.
    std::array<twod::SpriteInstance, 3> grouped;
    for (unsigned i = 0; i < grouped.size(); ++i) {
      grouped[i].id = i + 1;
      grouped[i].matrix = runtime::ToMatrix({});
      grouped[i].sprite.atlas = i == 0 ? red->id : i == 1 ? green->id : blue->id;
      grouped[i].sprite.region = 1;
      grouped[i].sprite.size = {4, 4};
      grouped[i].sprite.sortY = true;
      grouped[i].sprite.order = i == 0 ? -10 : i == 1 ? 10 : 0;
    }
    std::array<twod::SortingGroup, 2> sortingGroups{{{10, 0, 0, 0, 1, true}, {11, 10}}};
    const std::array<twod::SortingGroupMember, 2> sortingMembers{{{1, 11}, {2, 10}}};
    for (unsigned variant = 0; variant < 2; ++variant) {
      sortingGroups[0].worldY = variant ? -1 : 1;
      const auto groupedFrame =
          twod::ExtractSprites(grouped, camera,
                               [&](auto id) -> std::optional<twod::AtlasBinding> {
                                 if (id == red->id)
                                   return twod::AtlasBinding{red, 8801};
                                 if (id == green->id)
                                   return twod::AtlasBinding{green, 8802};
                                 return twod::AtlasBinding{blue, 8803};
                               },
                               {}, {sortingGroups, sortingMembers});
      Check(groupedFrame && groupedFrame->statistics.visible == 3,
            "native SortingGroup extraction");
      const auto groupedUploads = groupedFrame->Uploads();
      const auto groupedPacket = PrepareSpriteDraws(
          {groupedFrame->vertices, std::as_bytes(std::span(groupedFrame->indices)),
           groupedFrame->batches, groupedUploads, true},
          {}, 320, 240, true, 0xFF000000);
      Check(bool(groupedPacket), "native SortingGroup packet");
      for (unsigned repeat = 0; repeat < 3; ++repeat) {
        static_cast<void>(windows->PumpEvents());
        Check(surface->Acquire() == SurfaceStatus::Ready &&
                  surface->RenderUi(groupedPacket->View()) == SurfaceStatus::Ready &&
                  surface->Present() == SurfaceStatus::Ready,
              "native SortingGroup instanced draw");
      }
      WaitPixels(
          display, native,
          [&](XImage *image) {
            const auto pixel = XGetPixel(image, 160, 120);
            const int r = int(Channel(pixel, image->red_mask));
            const int g = int(Channel(pixel, image->green_mask));
            const int b = int(Channel(pixel, image->blue_mask));
            return variant ? std::abs(r - 187) <= 2 && std::abs(g - 188) <= 2 && b < 3
                           : r < 3 && g < 3 && b > 250;
          },
          "SortingGroup cross-Atlas/Y-crossing native blend");
    }
    std::cout << "SortingGroup nested cross-Atlas Y crossing native pixels passed\n";
    // Source pixels carry an asymmetric pattern. The oracle independently maps each
    // sampled screen point back through World/flip/Pivot and the requested draw mode.
    twod::Image panelImage{7, 8, 8, {}};
    const auto panelColor = [](unsigned x, unsigned y) {
      return std::array<unsigned, 3>{(x == 3 || y == 5) ? 255U : 0U,
                                     (x == 0 || x == 7 || x == 4) ? 255U : 0U,
                                     (y == 1 || y == 4 || x == 5) ? 255U : 0U};
    };
    for (unsigned y = 0; y < 8; ++y)
      for (unsigned x = 0; x < 8; ++x) {
        for (auto channel : panelColor(x, y))
          panelImage.rgba.push_back(std::byte(channel));
        panelImage.rgba.push_back(std::byte{255});
      }
    for (unsigned filtered = 0; filtered < 2; ++filtered) {
      const auto panelAtlas = std::make_shared<const twod::Atlas>(
          *twod::PackAtlas({88, 10}, std::span(&panelImage, 1), 16, 16, filtered == 0));
      const auto panelSource = std::make_shared<const twod::SpriteAsset>(
          twod::SpriteAsset{{88, 11}, panelAtlas->id, 7, 8, 8, 0, 0, 8, 8, 2, 3, 2, {2, 2, 2, 2}});
      for (unsigned mode = 0; mode < 2; ++mode)
        for (unsigned variant = 0; variant < 4; ++variant) {
          twod::SpriteInstance panel{37, {}, runtime::ToMatrix({})};
          panel.sprite.source = panelSource->id;
          panel.sprite.flipX = (variant & 1) != 0;
          panel.sprite.flipY = (variant & 2) != 0;
          panel.matrix[0] = variant == 3 ? -1 : 1;
          panel.matrix[12] = 0.5;
          panel.matrix[13] = -0.25;
          const twod::SpriteDraw draw{
              37, mode ? twod::SpriteDrawMode::Tiled : twod::SpriteDrawMode::Sliced, {8, 7}};
          const auto panelFrame = twod::ExtractSprites(
              std::span(&panel, 1), camera,
              [&](auto) -> std::optional<twod::AtlasBinding> {
                return twod::AtlasBinding{panelAtlas, 9902 + filtered};
              },
              [&](auto) { return panelSource; }, {}, std::span(&draw, 1));
          Check(panelFrame && panelFrame->statistics.visible == 1 &&
                    panelFrame->vertices.size() == (mode ? 100 : 36),
                "native panel expansion");
          const auto panelUploads = panelFrame->Uploads();
          const auto panelPacket = PrepareSpriteDraws(
              {panelFrame->vertices, std::as_bytes(std::span(panelFrame->indices)),
               panelFrame->batches, panelUploads, true},
              {}, 320, 240, true, 0xFF000000);
          Check(bool(panelPacket), "native panel instancing");
          for (unsigned repeat = 0; repeat < 3; ++repeat) {
            static_cast<void>(windows->PumpEvents());
            Check(surface->Acquire() == SurfaceStatus::Ready &&
                      surface->RenderUi(panelPacket->View()) == SurfaceStatus::Ready &&
                      surface->Present() == SurfaceStatus::Ready,
                  "native panel draw");
          }
          const auto axis = [mode](double point, double target) {
            if (point < 1)
              return point * 2;
            if (point >= target - 1)
              return 8 - (target - point) * 2;
            return 2 + (mode ? std::fmod((point - 1) * 2, 4.0) : (point - 1) / (target - 2) * 4);
          };
          WaitPixels(
              display, native,
              [&](XImage *image) {
                unsigned checked{};
                for (unsigned y = 8; y < 232; y += 8)
                  for (unsigned x = 8; x < 312; x += 8) {
                    double localX = ((double(x) + .5 - 160) / 24 - .5) / panel.matrix[0];
                    double localY = -(double(y) + .5 - 120) / 24 + .25;
                    if (panel.sprite.flipX)
                      localX = -localX;
                    if (panel.sprite.flipY)
                      localY = -localY;
                    const double px = localX + 2, py = localY + 2.625;
                    if (px <= 0 || px >= 8 || py <= 0 || py >= 7)
                      continue;
                    const double u = axis(px, 8), v = axis(py, 7);
                    if (std::abs(u - std::round(u)) < 1e-4 || std::abs(v - std::round(v)) < 1e-4)
                      continue;
                    auto expected =
                        panelColor(unsigned(std::floor(u)), 7 - unsigned(std::floor(v)));
                    if (filtered) {
                      const auto coordinate = [](double sample, double point, double target) {
                        const double low = point < 1 ? 0 : point >= target - 1 ? 6 : 2;
                        const double high = point < 1 ? 2 : point >= target - 1 ? 8 : 6;
                        return std::clamp(sample, low + .5, high - .5);
                      };
                      const double sampleX = coordinate(u, px, 8) - .5;
                      const double sampleY = 8 - coordinate(v, py, 7) - .5;
                      const auto x0 = unsigned(std::floor(sampleX)),
                                 y0 = unsigned(std::floor(sampleY));
                      const double fx = sampleX - x0, fy = sampleY - y0;
                      const auto c00 = panelColor(x0, y0),
                                 c10 = panelColor(std::min(7U, x0 + 1), y0);
                      const auto c01 = panelColor(x0, std::min(7U, y0 + 1)),
                                 c11 = panelColor(std::min(7U, x0 + 1), std::min(7U, y0 + 1));
                      for (unsigned c = 0; c < 3; ++c) {
                        double value = ((1 - fx) * (1 - fy) * c00[c] + fx * (1 - fy) * c10[c] +
                                        (1 - fx) * fy * c01[c] + fx * fy * c11[c]) /
                                       255;
                        if (surface->Diagnostics().uiTargetEncodesSrgb)
                          value = value <= .0031308 ? value * 12.92
                                                    : 1.055 * std::pow(value, 1 / 2.4) - .055;
                        expected[c] = unsigned(std::lround(value * 255));
                      }
                    }
                    const auto pixel = XGetPixel(image, x, y);
                    const std::array<unsigned, 3> actual{Channel(pixel, image->red_mask),
                                                         Channel(pixel, image->green_mask),
                                                         Channel(pixel, image->blue_mask)};
                    for (unsigned c = 0; c < 3; ++c)
                      if (std::abs(int(actual[c]) - int(expected[c])) > 2)
                        return false;
                    ++checked;
                  }
                return checked > 300;
              },
              "Sprite sliced/tiled independent pixels, Pivot, flips and negative scale");
        }
    }
    std::cout << "Sprite sliced/tiled sixteen nearest/linear native pattern cases passed\n";
    MaskPixels(*surface, display, native);
    Check(surface->DrainAndDestroy() == SurfaceStatus::Ready, "shutdown");
    Check(windows->Destroy(created.handle) == Nexora::Window::WindowError::None, "window shutdown");
    XCloseDisplay(display);
    std::cout
        << "Native 2D alpha/order/HUD, sampler, atlas and image nine-slice retirement passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
