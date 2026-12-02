#include "../Runtime/GameSceneFixture.h"
#include "Nexora/TwoD/GameSpriteSession.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef None
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

using namespace nexora;
using namespace Nexora::Presentation;
namespace {
constexpr runtime::AssetUuid red_id{201, 1}, green_id{202, 1}, source_id{203, 1}, added_id{204, 1},
    clip_id{205, 1};
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
twod::Atlas Atlas(runtime::AssetUuid id, bool green) {
  twod::Image image{1, 4, 4, {}};
  for (unsigned i = 0; i < 16; ++i)
    for (const unsigned channel : {green ? 0U : 255U, green ? 255U : 0U, 0U, 255U})
      image.rgba.push_back(std::byte(channel));
  const auto packed = twod::PackAtlas(id, std::span(&image, 1), 8, 8, true);
  Check(bool(packed), "native Clip Atlas");
  return *packed;
}
unsigned Channel(unsigned long pixel, unsigned long mask) {
  while (!(mask & 1)) {
    mask >>= 1;
    pixel >>= 1;
  }
  return unsigned((pixel & mask) * 255 / mask);
}
} // namespace
int main(int argc, char **argv) {
  try {
    Check(argc == 2, "capture path required");
    auto package = testscene::Package();
    const auto red = Atlas(red_id, false), green = Atlas(green_id, true);
    twod::SpriteAsset source;
    source.id = source_id;
    source.atlas = red_id;
    source.region = 1;
    source.sourceWidth = source.sourceHeight = source.trimWidth = source.trimHeight = 4;
    source.pivotX = source.pivotY = 2;
    source.pixelsPerUnit = 1;
    runtime::ByteBuffer reference{std::byte{1}};
    for (const auto word : {source_id.high, source_id.low})
      for (unsigned i = 0; i < 8; ++i)
        reference.push_back(std::byte(word >> (8 * i)));
    for (auto &blob : package.assets) {
      if (blob.type != runtime::kCookedSceneType)
        continue;
      auto decoded = runtime::DecodeCookedScene(blob.payload);
      Check(bool(decoded), "native Clip Scene");
      decoded.Value().opaque.push_back({2, runtime::kGameSpriteSourceReferenceType,
                                        std::string(runtime::kGameSpriteSourceReferenceName),
                                        reference});
      auto dependencies = blob.dependencies;
      dependencies.push_back(source_id);
      blob = testscene::Cook(blob.id, runtime::kCookedSceneType,
                             runtime::EncodeCookedScene(decoded.Value()).Value(), dependencies);
    }
    twod::Clip clip{
        clip_id, {}, true, {{0, .25, "old-a", source_id}, {0, .25, "old-b", source_id}}};
    package.animation_clips = {clip_id};
    package.assets.push_back(testscene::Cook(red_id, "sprite_atlas", twod::EncodeAtlas(red)));
    package.assets.push_back(
        testscene::Cook(source_id, "sprite_source", twod::EncodeSpriteAsset(source), {red_id}));
    package.assets.push_back(
        testscene::Cook(clip_id, "sprite_clip", twod::EncodeClip(clip), {source_id}));
    const auto loaded = runtime::LoadGameProjectPackage(package);
    Check(bool(loaded), "native Clip package");
    auto project = std::make_shared<const runtime::LoadedGameProject>(*loaded);
    game::GameWorld game{runtime::WorldKind::Play};
    runtime::GameSceneSession scenes(game, project);
    twod::GameSpriteSession sprites(game.InternalWorld(),
                                    *twod::GameSpriteAssets::Load(project->SpriteAssets()));
    std::uint64_t request{};
    Check(scenes.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                             request) == runtime::GameSceneError::None &&
              scenes.Process([&](const auto &view, std::string &error) {
                return sprites.Prepare(view, &error);
              }),
          "native Clip Play");
    const auto &instance = scenes.View().instances.front();
    const auto entity = instance.entities.at(2);
    runtime::WorldCommandBuffer edits;
    edits.SetTransform(entity, {});
    Check(edits.Apply(game.InternalWorld()), "center native Clip witness");
    const auto baseline = game.InternalWorld().SaveScene(instance.scene);
    NexoraTwoDApiV1 api{};
    api.struct_size = sizeof(api);
    Check(sprites.Bridge().GetApi(&api) == 0 &&
              api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
          "native Clip API");
    std::array<NexoraTwoDEvent, 4> events{};
    NexoraTwoDAnimationResult animation{};
    Check(api.advance_animation(api.context, entity, .125, events.data(), events.size(),
                                &animation) == 0,
          "native Clip quarter-cycle");
    auto windows = Nexora::Window::CreateWindowSystem();
    Check(bool(windows), "native Clip windows");
    const auto window = windows->Create({"Live Clip publication", 320, 240, true, true});
    Check(bool(window), "native Clip window");
    SurfaceDescriptor descriptor;
    descriptor.window = window.handle;
    descriptor.width = 320;
    descriptor.height = 240;
    descriptor.backend = SurfaceBackend::Vulkan;
    descriptor.srgbUiOutput = true;
    auto surface = CreateSurface(descriptor, *windows);
    Check(bool(surface), "native Clip Vulkan surface");
    auto *display = XOpenDisplay(nullptr);
    Check(display != nullptr, "native Clip display");
    const auto native = reinterpret_cast<::Window>(windows->NativeHandle(window.handle));
    const auto draw = [&](const twod::SpriteFrame &frame, bool green_expected) {
      const auto uploads = frame.Uploads();
      const auto packet = PrepareSpriteDraws(
          {frame.vertices, std::as_bytes(std::span(frame.indices)), frame.batches, uploads, true},
          {}, 320, 240, true);
      Check(bool(packet), "native Clip GPU packet");
      for (unsigned i = 0; i < 4; ++i) {
        static_cast<void>(windows->PumpEvents());
        Check(surface->Acquire() == SurfaceStatus::Ready &&
                  surface->RenderUi(packet->View()) == SurfaceStatus::Ready &&
                  surface->Present() == SurfaceStatus::Ready,
              "native Clip submission");
      }
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      bool matched{};
      do {
        XSync(display, False);
        auto *pixels = XGetImage(display, native, 0, 0, 320, 240, AllPlanes, ZPixmap);
        Check(pixels != nullptr, "native Clip readback");
        matched = true;
        for (unsigned y = 108; y < 132; ++y)
          for (unsigned x = 148; x < 172; ++x) {
            const auto pixel = XGetPixel(pixels, x, y);
            matched = matched && Channel(pixel, pixels->red_mask) == (green_expected ? 0 : 255) &&
                      Channel(pixel, pixels->green_mask) == (green_expected ? 255 : 0) &&
                      Channel(pixel, pixels->blue_mask) == 0;
          }
        XDestroyImage(pixels);
        if (!matched)
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
      } while (!matched && std::chrono::steady_clock::now() < deadline);
      Check(matched, "independent native Clip RGB oracle");
    };
    draw(*sprites.Extract(320, 240), false);
    auto blobs = std::vector(project->SpriteAssets().begin(), project->SpriteAssets().end());
    source.id = added_id;
    source.atlas = green_id;
    blobs.push_back(testscene::Cook(green_id, "sprite_atlas", twod::EncodeAtlas(green)));
    blobs.push_back(
        testscene::Cook(added_id, "sprite_source", twod::EncodeSpriteAsset(source), {green_id}));
    const auto replace = [&] {
      *std::ranges::find(blobs, clip_id, &runtime::RuntimeBlob::id) = testscene::Cook(
          clip_id, "sprite_clip", twod::EncodeClip(clip), twod::ClipDependencies(clip));
    };
    clip.frames = {{0, .5, "new-a", added_id}, {0, .5, "new-b", source_id}};
    replace();
    std::string error;
    auto update = sprites.PrepareSources(blobs, &error);
    Check(bool(update), error.c_str());
    update.reset(); // A discarded candidate must still draw the old red frame.
    draw(*sprites.Extract(320, 240), false);
    update = sprites.PrepareSources(blobs, &error);
    Check(bool(update), error.c_str());
    draw(*update->Extract(320, 240), true); // Exact native frame succeeds before publication.
    update->Commit();
    update.reset();
    Check(api.advance_animation(api.context, entity, .25, events.data(), events.size(),
                                &animation) == 0 &&
              animation.event_count == 1 &&
              std::string(events[0].name, events[0].length) == "new-b",
          "native Clip retained clock/events");
    draw(*sprites.Extract(320, 240), false);
    clip.frames = {{0, 1, "only-red", source_id}};
    replace();
    std::erase_if(blobs,
                  [](const auto &blob) { return blob.id == added_id || blob.id == green_id; });
    update = sprites.PrepareSources(blobs, &error);
    Check(bool(update), error.c_str());
    draw(*update->Extract(320, 240), false);
    update->Commit();
    update.reset();
    Check(!sprites.Assets().Source(added_id) && !sprites.Assets().ResolveAtlas(green_id) &&
              game.InternalWorld().SaveScene(instance.scene) == baseline,
          "native dependency retirement/World conservation");
    Check(surface->Diagnostics().spriteGpuInstances == 20,
          "native Clip did not use compact GPU instancing");
    auto *pixels = XGetImage(display, native, 0, 0, 320, 240, AllPlanes, ZPixmap);
    Check(pixels != nullptr, "native Clip capture");
    std::ofstream capture(argv[1], std::ios::binary);
    capture << "P6\n320 240\n255\n";
    for (unsigned y = 0; y < 240; ++y)
      for (unsigned x = 0; x < 320; ++x) {
        const auto pixel = XGetPixel(pixels, x, y);
        const char rgb[]{char(Channel(pixel, pixels->red_mask)),
                         char(Channel(pixel, pixels->green_mask)),
                         char(Channel(pixel, pixels->blue_mask))};
        capture.write(rgb, 3);
      }
    XDestroyImage(pixels);
    XCloseDisplay(display);
    Check(bool(capture), "native Clip capture write");
    std::cout << "PASS five live Clip stages, 2880 independent RGB samples, 20 compact GPU "
                 "instances, stable Play World\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
