#include "Nexora/Presentation/Surface.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#undef None

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace Nexora;
using Presentation::SurfaceStatus;
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
#if defined(NEXORA_TEST_VULKAN_LEAK_CONTROL)
#if defined(__clang__)
static_assert(__has_feature(address_sanitizer), "The leak control requires AddressSanitizer");
#elif !defined(__SANITIZE_ADDRESS__)
#error "The leak control requires AddressSanitizer"
#endif
[[gnu::noinline]] void InjectVulkanSanitizerLeak() {
  void *leaked = std::malloc(17);
  Require(leaked != nullptr, "positive-control allocation failed");
  asm volatile("" : : "r"(leaked) : "memory");
}
#endif
unsigned Channel(unsigned long pixel, unsigned long mask) {
  if (!mask)
    return 0;
  while (!(mask & 1)) {
    mask >>= 1;
    pixel >>= 1;
  }
  return static_cast<unsigned>((pixel & mask) * 255 / mask);
}
void CheckModifierTransitions(Display *display, ::Window native, Window::IWindowSystem &windows,
                              Window::WindowHandle handle) {
  struct Expected final {
    Window::Key key;
    bool down;
    Window::KeyModifiers modifiers;
  };
  std::vector<Expected> expected;
  const auto send = [&](KeySym symbol, Window::Key key, bool down, unsigned state,
                        Window::KeyModifiers modifiers) {
    XEvent event{};
    event.xkey.type = down ? KeyPress : KeyRelease;
    event.xkey.display = display;
    event.xkey.window = native;
    event.xkey.root = DefaultRootWindow(display);
    event.xkey.same_screen = True;
    event.xkey.keycode = XKeysymToKeycode(display, symbol);
    event.xkey.state = state;
    Require(XSendEvent(display, native, False, down ? KeyPressMask : KeyReleaseMask, &event) != 0,
            "X11 modifier event injection failed");
    expected.push_back({key, down, modifiers});
  };
  struct Family final {
    KeySym left, right;
    Window::Key leftKey, rightKey;
    unsigned mask;
    Window::KeyModifiers modifier;
  };
  const std::array families{Family{XK_Control_L, XK_Control_R, Window::Key::LeftControl,
                                   Window::Key::RightControl, ControlMask,
                                   Window::KeyModifiers::Control},
                            Family{XK_Shift_L, XK_Shift_R, Window::Key::LeftShift,
                                   Window::Key::RightShift, ShiftMask, Window::KeyModifiers::Shift},
                            Family{XK_Alt_L, XK_Alt_R, Window::Key::LeftAlt, Window::Key::RightAlt,
                                   Mod1Mask, Window::KeyModifiers::Alt},
                            Family{XK_Super_L, XK_Super_R, Window::Key::LeftSuper,
                                   Window::Key::RightSuper, Mod4Mask, Window::KeyModifiers::Super}};
  for (const auto &family : families) {
    send(family.left, family.leftKey, true, 0, family.modifier);
    send(family.right, family.rightKey, true, family.mask, family.modifier);
    send(family.left, family.leftKey, false, family.mask, family.modifier);
    send(family.right, family.rightKey, false, family.mask, Window::KeyModifiers::None);
  }
  send(XK_Shift_R, Window::Key::RightShift, true, 0, Window::KeyModifiers::Shift);
  XEvent focus{};
  focus.xfocus.type = FocusOut;
  focus.xfocus.display = display;
  focus.xfocus.window = native;
  focus.xfocus.mode = NotifyNormal;
  focus.xfocus.detail = NotifyNonlinear;
  Require(XSendEvent(display, native, False, FocusChangeMask, &focus) != 0,
          "X11 focus-loss injection failed");
  send(XK_Shift_L, Window::Key::LeftShift, true, 0, Window::KeyModifiers::Shift);
  send(XK_Shift_L, Window::Key::LeftShift, false, ShiftMask, Window::KeyModifiers::None);
  XSync(display, False);
  std::size_t received{};
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (received < expected.size() && std::chrono::steady_clock::now() < deadline) {
    for (const auto &event : windows.PumpEvents()) {
      if (event.window != handle || event.type != Window::WindowEventType::Key)
        continue;
      Require(received < expected.size(), "unexpected X11 key event");
      const auto &value = expected[received++];
      Require(event.value0 == static_cast<std::int32_t>(value.key) &&
                  (event.value1 != 0) == value.down && event.modifiers == value.modifiers,
              "X11 modifier transition kept a released key or dropped its held partner");
    }
    if (received < expected.size())
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  Require(received == expected.size(), "X11 modifier transition events did not arrive");
}
// Pixel readback belongs exclusively to this target-host test, never the render path.
void CheckPixels(Display *display, ::Window window, unsigned width, unsigned height,
                 bool translated, const std::filesystem::path &capture) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < deadline) {
    XSync(display, False);
    auto *image = XGetImage(display, window, 0, 0, width, height, AllPlanes, ZPixmap);
    Require(image != nullptr, "X11 scene readback failed");
    const auto center = XGetPixel(image, width / 2, height / 2);
    const auto right = XGetPixel(image, width * 3 / 4, height / 2);
    const auto green = Channel(center, image->green_mask);
    const auto rightGreen = Channel(right, image->green_mask);
    const bool valid = translated ? green < 100 && rightGreen > 180 : green > 180;
    if (valid && !capture.empty()) {
      std::ofstream file(capture, std::ios::binary);
      file << "P6\n" << width << ' ' << height << "\n255\n";
      for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) {
          const auto pixel = XGetPixel(image, x, y);
          const char rgb[] = {static_cast<char>(Channel(pixel, image->red_mask)),
                              static_cast<char>(Channel(pixel, image->green_mask)),
                              static_cast<char>(Channel(pixel, image->blue_mask))};
          file.write(rgb, sizeof(rgb));
        }
      Require(file.good(), "scene capture write failed");
    }
    XDestroyImage(image);
    if (valid)
      return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("scene pixels failed depth/material/transform acceptance");
}
void CheckViewportPixels(Display *display, ::Window window, unsigned width, unsigned height) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < deadline) {
    XSync(display, False);
    auto *image = XGetImage(display, window, 0, 0, width, height, AllPlanes, ZPixmap);
    Require(image != nullptr, "viewport readback failed");
    const auto inside = XGetPixel(image, width / 2, height / 2);
    const auto outside = XGetPixel(image, width / 8, height / 2);
    const bool valid =
        Channel(inside, image->green_mask) > 180 && Channel(outside, image->green_mask) < 80;
    XDestroyImage(image);
    if (valid)
      return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("scene viewport draw escaped its clipped render rectangle");
}

