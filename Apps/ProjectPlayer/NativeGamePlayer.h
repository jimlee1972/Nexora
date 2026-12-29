#pragma once
#include "NativePlayer.h"
#include "Nexora/Runtime/GameSceneSession.h"
#include <bit>
#if defined(NEXORA_PROJECT_PLAYER_2D)
#include "../Common/TextureStreaming.h"
#include "Nexora/TwoD/GameSpriteAssets.h"
#include "Nexora/TwoD/GameSpriteSession.h"
#endif
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nexora::player {
// CPU palette spans are borrowed only by DrawScene. The surface copies uploads into its own
// fence-owned frame resources, which remain alive across palette swaps and drain on teardown.
struct PreparedGameView final : runtime::GameScenePresentation {
  std::shared_ptr<StaticView> candidate;
  std::shared_ptr<StaticView> &published;
  PreparedGameView(std::shared_ptr<StaticView> view, std::shared_ptr<StaticView> &active)
      : candidate(std::move(view)), published(active) {}
  std::unique_ptr<runtime::GameScenePresentation> sprite_metadata;
  void Commit() noexcept override {
    if (sprite_metadata)
      sprite_metadata->Commit();
    published.swap(candidate);
  }
};

inline int RunNativeGame(std::shared_ptr<const runtime::LoadedGameProject> project,
                         NativeOptions options) {
  using namespace Nexora::Presentation;
  std::string sprite_error;
#if defined(NEXORA_PROJECT_PLAYER_2D)
  const auto sprite_assets = twod::GameSpriteAssets::Load(project->SpriteAssets(), &sprite_error);
  if (!sprite_assets) {
    std::cerr << "Game Sprite data admission failed: " << sprite_error << '\n';
    return 1;
  }
#else
  if (project->RequiresTwoD()) {
    std::cerr << "Game Sprite rendering requires TwoD support\n";
    return 1;
  }
#endif
  PlayerGameplay gameplay;
  if (!gameplay.InitializeServices(project->ProjectId(), options.save_directory)) {
    std::cerr << "Game services initialization failed\n";
    return 1;
  }
  runtime::GameSceneSession session(gameplay.world, project);
  gameplay.InstallSceneApi(session.Api());
#if defined(NEXORA_PROJECT_PLAYER_2D)
  std::unique_ptr<twod::GameSpriteSession> sprite_session;
  if (project->RequiresTwoD()) {
    sprite_session =
        std::make_unique<twod::GameSpriteSession>(gameplay.world.InternalWorld(), *sprite_assets);
    gameplay.get_twod = [&](NexoraTwoDApiV1 *api) {
      auto &bridge = sprite_session->Bridge();
      if (!bridge.SetApiVeto(&gameplay, &PlayerGameplay::RejectDuringProbe))
        return static_cast<std::int32_t>(NEXORA_GAMEPLAY_ERROR_LIFECYCLE);
      auto status = bridge.GetApi(api);
      if (status == NEXORA_GAMEPLAY_OK)
        gameplay.sprite_api_borrowed = true;
      return status;
    };
    gameplay.save_sprites = [&] {
      if (!gameplay.sprite_api_borrowed) {
        if (auto authored = sprite_session->Bridge().SaveAuthoredPlayback())
          return authored;
      }
      return sprite_session->Checkpoint();
    };
    gameplay.restore_sprites = [&](std::span<const std::byte> bytes) {
      if (!bytes.empty() && bytes.front() != std::byte{1})
        return sprite_session->RestoreCheckpoint(session.View(), bytes);
      if (gameplay.sprite_api_borrowed)
        return false;
      auto candidate =
          std::make_unique<twod::GameSpriteSession>(gameplay.world.InternalWorld(), *sprite_assets);
      auto prepared = candidate->Prepare(session.View());
      if (!prepared)
        return false;
      prepared->Commit();
      prepared.reset();
      auto &bridge = candidate->Bridge();
      if (!bridge.PrepareAnimations() || !bridge.RestoreAuthoredPlayback(bytes))
        return false;
      auto check = bridge.SaveAuthoredPlayback();
      if (!check || !std::ranges::equal(*check, bytes))
        return false;
      sprite_session.swap(candidate);
      return true;
    };
    // A fixed viewport makes replay checks independent of the host window.
    gameplay.sprite_check = [&]() -> std::optional<std::uint64_t> {
      if (!sprite_session->ValidateBindings())
        return {};
      const auto frame = sprite_session->Extract(1280, 720);
      if (!frame || frame->statistics.unavailable)
        return {};
      std::uint64_t hash = 14695981039346656037ULL;
      auto add = [&](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
      add(frame->statistics.input);
      add(frame->statistics.visible);
      add(frame->statistics.culled);
      for (const auto &vertex : frame->vertices) {
        for (auto x : vertex.position)
          add(std::bit_cast<std::uint32_t>(x));
        for (auto x : vertex.uv)
          add(std::bit_cast<std::uint32_t>(x));
        add(vertex.color);
      }
      for (auto index : frame->indices)
        add(index);
      for (const auto &batch : frame->batches) {
        add(batch.elementCount);
        add(batch.indexOffset);
        add(static_cast<std::uint32_t>(batch.vertexOffset));
      }
      return hash;
    };
  }
#endif
  runtime::GameplayModuleHost module(gameplay.Host());
  std::uint64_t startup{};
  if (session.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                          startup) != runtime::GameSceneError::None) {
    std::cerr << "Configured game startup scene could not be queued\n";
    return 1;
  }
  const auto created =
      CreateRenderSurface({.title = "Nexora Game",
                           .width = 960,
                           .height = 640,
                           .backend = options.backend,
                           .enableGpuTiming = options.gpu_profile || options.control,
                           .gpuMemory = {.automatic = true, .sparseAtlases = true},
                           .budgetRecovery = SurfaceBudgetRecovery::Resize,
                           .enableFrameCapture = options.capture_frame || options.control});
  if (!created) {
    std::cerr << "Native game unavailable: " << created.reason << '\n';
    return 1;
  }
  struct Shutdown final {
    runtime::GameSceneSession &session;
    runtime::GameplayModuleHost &module;
    ~Shutdown() {
      session.Stop();
      module.Unload();
    }
  } shutdown{session, module};
  auto &surface = *created.surface;
  PlayerGpuBudget gpuBudget;
  GpuInspection inspection;
  PlayerControl control(options.resume_replacement);
  PlayerMeshLod meshLod;
  std::uint64_t sprite_evictions{}, sprite_upload_bytes{};
#if defined(NEXORA_PROJECT_PLAYER_2D)
  auto sprite_cache = TextureStreaming::ForProject(options.atlas_directory);
#endif
  const auto resetTextures = [&] {
#if defined(NEXORA_PROJECT_PLAYER_2D)
    sprite_cache.ResetDevice();
    sprite_cache.SetReduced(gpuBudget.Level(), [](const auto &) { return true; });
#endif
  };
#if defined(NEXORA_PROJECT_PLAYER_2D)
  const auto maintain = [&](auto operation) {
    return gpuBudget.RetireTextures(surface, resetTextures, [&](auto release) {
      return operation([&](const auto &ids) {
        if (!release(ids))
          return false;
        sprite_evictions += sprite_cache.ResidentCount(ids);
        return true;
      });
    });
  };
#endif
  std::shared_ptr<StaticView> published;
  bool started{}, failed{}, module_loaded{};
  std::uint64_t frames{}, transitions{}, rejected{};
  std::uint64_t sprite_draws{}, sprite_visible{};
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
  auto previous_tick = std::chrono::steady_clock::now();
  double accumulator{}, audio_accumulator{};
  constexpr double fixed_delta = 1.0 / 60.0;
  while (!options.maximum_frames || frames < options.maximum_frames) {
    if (options.control && !control.Next(gameplay, module, surface, gpuBudget, inspection,
                                         options.reload_module, false, &session, project.get()))
      break;
    if (options.resume_replacement && !module_loaded)
      module_loaded = module.IsLoaded();
    if (options.maximum_frames && std::chrono::steady_clock::now() > deadline) {
      std::cerr << "Native game stalled beyond its bounded run deadline\n";
      failed = true;
      break;
    }
#if defined(NEXORA_PROJECT_PLAYER_2D)
    if (sprite_session && !maintain([&](auto retire) {
          return sprite_cache.BeginGameFrame(gpuBudget.Observe(surface.Diagnostics().gpuMemory),
                                             retire);
        })) {
      std::cerr << "Game Sprite texture retirement failed\n";
      failed = true;
      break;
    }
#endif
    const auto acquired = gpuBudget.Begin(surface, resetTextures);
    if (surface.CloseRequested())
      break;
    if (module_loaded && !options.control)
      gameplay.CaptureNativeInput(surface);
    const auto action = RecoveryAction(acquired);
    if (action == SurfaceAction::Suspend || action == SurfaceAction::RecreateSurface) {
#if defined(NEXORA_PROJECT_PLAYER_2D)
      if (acquired == SurfaceStatus::BudgetExceeded) {
        const auto cold = sprite_cache.PressureBatch();
        if (!cold.empty() && !maintain([&](auto retire) { return retire(cold); })) {
          std::cerr << "Game Sprite pressure eviction failed\n";
          failed = true;
          break;
        }
        sprite_cache.Forget(cold);
      }
#endif
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    if (action != SurfaceAction::Render) {
      std::cerr << "Native game acquire failed: " << ToString(acquired) << '\n';
      failed = true;
      break;
    }
    if (options.control && !control.Apply(gameplay, surface.FrameInfo())) {
      std::cerr << "Controlled game input failed\n";
      failed = true;
      break;
    }
    const auto now = std::chrono::steady_clock::now();
    const auto delta =
        options.control
            ? (control.Advance() ? fixed_delta : 0.0)
            : std::min(std::chrono::duration<double>(now - previous_tick).count(), 0.25);
    previous_tick = now;
    accumulator += delta;
    while (accumulator >= fixed_delta) {
      if (module_loaded && module.SupportsFixedUpdate()) {
        if (!module.FixedUpdate(fixed_delta)) {
          failed = true;
          break;
        }
        ++gameplay.fixed_updates;
      }
#if defined(NEXORA_PROJECT_PLAYER_2D)
      gameplay.world.EndFrame();
      if (sprite_session &&
          !sprite_session->Bridge().AdvanceSimulation(fixed_delta, &sprite_error)) {
        std::cerr << "Game physics step failed: " << sprite_error << '\n';
        failed = true;
        break;
      }
#endif
      accumulator -= fixed_delta;
    }
    if (failed)
      break;
    if (module_loaded && (!options.control || control.Advance())) {
      if (!module.Update(delta)) {
        std::cerr << "Game module callback failed\n";
        failed = true;
        break;
      }
      ++gameplay.updates;
      audio_accumulator += delta * 48000.;
      while (audio_accumulator >= 1) {
        const auto count = static_cast<std::uint32_t>(std::min(audio_accumulator, 4096.));
        if (!gameplay.audio.Pump(count)) {
          audio_accumulator = 0;
          break;
        }
        audio_accumulator -= count;
      }
    }
    if (options.control && control.Advance() && !module_loaded)
      (void)gameplay.audio.Pump(800);
    if (!control.Capture())
      gameplay.world.EndFrame();
#if defined(NEXORA_PROJECT_PLAYER_2D)
    if (sprite_session && !sprite_session->Reconcile()) {
      std::cerr << "Live game Sprite metadata reconciliation failed\n";
      failed = true;
      break;
    }
#endif
    const auto extent = surface.FrameInfo();
    const auto aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
#if !defined(NEXORA_PROJECT_PLAYER_2D)
    constexpr auto sprites = nullptr;
#endif
    const auto record = [&](auto &data, bool hasScene, [[maybe_unused]] const auto &spritePacket) {
#if defined(NEXORA_PROJECT_PLAYER_2D)
      const auto uploads =
          spritePacket->vertices.empty() ? std::vector<UiTextureUpload>{} : spritePacket->Uploads();
      // GameSpriteAssets bounds the package and extraction allows at most 64 IDs.
      // Never publish a candidate with a partial warmup packet.
      constexpr std::uint64_t packageBytes = 64ULL << 20;
      // Preserve the package working set at every quality level, including non-scalable pages.
      auto plan = sprite_cache.Prepare(uploads, packageBytes,
                                       (packageBytes << (std::max)(1U, gpuBudget.Level())));
#endif
      const auto draw = [&](bool reduced) {
        inspection.Mesh(0, 0);
#if defined(NEXORA_PROJECT_PLAYER_2D)
        if (!plan.ready)
          return SurfaceStatus::InvalidDescriptor;
#endif
        data.retainMeshGeometry = !control.tools.simulation.HasSkin() && !reduced &&
                                  surface.SupportsSceneGeometryResidency();
        if (hasScene) {
          auto selected = data;
          std::vector<SceneVertex> fallback;
          if (!control.tools.simulation.AttachSkin(selected, reduced, fallback))
            return SurfaceStatus::InvalidDescriptor;
          if (selected.skinPalette.empty())
            selected = meshLod.Select(selected, gpuBudget.Level());
          inspection.Mesh(data.vertices.size(), selected.vertices.size());
          const auto result = options.control ? control.tools.visuals.Draw(surface, selected)
                                              : surface.DrawScene(selected);
          if (result != SurfaceStatus::Ready)
            return result;
        }
#if defined(NEXORA_PROJECT_PLAYER_2D)
        if (!spritePacket->vertices.empty()) {
          const UiDrawData packet{spritePacket->vertices,
                                  std::as_bytes(std::span(spritePacket->indices)),
                                  spritePacket->batches, plan.uploads, true};
          const auto result = control.tools.visuals.canvas.Draw(surface, packet);
          if (result != SurfaceStatus::Ready) {
            sprite_cache.Rejected(plan);
            return result;
          }
          sprite_cache.Recorded(plan);
          sprite_upload_bytes += plan.bytes;
          ++sprite_draws;
        }
        sprite_visible = spritePacket->statistics.visible;
        if (!spritePacket->vertices.empty())
          return SurfaceStatus::Ready;
#endif
        return control.tools.visuals.canvas.Draw(surface);
      };
#if defined(NEXORA_PROJECT_PLAYER_2D)
      return gpuBudget.Record(
          surface, draw,
          [&] {
            return sprite_cache.Restart(surface, plan, uploads, packageBytes,
                                        (packageBytes << (std::max)(1U, gpuBudget.Level())),
                                        sprite_evictions, gpuBudget.Level());
          },
          [&] {
            resetTextures();
            plan = sprite_cache.Prepare(uploads, packageBytes,
                                        (packageBytes << (std::max)(1U, gpuBudget.Level())));
          });
#else
      return gpuBudget.Record(surface, draw);
#endif
    };
    bool drawn{};
    auto candidate_status = SurfaceStatus::Ready;
    const auto processed =
        control.Capture() ||
        session.Process([&](const runtime::GameSceneView &view,
                            std::string &error) -> std::unique_ptr<runtime::GameScenePresentation> {
          auto items = runtime::CaptureGameSceneRenderItems(view, &error);
          if (items && options.control &&
              !control.tools.simulation.Deform(*items, view.world,
                                               gpuBudget.Level() ? nullptr : &surface))
            items.reset();
          if (!items)
            return {};
          auto palette = PrepareSceneView(*items, view.world, view.primary, &error, true);
          if (!palette)
            return {};
#if defined(NEXORA_PROJECT_PLAYER_2D)
          std::unique_ptr<twod::GameSpriteSession::Prepared> metadata;
          std::optional<twod::SpriteFrame> sprites;
          if (sprite_session) {
            metadata = sprite_session->Prepare(view, &error);
            if (!metadata)
              return {};
            sprites = metadata->Extract(view.world, extent.width, extent.height);
          } else
            sprites.emplace();
          if (!sprites || sprites->statistics.unavailable) {
            error = "Candidate game Sprite extraction failed.";
            return {};
          }
#endif
          auto staged = std::make_shared<StaticView>(std::move(*palette));
          auto prepared = std::make_unique<PreparedGameView>(staged, published);
#if defined(NEXORA_PROJECT_PLAYER_2D)
          prepared->sprite_metadata = std::move(metadata);
#endif
          auto data = staged->DrawData(view.world, aspect);
          if (!data) {
            error = "Candidate camera projection failed.";
            return {};
          }
          candidate_status = record(*data, !staged->instances.empty(), sprites);
          if (candidate_status != SurfaceStatus::Ready) {
            error = "Candidate native draw preparation failed: ";
            error.append(ToString(candidate_status));
            return {};
          }
          drawn = true;
          return prepared;
        });
    if (!processed) {
      if (options.control && gpuBudget.Deferred()) {
        failed = true;
        break;
      }
      // Startup is host-owned. Nothing has been published and no module is running yet.
      if (!published && gpuBudget.Deferred() && std::chrono::steady_clock::now() < deadline &&
          session.RequestLoad(project->StartupScene(), runtime::GameSceneLoadMode::Replace, false,
                              startup) == runtime::GameSceneError::None) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
      ++rejected;
      std::cerr << "Game scene request failed; live World retained: " << session.ErrorText()
                << '\n';
      // A refused candidate keeps the published world, but the image has already ended.
      if (published && gpuBudget.Deferred()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        continue;
      }
      if (!published || (candidate_status != SurfaceStatus::Ready &&
                         !sceneview::CanRedrawRetainedScene(candidate_status))) {
        failed = true;
        break;
      }
    }
    if (processed && drawn) {
      ++transitions;
      const auto instance = std::ranges::find(session.View().instances, session.View().primary,
                                              &runtime::GameSceneInstance::scene);
      std::cerr << "game scene committed: " << instance->asset.ToString() << ' '
                << session.View().primary << ' ' << session.View().camera << '\n';
    }
    if (!drawn) {
      std::string error;
      auto items = runtime::CaptureGameSceneRenderItems(session.View(), &error);
      if (items && options.control &&
          !control.tools.simulation.Deform(*items, gameplay.world.InternalWorld(),
                                           gpuBudget.Level() ? nullptr : &surface))
        items.reset();
      auto refreshed = items ? PrepareSceneView(*items, gameplay.world.InternalWorld(),
                                                session.View().primary, &error, true)
                             : std::nullopt;
      if (!refreshed) {
        std::cerr << "Live game render admission failed: " << error << '\n';
        failed = true;
        break;
      }
#if defined(NEXORA_PROJECT_PLAYER_2D)
      const auto sprites = sprite_session ? sprite_session->Extract(extent.width, extent.height)
                                          : std::optional<twod::SpriteFrame>{std::in_place};
      if (!sprites || sprites->statistics.unavailable) {
        std::cerr << "Live game Sprite extraction failed\n";
        failed = true;
        break;
      }
#endif
      auto data = refreshed->DrawData(gameplay.world.InternalWorld(), aspect);
      const auto result = data ? record(*data, !refreshed->instances.empty(), sprites)
                               : SurfaceStatus::InvalidDescriptor;
      if (gpuBudget.Deferred()) {
        if (options.control) {
          failed = true;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        continue;
      }
      if (result != SurfaceStatus::Ready) {
        std::cerr << "Live game draw failed\n";
        failed = true;
        break;
      }
    }
    const auto presented = inspection.Present(
        surface, gpuBudget, resetTextures, options.gpu_profile || options.control,
        control.Capture() || (options.capture_frame && frames + 1 == options.maximum_frames));
    if (presented == SurfaceStatus::Ready) {
#if defined(NEXORA_PROJECT_PLAYER_2D)
      inspection.SpriteCache(sprite_cache.ResidentBytes(), sprite_evictions, sprite_upload_bytes,
                             sprite_cache.Reduced());
#endif
      ++frames;
#if defined(_WIN32)
      if (frames == 2 && GetEnvironmentVariableW(L"NEXORA_PLAYER_STARTUP_EVIDENCE", nullptr, 0))
        std::cerr << "player native ready: presented_frames=2\n";
#endif
      deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
      if (!started) {
#if defined(NEXORA_PROJECT_PLAYER_2D)
        if (sprite_session && !sprite_session->Bridge().PrepareAnimations()) {
          std::cerr << "Game Animator2D preparation failed\n";
          failed = true;
          break;
        }
#endif
        started = true;
        if (!options.gameplay_module.empty()) {
          if (!options.resume_replacement && !module.Load(options.gameplay_module)) {
            std::cerr << "Game module initialization failed\n";
            failed = true;
            break;
          }
          module_loaded = module.IsLoaded();
          previous_tick = std::chrono::steady_clock::now();
        }
      }
      if (options.control)
        control.Delivered(gameplay, module, surface, gpuBudget, inspection);
    } else if (options.control || (RecoveryAction(presented) != SurfaceAction::RecreateSurface &&
                                   RecoveryAction(presented) != SurfaceAction::Suspend)) {
      std::cerr << "Native game presentation failed: " << ToString(presented) << '\n';
      failed = true;
      break;
    }
  }
  if (options.control && failed)
    control.ReportFailure(module);
  session.Stop();
  module.Unload();
  const auto observed = gpuBudget.SessionDiagnostics(surface.Diagnostics());
  if (options.gpu_profile && !failed)
    inspection.Snapshot(surface);
  const auto drained = surface.DrainAndDestroy();
  if (options.gpu_profile && frames != options.maximum_frames)
    failed = true;
  if (failed || !frames || drained != SurfaceStatus::Ready)
    return 1;
  const auto stats = session.Stats();
  const auto current = session.View();
  const auto primary =
      std::ranges::find(current.instances, current.primary, &runtime::GameSceneInstance::scene);
  if (options.control)
    return 0;
  std::cout << "{\"status\":\"RENDERED_GAME_PACKAGE\",\"native_rendering\":true,"
               "\"start_scene\":\""
            << project->StartupScene().ToString() << "\",\"active_scene\":\""
            << primary->asset.ToString() << "\",\"camera\":\"" << current.camera
            << "\",\"gameplay_loaded\":" << (module_loaded ? "true" : "false")
            << ",\"gameplay_updates\":" << gameplay.updates << ",\"scene_commits\":" << transitions
            << ",\"rejected_requests\":" << rejected << ",\"scene_records\":" << stats.scene_records
            << ",\"instances\":" << stats.instances
            << ",\"stored_entities\":" << stats.stored_entities
            << ",\"presented_frames\":" << observed.presentedFrames
            << ",\"delivered_frames\":" << frames
            << ",\"scene_draw_calls\":" << observed.sceneDrawCalls
            << gpuBudget.ProfileJson(observed);
  if (options.gpu_profile)
    inspection.Write(std::cout, gpuBudget, observed, surface.Diagnostics().gpuTiming);
  std::cout << ",\"sprite_draw_calls\":" << sprite_draws
            << ",\"sprite_upload_bytes\":" << sprite_upload_bytes
            << ",\"sprite_evictions\":" << sprite_evictions
            << ",\"visible_sprites\":" << sprite_visible << ",\"geometry_residency_available\":"
            << (observed.sceneGeometryResidency.available ? "true" : "false")
            << ",\"geometry_uploads\":" << observed.sceneGeometryResidency.uploads
            << ",\"geometry_hits\":" << observed.sceneGeometryResidency.hits
            << ",\"geometry_native_bytes\":"
            << observed.sceneGeometryResidency.nativeAllocationBytes
            << ",\"geometry_cpu_bytes\":" << observed.sceneGeometryResidency.retainedCpuBytes
            << ",\"scene_texture_uploads\":" << observed.sceneTextureUploads
            << ",\"software_rasterizer\":" << (observed.softwareRasterizer ? "true" : "false")
            << ",\"drained\":true}\n";
  std::cout.flush();
  if (!std::cout) {
    std::cerr << "Native game report output failed\n";
    return 1;
  }
  return 0;
}
} // namespace nexora::player
