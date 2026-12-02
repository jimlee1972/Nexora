#include "EditorImGuiTestAccess.h"
#include "Nexora/EditorImGui/EditorImGui.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace {
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
Window FindWindow(Display *display, Window parent) {
  char *name{};
  if (XFetchName(display, parent, &name) && name) {
    const bool found = std::string_view(name) == "Editor Sprite mask DPI";
    XFree(name);
    if (found)
      return parent;
  }
  Window root{}, previous{}, *children{};
  unsigned count{};
  if (!XQueryTree(display, parent, &root, &previous, &children, &count))
    return 0;
  Window found{};
  for (unsigned i = 0; i < count && !found; ++i)
    found = FindWindow(display, children[i]);
  if (children)
    XFree(children);
  return found;
}
unsigned Channel(unsigned long value, unsigned long mask) {
  while (mask && !(mask & 1)) {
    value >>= 1;
    mask >>= 1;
  }
  return mask ? (value & mask) * 255 / mask : 0;
}
void Run(const std::filesystem::path &capture) {
  using namespace nexora::editor;
  using namespace nexora::editor::imgui;
  using namespace Nexora::Presentation;
  EditorImGuiHost host;
  ProductShell shell;
  const std::array white{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};
  const auto texture = host.RegisterNativeTexture(1, 1, white);
  Check(texture != 0, "mask texture");
  auto surface = CreateRenderSurface({"Editor Sprite mask DPI", 960, 640});
  Check(bool(surface), "native surface");
  Display *display = XOpenDisplay(nullptr);
  Check(display != nullptr, "native display");
  for (const float dpi : {1.F, 2.F}) {
    bool passed{};
    unsigned presented{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
      if (surface.surface->BeginFrame() != SurfaceStatus::Ready)
        continue;
      host.SetDisplay(960 / dpi, 640 / dpi, dpi);
      host.ProcessEvents(surface.surface->Events());
      host.BeginFrame();
      host.DrawProductShell(shell);
      auto *list = ImGui::GetForegroundDrawList();
      list->AddRectFilled({30, 70}, {260, 220}, IM_COL32(0, 0, 0, 255));
      auto mask = std::make_shared<SpriteMaskStack>();
      mask->count = mask->interaction = 1;
      mask->textures[0] = texture;
      mask->layers[0].u = {1.F / (80 * dpi), 0, -.5F, .5F};
      mask->layers[0].v = {0, 1.F / (80 * dpi), -1, .5F};
      mask->layers[0].parameters[2] = 4;
      std::vector<UiVertex> vertices;
      const auto quad = [&](float left, float right, std::uint32_t color) {
        for (const auto point :
             std::array<ImVec2, 4>{{{left, 80}, {right, 80}, {right, 160}, {left, 160}}})
          vertices.push_back({{point.x * dpi, point.y * dpi}, {.5F, .5F}, color});
      };
      quad(40, 200, IM_COL32(255, 0, 0, 255));
      quad(180, 200, IM_COL32(0, 255, 0, 255));
      const std::array<std::uint32_t, 12> indices{0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
      std::array<UiDrawCommand, 2> commands;
      for (auto &command : commands) {
        command.elementCount = 6;
        command.textureId = texture;
        command.clipWidth = static_cast<std::uint32_t>(220 * dpi);
        command.clipHeight = static_cast<std::uint32_t>(180 * dpi);
      }
      commands[0].spriteMask = mask;
      commands[1].indexOffset = 6;
      const UiDrawData packet{vertices, std::as_bytes(std::span(indices)), commands, {}, true};
      Check(EditorImGuiTestAccess::DrawGameSpriteProbe(
                host, packet,
                {static_cast<unsigned>(20 * dpi), static_cast<unsigned>(30 * dpi),
                 static_cast<unsigned>(220 * dpi), static_cast<unsigned>(180 * dpi)}),
            "main Game Sprite translation");
      static_cast<void>(host.EndFrame());
      Check(host.Render(*surface.surface, 960, 640) == SurfaceStatus::Ready &&
                surface.surface->EndFrame() == SurfaceStatus::Ready,
            "native mask presentation");
      ++presented;
      XSync(display, False);
      const auto window = FindWindow(display, DefaultRootWindow(display));
      if (!window)
        continue;
      auto *image = XGetImage(display, window, 0, 0, 960, 640, AllPlanes, ZPixmap);
      Check(image != nullptr, "native readback");
      const auto inside = XGetPixel(image, int(80 * dpi), int(130 * dpi));
      const auto outside = XGetPixel(image, int(180 * dpi), int(130 * dpi));
      const auto unmasked = XGetPixel(image, int(210 * dpi), int(130 * dpi));
      passed = presented >= 4 && Channel(inside, image->red_mask) > 250 &&
               Channel(inside, image->green_mask) < 3 && Channel(outside, image->red_mask) < 3 &&
               Channel(outside, image->green_mask) < 3 &&
               Channel(unmasked, image->green_mask) > 250 && Channel(unmasked, image->red_mask) < 3;
      if ((passed || std::chrono::steady_clock::now() >= deadline) && !capture.empty()) {
        std::cout << "dpi=" << dpi << " inside=" << Channel(inside, image->red_mask) << ','
                  << Channel(inside, image->green_mask)
                  << " outside=" << Channel(outside, image->red_mask) << ','
                  << Channel(outside, image->green_mask)
                  << " reset=" << Channel(unmasked, image->red_mask) << ','
                  << Channel(unmasked, image->green_mask) << '\n';
        const auto file =
            capture.parent_path() / (capture.stem().string() + (dpi == 1 ? "-1x.ppm" : "-2x.ppm"));
        std::ofstream output(file, std::ios::binary);
        output << "P6\n960 640\n255\n";
        for (int y = 0; y < 640; ++y)
          for (int x = 0; x < 960; ++x) {
            const auto pixel = XGetPixel(image, x, y);
            const char rgb[]{char(Channel(pixel, image->red_mask)),
                             char(Channel(pixel, image->green_mask)),
                             char(Channel(pixel, image->blue_mask))};
            output.write(rgb, 3);
          }
        Check(bool(output), "native capture write");
      }
      XDestroyImage(image);
      if (!passed)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    } while (!passed && std::chrono::steady_clock::now() < deadline);
    Check(passed, "GUI mask coverage, reset or DPI conversion differs from pixel oracle");
  }
  if (!capture.empty())
    std::filesystem::copy_file(capture.parent_path() / (capture.stem().string() + "-2x.ppm"),
                               capture, std::filesystem::copy_options::overwrite_existing);
  XCloseDisplay(display);
  Check(surface.surface->DrainAndDestroy() == SurfaceStatus::Ready, "native teardown");
}
} // namespace
int main(int argc, char **argv) {
  try {
    Run(argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{});
    std::cout << "PASS actual Editor GUI mask pixels/reset at 1x/2x DPI\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