void CheckConcurrentPixels(Display *display, ::Window window, unsigned width, unsigned height) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < deadline) {
    XSync(display, False);
    auto *image = XGetImage(display, window, 0, 0, width, height, AllPlanes, ZPixmap);
    Require(image != nullptr, "concurrent viewport readback failed");
    const auto left = XGetPixel(image, width / 4, height / 2);
    const auto right = XGetPixel(image, width * 15 / 16, height / 2);
    const auto outside = XGetPixel(image, width / 2, height / 8);
    const bool valid =
        Channel(left, image->red_mask) > 180 && Channel(left, image->green_mask) < 100 &&
        Channel(right, image->green_mask) > 180 && Channel(right, image->red_mask) < 100 &&
        Channel(outside, image->blue_mask) > 220 && Channel(outside, image->red_mask) < 10;
    XDestroyImage(image);
    if (valid)
      return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("concurrent scene uploads aliased or lost UI pixels");
}

} // namespace

int main(int argc, char **argv) {
  try {
    auto windows = Window::CreateWindowSystem();
    Require(windows != nullptr, "X11 window system unavailable");
    const auto created = windows->Create({"Nexora Vulkan scene acceptance", 640, 480, true, false});
    Require(static_cast<bool>(created), "X11 window creation failed");
    Require(windows->Show(created.handle, true) == Window::WindowError::None, "show failed");
    auto *display = XOpenDisplay(nullptr);
    Require(display != nullptr, "X11 readback display unavailable");
    const auto native = reinterpret_cast<::Window>(windows->NativeHandle(created.handle));
    CheckModifierTransitions(display, native, *windows, created.handle);
    Presentation::SurfaceDescriptor descriptor{};
    descriptor.window = created.handle;
    descriptor.width = 640;
    descriptor.height = 480;
    descriptor.backend = Presentation::SurfaceBackend::Vulkan;
    descriptor.enableGpuTiming = true;
    auto surface = Presentation::CreateSurface(descriptor, *windows);
    Require(surface != nullptr, "Vulkan surface creation failed");
    std::array<Presentation::SceneVertex, 6> vertices{{
        {{-0.7F, -0.7F, 0.2F}, {0, 0, 1}},
        {{0.7F, -0.7F, 0.2F}, {0, 0, 1}},
        {{0, 0.7F, 0.2F}, {0, 0, 1}},
        {{-0.7F, -0.7F, 0.8F}, {1, 0, 0}},
        {{0.7F, -0.7F, 0.8F}, {1, 0, 0}},
        {{0, 0.7F, 0.8F}, {1, 0, 0}},
    }};
    std::array<std::uint16_t, 6> indices{0, 1, 2, 3, 4, 5};
    Presentation::SceneDrawData draw{};
    draw.vertices = vertices;
    draw.indices = indices;
    draw.light_direction[0] = draw.light_direction[1] = 0;
    draw.light_direction[2] = -1;
    draw.base_color[0] = draw.base_color[2] = 0.1F;
    draw.base_color[1] = 0.8F;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "draw without acquire accepted");
    unsigned width = 640, height = 480;
    bool previousSkin{};
    unsigned skinnedFrames{};
    for (unsigned frame = 0; frame < 12; ++frame) {
      if (frame == 4 || frame == 8) {
        width = frame == 4 ? 480 : 640;
        height = frame == 4 ? 360 : 480;
        Require(windows->Resize(created.handle, width, height) == Window::WindowError::None,
                "resize failed");
        // The event belongs to the application; the public surface consumes its published extent.
        Require(surface->NotifyWindowExtent(width, height) == SurfaceStatus::Ready,
                "extent failed");
      }
      static_cast<void>(windows->PumpEvents());
      Require(surface->Acquire() == SurfaceStatus::Ready, "scene acquire failed");
      if (frame == 4 || frame == 8) {
        const auto timing = surface->Diagnostics().gpuTiming;
        Require(timing.completedSubmission == frame && timing.completedFrames.graphics == frame &&
                    timing.completedFrames.skin == skinnedFrames &&
                    timing.completedFrames.compute <= skinnedFrames &&
                    timing.skinDispatched == previousSkin &&
                    (!timing.computeSubmitted || previousSkin) &&
                    (!timing.computeMilliseconds || timing.computeSubmitted),
                "Vulkan resize lost or misattributed the last skin submission");
        if (const auto &c = timing.pipelineStatistics)
          Require(!c->singleRenderPass && c->vertexInvocations &&
                      (!c->computeInvocations || !previousSkin || *c->computeInvocations > 0),
                  "pipeline counts do not match the scene draw");
        if (timing.computeOverlap)
          Require(timing.computeOverlap->concurrentComputePercent >= 0 &&
                      timing.computeOverlap->concurrentComputePercent <= 100,
                  "Vulkan overlap outside its measured range");
      }
      if (frame == 0) {
        Require(surface->Acquire() == SurfaceStatus::InvalidDescriptor,
                "duplicate acquire accepted");
        auto invalid = draw;
        invalid.model_view_projection[0] = std::numeric_limits<float>::quiet_NaN();
        Require(surface->DrawScene(invalid) == SurfaceStatus::InvalidDescriptor,
                "nonfinite matrix accepted");
        indices[0] = 6;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "invalid index accepted");
        indices[0] = 0;
        invalid = draw;
        invalid.indices = std::span(indices).first(2);
        Require(surface->DrawScene(invalid) == SurfaceStatus::InvalidDescriptor,
                "incomplete triangle accepted");
        SurfaceStatus wrongThread{};
        std::thread other([&] { wrongThread = surface->DrawScene(draw); });
        other.join();
        Require(wrongThread == SurfaceStatus::WrongThread, "wrong thread accepted");
        Require(surface->Diagnostics().sceneDrawCalls == 0, "invalid draws changed counters");
      }
      const bool translated = frame % 2 != 0;
      // Exercise both sides of the resize. The same pixel expectations apply
      // whether the blend runs on the GPU or the model matrix translates.
      auto packet = draw;
      std::array<Presentation::SceneSkinJoint, 2> palette{};
      std::array<Presentation::SceneSkinWeights, 6> weights{};
      if (translated && frame < 8 && surface->PrepareSceneSkinning()) {
        for (auto &joint : palette) {
          joint.transform[0] = joint.transform[5] = joint.transform[10] = joint.transform[15] = 1;
          joint.inverse = joint.transform;
        }
        palette[1].transform[12] = 1.5F;
        palette[1].inverse[12] = -1.5F;
        for (auto &entry : weights) {
          entry.joints[1] = 1;
          entry.weights[0] = entry.weights[1] = 0.5F;
        }
        packet.skinPalette = palette;
        packet.skinWeights = weights;
      } else
        packet.model_view_projection[3] = translated ? 0.75F : 0.0F;
      // Reverse triangle order on alternate pairs; both orders must preserve the near lit face.
      indices = frame % 4 < 2 ? std::array<std::uint16_t, 6>{0, 1, 2, 3, 4, 5}
                              : std::array<std::uint16_t, 6>{3, 4, 5, 0, 1, 2};
      Require(surface->DrawScene(packet) == SurfaceStatus::Ready,
              "native indexed scene draw failed");
      Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
              "duplicate draw accepted");
      const std::vector<std::byte> composite(static_cast<std::size_t>(width) * height * 4);
      Require(surface->CompositeRgba8(composite, width, height) == SurfaceStatus::InvalidDescriptor,
              "scene/composite mixing accepted");
      Require(surface->RenderUi({}) == SurfaceStatus::InvalidDescriptor,
              "empty UI geometry accepted");
      Require(surface->Present() == SurfaceStatus::Ready, "scene present failed");
      previousSkin = !packet.skinPalette.empty();
      skinnedFrames += previousSkin;
      const auto capture =
          argc == 2 && frame == 10 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
      CheckPixels(display, native, width, height, translated, capture);
    }
    draw.model_view_projection[3] = 0;
    draw.viewport = {width / 4, height / 4, width / 2, height / 2};
    Require(surface->Acquire() == SurfaceStatus::Ready, "viewport acquire failed");
    auto invalidViewport = draw;
    invalidViewport.viewport = {width - 10, 0, 20, height};
    Require(surface->DrawScene(invalidViewport) == SurfaceStatus::InvalidDescriptor,
            "out-of-bounds scene viewport accepted");
    invalidViewport.viewport = {0, 0, 0, height};
    Require(surface->DrawScene(invalidViewport) == SurfaceStatus::InvalidDescriptor,
            "zero-width scene viewport accepted");
    invalidViewport = draw;
    invalidViewport.offscreen = true;
    Require(surface->DrawScene(invalidViewport) == SurfaceStatus::InvalidDescriptor,
            "partial offscreen scene viewport accepted");
    Require(surface->DrawScene(draw) == SurfaceStatus::Ready,
            "bounded native scene viewport draw failed");
    Require(surface->Present() == SurfaceStatus::Ready, "viewport present failed");
    CheckViewportPixels(display, native, width, height);
    draw.viewport = {};
    // Scene and Game each need an independent bounded upload after the single UI pass.
    {
      const auto w = static_cast<float>(width), h = static_cast<float>(height);
      const std::array<Presentation::UiVertex, 4> uiVertices{{{{0, 0}, {0, 0}, 0xffff0000U},
                                                              {{w, 0}, {0, 0}, 0xffff0000U},
                                                              {{w, h}, {0, 0}, 0xffff0000U},
                                                              {{0, h}, {0, 0}, 0xffff0000U}}};
      const std::array<std::uint16_t, 6> uiIndices{0, 1, 2, 0, 2, 3};
      const std::array uiCommands{Presentation::UiDrawCommand{0, 0, width, height, 901, 6, 0, 0}};
      const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                           std::byte{255}};
      const std::array uiUploads{Presentation::UiTextureUpload{901, 1, 1, 4, white}};
      const Presentation::UiDrawData ui{uiVertices, std::as_bytes(std::span(uiIndices)), uiCommands,
                                        uiUploads};
      Require(surface->Acquire() == SurfaceStatus::Ready, "concurrent viewport acquire failed");
      Require(surface->RenderUi(ui) == SurfaceStatus::Ready, "concurrent viewport UI failed");
      auto left = draw, right = draw;
      left.viewport = {0, height / 4, width / 2, height / 2};
      right.viewport = {width / 2, height / 4, width - width / 2, height / 2};
      left.base_color[0] = 0.8F;
      left.base_color[1] = 0.1F;
      Require(surface->DrawScene(left) == SurfaceStatus::Ready, "first concurrent scene failed");
      Require(surface->DrawScene(left) == SurfaceStatus::InvalidDescriptor,
              "overlapping view consumed second admission");
      auto shifted = vertices;
      for (auto &vertex : shifted)
        vertex.position[0] += 0.9F;
      right.vertices = shifted;
      Require(surface->DrawScene(right) == SurfaceStatus::Ready,
              "second bounded Scene/Game viewport is unavailable");
      Require(surface->DrawScene(right) == SurfaceStatus::InvalidDescriptor,
              "third scene viewport accepted");
      Require(surface->Present() == SurfaceStatus::Ready, "concurrent viewport present failed");
      CheckConcurrentPixels(display, native, width, height);
    }
    // One triangle upload, two hardware instances, with independent transforms and tints.
    // Three uint16 indices also exercise the instance-buffer's four-byte alignment.
    std::array<Presentation::SceneInstance, 2> instances{
        {{{-0.5F, 0, 0}, {0.4F, 0.8F, 1}, {1, 0, 0, 1}},
         {{0.5F, 0, 0}, {0.4F, 0.8F, 1}, {0, 1, 0, 1}}}};
    draw.vertices = std::span(vertices).first(3);
    indices = {0, 1, 2, 3, 4, 5};
    draw.indices = std::span(indices).first(3);
    draw.instances = instances;
    draw.model_view_projection[3] = 0;
    draw.base_color[0] = draw.base_color[1] = draw.base_color[2] = 0.8F;
    Require(surface->Acquire() == SurfaceStatus::Ready, "instance acquire failed");
    instances[0].scale[0] = 0;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "zero instance scale accepted");
    instances[0].scale[0] = 0.4F;
    instances[0].translation[0] = std::numeric_limits<float>::infinity();
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "nonfinite instance accepted");
    instances[0].translation[0] = -0.5F;
    instances[0].rotation[3] = 0.0F;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "non-unit instance rotation accepted");
    instances[0].rotation[3] = 1.0F;
    const std::vector<Presentation::SceneInstance> excessive(4097);
    auto invalidInstances = draw;
    invalidInstances.instances = excessive;
    Require(surface->DrawScene(invalidInstances) == SurfaceStatus::InvalidDescriptor,
            "unbounded instances accepted");
    Require(surface->DrawScene(draw) == SurfaceStatus::Ready,
            "native hardware instance draw failed");
    Require(surface->Present() == SurfaceStatus::Ready, "instance present failed");
    bool instancePixels = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!instancePixels && std::chrono::steady_clock::now() < deadline) {
      XSync(display, False);
      auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
      Require(image != nullptr, "instance readback failed");
      const auto left = XGetPixel(image, width / 4, height / 2);
      const auto right = XGetPixel(image, width * 3 / 4, height / 2);
      instancePixels =
          Channel(left, image->red_mask) > 150 && Channel(left, image->green_mask) < 20 &&
          Channel(right, image->green_mask) > 150 && Channel(right, image->red_mask) < 20;
      XDestroyImage(image);
      if (!instancePixels)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    Require(instancePixels, "independent instance transform/tint pixels failed");
    // Distinct geometry ranges use distinct instance ranges in the same native depth pass.
    // Drawing every triangle with every instance would color both shapes alike; ignoring either
    // offset therefore fails the actual pixel check below.
    std::array<Presentation::SceneVertex, 6> batchVertices{};
    for (std::size_t i = 0; i < batchVertices.size(); ++i) {
      batchVertices[i] = vertices[i % 3];
      const auto corner = i % 3;
      batchVertices[i].position[0] = (i < 3 ? -0.5F : 0.5F) + (corner == 0   ? -0.3F
                                                               : corner == 1 ? 0.3F
                                                                             : 0.0F);
      batchVertices[i].position[1] = corner == 2 ? 0.8F : -0.8F;
    }
    std::array<Presentation::SceneInstance, 2> batchInstances{};
    batchInstances[0].color[1] = batchInstances[0].color[2] = 0;
    batchInstances[1].color[0] = batchInstances[1].color[2] = 0;
    std::array batchRanges{Presentation::SceneMeshBatch{0, 3, 0, 1},
                           Presentation::SceneMeshBatch{3, 3, 1, 1}};
    draw.vertices = batchVertices;
    draw.indices = indices;
    draw.instances = batchInstances;
    draw.batches = batchRanges;
    Require(surface->Acquire() == SurfaceStatus::Ready, "mesh batches acquire failed");
    batchRanges[1].firstIndex = UINT32_MAX;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "overflowing mesh index range accepted");
    batchRanges[1].firstIndex = 3;
    batchRanges[1].firstInstance = 2;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "out-of-range mesh instances accepted");
    batchRanges[1].firstInstance = 1;
    batchRanges[1].indexCount = 2;
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "incomplete batch triangle accepted");
    batchRanges[1].indexCount = 3;
    Require(surface->DrawScene(draw) == SurfaceStatus::Ready, "native mesh batches draw failed");
    Require(surface->Present() == SurfaceStatus::Ready, "mesh batches present failed");
    bool batchPixels = false;
    const auto batchDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!batchPixels && std::chrono::steady_clock::now() < batchDeadline) {
      XSync(display, False);
      auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
      Require(image != nullptr, "mesh batches readback failed");
      const auto left = XGetPixel(image, width / 4, height / 2);
      const auto right = XGetPixel(image, width * 3 / 4, height / 2);
      batchPixels = Channel(left, image->red_mask) > 150 && Channel(left, image->green_mask) < 20 &&
                    Channel(right, image->green_mask) > 150 && Channel(right, image->red_mask) < 20;
      XDestroyImage(image);
      if (!batchPixels)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    Require(batchPixels, "mesh geometry/instance ranges did not produce independent pixels");
    // Neutral instance tints isolate material colors and texture selection from instancing.
    batchInstances = {};
    std::array<Presentation::SceneMaterial, 2> materials{
        {{{0.8F, 0, 0, 1}, 0}, {{0, 0.8F, 0, 1}, 0}}};
    draw.materials = materials;
    batchRanges[0].materialIndex = 0;
    batchRanges[1].materialIndex = 1;
    const std::array<std::byte, 4> red{std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255}};
    const std::array<std::byte, 4> green{std::byte{0}, std::byte{255}, std::byte{0},
                                         std::byte{255}};
    const std::array textureUploads{Presentation::UiTextureUpload{21, 1, 1, 4, red},
                                    Presentation::UiTextureUpload{22, 1, 1, 4, green}};
    for (unsigned materialFrame = 0; materialFrame < 5; ++materialFrame) {
      if (materialFrame == 1) {
        materials[0] = {{0.8F, 0.8F, 0.8F, 1}, 21};
        materials[1] = {{0.8F, 0.8F, 0.8F, 1}, 22};
        draw.textureUploads = textureUploads;
      } else if (materialFrame > 1) {
        draw.textureUploads = {}; // Immutable texture generations survive frame-slot reuse.
      }
      draw.offscreen = materialFrame % 2 != 0;
      Require(surface->Acquire() == SurfaceStatus::Ready, "material acquire failed");
      if (materialFrame == 0) {
        const auto retained = surface->Diagnostics().sceneDrawCalls;
        batchRanges[1].materialIndex = 2;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "out-of-range material accepted");
        batchRanges[1].materialIndex = 1;
        materials[1].textureId = 987;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "missing material texture accepted");
        materials[1].textureId = 0;
        materials[1].baseColor[3] = 0.5F;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "unsupported material alpha accepted");
        materials[1].baseColor[3] = 1;
        Require(surface->Diagnostics().sceneDrawCalls == retained,
                "invalid materials changed scene counters");
      }
      Require(surface->DrawScene(draw) == SurfaceStatus::Ready, "material draw failed");
      if (draw.offscreen)
        Require(surface->CompositeScene() == SurfaceStatus::Ready, "material composite failed");
      Require(surface->Present() == SurfaceStatus::Ready, "material present failed");
      bool rangePixels = false;
      const auto rangeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      while (!rangePixels && std::chrono::steady_clock::now() < rangeDeadline) {
        XSync(display, False);
        auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
        Require(image != nullptr, "mesh batches readback failed");
        const auto left = XGetPixel(image, width / 4, height / 2);
        const auto right = XGetPixel(image, width * 3 / 4, height / 2);
        rangePixels =
            Channel(left, image->red_mask) > 150 && Channel(left, image->green_mask) < 20 &&
            Channel(right, image->green_mask) > 150 && Channel(right, image->red_mask) < 20;
        XDestroyImage(image);
        if (!rangePixels)
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      Require(rangePixels, "mesh geometry/instance ranges did not produce independent pixels");
    }
    draw.materials = {};
    draw.textureUploads = {};
    draw.offscreen = false;
    draw.vertices = std::span(vertices).first(3);
    draw.indices = std::span(indices).first(3);
    draw.instances = instances;
    draw.batches = {};
    instances[0].rotation[1] = 1.0F;
    instances[0].rotation[3] = 0.0F;
    Require(surface->Acquire() == SurfaceStatus::Ready, "rotation acquire failed");
    Require(surface->DrawScene(draw) == SurfaceStatus::Ready, "rotated instance draw failed");
    Require(surface->Present() == SurfaceStatus::Ready, "rotation present failed");
    bool rotationPixels = false;
    const auto rotationDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!rotationPixels && std::chrono::steady_clock::now() < rotationDeadline) {
      XSync(display, False);
      auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
      Require(image != nullptr, "rotation readback failed");
      const auto left = XGetPixel(image, width / 4, height / 2);
      const auto right = XGetPixel(image, width * 3 / 4, height / 2);
      rotationPixels =
          Channel(left, image->red_mask) < 80 && Channel(right, image->green_mask) > 150;
      XDestroyImage(image);
      if (!rotationPixels)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    Require(rotationPixels, "rotated instance pixels did not change lighting");
    // Mirrored/sheared instance versus independently baked geometry and normals. Both halves
    // must have identical interior pixels; a TRS approximation or A*n normal fails this oracle.
    std::array<Presentation::SceneVertex, 6> affineVertices;
    for (std::size_t i = 0; i < 3; ++i) {
      affineVertices[i] = vertices[i];
      for (auto &value : affineVertices[i].normal)
        value = 1;
      const auto &p = vertices[i].position;
      affineVertices[i + 3] = {
          {-0.4F * p[0] + 0.2F * p[1] + 0.5F, 0.6F * p[1], 0.15F * p[0] + p[2] + 0.2F},
          {-2.125F, 2.375F, 1}};
    }
    std::array<Presentation::SceneInstance, 2> affineInstances;
    affineInstances[0].model_transform =
        std::array<float, 16>{-0.4F, 0.2F, 0, -0.5F, 0, 0.6F, 0, 0, 0.15F, 0, 1, 0.2F, 0, 0, 0, 1};
    affineInstances[0].translation[0] = std::numeric_limits<float>::quiet_NaN();
    affineInstances[0].scale[0] = 0; // The exact affine override owns the transform.
    const std::array affineBatches{Presentation::SceneMeshBatch{0, 3, 0, 1},
                                   Presentation::SceneMeshBatch{3, 3, 1, 1}};
    auto affineDraw = draw;
    affineDraw.vertices = affineVertices;
    affineDraw.indices = indices;
    affineDraw.instances = affineInstances;
    affineDraw.batches = affineBatches;
    for (const auto normalScale : {1.0F, 1e-25F, 1e25F}) {
      // Scale only normal inputs so geometry remains visible; compare tiny and huge normals
      // with the same baked reference to catch normalization overflow/underflow on the GPU.
      for (std::size_t i = 0; i < 3; ++i)
        for (auto &value : affineVertices[i].normal)
          value = normalScale;
      Require(surface->Acquire() == SurfaceStatus::Ready, "affine acquire failed");
      const auto validMatrix = *affineInstances[0].model_transform;
      for (const auto badIndex : {0, 12, 15}) {
        (*affineInstances[0].model_transform)[badIndex] = std::numeric_limits<float>::infinity();
        Require(surface->DrawScene(affineDraw) == SurfaceStatus::InvalidDescriptor,
                "malformed affine matrix consumed a scene submission");
        affineInstances[0].model_transform = validMatrix;
      }
      (*affineInstances[0].model_transform)[5] = 0;
      Require(surface->DrawScene(affineDraw) == SurfaceStatus::InvalidDescriptor,
              "singular affine matrix accepted");
      affineInstances[0].model_transform = validMatrix;
      Require(surface->DrawScene(affineDraw) == SurfaceStatus::Ready &&
                  surface->Present() == SurfaceStatus::Ready,
              "valid affine draw failed after rejected matrices");
      bool affinePixels = false;
      const auto affineDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      while (!affinePixels && std::chrono::steady_clock::now() < affineDeadline) {
        XSync(display, False);
        auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
        Require(image != nullptr, "affine pixel readback failed");
        affinePixels = true;
        for (const int dy : {-1, 0, 1})
          for (const int dx : {-1, 0, 1}) {
            const auto left = XGetPixel(image, width / 4 + dx * int(width / 40),
                                        height / 2 + dy * int(height / 20));
            const auto right = XGetPixel(image, width * 3 / 4 + dx * int(width / 40),
                                         height / 2 + dy * int(height / 20));
            for (const auto mask : {image->red_mask, image->green_mask, image->blue_mask}) {
              const auto a = Channel(left, mask), b = Channel(right, mask);
              affinePixels &= a > 100 && a < 190 && std::abs(int(a) - int(b)) <= 2;
            }
          }
        XDestroyImage(image);
        if (!affinePixels)
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      Require(affinePixels,
              "affine instance differs from baked geometry or inverse-transpose lighting");
    }
    const std::array<std::byte, 8> texels{std::byte{255}, std::byte{0},  std::byte{0},
                                          std::byte{255}, std::byte{0},  std::byte{255},
                                          std::byte{0},   std::byte{255}};
    std::array<Presentation::UiTextureUpload, 1> uploads{{{7, 2, 1, 8, texels}}};
    draw.instances = {};
    draw.textureId = 7;
    draw.offscreen = true;
    draw.textureUploads = uploads;
    for (unsigned materialFrame = 0; materialFrame < 3; ++materialFrame) {
      const bool expectGreen = materialFrame == 2;
      if (expectGreen) {
        width = 480;
        height = 360;
        Require(windows->Resize(created.handle, width, height) == Window::WindowError::None,
                "material resize failed");
        Require(surface->NotifyWindowExtent(width, height) == SurfaceStatus::Ready,
                "material extent failed");
      }
      static_cast<void>(windows->PumpEvents());
      for (auto &vertex : vertices) {
        vertex.uv[0] = expectGreen ? 0.75F : 0.25F;
        vertex.uv[1] = 0.5F;
      }
      Require(surface->Acquire() == SurfaceStatus::Ready, "material acquire failed");
      if (materialFrame == 0) {
        auto invalidTexture = draw;
        invalidTexture.textureId = 99;
        Require(surface->DrawScene(invalidTexture) == SurfaceStatus::InvalidDescriptor,
                "unknown material texture accepted");
        uploads[0].rowPitch = 4;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "malformed material row pitch accepted");
        uploads[0].rowPitch = 8;
        uploads[0].width = 1025;
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "unbounded material extent accepted");
        uploads[0].width = 2;
        vertices[0].uv[0] = std::numeric_limits<float>::quiet_NaN();
        Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
                "nonfinite UV accepted");
        vertices[0].uv[0] = 0.25F;
      }
      const auto beforeUploads = surface->Diagnostics().sceneTextureUploads;
      Require(surface->DrawScene(draw) == SurfaceStatus::Ready, "native material draw failed");
      if (materialFrame > 0)
        Require(surface->Diagnostics().sceneTextureUploads == beforeUploads,
                "immutable material texture was reuploaded after frame reuse/resize");
      Require(surface->Present() == SurfaceStatus::InvalidDescriptor,
              "uncomposited offscreen present accepted");
      Require(surface->RenderUi({}) == SurfaceStatus::InvalidDescriptor,
              "UI before offscreen composite accepted");
      Require(surface->CompositeScene() == SurfaceStatus::Ready,
              "native GPU scene composite failed");
      Require(surface->CompositeScene() == SurfaceStatus::InvalidDescriptor,
              "duplicate scene composite accepted");
      Require(surface->Present() == SurfaceStatus::Ready, "material present failed");
      bool materialPixels = false;
      const auto materialDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      while (!materialPixels && std::chrono::steady_clock::now() < materialDeadline) {
        XSync(display, False);
        auto *image = XGetImage(display, native, 0, 0, width, height, AllPlanes, ZPixmap);
        Require(image != nullptr, "material readback failed");
        const auto center = XGetPixel(image, width / 2, height / 2);
        const auto redChannel = Channel(center, image->red_mask);
        const auto greenChannel = Channel(center, image->green_mask);
        materialPixels = expectGreen ? greenChannel > 150 && redChannel < 20
                                     : redChannel > 150 && greenChannel < 20;
        XDestroyImage(image);
        if (!materialPixels)
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      Require(materialPixels, "UV texture sampling/resize pixels failed");
    }
    const auto diagnostics = surface->Diagnostics();
    Require(diagnostics.device.name[0] != '\0' && diagnostics.device.name.back() == '\0' &&
                diagnostics.device.deviceIdsAvailable &&
                diagnostics.device.driverVersionFormat ==
                    Nexora::Presentation::DriverVersionFormat::VulkanRaw,
            "selected Vulkan device identity missing");
    if (diagnostics.gpuTiming.source == Presentation::GpuTimingSource::VulkanTimestamps)
      Require(diagnostics.gpuTiming.completedSubmission > 0 && diagnostics.gpuTiming.milliseconds &&
                  std::isfinite(*diagnostics.gpuTiming.milliseconds) &&
                  *diagnostics.gpuTiming.milliseconds >= 0,
              "real completed Vulkan query timing unavailable or invalid");
    Require(diagnostics.sceneDrawCalls == 29 && diagnostics.sceneInstances == 40 &&
                diagnostics.acquiredFrames == 28 && diagnostics.presentedFrames == 28 &&
                diagnostics.resizeGenerations == 3 && diagnostics.sceneTextureUploads == 4 &&
                diagnostics.sceneOffscreenDrawCalls == 5 && diagnostics.sceneComposites == 5,
            "native scene counters or resize evidence mismatch");
    Require(surface->Acquire() == SurfaceStatus::Ready, "abandoned frame acquire failed");
    Require(surface->DrainAndDestroy() == SurfaceStatus::Ready, "scene teardown failed");
    Require(
        surface->Diagnostics().gpuTiming.completedSubmission == 28 &&
            surface->Diagnostics().gpuTiming.completedFrames.graphics == 28 &&
            (!surface->Diagnostics().gpuTiming.milliseconds ||
             std::isfinite(*surface->Diagnostics().gpuTiming.milliseconds)),
        "drain did not collect latest completed submission or abandoned recording changed timing");
    Require(surface->Diagnostics().device.name == diagnostics.device.name,
            "device identity lost during drain");
    Require(surface->DrawScene(draw) == SurfaceStatus::InvalidDescriptor,
            "draw after abandoned-frame teardown accepted");
    Require(surface->Acquire() == SurfaceStatus::SurfaceLost, "acquire after teardown accepted");
    Require(surface->DrainAndDestroy() == SurfaceStatus::Ready, "scene teardown not idempotent");
    surface.reset();
    XCloseDisplay(display);
    Require(windows->Destroy(created.handle) == Window::WindowError::None,
            "window teardown failed");
    std::cout << "PASS: 29 scene submissions including concurrent viewports, affine mesh/normal "
                 "oracles, mesh batches, "
                 "independent batch materials, rotated native instances and UV "
                 "texture pixels, "
                 "depth-order invariance, lighting, matrix translation, "
                 "3 resize generations, immutable texture reuse, invalid-input containment and "
                 "ordered teardown\n";
#if defined(NEXORA_TEST_VULKAN_LEAK_CONTROL)
    std::cout.flush();
    InjectVulkanSanitizerLeak();
#endif
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
