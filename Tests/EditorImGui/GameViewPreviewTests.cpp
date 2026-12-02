#include "EditorImGuiTestAccess.h"
#include "GameViewPreview.h"
#include "Nexora/EditorImGui/EditorImGui.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>

namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void CheckCompactGame(float dpi) {
  using namespace nexora;
  using namespace editor;
  runtime::World world;
  const auto scene = world.LoadScene("Compact Game");
  Require(world.Activate(scene), "compact Game activation failed");
  SceneDocument document(world, scene);
  const auto inspected = document.Create("Inspect me");
  const auto baseline = world.SaveScene(scene);
  runtime::PlaySession play(world);
  Require(play.Start(.1, [](runtime::World &, double) { return true; }),
          "compact Game start failed");
  ProductShell shell;
  imgui::EditorImGuiHost ui;
  ui.SetDisplay(1280 * dpi, 900 * dpi, dpi);
  imgui::EditorImGuiTestAccess::ConfigureSyntheticInput(ui);
  Nexora::Window::WindowEvent focus{};
  focus.type = Nexora::Window::WindowEventType::FocusChanged;
  focus.value0 = 1;
  ui.ProcessEvents(std::array{focus});
  std::string frame_text;
  const auto draw = [&](bool log = false) {
    ui.BeginFrame();
    if (log)
      ImGui::LogToBuffer();
    ui.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
    if (log) {
      frame_text = GImGui->LogBuffer.c_str();
      ImGui::LogFinish();
    }
    static_cast<void>(ui.EndFrame());
  };
  imgui::EditorImGuiTestAccess::FocusGame(ui);
  for (int i = 0; i < 4; ++i)
    draw();
  const auto viewport = ui.NativeGameViewport();
  auto *window = ImGui::FindWindowByName("Game###nexora.game");
  Require(viewport && window && viewport->y / dpi - window->Pos.y < 110,
          "Game header still reserves permanent diagnostic/instruction rows");
  using Access = imgui::EditorImGuiTestAccess;
  using Event = Nexora::Window::WindowEvent;
  using Type = Nexora::Window::WindowEventType;
  using Key = Nexora::Window::Key;
  const auto click = [&](std::optional<std::array<float, 2>> point) {
    Require(point.has_value(), "Game control absent");
    Event pointer{}, button{};
    pointer.type = Type::Pointer;
    pointer.value0 = static_cast<int>((*point)[0] * dpi);
    pointer.value1 = static_cast<int>((*point)[1] * dpi);
    button.type = Type::PointerButton;
    button.value0 = 0;
    ui.ProcessEvents(std::array{pointer});
    draw();
    button.value1 = 1;
    ui.ProcessEvents(std::array{button});
    draw();
    button.value1 = 0;
    ui.ProcessEvents(std::array{button});
    draw();
    draw();
  };
  const auto control = [&](std::size_t index) { click(Access::GameToolbarPosition(ui, index)); };
  const auto escape = [&] {
    Event key{};
    key.type = Type::Key;
    key.value0 = static_cast<int>(Key::Escape);
    key.value1 = 1;
    ui.ProcessEvents(std::array{key});
    draw();
    key.value1 = 0;
    ui.ProcessEvents(std::array{key});
    draw();
  };
  draw(true);
  Require(frame_text.find("Fixed ticks:") == std::string::npos &&
              frame_text.find("Play World entities:") == std::string::npos &&
              !Access::GameToolbarPosition(ui, 6),
          "Game still renders diagnostics or secondary settings permanently");
  click(std::array{(viewport->x + viewport->width * .5F) / dpi,
                   (viewport->y + viewport->height * .5F) / dpi});
  Require(ui.GameInputFocused(), "actual Game canvas did not capture input");
  Require(ui.NativeGameViewport() && ui.NativeGameViewport()->y == viewport->y,
          "input capture status reflowed the Game toolbar");
  control(0);
  draw(true);
  Require(!ui.GameInputFocused() && GImGui->OpenPopupStack.Size > 0 &&
              frame_text.find("Fixed ticks:") != std::string::npos &&
              frame_text.find("Play World entities:") != std::string::npos,
          "Game diagnostics did not open with actual counters and release input");
  control(5);
  Require(Access::PlayInspectorEntity(ui) == inspected,
          "contextual Play entity selection no longer reaches the Inspector");
  escape();
  Access::FocusGame(ui);
  draw();
  control(1);
  draw(true);
  Require(GImGui->OpenPopupStack.Size > 0 && Access::GameToolbarPosition(ui, 6),
          "optional gameplay-library settings are unreachable");
  control(6);
  Event text{};
  text.type = Type::Text;
  text.value0 = 'x';
  ui.ProcessEvents(std::array{text});
  draw();
  Require(ui.GameplayLibrary().empty(), "running Play allowed library edits");
  escape();
  Access::FocusGame(ui);
  draw();
  control(3);
  Require(ui.TakePlayCommand() == imgui::PlayCommand::Pause && play.Pause(),
          "compact Pause did not emit its original command");
  draw();
  control(4);
  Require(ui.TakePlayCommand() == imgui::PlayCommand::Step && play.Step(),
          "compact Step did not emit its original command");
  draw();
  control(3);
  Require(ui.TakePlayCommand() == imgui::PlayCommand::Resume && play.Resume(),
          "compact Resume did not emit its original command");
  draw();
  // A floating narrow Game panel must retain every common action without clipping.
  ImGui::SetWindowDock(window, 0, ImGuiCond_Always);
  ImGui::SetWindowPos(window, {300, 100}, ImGuiCond_Always);
  ImGui::SetWindowSize(window, {240, 650}, ImGuiCond_Always);
  Access::FocusGame(ui);
  draw();
  draw();
  const auto in_panel = [&](const auto &point) {
    return point && (*point)[0] >= window->Pos.x && (*point)[0] < window->Pos.x + window->Size.x &&
           (*point)[1] >= window->Pos.y && (*point)[1] < window->Pos.y + window->Size.y;
  };
  for (std::size_t index = 0; index < 4; ++index)
    Require(in_panel(Access::GameToolbarPosition(ui, index)),
            "narrow Game clipped a common action");
  Require(in_panel(Access::GameInputUserPosition(ui)) && in_panel(Access::PlayMemoryButton(ui)) &&
              in_panel(Access::GameInputBindingPosition(ui, 0)) &&
              in_panel(Access::GameCameraPosition(ui, {})),
          "narrow Game clipped its input, memory or camera control");
  const auto before_error = ui.NativeGameViewport();
  ui.SetGameplayStatus("Gameplay module failed to load.");
  draw(true);
  Require(before_error && ui.NativeGameViewport() && ui.NativeGameViewport()->y > before_error->y &&
              frame_text.find("Gameplay module failed to load.") != std::string::npos,
          "compact Game hid actionable module feedback");
  ui.SetGameplayStatus("");
  draw();
  const std::string compiler_output =
      "Game build tool failed: Build process returned a nonzero exit code.\n"
      "cmake -P /private/compiler/operation.cmake\n" +
      std::string(8192, 'x') + "\nScripts/game.zig:1:20: error: expected expression\n";
  ui.SetGameplayStatus(compiler_output);
  draw(true);
  const auto summary_viewport = ui.NativeGameViewport();
  Require(summary_viewport && before_error && summary_viewport->y - before_error->y < 100 * dpi &&
              frame_text.find("Script build failed.") != std::string::npos &&
              frame_text.find("/private/compiler/operation.cmake") == std::string::npos &&
              frame_text.find("Scripts/game.zig:1:20") == std::string::npos,
          "narrow Game compiler failure still exposes internal output or consumes its canvas");
  click(std::array{(summary_viewport->x + summary_viewport->width * .5F) / dpi,
                   (summary_viewport->y + summary_viewport->height * .5F) / dpi});
  Require(ui.GameInputFocused(), "compiler summary prevented ordinary Game input capture");
  control(0);
  draw(true);
  Require(!ui.GameInputFocused() && Access::GameDiagnosticsRect(ui),
          "Play diagnostics failed to release Game input or open its popup");
  // Dear ImGui's rendered-text log emits IM_NEWLINE for each source newline.
  // Preserve the full-output comparison on both LF and Windows CRLF hosts.
  std::string logged_compiler_output;
  for (const char character : compiler_output) {
    if (character == '\n')
      logged_compiler_output += IM_NEWLINE;
    else
      logged_compiler_output += character;
  }
  Require(frame_text.find("/private/compiler/operation.cmake") != std::string::npos &&
              frame_text.find("Scripts/game.zig:1:20") != std::string::npos &&
              frame_text.find(logged_compiler_output) != std::string::npos,
          "Play diagnostics lost full compiler output");
  escape();
  Access::FocusGame(ui);
  draw(true);
  Require(ui.NativeGameViewport() && ui.NativeGameViewport()->y == summary_viewport->y &&
              frame_text.find("/private/compiler/operation.cmake") == std::string::npos,
          "closing diagnostics replayed compiler internals or changed compact status layout");
  ui.SetGameplayStatus("");
  draw();
  control(2);
  Require(ui.TakePlayCommand() == imgui::PlayCommand::Stop && play.Stop(),
          "compact Stop did not emit its original command");
  draw();
  control(1);
  control(6);
  for (const char character : std::string("libGame.so")) {
    text.value0 = character;
    ui.ProcessEvents(std::array{text});
    draw();
  }
  Require(ui.GameplayLibrary() == "libGame.so",
          "stopped library settings did not accept real text");
  escape();
  Require(world.SaveScene(scene) == baseline,
          "Game toolbar or diagnostics mutated the Editor World");
}
} // namespace
int main() {
  try {
    CheckCompactGame(1);
    CheckCompactGame(2);
    using namespace nexora;
    using namespace editor;
    runtime::World world;
    const auto scene = world.LoadScene("Game");
    Require(world.Activate(scene), "activate failed");
    const auto camera = world.CreateEntity(scene).id;
    const auto mesh = world.CreateEntity(scene).id;
    const auto duplicate = world.CreateEntity(scene).id;
    const auto missing = world.CreateEntity(scene).id;
    const auto inactive = world.LoadScene("Inactive");
    auto &hidden = world.CreateEntity(inactive);
    hidden.camera = true;
    hidden.mesh_renderer = true;
    const runtime::AssetUuid uuid{0x123456789abcdef0, 0xfedcba9876543210};
    const auto imported = ImportObjMesh("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Require(imported.geometry.has_value(), "import failed");
    auto geometry = std::make_shared<const MeshGeometry>(*imported.geometry);
    ContentBrowserModel browser;
    Require(browser.Reset(std::array{ContentItem{uuid, "Triangle.obj", ".obj", "old",
                                                 ThumbnailState::Ready, geometry}},
                          7),
            "content reset failed");
    MeshAssetCatalog assets;
    Require(assets.PublishContent(browser), "catalog failed");
    runtime::WorldCommandBuffer commands;
    commands.SetCamera(camera, runtime::CameraComponent{});
    commands.SetTransform(camera, {0, 0, 5});
    commands.SetLight(camera, runtime::LightComponent{2.5F});
    commands.SetParent(duplicate, camera, false);
    commands.SetMeshRenderer(mesh, runtime::MeshComponent{MeshResourceId(uuid), {}});
    commands.SetMeshRenderer(
        duplicate,
        runtime::MeshComponent{MeshResourceId(uuid), {std::numeric_limits<runtime::Id>::max()}});
    commands.SetMeshRenderer(missing, runtime::MeshComponent{99, {}});
    Require(commands.Apply(world), "components failed");
    runtime::PlaySession play(world);
    Require(play.Start(1.0 / 60.0,
                       [mesh](runtime::World &clone, double) {
                         auto pose = clone.FindEntity(mesh)->transform;
                         pose.x += 1;
                         runtime::WorldCommandBuffer move;
                         move.SetTransform(mesh, pose);
                         return move.Apply(clone);
                       }),
            "Play start failed");
    const auto owning = play.Inspect();
    Require(owning.entities.front().id == camera && owning.entities.front().camera_data &&
                owning.entities.front().camera_data->vertical_field_of_view == 60 &&
                owning.entities.front().scene_state == runtime::SceneState::Active &&
                owning.entities.front().parent == 0 && owning.entities.front().light_data &&
                owning.entities.front().light_data->intensity == 2.5F &&
                owning.entities[2].parent == camera && owning.entities[2].world_transform.z == 5 &&
                owning.entities[2].mesh_data->material.shader ==
                    std::numeric_limits<runtime::Id>::max() &&
                owning.entities.back().scene_state == runtime::SceneState::LoadedInactive &&
                owning.entities[1].mesh_data &&
                owning.entities[1].mesh_data->mesh == MeshResourceId(uuid) &&
                !owning.entities[1].camera_data &&
                owning.entities.back().light_data == std::nullopt,
            "owning component payloads or scene metadata failed");
    const MeshAssetCatalog frozen = assets;
    auto frame = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(frame.camera == camera && frame.instances.size() == 2 && frame.unavailable == 1 &&
                frame.geometry.vertices.size() == 3 && frame.geometry.indices.size() == 3 &&
                frame.batches[0].firstIndex == frame.batches[1].firstIndex,
            "active scenes, missing assets, or shared geometry violated");
    const auto camera_view = runtime::CameraView(*play.PlayWorld(), camera, 2);
    Require(camera_view && frame.view_projection.values == camera_view->view_projection.values,
            "Game camera did not use the runtime camera contract");
    Require(play.Tick() && play.Pause(), "tick/pause failed");
    auto paused = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(paused.instances[0].model_transform &&
                paused.instances[0].model_transform->at(3) == 1 && !play.Tick(),
            "paused pose failed");
    Require(play.Step(), "manual step failed");
    auto stepped = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(stepped.instances[0].model_transform &&
                stepped.instances[0].model_transform->at(3) == 2 &&
                world.FindEntity(mesh)->transform.x == 0,
            "step escaped the isolated Play World");
    auto replacement = *geometry;
    replacement.vertices[0].position[0] = 9;
    Require(browser.PublishArtifact(uuid, "new", ThumbnailState::Ready, nullptr,
                                    std::make_shared<const MeshGeometry>(replacement)) &&
                assets.PublishContent(browser),
            "reimport publication failed");
    auto retained = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    auto changed = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), assets, 2);
    Require(retained.geometry.vertices[0].position[0] == 0 &&
                changed.geometry.vertices[0].position[0] == 9,
            "editor reimport changed frozen Play geometry");
    // Exact affine instances retain representable scales below the legacy TRS minimum;
    // unrepresentable double matrices are omitted without rejecting the whole acquired frame.
    runtime::WorldCommandBuffer tiny;
    auto tiny_pose = play.PlayWorld()->FindEntity(mesh)->transform;
    tiny_pose.sx = 0.000001;
    tiny.SetTransform(mesh, tiny_pose);
    Require(tiny.Apply(*play.PlayWorld()), "small scale fixture failed");
    const auto bounded = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(bounded.instances.size() == 2 && bounded.unavailable == 1 &&
                bounded.instances[0].model_transform &&
                Nexora::Presentation::ValidateSceneInstance(bounded.instances[0]),
            "representable small affine scale was dropped");
    tiny_pose.sx = 1e-300;
    runtime::WorldCommandBuffer unrepresentable;
    unrepresentable.SetTransform(mesh, tiny_pose);
    Require(unrepresentable.Apply(*play.PlayWorld()), "unrepresentable matrix fixture failed");
    const auto omitted = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(omitted.instances.size() == 1 && omitted.unavailable == 2,
            "unrepresentable affine matrix rejected the whole native Game frame");
    imgui::EditorImGuiHost host;
    host.SetDisplay(640, 360, 2);
    ProductShell shell;
    SceneDocument document(world, scene);
    for (int index = 0; index < 4; ++index) {
      host.BeginFrame();
      Require(!host.NativeGameViewport(), "Game viewport survived BeginFrame");
      host.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
      static_cast<void>(host.EndFrame());
    }
    const auto viewport = host.NativeGameViewport();
    Require(viewport && viewport->width && viewport->height &&
                viewport->x + viewport->width <= 1280 && viewport->y + viewport->height <= 720 &&
                !host.NativeScenePreviewViewport(),
            "Game tab focus or framebuffer-clipped viewport failed");
    imgui::EditorImGuiTestAccess::SelectPlayEntity(host, mesh);
    host.BeginFrame();
    host.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
    static_cast<void>(host.EndFrame());
    Require(imgui::EditorImGuiTestAccess::PlayInspectorEntity(host) == mesh &&
                world.FindEntity(mesh)->transform.x == 0,
            "read-only Play selection changed the Editor World");
    imgui::EditorImGuiTestAccess::SelectPlayEntity(host, std::numeric_limits<runtime::Id>::max());
    host.BeginFrame();
    host.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
    static_cast<void>(host.EndFrame());
    Require(imgui::EditorImGuiTestAccess::PlayInspectorEntity(host) == 0,
            "missing Play entity retained stale inspection");
    play.SetInputFocus(true);
    Require(play.ReportRuntimeFailure() && play.State() == runtime::PlayState::Paused &&
                play.LastPauseReason() == runtime::PauseReason::RuntimeFailure &&
                !play.AcceptsInput() && play.Stats().crashes == 1,
            "embedding callback failure did not pause and revoke input");
    host.SetNativeGameStatus("unsupported", false);
    host.BeginFrame();
    host.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
    static_cast<void>(host.EndFrame());
    Require(!host.NativeGameViewport(), "unsupported backend retained native Game canvas");
    runtime::WorldCommandBuffer remove_camera;
    remove_camera.SetCamera(camera, std::nullopt);
    Require(remove_camera.Apply(*play.PlayWorld()), "camera removal failed");
    auto no_camera = preview::BuildGameFrame(*play.PlayWorld(), play.Inspect(), frozen, 2);
    Require(!no_camera.camera && no_camera.instances.empty(), "missing camera did not fail closed");
    Require(play.Stop() && !play.PlayWorld(), "Stop retained the clone");
    Require(owning.entities.front().camera_data &&
                owning.entities[1].mesh_data->mesh == MeshResourceId(uuid) &&
                !play.ReportRuntimeFailure(),
            "snapshot did not survive component removal/Stop or stopped failure accepted");
    host.BeginFrame();
    host.DrawProductShell(shell, &document, nullptr, nullptr, nullptr, nullptr, nullptr, &play);
    static_cast<void>(host.EndFrame());
    Require(imgui::EditorImGuiTestAccess::PlayInspectorEntity(host) == 0,
            "Stop retained Play inspector state");
    const auto draw = stepped.DrawData({1, 2, 400, 200});
    Require(draw.vertices.size() == 3 && draw.instances[0].model_transform &&
                draw.instances[0].model_transform->at(3) == 2 &&
                Nexora::Presentation::ValidateSceneMeshBatches(draw.batches, draw.indices.size(),
                                                               draw.instances.size()),
            "frame data borrowed destroyed Play World or invalid ranges");
    runtime::World sheared_world;
    const auto sheared_scene = sheared_world.LoadScene("Sheared Game meshes");
    Require(sheared_world.Activate(sheared_scene), "sheared Game scene activation failed");
    const auto view_camera = sheared_world.CreateEntity(sheared_scene).id;
    const auto stretch_root = sheared_world.CreateEntity(sheared_scene).id;
    const auto turn_parent = sheared_world.CreateEntity(sheared_scene).id;
    const auto rendered_leaf = sheared_world.CreateEntity(sheared_scene).id;
    runtime::Transform stretch{10, -3, 4};
    stretch.sx = -2;
    stretch.sy = 3;
    stretch.sz = 0.5;
    runtime::Transform turn;
    turn.qz = std::sin(std::numbers::pi / 8);
    turn.qw = std::cos(std::numbers::pi / 8);
    runtime::WorldCommandBuffer setup;
    setup.SetCamera(view_camera, runtime::CameraComponent{});
    setup.SetTransform(view_camera, {0, 0, 10});
    setup.SetTransform(stretch_root, stretch);
    setup.SetTransform(turn_parent, turn);
    setup.SetTransform(rendered_leaf, {1, 0, 2});
    setup.SetParent(turn_parent, stretch_root, false);
    setup.SetParent(rendered_leaf, turn_parent, false);
    setup.SetMeshRenderer(rendered_leaf, runtime::MeshComponent{MeshResourceId(uuid), {}});
    Require(setup.Apply(sheared_world), "sheared Game hierarchy setup failed");
    runtime::PlaySession sheared_play(sheared_world);
    Require(sheared_play.Start(1.0 / 60.0,
                               [stretch_root](runtime::World &clone, double) {
                                 auto pose = clone.FindEntity(stretch_root)->transform;
                                 ++pose.x;
                                 runtime::WorldCommandBuffer move;
                                 move.SetTransform(stretch_root, pose);
                                 return move.Apply(clone);
                               }),
            "sheared Game Start failed");
    const auto stale_snapshot = sheared_play.Inspect();
    Require(sheared_play.Tick() && sheared_play.Pause(), "sheared Game tick failed");
    const auto exact_frame =
        preview::BuildGameFrame(*sheared_play.PlayWorld(), stale_snapshot, frozen, 2);
    Require(exact_frame.instances.size() == 1 && exact_frame.instances.front().model_transform,
            "sheared mesh did not produce an owning affine instance");
    const auto model = *exact_frame.instances.front().model_transform;
    const double c = std::sqrt(0.5);
    Require(std::abs(model[0] + 2 * c) < 1e-6 && std::abs(model[1] - 2 * c) < 1e-6 &&
                std::abs(model[4] - 3 * c) < 1e-6 && std::abs(model[5] - 3 * c) < 1e-6 &&
                std::abs(model[3] - (11 - 2 * c)) < 1e-6 &&
                std::abs(model[7] - (-3 + 3 * c)) < 1e-6 && model[11] == 5 &&
                sheared_world.FindEntity(stretch_root)->transform.x == 10,
            "Game geometry used stale snapshot TRS instead of the exact post-tick Play matrix");
    Require(sheared_play.Stop() &&
                exact_frame.DrawData({0, 0, 640, 360}).instances[0].model_transform ==
                    exact_frame.instances[0].model_transform &&
                exact_frame.geometry.vertices.size() == 3,
            "Game affine frame did not survive destruction of its borrowed Play World");
    std::cout << "Native Game View isolation contracts passed\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
