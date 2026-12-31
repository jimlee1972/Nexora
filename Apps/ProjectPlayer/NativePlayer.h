#pragma once

#include "../Common/PlayerGpuBudget.h"
#include "../Common/PlayerMeshLod.h"
#include "GameplayPlayer.h"
#include "GpuInspection.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "PlayerControl.h"
#include "StaticView.h"

#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace nexora::player {

struct NativeOptions final {
  Nexora::Presentation::SurfaceBackend backend{Nexora::Presentation::SurfaceBackend::Automatic};
  std::filesystem::path save_directory;
  std::filesystem::path atlas_directory;
  std::filesystem::path gpu_trace;
  std::filesystem::path
      gameplay_module; // Explicit trusted executable code; never package discovery.
  std::vector<std::filesystem::path> reload_module;
  bool gpu_profile{}, capture_frame{}, control{}, resume_replacement{};
  std::uint32_t maximum_frames{}; // Zero runs until a real close request.
};

inline int RunNative(const runtime::LoadedStaticProject &project, NativeOptions options) {
  using namespace Nexora::Presentation;
  std::string error;
  auto view = PrepareStaticView(project, &error);
  if (!view) {
    std::cerr << "Native StaticView admission failed: " << error << '\n';
    return 1;
  }
  PlayerGameplay gameplay;
  runtime::GameplayModuleHost module(gameplay.Host());
  const bool has_gameplay = !options.gameplay_module.empty();
  const bool active_world = has_gameplay || options.control;
  if ((active_world && !gameplay.Initialize(project, options.save_directory)) ||
      (has_gameplay && !options.resume_replacement && !module.Load(options.gameplay_module))) {
    std::cerr << "ProjectPlayer gameplay initialization failed\n";
    return 1;
  }
  const auto created =
      CreateRenderSurface({.title = "Nexora Project Player",
                           .width = 960,
                           .height = 640,
                           .backend = options.backend,
                           .enableGpuTiming = options.gpu_profile || options.control,
                           .gpuMemory = {.automatic = true, .sparseAtlases = true},
                           .budgetRecovery = SurfaceBudgetRecovery::Resize,
                           .enableFrameCapture = options.capture_frame || options.control});
  if (!created) {
    std::cerr << "Native ProjectPlayer unavailable: " << created.reason << '\n';
    return 1;
  }
  struct UnloadBeforeSurface final {
    runtime::GameplayModuleHost &module;
    ~UnloadBeforeSurface() { module.Unload(); }
  } unload_before_surface{module};
  auto &surface = *created.surface;
  PlayerGpuBudget gpuBudget;
  GpuInspection inspection;
  PlayerControl control(options.resume_replacement);
  control.tools.staticItems = project.RenderItems();
  PlayerMeshLod meshLod;
  std::uint64_t frames{};
  bool failed{};
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  std::uint64_t reported_resize = UINT64_MAX;
  auto previous_tick = std::chrono::steady_clock::now();
  double accumulator{}, audio_accumulator{};
  constexpr double fixed_delta = 1.0 / 60.0;
  while (!options.maximum_frames || frames < options.maximum_frames) {
    if (options.control && !control.Next(gameplay, module, surface, gpuBudget, inspection,
                                         options.reload_module, true))
      break;
    if (options.maximum_frames && std::chrono::steady_clock::now() > deadline) {
      std::cerr << "Native ProjectPlayer stalled beyond its bounded run deadline\n";
      failed = true;
      break;
    }
    if (frames + 1 == options.maximum_frames &&
        !inspection.StartTrace(surface, gpuBudget, options.gpu_trace)) {
      failed = true;
      break;
    }
    const auto acquired = gpuBudget.Begin(surface, [] {});
    if (surface.CloseRequested())
      break;
    // BeginFrame owns a fresh event batch even when presentation is suspended.
    // Consume focus/release events before a retry can replace that batch.
    if (has_gameplay && !options.control)
      gameplay.CaptureNativeInput(surface);
    const auto action = RecoveryAction(acquired);
    if (action == SurfaceAction::Suspend || action == SurfaceAction::RecreateSurface) {
      // Acquisition owns swapchain recreation and bounded device replacement.
      if (options.maximum_frames && std::chrono::steady_clock::now() > deadline) {
        std::cerr << "Native ProjectPlayer did not present within its bounded run deadline\n";
        failed = true;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    if (action != SurfaceAction::Render) {
      std::cerr << "Native ProjectPlayer acquire failed: " << ToString(acquired) << '\n';
      failed = true;
      break;
    }
    if (options.control && !control.Apply(gameplay, surface.FrameInfo())) {
      std::cerr << "Controlled gameplay failed\n";
      failed = true;
      break;
    }
    if (has_gameplay && (!options.control || control.Advance())) {
      const auto now = std::chrono::steady_clock::now();
      const auto delta =
          options.control
              ? (control.Advance() ? fixed_delta : 0.0)
              : std::min(std::chrono::duration<double>(now - previous_tick).count(), 0.25);
      previous_tick = now;
      accumulator += delta;
      while (accumulator >= fixed_delta) {
        if (module.SupportsFixedUpdate()) {
          if (!module.FixedUpdate(fixed_delta)) {
            failed = true;
            break;
          }
          ++gameplay.fixed_updates;
        }
        accumulator -= fixed_delta;
      }
      if (failed || !module.Update(delta)) {
        std::cerr << "ProjectPlayer gameplay callback failed\n";
        failed = true;
        break;
      }
      ++gameplay.updates;
      // Output is optional; the service reports unsupported when a device cannot be opened.
      audio_accumulator += delta * 48000.0;
      while (audio_accumulator >= 1) {
        const auto samples = static_cast<std::uint32_t>(std::min(audio_accumulator, 4096.0));
        if (!gameplay.audio.Pump(samples)) {
          audio_accumulator = 0;
          break;
        }
        audio_accumulator -= samples;
      }
    }
    if (options.control && control.Advance() && !has_gameplay)
      (void)gameplay.audio.Pump(800);
    if (active_world) {
      if (!control.Capture())
        gameplay.world.EndFrame();
      if (!view->RefreshWorld(project, gameplay.world.InternalWorld())) {
        std::cerr << "ProjectPlayer gameplay invalidated admitted StaticView objects\n";
        failed = true;
        break;
      }
    }
    const auto extent = surface.FrameInfo();
    const auto &draw_world = active_world ? gameplay.world.InternalWorld() : project.WorldView();
    std::optional<StaticView> skinned;
    if (options.control && control.tools.simulation.HasSkin()) {
      auto source = project.RenderItems();
      std::vector<runtime::StaticRenderItem> items(source.begin(), source.end());
      for (auto &item : items) {
        auto t = draw_world.WorldMatrix(item.entity);
        if (!t) {
          failed = true;
          break;
        }
        item.world_transform = *t;
      }
      if (!failed && control.tools.simulation.Deform(items, draw_world,
                                                     gpuBudget.Level() ? nullptr : &surface))
        skinned = PrepareSceneView(items, draw_world, project.SceneId(), &error);
      if (!skinned) {
        std::cerr << "Skinning failed " << error << '\n';
        failed = true;
        break;
      }
    }
    auto draw = (skinned ? *skinned : *view)
                    .DrawData(draw_world,
                              static_cast<float>(extent.width) / static_cast<float>(extent.height));
    if (!draw) {
      std::cerr << "Native ProjectPlayer camera projection failed after resize\n";
      failed = true;
      break;
    }
    const auto drawn = gpuBudget.Record(surface, [&](bool reduced) {
      draw->retainMeshGeometry = !skinned && !reduced && surface.SupportsSceneGeometryResidency();
      auto selected = *draw;
      std::vector<SceneVertex> fallback;
      if (!control.tools.simulation.AttachSkin(selected, reduced, fallback))
        return SurfaceStatus::InvalidDescriptor;
      if (selected.skinPalette.empty())
        selected = meshLod.Select(selected, gpuBudget.Level());
      inspection.Mesh(draw->vertices.size(), selected.vertices.size());
      if (!options.control)
        return surface.DrawScene(selected);
      auto status = control.tools.visuals.Draw(surface, selected);
      return status == SurfaceStatus::Ready ? control.tools.visuals.canvas.Draw(surface) : status;
    });
    if (gpuBudget.Deferred()) {
      if (options.control) {
        failed = true;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    if (drawn != SurfaceStatus::Ready) {
      std::cerr << "Native ProjectPlayer draw failed: " << ToString(drawn) << '\n';
      failed = true;
      break;
    }
    const auto presented = inspection.Present(
        surface, gpuBudget, [] {}, options.gpu_profile || options.control,
        control.Capture() || (options.capture_frame && frames + 1 == options.maximum_frames));
    if (presented == SurfaceStatus::Ready) {
      ++frames;
      deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
      const auto diagnostics = surface.Diagnostics();
      if (reported_resize != diagnostics.resizeGenerations) {
        reported_resize = diagnostics.resizeGenerations;
        std::cerr << "native project frame: " << extent.width << ' ' << extent.height << ' '
                  << diagnostics.sceneDrawCalls << ' ' << diagnostics.presentedFrames << ' '
                  << diagnostics.resizeGenerations << '\n';
      }
      if (options.control)
        control.Delivered(gameplay, module, surface, gpuBudget, inspection);
    } else if (options.control || (RecoveryAction(presented) != SurfaceAction::RecreateSurface &&
                                   RecoveryAction(presented) != SurfaceAction::Suspend)) {
      std::cerr << "Native ProjectPlayer present failed: " << ToString(presented) << '\n';
      failed = true;
      break;
    }
  }
  if (options.control && failed)
    control.ReportFailure(module);
  module.Unload(); // Stop/destroy code before draining or destroying native resources.
  if (!inspection.FinishPixTrace())
    failed = true;
  const auto observed = gpuBudget.SessionDiagnostics(surface.Diagnostics());
  if (options.gpu_profile && !failed)
    inspection.Snapshot(surface);
  const auto drained = surface.DrainAndDestroy();
  if (options.gpu_profile &&
      (frames != options.maximum_frames ||
       !inspection.TraceComplete(options.gpu_trace, gpuBudget, surface.Diagnostics().gpuTiming,
                                 observed.lastSubmission)))
    failed = true;
  if (drained != SurfaceStatus::Ready || failed || !frames || !observed.presentedFrames ||
      !observed.sceneDrawCalls) {
    std::cerr
        << "Native ProjectPlayer did not complete a drawn presentation and successful drain\n";
    return 1;
  }
  if (options.control)
    return 0;
  std::cout << "{\"status\":\"RENDERED_STATIC_VIEW\",\"native_rendering\":true,"
               "\"gameplay_loaded\":"
            << (has_gameplay ? "true" : "false") << ",\"gameplay_updates\":" << gameplay.updates
            << ",\"gameplay_fixed_updates\":" << gameplay.fixed_updates
            << ",\"requested_backend\":\"" << ToString(options.backend)
            << "\",\"render_instances\":" << view->instances.size() << ",\"camera\":\""
            << view->camera << "\",\"light\":\"" << view->light
            << "\",\"presented_frames\":" << observed.presentedFrames
            << ",\"delivered_frames\":" << frames
            << ",\"scene_draw_calls\":" << observed.sceneDrawCalls
            << gpuBudget.ProfileJson(observed);
  if (options.gpu_profile) {
    const auto latest = surface.Diagnostics().gpuTiming;
    inspection.Write(std::cout, gpuBudget, observed, latest, surface.CompletedGpuSlots());
  }
  std::cout << ",\"software_rasterizer\":" << (observed.softwareRasterizer ? "true" : "false")
            << ",\"resize_generations\":" << observed.resizeGenerations
            << ",\"inactive_components\":" << project.InactiveComponentCount()
            << ",\"drained\":true}\n";
  std::cout.flush();
  return std::cout ? 0 : 1;
}
} // namespace nexora::player
