#include "Nexora/EditorImGui/EditorImGui.h"
#include "EditorIcons.h"
#include "EditorSystemFont.h"
#include "EditorTheme.h"
#include "ModifierInputFrame.h"
#include "Nexora/Editor/InspectorRotation.h"
#include "Nexora/Editor/PrefabAssets.h"
#include "Nexora/Editor/ViewportMath.h"
#include "Nexora/Runtime/RenderSync.h"
#include "SpriteMaskMetadata.h"
#include "SpriteSampleBounds.h"
#if defined(NEXORA_HAS_2D)
#include "Nexora/Editor/SpriteSourceCatalog.h"
#include "Nexora/TwoD/Scene.h"
#endif
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
#include "EditorImGuiTestAccess.h"
#include <set>
#endif

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <new>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace nexora::editor::imgui {
static_assert(sizeof(ImWchar) == 4, "Editor text input must preserve all Unicode scalar values");
struct EditorImGuiHost::State final {
  struct HierarchyRowObservation final {
    SceneDocument::NodeKey key;
    std::array<float, 2> position;
    std::optional<bool> expanded;
  };
  struct HierarchySelectionRequest final {
    SceneDocument::NodeKey entity;
    bool additive = false;
    bool range = false;
  };
  struct HierarchyMoveRequest final {
    SceneDocument::NodeKey entity;
    std::optional<SceneDocument::NodeKey> parent;
    std::size_t index{};
  };
  struct HierarchyCreateRequest final {
    std::string name;
    std::optional<SceneDocument::NodeKey> parent;
    int kind{}; // Empty, Camera, Light.
    std::uint64_t document_generation{};
  };
  struct Renderer final {
    struct UploadSlot final {
      nexora::rhi::BufferHandle vertices;
      nexora::rhi::BufferHandle indices;
      std::uint64_t vertex_capacity = 0;
      std::uint64_t index_capacity = 0;
      std::uint64_t completion = 0;
    };
    struct TextureSlot final {
      nexora::rhi::TextureHandle texture;
      std::uint32_t generation = 1;
      bool live = false;
    };
    struct RetiredTexture final {
      nexora::rhi::TextureHandle texture;
      std::uint64_t completion = 0;
    };
    nexora::rhi::Device *device = nullptr;
    nexora::rhi::PipelineHandle pipeline;
    nexora::rhi::TextureHandle font_texture;
    // Keep failed rollback handles reachable for the next render or shutdown.
    nexora::rhi::TextureHandle staged_font;
    nexora::rhi::BufferHandle staged_buffer;
    void DiscardStaged() {
      if (staged_font.IsValid()) {
        device->RetireTexture(staged_font);
        staged_font = {};
      }
      if (staged_buffer.IsValid()) {
        device->RetireBuffer(staged_buffer);
        staged_buffer = {};
      }
    }
    std::array<UploadSlot, 3> upload_slots;
    void ReleaseSlot(UploadSlot &slot) {
      if (slot.vertices.IsValid()) {
        device->RetireBuffer(slot.vertices);
        slot.vertices = {};
        slot.vertex_capacity = 0;
      }
      if (slot.indices.IsValid()) {
        device->RetireBuffer(slot.indices);
        slot.indices = {};
        slot.index_capacity = 0;
      }
      slot.completion = 0;
    }
    std::vector<TextureSlot> textures{{}};
    std::vector<RetiredTexture> retired_textures;
    std::size_t upload_slot = 0;
    std::uint32_t font_generation = 0;
  } renderer;
  ~State() {
    if (context == nullptr)
      return;
    auto *previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(context);
    surface = nullptr;
    ImGui::GetIO().BackendPlatformUserData = nullptr;
    ImGui::GetIO().UserData = nullptr;
    ImGui::DestroyContext(context);
    if (previous != context)
      ImGui::SetCurrentContext(previous);
  }
  bool diagnostic_privacy_open{}, diagnostic_scope_initialized{};
  foundation::Uuid diagnostic_scope;
  std::array<std::optional<std::array<float, 2>>, 2> diagnostic_positions;
  std::size_t diagnostic_visible_events{}, diagnostic_excluded_events{};
  ImGuiContext *context = nullptr;
  Nexora::Presentation::RenderSurface *surface = nullptr;
  float dpi_scale = 1.0F;
  std::optional<std::array<std::int32_t, 2>> native_pointer;
  // Sentinel below every real DpiBucket() result ({1.0, 1.25, 1.5, 2.0}) so the first SetDisplay()
  // call always builds the font atlas, even when the initial DPI resolves to the 1.0 bucket; a
  // default of 1.0F here would make that common case a no-op and leave the atlas unbuilt, which
  // ImGui::NewFrame() asserts on.
  float dpi_bucket = 0.0F;
  // Plans own bounded source bytes and the ranges borrowed by an atlas. Pinned ImGui also
  // copies FontData per atlas even with FontDataOwnedByAtlas=false. This is not a total-peak
  // memory budget. Default plans share one cache; explicit owner/test plans remain host-local.
  std::shared_ptr<const Nexora::EditorImGuiDetail::FontPlan> font_plan;
  std::vector<std::uint32_t> font_profile, missing_font_scalars;
  std::optional<std::vector<Nexora::EditorImGuiDetail::FontSource>> font_sources;
  std::uint64_t font_build_microseconds{};
  bool font_atlas_fallback{};
  std::uint32_t font_generation = 1;
  std::uint32_t surface_font_generation = 0;
  std::uint64_t surface_font_domain = 0;
  // Host-scoped IDs must not resurrect after ReleaseRenderer resets the device cache.
  std::uint64_t next_texture_generation = 1;
  struct NativeTextureSlot final {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::byte> pixels;
    std::uint32_t generation = 0;
    std::uint32_t uploaded_generation = 0;
    bool nearest = false;
  };
  std::vector<NativeTextureSlot> native_textures{{}}; // Slot zero is the font atlas.
  std::size_t native_texture_bytes = 0;
  RendererMetrics renderer_metrics;
  RecoveryChoice recovery_choice = RecoveryChoice::None;
  foundation::Uuid recovery_project;
  std::filesystem::path recovery_root;
  bool recovery_activation_quarantined = false;
  CloseChoice close_choice = CloseChoice::None;
  PlayCommand play_command = PlayCommand::None;
  bool play_apply_open = false;
  bool play_apply_popup_pending = false;
  PlayTransformReview play_apply_review;
  std::optional<PlayTransformReview> play_apply_requested;
  std::optional<std::array<float, 2>> play_apply_position;
  std::optional<std::array<float, 2>> play_apply_confirm_position;
  bool memory_export_requested = false;
  bool memory_import_requested = false;
  std::optional<ProcessMemoryCapture> imported_memory;
  std::array<std::optional<std::array<float, 2>>, 3> memory_control_positions{};
  bool chrome_trace_open{};
  std::array<char, 257> chrome_event_name{'F', 'r', 'a', 'm', 'e', 0};
  std::array<char, 21> chrome_process{'0', 0}, chrome_thread{'0', 0};
  std::optional<ChromeTraceImportRequest> chrome_trace_request;
  std::optional<ChromeTraceCapture> imported_chrome_trace;
  std::array<std::optional<std::array<float, 2>>, 5> chrome_positions{};
  bool gpu_export_requested = false;
  bool gpu_import_requested = false;
  std::optional<GpuTimingCapture> imported_gpu;
  std::array<std::optional<std::array<float, 2>>, 3> gpu_control_positions{};
  bool profile_export_requested = false;
  std::optional<StaticExportRequest> static_export_request;
  StaticExportSnapshot static_export;
  bool static_export_busy{};
  bool build_settings_open{}, build_settings_ready{};
  foundation::Uuid build_settings_project;
  std::filesystem::path build_settings_root;
  ProjectBuildSettings build_settings;
  std::string build_settings_status;
  std::array<char, ProjectBuildSettings::kMaximumPathBytes + 1> build_settings_path{};
  std::optional<std::size_t> build_settings_selected;
  std::optional<ProjectBuildSettingsRequest> build_settings_request;
  bool game_build_busy{}, game_build_script{}, saved_game_decision_pending{}, game_run_busy{};
  std::string game_run_status;
  GameBuildProgress game_build_progress;
  bool game_build_progress_available{};
  std::string game_build_status;
  char game_build_output[1025] = "Build/Game";
  char game_build_manifest[1025] = "Scripts/project.json";
  std::optional<SavedGameDecision> saved_game_decision;
  std::array<std::optional<std::array<float, 2>>, 3> saved_game_decision_positions{};
  std::array<std::optional<std::array<float, 2>>, 16 + ProjectBuildSettings::kMaximumScenes * 3>
      build_settings_positions{};
  struct BuildAnimationPicker final {
    struct Choice final {
      runtime::AssetUuid id;
      std::string path;
    };
    std::uintptr_t owner{};
    std::filesystem::path root;
    std::uint64_t generation{}, revision{};
    int frame{};
    std::vector<Choice> choices;
    std::unordered_map<runtime::AssetUuid, std::size_t, runtime::AssetUuidHash> index;
    std::string error;
  };
  std::optional<BuildAnimationPicker> build_animation_picker;
  std::array<std::optional<std::array<float, 2>>, 2> build_animation_positions{};
  std::vector<std::pair<runtime::AssetUuid, std::array<float, 2>>> build_animation_add_positions,
      build_animation_remove_positions;
  SceneComparisonSnapshot scene_comparison;
  std::optional<SceneFileToken> scene_comparison_request;
  bool scene_comparison_busy{}, scene_comparison_open{}, scene_comparison_in_overwrite{};
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  std::optional<std::array<float, 2>> recovery_discard_position;
  bool scene_comparison_shortcut_allowed{}, scene_history_shortcut_allowed{};
  std::uint64_t scene_undo_attempts{}, scene_undo_applied{};
  bool play_shortcut_allowed{};
  std::uint64_t play_shortcut_requests{};
  PlayCommand last_play_shortcut_command = PlayCommand::None;
  bool game_canvas_hovered{}, game_canvas_clicked{}, game_capture_allowed{};
  std::uint64_t game_capture_requests{};
  bool scene_file_open_shortcut_allowed{}, scene_file_path_ready{}, scene_file_path_active{};
  std::uint64_t scene_file_open_shortcut_requests{};
#endif
  bool scene_comparison_cancel_requested{};
  std::array<std::optional<std::array<float, 2>>, 4> scene_comparison_positions{};
  std::uint32_t scene_comparison_rendered_rows{};
  std::vector<std::optional<SceneMergeChoice>> scene_merge_choices;
  std::uint64_t scene_merge_review{}, scene_merge_draft{};
  std::size_t scene_merge_unresolved{};
  std::optional<SceneMergeUiRequest> scene_merge_request;
  SceneMergeCandidateSnapshot scene_merge_status;
  bool scene_merge_busy{}, scene_merge_cancel{};
  bool scene_merge_interaction_allowed{};
  bool scene_merge_publication_allowed{}, scene_merge_publication_writable{},
      scene_merge_publication_popup_pending{};
  std::optional<SceneMergeUiRequest> scene_merge_publication_request;
  std::optional<SceneMergePublicationPreview> scene_merge_publication_preview;
  std::optional<SceneMergePublicationDecision> scene_merge_publication_decision;
  std::string scene_merge_publication_message;
  std::array<std::optional<std::array<float, 2>>, 3> scene_merge_publication_positions{};
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  bool scene_merge_fail_choice_allocation{};
#endif
  std::array<std::optional<std::array<float, 2>>, 2> scene_merge_positions{};
  std::unordered_map<std::size_t, std::array<std::optional<std::array<float, 2>>, 3>>
      scene_merge_choice_positions;
  std::array<std::optional<std::array<float, 2>>, 3> static_export_positions{};
  bool build_console_open{};
  bool git_status_open{};
  std::uint64_t git_status_scope{};
  std::filesystem::path git_status_root;
  std::array<char, 4096> git_executable{};
  ImGuiID git_executable_id{};
  GitStatusError git_intake_error{GitStatusError::None};
  std::array<std::optional<std::array<float, 2>>, 3> git_control_positions{};
  std::size_t git_rendered_rows{};
  std::shared_ptr<const GitStatusCapture> git_diff_selection;
  std::size_t git_diff_selected_row{};
  std::uint64_t git_diff_pending_operation{};
  GitDiffTarget git_diff_pending_target{};
  GitDiffError git_diff_intake_error{GitDiffError::None};
  std::shared_ptr<const GitDiffCapture> git_diff_capture;
  std::string git_diff_text;
  std::vector<std::uint32_t> git_diff_lines;
  std::array<std::optional<std::array<float, 2>>, 3> git_diff_control_positions{};
  std::array<std::optional<std::pair<std::size_t, std::array<float, 2>>>, 64> git_row_positions{};
  std::size_t git_diff_rendered_lines{};
  bool git_diff_fail_display{};
  bool prefab_isolation_open{};
  std::optional<PrefabIsolationObservation> prefab_isolation;
  std::optional<PrefabIsolationRequest> prefab_request, prefab_confirmation;
  std::optional<SceneComparison> prefab_review;
  bool prefab_can_revert{}, prefab_revert_confirmation{};
  bool prefab_can_apply{}, prefab_apply_confirmation{};
  bool prefab_targeted{};
  bool prefab_rebase{}, prefab_can_rebase{}, prefab_rebase_confirmation{};
  std::optional<PrefabRevisionReference> prefab_previous_base, prefab_next_base;
  std::vector<PrefabPropertySelection> prefab_conflicts;
  std::vector<PrefabRebaseChoice> prefab_choices;
  std::size_t prefab_unresolved{};
  std::vector<std::tuple<std::size_t, std::size_t, std::array<float, 2>>> prefab_choice_positions;
  std::vector<PrefabPropertySelection> prefab_selected;
  std::vector<std::pair<std::size_t, std::array<float, 2>>> prefab_property_positions;
  std::array<char, 65> prefab_target{};
  std::array<char, 1025> prefab_name{};
  std::array<std::array<char, 64>, 3> prefab_position{};
  std::optional<SceneDocument::NodeKey> prefab_edit_key;
  std::string prefab_name_original, prefab_status;
  std::array<double, 3> prefab_position_original{};
  std::array<bool, 3> prefab_position_active{};
  bool prefab_name_active{};
  std::array<std::optional<std::array<float, 2>>, 29> prefab_positions{};
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  PrefabInputObservation prefab_input;
#endif
  std::uint64_t build_console_scope{};
  bool build_console_interaction_blocked{};
  std::array<char, 4096> build_executable{}, build_cwd{};
  std::vector<std::array<char, 2048>> build_arguments;
  BuildProcessSnapshot build_console_status;
  std::string build_console_error, build_console_output;
  std::array<std::optional<std::array<float, 2>>, 8> build_console_positions{};
  bool profile_json_export_requested = false;
  bool profile_csv_import_requested = false;
  bool profile_json_import_requested = false;
  std::optional<FrameProcessingCapture> imported_profile;
  std::filesystem::path profile_project_root;
  std::string profile_project_id;
  std::optional<MeshMemoryCaptureRequest> mesh_memory_export_request, mesh_memory_import_request;
  std::optional<MeshMemoryCapture> imported_mesh_memory;
  std::array<std::optional<std::array<float, 2>>, 3> mesh_memory_control_positions{};
  std::array<ImGuiID, 3> mesh_memory_control_ids{};
  bool mesh_capture_allowed = false, mesh_export_allowed = false;
  std::string profile_export_status;
  std::optional<std::array<float, 2>> profile_export_position;
  std::optional<std::array<float, 2>> profile_json_export_position;
  std::optional<std::array<float, 2>> profile_csv_import_position;
  std::optional<std::array<float, 2>> profile_json_import_position;
  std::optional<std::array<float, 2>> profile_import_clear_position;
  std::optional<std::array<float, 2>> profile_capture_position;
  std::optional<std::array<float, 2>> profile_clear_position;
  ProcessMemoryObservation profile_memory;
  MeshMemoryObservation profile_mesh_memory;
  GpuProfileObservation profile_gpu;
  std::array<char, 1024> gameplay_library{};
  std::string gameplay_status;
  std::array<std::optional<std::array<float, 2>>, 7> game_toolbar_positions;
  std::optional<std::array<float, 4>> game_diagnostics_rect;
  std::optional<PlayHostMemoryObservation> play_memory;
  std::uint64_t play_memory_scope_generation{};
  bool play_memory_open{};
  std::optional<std::array<float, 2>> play_memory_button;
  ImGuiID play_memory_button_id{};
  std::string play_memory_text;
  std::uint64_t gameplay_project_generation{};
  bool close_prompt_requested = false;
  std::array<std::optional<std::array<float, 2>>, 3> close_positions{};
  bool recovery_prompt_opened = false;
  EditorColorTheme color_theme{EditorColorTheme::Dark};
  detail::ThemeOutput theme_output;
  std::optional<EditorColorTheme> color_theme_request;
  std::string color_theme_status;
  std::array<std::optional<std::array<float, 2>>, 4> appearance_positions{};
  bool initial_dock_layout_built = false;
  bool focus_initial_content = false;
  bool focus_initial_scene = false;
  bool loaded_layout = false;
  ImGuiTextFilter console_filter;
  int console_min_severity = 0;
  runtime::RuntimeConsole *console_scope = nullptr;
  bool console_display_paused = false;
  std::uint64_t console_clear_sequence = 0;
  std::vector<runtime::RuntimeLogRecord> console_frozen_records;
  std::array<std::optional<std::array<float, 2>>, 2> console_control_positions{};
  std::size_t console_visible_count = 0;
  std::optional<std::uint64_t> console_first_visible_sequence;
  std::string recovery_error;
  std::array<char, 128> hierarchy_filter{};
  std::array<char, 128> hierarchy_create_name{'E', 'n', 't', 'i', 't', 'y'};
  int hierarchy_create_kind{};
  bool hierarchy_create_custom_name{};
  std::array<std::optional<std::array<float, 2>>, 17> hierarchy_create_positions{};
  std::array<std::optional<std::array<float, 2>>, 6> hierarchy_context_positions{};
  std::vector<SceneDocument::NodeKey> hierarchy_context_keys;
  std::array<char, 256> hierarchy_rename{};
  std::uint32_t hierarchy_visible_rows = 0;
  std::uint32_t hierarchy_rendered_rows = 0;
  std::uint32_t hierarchy_selection = 0;
  std::optional<SceneDocument::NodeKey> hierarchy_selection_anchor;
  std::optional<SceneDocument::NodeKey> hierarchy_navigation_cursor;
  std::uint64_t hierarchy_navigation_generation{};
  std::string hierarchy_navigation_filter;
  std::vector<HierarchyRowObservation> hierarchy_row_observations;
  std::vector<SceneDocument::NodeKey> hierarchy_expanded;
  std::optional<HierarchySelectionRequest> hierarchy_selection_request;
  std::optional<HierarchyMoveRequest> hierarchy_move_request;
  std::optional<HierarchyCreateRequest> hierarchy_create_request;
  std::optional<int> hierarchy_reorder_request;
  std::optional<std::pair<SceneDocument::NodeKey, bool>> hierarchy_expansion_request;
  std::optional<SceneDocument::NodeKey> hierarchy_rename_target;
  bool hierarchy_rename_focus_pending = false;
  std::optional<std::array<float, 2>> hierarchy_rename_position;
  std::optional<std::pair<SceneDocument::NodeKey, std::string>> hierarchy_rename_request;
  std::string hierarchy_error;
  std::string hierarchy_status;
  struct SceneMarker final {
    SceneDocument::NodeKey entity;
    ImVec2 position;
  };
  std::vector<SceneMarker> scene_markers;
  std::optional<Nexora::Presentation::SceneViewport> scene_canvas_viewport;
  std::optional<std::array<float, 2>> scene_frame_position;
  std::optional<std::array<float, 2>> scene_frame_all_position, scene_select_all_position;
  std::optional<SceneFileToken> native_scene_select_all_request;
  std::array<std::optional<std::array<float, 2>>, 5> native_scene_tool_positions;
  std::array<std::optional<std::array<float, 2>>, 7> scene_toolbar_positions;
  std::optional<SceneFileToken> scene_frame_token;
  std::optional<SceneFileToken> native_scene_frame_all_request, native_scene_frame_all_apply;
  std::optional<Nexora::Presentation::SceneViewport> native_game_viewport;
  bool native_game_available = true;
  bool game_two_d_available{}, game_two_d_selected{}, game_two_d_frame_open{}, game_two_d_drawn{};
  std::string game_two_d_status;
  std::optional<Nexora::Presentation::SceneViewport> game_two_d_viewport;
  ImDrawList *game_two_d_draw_list{}, *game_native_draw_list{};
  bool game_native_composed{};
  ImVec2 game_native_clip_min{}, game_native_clip_max{};
  struct SceneImage final {
    ImDrawList *list{};
    unsigned first{}, count{};
    Nexora::Presentation::SceneTextureReference reference{};
  };
  std::optional<SceneImage> game_scene_image, authoring_scene_image;
  std::string scene_sprite_status;
  ImDrawList *authoring_scene_draw_list{};
  ImVec2 authoring_scene_clip_min{}, authoring_scene_clip_max{};
  ImVec2 game_two_d_clip_min{}, game_two_d_clip_max{};
  std::optional<std::array<float, 2>> game_view_combo;
  std::array<std::optional<std::array<float, 2>>, 2> game_view_options;
  bool concurrent_native_views{}, overlapping_native_views{};
  bool game_was_running = false;
  std::optional<std::array<float, 2>> hierarchy_cut_position;
  std::optional<std::array<float, 2>> content_add_mesh_position;
  std::optional<std::array<float, 2>> content_open_scene_position;
  std::string content_scene_error;
  std::vector<std::pair<runtime::AssetUuid, std::array<float, 2>>> content_asset_positions;
  std::array<std::vector<std::pair<std::filesystem::path, std::array<float, 2>>>, 2>
      content_path_positions;
  std::optional<runtime::AssetUuid> content_focused_asset;
  bool content_navigation_reinit{};
  std::optional<std::array<float, 2>> camera_align_position;
  runtime::Id game_camera_selection{};
  std::uint64_t game_camera_generation{};
  std::optional<std::array<float, 2>> game_camera_combo_position;
  std::vector<std::pair<runtime::Id, std::array<float, 2>>> game_camera_positions;
  bool game_input_focused = false;
  std::uint32_t game_input_user{};
  std::array<std::optional<std::array<float, 2>>, 5> game_input_user_positions;
  PlayInputBindings game_input_bindings{}, game_input_draft{};
  std::filesystem::path game_input_root;
  foundation::Uuid game_input_project{};
  bool game_input_binding_open{}, game_input_binding_pending{};
  std::string game_input_binding_error;
  std::string game_input_binding_status;
  std::optional<GameInputBindingsSaveRequest> game_input_save_requested;
  std::array<std::optional<std::array<float, 2>>, 23> game_input_binding_positions;
  std::vector<std::pair<PlayInputControl, std::array<float, 2>>> game_input_choice_positions;
  runtime::Id play_inspection_entity{};
  runtime::Id play_inspector_rendered{};
  bool inspect_play_selection{};
  std::string native_game_status;
  bool native_scene_preview = false;
  bool native_scene_preview_available = true;
  NativeSceneOrbit native_scene_orbit{};
  double native_scene_fly_speed{5.0};
  NativeSceneTool native_scene_tool{NativeSceneTool::Move};
  bool native_scene_center_pivot{};
  bool native_scene_follow_selection{};
  bool native_scene_local_axes{};
  std::optional<NativeScenePickRequest> native_scene_pick;
  std::optional<std::array<std::int32_t, 2>> native_scene_drag_origin;
  double native_scene_drag_snap_step{};
  bool native_scene_drag_vertical{};
  std::optional<NativeSceneDragRequest> native_scene_drag;
  std::optional<NativeSceneDragRequest> native_scene_drag_preview;
  ImVec2 scene_center_world{};
  float scene_pixels_per_unit = 32.0F;
  bool scene_snap_to_grid = false;
  int scene_snap_step_index = 2;
  struct SceneDrag final {
    enum class Axis { Free, X, Z };
    std::vector<SceneDocument::NodeKey> entities;
    ImVec2 start_mouse;
    float pixels_per_unit{};
    Axis axis{Axis::Free};
    float snap_step{};
  };
  std::optional<SceneDrag> scene_drag;
  std::uint64_t scene_gesture_document_generation{};
  bool scene_tool_shortcuts_allowed{};
  struct InspectorTransformRequest final {
    std::vector<SceneDocument::NodeKey> entities;
    std::vector<runtime::Transform> transforms;
  };
  struct InspectorEulerHint final {
    SceneDocument::NodeKey entity;
    runtime::Transform transform;
    EulerDegrees degrees;
  };
  struct InspectorEulerRequest final {
    std::vector<SceneDocument::NodeKey> entities;
    std::size_t axis;
    double degrees;
  };
  std::unordered_map<runtime::Id, InspectorEulerHint> inspector_euler_hints;
  std::vector<SceneDocument::NodeKey> inspector_euler_selection;
  std::array<std::array<char, 64>, 3> inspector_euler_text{};
  std::array<bool, 3> inspector_euler_active{};
  std::optional<std::size_t> inspector_euler_focus_request;
  std::optional<InspectorEulerRequest> inspector_euler_request;
  std::optional<InspectorTransformRequest> inspector_transform_request;
  std::vector<SceneDocument::NodeKey> inspector_transform_selection;
  std::array<std::array<char, 64>, 6> inspector_transform_text{};
  std::array<bool, 6> inspector_transform_active{}, inspector_transform_mixed{};
  std::array<std::optional<std::array<float, 4>>, 9> inspector_transform_field_rects{};
  std::optional<std::size_t> inspector_transform_focus_request;
  std::uint32_t inspector_draft_generation{};
  template <typename Component> struct InspectorComponentRequest final {
    std::vector<SceneDocument::NodeKey> entities;
    std::vector<std::optional<Component>> values;
  };
  using InspectorCameraRequest = InspectorComponentRequest<runtime::CameraComponent>;
  using InspectorLightRequest = InspectorComponentRequest<runtime::LightComponent>;
  std::optional<InspectorCameraRequest> inspector_camera_request;
  std::optional<InspectorLightRequest> inspector_light_request;
  std::array<std::optional<std::array<float, 2>>, 3> inspector_reset_positions{};
  struct TransformValues final {
    runtime::Transform transform;
    EulerDegrees degrees;
  };
  using ComponentValues =
      std::variant<TransformValues, runtime::CameraComponent, runtime::LightComponent>;
  std::optional<ComponentValues> inspector_component_clipboard;
  std::array<std::array<std::optional<std::array<float, 2>>, 3>, 3> inspector_clipboard_positions{};
  std::optional<std::size_t> inspector_camera_focus_request;
  std::vector<SceneDocument::NodeKey> inspector_component_selection;
  std::array<std::array<char, 64>, 3> inspector_camera_text{};
  std::array<bool, 3> inspector_camera_active{};
  std::array<char, 64> inspector_light_text{};
  bool inspector_light_active{}, inspector_light_focus_request{};
  std::array<bool, 3> inspector_camera_mixed{};
  bool inspector_camera_presence_mixed{}, inspector_light_presence_mixed{}, inspector_light_mixed{};
  struct InspectorMeshRequest final {
    std::vector<SceneDocument::NodeKey> entities;
    std::optional<runtime::AssetUuid> asset;
    std::uint64_t generation{};
  };
  std::optional<InspectorMeshRequest> inspector_mesh_request;
  struct InspectorMaterialRequest final {
    std::vector<SceneDocument::NodeKey> entities;
    std::optional<runtime::AssetUuid> asset;
    std::uint64_t generation{};
  };
  std::optional<InspectorMaterialRequest> inspector_material_request;
  std::string inspector_material_label;
  std::array<std::optional<std::array<float, 2>>, 3> inspector_material_positions{};
  std::string inspector_mesh_label;
  std::array<std::optional<std::array<float, 2>>, 3> inspector_mesh_positions{};
#if defined(NEXORA_HAS_2D)
  struct SpriteSourcePopup final {
    std::uintptr_t owner{};
    std::filesystem::path root;
    SpriteSourceContentVersion version;
    std::vector<SceneDocument::NodeKey> keys;
    SpriteSourceCatalog catalog;
    std::vector<std::pair<runtime::AssetUuid, std::string>> choices;
    std::string error;
    int frame{};
  };
  std::optional<SpriteSourcePopup> inspector_sprite_popup;
  std::string inspector_sprite_label;
  std::string inspector_sprite_details;
  std::array<int, 2> inspector_tile_cell{}, inspector_tile_chunk{};
  int inspector_tile_layer{};
  std::uint32_t inspector_tile_region{1};
  bool inspector_tile_collision{true};
  std::size_t inspector_body_shape{};
  std::array<std::optional<std::array<float, 2>>, 4> inspector_sprite_positions{};
  std::vector<std::pair<runtime::AssetUuid, std::array<float, 2>>> inspector_sprite_choices;
  struct SpriteSourceCreator final {
    foundation::Uuid project;
    std::filesystem::path root, folder;
    SpriteSourceContentVersion version;
    runtime::AssetUuid atlas;
    std::string atlas_label, status;
    std::vector<twod::Region> regions;
    std::size_t region{};
    std::array<char, 129> name{'S', 'p', 'r', 'i', 't', 'e', 0};
    std::array<int, 2> canvas{}, trim{};
    std::array<float, 2> pivot{};
    std::array<int, 4> borders{};
    std::optional<SpriteSourceEditingRequest> editing;
    float ppu{100};
    std::uint64_t submitted{};
    bool dismiss{};
  };
  struct TwoDAssetDraft final {
    TwoDAssetEditingRequest baseline;
    twod::Atlas atlas;
    twod::Clip clip;
    std::vector<std::pair<runtime::AssetUuid, std::string>> sources;
    std::unordered_map<runtime::AssetUuid, SpriteSourceSnapshot, runtime::AssetUuidHash> snapshots;
    std::array<int, 2> cell{16, 16}, offset{1, 1}, gap{2, 2};
    std::size_t selected{};
    std::uint64_t submitted{};
    std::string status;
    bool dismiss{}, paused{true}, dirty{true}, valid{};
    twod::Animator preview;
    std::optional<twod::AnimationUpdate> frame;
    std::vector<twod::Clip> clipUndo, clipRedo;
    using AtlasDraftState = std::pair<std::vector<twod::Region>, std::size_t>;
    std::vector<AtlasDraftState> atlasUndo, atlasRedo;
  };
  std::optional<TwoDAssetDraft> asset_editor;
  std::optional<runtime::AssetUuid> asset_editor_open;
  std::optional<TwoDAssetEditingUiRequest> asset_editor_request;
  std::uint64_t asset_editor_next{1};
  std::string asset_editor_status;
  std::array<std::optional<std::array<float, 4>>, 21> asset_editor_controls{};
  std::optional<std::array<float, 2>> atlas_editor_menu, clip_editor_menu;
  std::optional<SpriteSourceCreator> sprite_creator;
  std::optional<runtime::AssetUuid> sprite_creator_open;
  std::optional<SpriteSourceCreationUiRequest> sprite_creator_request;
  std::optional<runtime::AssetUuid> sprite_editor_open;
  std::optional<SpriteSourceEditingUiRequest> sprite_editor_request;
  std::uint64_t sprite_creator_next{1};
  bool sprite_creator_allowed{};
  std::string sprite_creator_status;
  std::filesystem::path sprite_creator_scope;
  std::array<std::optional<std::array<float, 4>>, 15> sprite_creator_controls{};
  std::optional<std::array<float, 2>> sprite_creator_menu;
  std::optional<std::array<float, 2>> sprite_editor_menu;
#endif
  std::uint32_t inspector_selection = 0;
  std::vector<OpaqueComponentInfo> inspector_opaque_info;
  ReflectedInspector reflected_inspector;
  bool reflected_metadata_reload{};
  std::vector<std::pair<std::string, std::array<float, 2>>> reflected_positions;
  std::vector<std::pair<std::string, std::array<float, 4>>> reflected_bounds;
  std::vector<std::pair<std::string, std::array<float, 2>>> reflected_choice_positions;
  std::vector<std::pair<std::string, bool>> reflected_mixed;
  struct ReflectedArrayControl final {
    runtime::TypeId type{};
    std::string path, action;
    std::optional<std::size_t> element;
    std::array<float, 2> position{};
  };
  std::vector<ReflectedArrayControl> reflected_array_controls;
  std::vector<runtime::TypeId> reflected_rendered_types;
  std::uint64_t reflected_draft_generation{1};
  std::optional<ReflectedObservation> reflected_pending;
  std::string reflected_pending_path;
  std::array<char, 512> reflected_pending_text{};
  std::uint64_t reflected_pending_identity{};
  bool inspector_transform_visible = false;
  bool extension_manager_open{};
  bool extension_input_blocked{true};
  std::optional<ExtensionManagerObservation> extension_manager;
  std::optional<ExtensionManagerRequest> extension_manager_request;
  std::string extension_manager_status;
  std::array<char, 1024> extension_package_path{};
  std::array<char, 129> extension_publisher{};
  std::array<char, 65> extension_public_key{};
  std::uint32_t extension_permission_draft{};
  std::vector<std::pair<std::string, std::array<float, 2>>> extension_positions;
  std::string inspector_error;
  std::filesystem::path prefab_source_root;
  bool prefab_source_read_allowed{};
  std::optional<PrefabPlacementSourceRequest> prefab_source_scope, prefab_source_request;
  std::optional<PrefabPlacementSourceReport> prefab_source_report;
  std::optional<std::array<float, 2>> prefab_source_position;
  int prefab_source_frame{};
  bool prefab_override_authoring{}, prefab_override_confirm{}, prefab_override_popup{};
  std::optional<PrefabPlacementOverrideRequest> prefab_override_request, prefab_override_consent;
  std::vector<bool> prefab_override_selected;
  std::map<std::size_t, std::array<float, 2>> prefab_override_row_positions;
  std::optional<PrefabPlacementOverrideReport> prefab_override_report;
  std::string prefab_override_error;
  std::array<std::optional<std::array<float, 2>>, 6> prefab_override_positions{};
  bool prefab_rebase_confirm{}, prefab_rebase_popup{};
  std::optional<PrefabPlacementRebaseRequest> prefab_rebase_request, prefab_rebase_consent;
  std::optional<PrefabPlacementRebaseReport> prefab_rebase_report;
  std::vector<std::uint8_t> prefab_rebase_choices;
  std::string prefab_rebase_error;
  std::array<std::optional<std::array<float, 2>>, 4> prefab_rebase_positions{};
  std::map<std::pair<std::size_t, bool>, std::array<float, 2>> prefab_rebase_choice_positions;
  enum class FileDialog { None, OpenPath, SavePath, Unsaved, Overwrite };
  FileDialog scene_file_dialog{FileDialog::None};
  bool scene_file_context{}, scene_file_save_blocked{}, scene_file_popup_pending{};
  bool scene_file_focus_path = false;
  bool scene_file_save_before_switch{}, scene_file_close_popup{};
  SceneFileToken scene_file_token;
  std::optional<std::filesystem::path> scene_file_path;
  std::optional<SceneFileRequest> scene_file_intent, scene_file_output;
  std::array<char, 1024> scene_file_text{};
  std::array<std::optional<std::array<float, 2>>, 11> scene_file_positions{};
  bool scene_save_requested = false;
  std::string scene_save_message;
  bool scene_save_success = false;
  std::vector<SceneTabItem> scene_tabs;
  std::uint64_t scene_tab_active{};
  SceneFileToken scene_tab_source{};
  bool scene_tabs_busy{}, scene_tab_popup_pending{};
  int scene_tab_dialog{}; // 1: owned path, 2: reference path, 3: close choice.
  std::optional<SceneTabRequest> scene_tab_close, scene_tab_output;
  std::array<char, 1024> scene_tab_path{};
  std::string scene_tab_status;
  std::array<std::optional<std::array<float, 2>>, 11> scene_tab_controls{};
  std::unordered_map<std::uint64_t, std::array<float, 2>> scene_tab_positions;
  std::array<char, 128> content_query{};
  std::array<char, 64> content_type{};
  std::array<char, 1024> content_rename{};
  std::optional<std::array<float, 2>> content_search_position;
  std::array<std::optional<std::array<float, 4>>, 7> content_toolbar_rects{};
  struct ContentReveal final {
    runtime::AssetUuid asset;
    std::uint64_t generation, revision;
    std::filesystem::path root, folder;
  };
  std::optional<ContentReveal> content_reveal;
  struct ContentDependencyControl final {
    runtime::AssetUuid asset;
    std::array<float, 2> position;
    ImGuiID widget;
    ImGuiID window;
  };
  std::array<std::vector<ContentDependencyControl>, 2> content_dependency_controls;
  std::array<std::optional<std::array<float, 2>>, 2> content_dependency_headers;
  std::optional<runtime::AssetUuid> content_navigation_cursor, content_navigation_anchor;
  std::uint64_t content_navigation_generation{}, content_navigation_revision{};
  std::filesystem::path content_navigation_root, content_navigation_folder;
  std::optional<std::filesystem::path> content_focused_folder;
  std::optional<runtime::AssetUuid> content_rename_target;
  std::uint64_t content_rename_generation{};
  std::filesystem::path content_rename_root, content_rename_path;
  bool content_rename_focus{};
  std::array<std::optional<std::array<float, 2>>, 3> content_rename_positions;
  std::array<std::optional<std::array<float, 2>>, 2> content_context_positions;
  std::optional<std::array<float, 2>> content_undo_position, content_reimport_position;
  std::uint32_t content_visible_items = 0;
  std::uint32_t content_visible_folders = 0;
  std::uint32_t content_rendered_folders = 0;
  std::uint32_t content_selection = 0;
  std::uint32_t content_forward_dependencies = 0;
  std::uint32_t content_reverse_dependencies = 0;
  std::uint32_t content_dependency_cycle = 0;
  bool content_import_active = false;
  ImportOperationState content_import_state = ImportOperationState::Succeeded;
  std::uint32_t content_import_diagnostics = 0;
  std::string content_asset_diagnostic;
  std::uint32_t content_conflicts = 0;
  bool content_conflict_visible = false;
  bool content_conflict_compare_visible = false;
  DirtyConflictChoice content_conflict_choice = DirtyConflictChoice::Pending;
  std::optional<std::pair<runtime::AssetUuid, DirtyConflictChoice>> content_conflict_choice_request;
  bool project_writable = false;
  bool project_upgrade_required = false;
  std::uint32_t recent_projects = 0;
  std::array<char, 1024> selector_root{};
  std::array<char, 256> selector_name{};
  std::optional<ProjectSelectorRequest> selector_request;
  std::optional<ProjectUpgradeObservation> selector_upgrade;
  std::array<std::optional<std::array<float, 2>>, 7> selector_upgrade_positions;
  ProjectLocationPicker selector_location_picker;
  bool selector_create_open{};
  bool selector_cancel_requested = false;
  std::string selector_error;
  std::filesystem::path project_files_root, project_file_selection;
  std::vector<ProjectFileItem> project_files;
  std::string project_files_error;
  bool project_files_refresh{};
  bool project_files_show_internal{};
  std::array<std::optional<std::array<float, 4>>, 4> project_toolbar_rects{};
  bool project_window_requested{};
  std::vector<std::pair<std::filesystem::path, std::array<float, 2>>> project_file_positions;
  std::vector<std::pair<std::filesystem::path, std::uint32_t>> project_file_ids;
  bool selector_error_visible{};
  std::string selector_status;
  bool selector_busy = false;
  bool selector_initialized = false;
  bool selector_focus_root = true;
  bool selector_read_only = false;
  bool selector_visible = false;
  std::uint32_t selector_recent_projects = 0;
  bool selector_root_active = false;
  bool app_focused = false;

  static void SetImeData(ImGuiContext *context, ImGuiViewport *, ImGuiPlatformImeData *data) {
    ImGui::SetCurrentContext(context);
    auto *state = static_cast<State *>(ImGui::GetIO().BackendPlatformUserData);
    if (state == nullptr || state->surface == nullptr || !data->WantVisible)
      return;
    static_cast<void>(state->surface->SetImeCandidatePosition(
        static_cast<std::int32_t>(std::lround(data->InputPos.x * state->dpi_scale)),
        static_cast<std::int32_t>(std::lround(data->InputPos.y * state->dpi_scale))));
  }
};

namespace {
void Activate(ImGuiContext *context) { ImGui::SetCurrentContext(context); }

template <typename StateT> bool ApplySceneUndo(StateT &state, SceneDocument *scene) {
  if (!scene)
    return false;
  const bool applied = scene->Undo();
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  ++state.scene_undo_attempts;
  state.scene_undo_applied += applied;
#else
  static_cast<void>(state);
#endif
  return applied;
}

template <typename StateT> void CancelRecoveryPopup(StateT &state) {
  auto &context = *ImGui::GetCurrentContext();
  auto *window = ImGui::FindWindowByName("Recover workspace###editor.recovery");
  if (window) {
    if (context.ActiveIdWindow &&
        ImGui::IsWindowChildOf(context.ActiveIdWindow, window, true, false))
      ImGui::ClearActiveID();
    const auto recover = window->GetID("Recover");
    const auto discard = window->GetID("Discard recovery data");
    const auto old_action = [&](ImGuiID id) { return id == recover || id == discard; };
    if (old_action(context.NavActivateId) || old_action(context.NavActivateDownId) ||
        old_action(context.NavActivatePressedId)) {
      context.NavActivateId = context.NavActivateDownId = context.NavActivatePressedId = 0;
      context.NavActivateFlags = ImGuiActivateFlags_None;
    }
    if (old_action(context.NavNextActivateId)) {
      context.NavNextActivateId = 0;
      context.NavNextActivateFlags = ImGuiActivateFlags_None;
    }
    for (int index = 0; index < context.OpenPopupStack.Size; ++index) {
      if (context.OpenPopupStack[index].Window == window) {
        ImGui::ClosePopupToLevel(index, true);
        break;
      }
    }
  }
  state.recovery_prompt_opened = false;
  state.recovery_activation_quarantined = true;
}

bool RecoveryActivationPending() {
  const auto &context = *ImGui::GetCurrentContext();
  for (bool down : context.IO.MouseDown)
    if (down)
      return true;
  const auto activation_key = [](ImGuiKey key) {
    return key == ImGuiKey_Enter || key == ImGuiKey_Space || key == ImGuiKey_GamepadFaceDown;
  };
  for (const auto key : {ImGuiKey_Enter, ImGuiKey_Space, ImGuiKey_GamepadFaceDown})
    if (ImGui::GetKeyData(key)->Down)
      return true;
  // Trickling can defer a press/release from the old scope to a later GUI frame. Drain those
  // events normally, but require one neutral frame before recovery buttons accept new actions.
  for (const auto &event : context.InputEventsQueue)
    if (event.Type == ImGuiInputEventType_MouseButton ||
        (event.Type == ImGuiInputEventType_Key && activation_key(event.Key.Key)))
      return true;
  return false;
}

template <typename StateT>
void SynchronizeRecoveryScope(StateT &state, const std::filesystem::path &root,
                              foundation::Uuid project) {
  if (state.recovery_root == root && state.recovery_project == project)
    return;
  // Stage the owning path before cancelling UI. No workspace/model borrow survives this call.
  auto owned_root = root;
  CancelRecoveryPopup(state);
  state.recovery_root = std::move(owned_root);
  state.recovery_project = project;
  state.recovery_choice = RecoveryChoice::None;
  state.recovery_error.clear();
}

template <typename StateT> void CancelNativeSceneGesture(StateT &state) {
  state.native_scene_drag_origin.reset();
  state.native_scene_drag_preview.reset();
  state.native_scene_drag.reset();
  state.native_scene_pick.reset();
  state.native_scene_select_all_request.reset();
  state.native_scene_frame_all_request.reset();
  state.native_scene_frame_all_apply.reset();
}

template <typename StateT> void CancelSceneGestures(StateT &state) {
  CancelNativeSceneGesture(state);
  state.scene_drag.reset();
}

template <typename StateT> void CancelInspectorDrafts(StateT &state) {
#if defined(NEXORA_HAS_2D)
  state.inspector_sprite_popup.reset();
#endif
  ++state.reflected_draft_generation;
  state.reflected_pending.reset();
  if (std::ranges::any_of(state.inspector_transform_active, [](bool active) { return active; }) ||
      std::ranges::any_of(state.inspector_euler_active, [](bool active) { return active; }) ||
      std::ranges::any_of(state.inspector_camera_active, [](bool active) { return active; }) ||
      state.inspector_light_active || state.inspector_transform_request ||
      state.inspector_euler_request || state.inspector_camera_request ||
      state.inspector_light_request || state.inspector_material_request)
    ++state.inspector_draft_generation;
  state.inspector_transform_selection.clear();
  state.inspector_euler_selection.clear();
  state.inspector_transform_active = {};
  state.inspector_euler_active = {};
  state.inspector_transform_request.reset();
  state.inspector_euler_request.reset();
  state.inspector_component_selection.clear();
  state.inspector_camera_active = {};
  state.inspector_light_active = false;
  state.inspector_camera_request.reset();
  state.inspector_light_request.reset();
  state.inspector_material_request.reset();
}

float DpiBucket(float scale) {
  constexpr std::array buckets{1.0F, 1.25F, 1.5F, 2.0F};
  return *std::ranges::min_element(buckets, {},
                                   [scale](float bucket) { return std::abs(bucket - scale); });
}

std::uint64_t GrownCapacity(std::uint64_t required) {
  std::uint64_t capacity = 4096;
  while (capacity < required) {
    if (capacity > UINT64_MAX / 2)
      return required;
    capacity *= 2;
  }
  return capacity;
}

std::uint64_t TextureId(std::uint32_t index, std::uint32_t generation) {
  return static_cast<std::uint64_t>(generation) << 32U | index;
}

std::string PanelWindowName(std::string_view id) {
  const auto panels = ProductShell::Panels();
  const auto panel = std::ranges::find(panels, id, &PanelDescriptor::id);
  if (panel == panels.end())
    return std::string(id);
  return std::string(panel->title) + "###" + std::string(panel->id);
}

template <typename StateT> ImGuiWindowFlags PanelWindowFlags(const StateT &state) {
  return state.loaded_layout ? ImGuiWindowFlags_NoFocusOnAppearing : ImGuiWindowFlags_None;
}

std::string PathLabel(const std::filesystem::path &path) {
  const auto encoded = path.generic_u8string();
  std::string result;
  result.reserve(encoded.size());
  for (const char8_t byte : encoded)
    result.push_back(static_cast<char>(byte));
  return result;
}

std::optional<std::filesystem::path> PathFromLabel(std::string_view label) {
  if (label.empty() || !foundation::IsValidUtf8(label) ||
      label.find('\0') != std::string_view::npos)
    return std::nullopt;
  try {
    std::u8string encoded;
    encoded.reserve(label.size());
    for (const char byte : label)
      encoded.push_back(static_cast<char8_t>(static_cast<unsigned char>(byte)));
    return std::filesystem::path(encoded);
  } catch (const std::exception &) {
    return std::nullopt;
  }
}

template <typename StateT>
void QueueProjectSelection(StateT &state, ProjectSelectorAction action,
                           const std::filesystem::path &root, std::string name,
                           ProjectAccess access) {
  if (root.empty()) {
    state.selector_error = "Choose a project root before continuing.";
    return;
  }
  if (action == ProjectSelectorAction::Create && name.empty()) {
    state.selector_error = "Enter a project name before creating it.";
    return;
  }
  state.selector_upgrade.reset();
  state.selector_error.clear();
  state.selector_request = {action, root, std::move(name), access};
}

template <typename StateT> bool PickProjectLocation(StateT &state, ProjectSelectorAction action) {
  state.selector_request.reset();
  state.selector_upgrade.reset();
  state.selector_error.clear();
  std::optional<std::filesystem::path> selected;
  try {
    selected = state.selector_location_picker(action, state.selector_error);
  } catch (const std::exception &) {
    state.selector_error = "The project chooser failed.";
    return false;
  }
  if (!selected)
    return false;
  const auto label = PathLabel(*selected);
  if (!state.selector_error.empty() || !selected->is_absolute() ||
      label.size() >= state.selector_root.size() || !PathFromLabel(label)) {
    state.selector_error = "Select an absolute project folder within the supported path length.";
    return false;
  }
  state.selector_root.fill(0);
  std::copy(label.begin(), label.end(), state.selector_root.begin());
  return true;
}

template <typename StateT> void DrawPickedProjectControls(StateT &state) {
  const auto position = [&](std::size_t index) {
    state.selector_upgrade_positions[index] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
  };
  state.selector_root_active = false;
  if (state.selector_focus_root && state.app_focused) {
    ImGui::SetWindowFocus();
    state.selector_focus_root = false;
  }
  const bool open = detail::IconButton("Open project (Ctrl+O)", detail::EditorIcon::Open);
  position(0);
  if (!state.selector_busy && !state.selector_create_open &&
      (open || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) &&
      PickProjectLocation(state, ProjectSelectorAction::Open)) {
    QueueProjectSelection(
        state, ProjectSelectorAction::Open, *PathFromLabel(state.selector_root.data()), {},
        state.selector_read_only ? ProjectAccess::ReadOnly : ProjectAccess::ReadWrite);
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(state.selector_read_only);
  const bool create = detail::IconButton("Create project (Ctrl+N)", detail::EditorIcon::Add);
  position(1);
  if (!state.selector_busy && !state.selector_read_only && !state.selector_create_open &&
      (create || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) &&
      PickProjectLocation(state, ProjectSelectorAction::Create)) {
    const auto path = PathFromLabel(state.selector_root.data());
    auto name = PathLabel(path->filename());
    if (name.empty() || name.size() >= state.selector_name.size())
      name = "New Project";
    state.selector_name.fill(0);
    std::copy(name.begin(), name.end(), state.selector_name.begin());
    state.selector_create_open = true;
    ImGui::OpenPopup("Create project###editor.create-project");
  }
  ImGui::EndDisabled();
  ImGui::Checkbox("Open read-only", &state.selector_read_only);
  position(2);

  if (ImGui::BeginPopupModal("Create project###editor.create-project", &state.selector_create_open,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    if (ImGui::IsWindowAppearing())
      ImGui::SetKeyboardFocusHere();
    ImGui::InputText("Project name", state.selector_name.data(), state.selector_name.size());
    position(3);
    ImGui::TextWrapped("Location: %s", state.selector_root.data());
    ImGui::TextWrapped("The selected folder is the project folder.");
    ImGui::BeginDisabled(state.selector_busy || state.selector_read_only);
    if (detail::IconButton("Create", detail::EditorIcon::Add)) {
      const auto path = PathFromLabel(state.selector_root.data());
      if (path) {
        QueueProjectSelection(state, ProjectSelectorAction::Create, *path,
                              state.selector_name.data(), ProjectAccess::ReadWrite);
        if (state.selector_request) {
          state.selector_create_open = false;
          ImGui::CloseCurrentPopup();
        }
      }
    }
    position(4);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (detail::IconButton("Cancel", detail::EditorIcon::Cancel)) {
      state.selector_create_open = false;
      ImGui::CloseCurrentPopup();
    }
    position(5);
    if (!state.selector_error.empty())
      ImGui::TextWrapped("%s", state.selector_error.c_str());
    ImGui::EndPopup();
  }
}

void BuildInitialDockLayout(ImGuiID dockspace, const ImGuiViewport &viewport) {
  ImGui::DockBuilderRemoveNode(dockspace);
  // ImGuiDockNodeFlags_DockSpace is ImGuiDockNodeFlagsPrivate_, a different enum type from the
  // public ImGuiDockNodeFlags_ that ImGuiDockNodeFlags_PassthruCentralNode belongs to; OR-ing them
  // directly triggers -Wdeprecated-enum-enum-conversion, so combine them as plain ints first.
  ImGui::DockBuilderAddNode(
      dockspace,
      static_cast<ImGuiDockNodeFlags>(static_cast<int>(ImGuiDockNodeFlags_DockSpace) |
                                      static_cast<int>(ImGuiDockNodeFlags_PassthruCentralNode)));
  ImGui::DockBuilderSetNodeSize(dockspace, viewport.Size);

  ImGuiID center = dockspace;
  const ImGuiID hierarchy =
      ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.22F, nullptr, &center);
  const ImGuiID inspector =
      ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28F, nullptr, &center);
  const ImGuiID console =
      ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.25F, nullptr, &center);
  const auto project_window = PanelWindowName("nexora.project");
  const auto hierarchy_window = PanelWindowName("nexora.hierarchy");
  const auto inspector_window = PanelWindowName("nexora.inspector");
  const auto console_window = PanelWindowName("nexora.console");
  const auto profiler_window = PanelWindowName("nexora.profiler");
  const auto content_window = PanelWindowName("nexora.content");
  const auto scene_window = PanelWindowName("nexora.scene");
  const auto game_window = PanelWindowName("nexora.game");
  ImGui::DockBuilderDockWindow(project_window.c_str(), hierarchy);
  ImGui::DockBuilderDockWindow(hierarchy_window.c_str(), hierarchy);
  ImGui::DockBuilderDockWindow(inspector_window.c_str(), inspector);
  ImGui::DockBuilderDockWindow(console_window.c_str(), console);
  ImGui::DockBuilderDockWindow(profiler_window.c_str(), console);
  ImGui::DockBuilderDockWindow(content_window.c_str(), console);
  ImGui::DockBuilderDockWindow(scene_window.c_str(), center);
  ImGui::DockBuilderDockWindow(game_window.c_str(), center);
  ImGui::DockBuilderFinish(dockspace);
  // DockBuilderFinish binds existing windows and may replace the pre-finish selection. Set the
  // selected tabs after that bind so first-frame submission order cannot hide authoring views.
  if (auto *node = ImGui::DockBuilderGetNode(hierarchy))
    node->SelectedTabId = ImHashStr(hierarchy_window.c_str());
  if (auto *node = ImGui::DockBuilderGetNode(console))
    node->SelectedTabId = ImHashStr(content_window.c_str());
  if (auto *node = ImGui::DockBuilderGetNode(center))
    node->SelectedTabId = ImHashStr(scene_window.c_str());
}

struct AssetDragData final {
  std::uint64_t project_generation{};
  runtime::AssetUuid asset;
};
static_assert(std::is_trivially_copyable_v<AssetDragData>);

struct HierarchyDragData final {
  runtime::Id entity{};
  std::uint64_t entity_generation{};
  std::uint64_t document_generation{};
};
static_assert(std::is_trivially_copyable_v<HierarchyDragData>);

constexpr std::string_view kHierarchyDragType = "NEXORA_HIERARCHY_ENTITY";

bool ContainsAsciiInsensitive(std::string_view value, std::string_view query) {
  if (query.empty())
    return true;
  return std::ranges::search(value, query, [](char left, char right) {
           return std::tolower(static_cast<unsigned char>(left)) ==
                  std::tolower(static_cast<unsigned char>(right));
         }).begin() != value.end();
}

struct HierarchyRow final {
  const SceneDocument::NodeView *node = nullptr;
  std::uint32_t depth = 0;
  bool has_children = false;
  bool expanded = false;
};

// Only the synchronous TreeNode call uses this store. Capture the slot itself so unwinding
// restores the original window's pointer, independently of the current-window stack.
class ScopedHierarchyStorage final {
public:
  explicit ScopedHierarchyStorage(ImGuiStorage &storage)
      : slot_(ImGui::GetCurrentWindow()->DC.StateStorage), previous_(slot_) {
    ImGui::SetStateStorage(&storage);
  }
  ~ScopedHierarchyStorage() { slot_ = previous_; }
  ScopedHierarchyStorage(const ScopedHierarchyStorage &) = delete;
  ScopedHierarchyStorage &operator=(const ScopedHierarchyStorage &) = delete;

private:
  ImGuiStorage *&slot_;
  ImGuiStorage *previous_;
};

template <typename StateT>
std::vector<HierarchyRow> BuildHierarchyRows(const StateT &state,
                                             std::span<const SceneDocument::NodeView> nodes,
                                             std::string_view filter) {
  std::vector<HierarchyRow> rows;
  rows.reserve(nodes.size());
  if (!filter.empty()) {
    for (const auto &node : nodes)
      if (ContainsAsciiInsensitive(node.name, filter))
        rows.push_back({&node, 0, false});
    return rows;
  }

  std::unordered_map<runtime::Id, std::size_t> by_id;
  by_id.reserve(nodes.size());
  for (std::size_t i = 0; i < nodes.size(); ++i)
    by_id.emplace(nodes[i].id, i);
  const auto end = nodes.size();
  struct Links final {
    std::size_t first_child;
    std::size_t next_sibling;
    bool expanded = false;
  };
  std::vector<Links> links(nodes.size(), {end, end});
  // Reuse the current slot lookup instead of allocating another hash node per expanded key.
  // Full scope equality prevents a reused entity ID from opening a replacement document/node.
  for (const auto &key : state.hierarchy_expanded) {
    const auto current = by_id.find(key.id);
    if (current != by_id.end() && nodes[current->second].Key() == key)
      links[current->second].expanded = true;
  }
  std::size_t first_root = end;
  // Prepend in reverse input order: roots and each child group retain exact Runtime order,
  // including children stored before their parent and parents absent from document metadata.
  for (std::size_t i = nodes.size(); i > 0;) {
    --i;
    const auto parent = by_id.find(nodes[i].parent);
    auto &first = nodes[i].parent != 0 && parent != by_id.end() ? links[parent->second].first_child
                                                                : first_root;
    links[i].next_sibling = first;
    first = i;
  }

  // All links and borrows are frame-local. Explicit work storage grows with input, so a valid
  // deep tree cannot exhaust the native stack. Returned rows borrow the caller-owned snapshot;
  // the index links retain no topology or name view after this call.
  struct Pending final {
    std::size_t slot;
    std::uint32_t depth;
  };
  std::vector<Pending> pending;
  pending.reserve(nodes.size());
  if (first_root != end)
    pending.push_back({first_root, 0});
  while (!pending.empty()) {
    const auto current = pending.back();
    pending.pop_back();
    const auto &node = nodes[current.slot];
    const auto &link = links[current.slot];
    const bool has_children = link.first_child != end;
    rows.push_back({&node, current.depth, has_children, link.expanded});
    if (link.next_sibling != end)
      pending.push_back({link.next_sibling, current.depth});
    if (has_children && link.expanded)
      pending.push_back({link.first_child, current.depth + 1});
  }
  return rows;
}

template <typename StateT>
bool ApplyHierarchySelection(StateT &state, SceneDocument &scene,
                             std::span<const SceneDocument::NodeKey> visible,
                             SceneDocument::NodeKey entity, bool additive, bool range) {
  const auto target = std::ranges::find(visible, entity);
  if (target == visible.end())
    return false;

  std::vector<SceneDocument::NodeKey> selection;
  if (range && state.hierarchy_selection_anchor) {
    const auto anchor = std::ranges::find(visible, *state.hierarchy_selection_anchor);
    if (anchor != visible.end()) {
      const auto first = std::min(anchor, target);
      const auto last = std::max(anchor, target);
      selection.assign(first, std::next(last));
    }
  }
  if (selection.empty() && additive) {
    for (const auto selected : scene.Selection()) {
      const auto key = scene.Key(selected);
      if (!key)
        return false;
      selection.push_back(*key);
    }
    if (const auto selected = std::ranges::find(selection, entity); selected != selection.end())
      selection.erase(selected);
    else
      selection.push_back(entity);
  } else if (selection.empty()) {
    selection.push_back(entity);
  }
  if (!scene.Select(selection))
    return false;
  if (!range || !state.hierarchy_selection_anchor)
    state.hierarchy_selection_anchor = entity;
  return true;
}

std::size_t SiblingIndex(std::span<const SceneDocument::NodeView> nodes, runtime::Id entity) {
  const auto target = std::ranges::find(nodes, entity, &SceneDocument::NodeView::id);
  if (target == nodes.end())
    return 0;
  return static_cast<std::size_t>(std::ranges::count_if(
      nodes.begin(), target, [parent = target->parent](const SceneDocument::NodeView &node) {
        return node.parent == parent;
      }));
}

bool MoveHierarchySelection(SceneDocument &scene, std::span<const SceneDocument::NodeView> nodes,
                            int direction) {
  if (scene.Selection().size() != 1 || direction == 0)
    return false;
  const auto entity = scene.Selection().front();
  const auto target = std::ranges::find(nodes, entity, &SceneDocument::NodeView::id);
  if (target == nodes.end())
    return false;
  const auto sibling_count = static_cast<std::size_t>(
      std::ranges::count(nodes, target->parent, &SceneDocument::NodeView::parent));
  const auto current = SiblingIndex(nodes, entity);
  if ((direction < 0 && current == 0) || (direction > 0 && current + 1 >= sibling_count))
    return false;
  const auto parent = target->parent == 0 ? std::nullopt : scene.Key(target->parent);
  if (target->parent != 0 && !parent)
    return false;
  return scene.Move(target->Key(), parent, direction < 0 ? current - 1 : current + 1);
}

const char *ThumbnailLabel(ThumbnailState state) {
  switch (state) {
  case ThumbnailState::Loading:
    return "[Loading]";
  case ThumbnailState::Ready:
    return "[Ready]";
  case ThumbnailState::Failed:
    return "[Failed]";
  }
  return "[Unknown]";
}

// ImHashStr interprets ### even inside a PushID string. Hash owning scope and identity
// as raw bytes; display names never participate in control identity.
ImGuiID ContentIdentity(ImGuiID scope, std::string_view role, std::string_view key) {
  const auto seed = ImHashData(role.data(), role.size(), scope);
  return ImHashData(key.data(), key.size(), seed);
}

ImGuiID ContentRowId(ImGuiID scope, std::string_view role, std::string_view key) {
  return ImHashStr("##content-row", 0, ContentIdentity(scope, role, key));
}

bool LiteralContentRow(std::string_view text, bool selected) {
  auto position = ImGui::GetCursorScreenPos();
  position.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
  const bool activated =
      ImGui::Selectable("##content-row", selected, ImGuiSelectableFlags_AllowDoubleClick,
                        ImVec2(0, ImGui::GetTextLineHeight()));
  ImGui::GetWindowDrawList()->AddText(position, ImGui::GetColorU32(ImGuiCol_Text), text.data(),
                                      text.data() + text.size());
  return activated;
}

bool ActionableConflict(const DirtyConflict &conflict) noexcept {
  return conflict.choice == DirtyConflictChoice::Pending ||
         conflict.choice == DirtyConflictChoice::Compare;
}

bool AcceptAssetDrop(ProjectContentSession &content, const std::filesystem::path &folder) {
  if (!ImGui::BeginDragDropTarget())
    return false;
  bool moved = false;
  if (const auto *payload = ImGui::AcceptDragDropPayload(AssetDragPayload::kType.data());
      payload != nullptr && payload->DataSize == sizeof(AssetDragData)) {
    const auto &data = *static_cast<const AssetDragData *>(payload->Data);
    moved = content.Move(
        {std::string(AssetDragPayload::kType), data.project_generation, data.asset}, folder);
  }
  ImGui::EndDragDropTarget();
  return moved;
}

template <typename StateT>
void ApplyPendingHierarchyRequests(StateT &state, SceneDocument *scene, bool editable,
                                   bool retain_rename, bool hidden_row_count) {
  state.hierarchy_visible_rows = 0;
  state.hierarchy_rendered_rows = 0;
  state.hierarchy_row_observations.clear();
  state.hierarchy_selection = 0;
  if (scene == nullptr) {
    state.hierarchy_selection_anchor.reset();
    state.hierarchy_navigation_cursor.reset();
    state.hierarchy_navigation_generation = 0;
    state.hierarchy_expanded.clear();
    state.hierarchy_selection_request.reset();
    state.hierarchy_create_request.reset();
    state.hierarchy_move_request.reset();
    state.hierarchy_reorder_request.reset();
    state.hierarchy_expansion_request.reset();
    state.hierarchy_rename_target.reset();
    state.hierarchy_rename_request.reset();
    state.hierarchy_error.clear();
    return;
  }
  if (!editable) {
    state.hierarchy_create_request.reset();
    state.hierarchy_move_request.reset();
    state.hierarchy_reorder_request.reset();
    state.hierarchy_rename_request.reset();
    if (!retain_rename)
      state.hierarchy_rename_target.reset();
  }
  // Expansion pruning, queued selection, sibling reorder and hidden counts need this snapshot.
  // Ordinary rendering takes its own fresh observation after any authoring buttons run.
  const bool needs_nodes = !state.hierarchy_expanded.empty() || state.hierarchy_selection_request ||
                           state.hierarchy_reorder_request || hidden_row_count;
  const auto nodes = needs_nodes ? scene->Nodes() : std::vector<SceneDocument::NodeView>{};
  if (!state.hierarchy_expanded.empty()) {
    std::unordered_map<runtime::Id, SceneDocument::NodeKey> current_keys;
    current_keys.reserve(nodes.size());
    for (const auto &node : nodes)
      current_keys.emplace(node.id, node.Key());
    std::erase_if(state.hierarchy_expanded, [&](const auto key) {
      const auto current = current_keys.find(key.id);
      return current == current_keys.end() || current->second != key;
    });
  }
  if (state.hierarchy_selection_anchor &&
      scene->Key(state.hierarchy_selection_anchor->id) != state.hierarchy_selection_anchor)
    state.hierarchy_selection_anchor.reset();
  if (state.hierarchy_rename_target &&
      scene->Key(state.hierarchy_rename_target->id) != state.hierarchy_rename_target)
    state.hierarchy_rename_target.reset();

  if (state.hierarchy_expansion_request) {
    const auto request = std::exchange(state.hierarchy_expansion_request, std::nullopt);
    if (scene->Key(request->first.id) == request->first) {
      const auto expanded = std::ranges::find(state.hierarchy_expanded, request->first);
      if (request->second && expanded == state.hierarchy_expanded.end())
        state.hierarchy_expanded.push_back(request->first);
      else if (!request->second && expanded != state.hierarchy_expanded.end())
        state.hierarchy_expanded.erase(expanded);
    }
  }

  if (state.hierarchy_selection_request || hidden_row_count) {
    // Queued range selection and hidden-window statistics require the complete projection.
    // Visible DrawHierarchy computes its own current UI rows.
    const auto rows =
        BuildHierarchyRows(state, nodes, std::string_view(state.hierarchy_filter.data()));
    std::vector<SceneDocument::NodeKey> visible;
    visible.reserve(rows.size());
    for (const auto &row : rows)
      visible.push_back(row.node->Key());
    state.hierarchy_visible_rows = static_cast<std::uint32_t>(
        std::min<std::size_t>(rows.size(), std::numeric_limits<std::uint32_t>::max()));

    if (state.hierarchy_selection_request) {
      const auto request = std::exchange(state.hierarchy_selection_request, std::nullopt);
      static_cast<void>(ApplyHierarchySelection(state, *scene, visible, request->entity,
                                                request->additive, request->range));
    }
  }
  if (state.hierarchy_move_request) {
    const auto request = std::exchange(state.hierarchy_move_request, std::nullopt);
    static_cast<void>(scene->Move(request->entity, request->parent, request->index));
  }
  if (state.hierarchy_reorder_request) {
    const auto direction = std::exchange(state.hierarchy_reorder_request, std::nullopt);
    static_cast<void>(MoveHierarchySelection(*scene, nodes, *direction));
  }
  if (state.hierarchy_rename_request) {
    auto request = std::exchange(state.hierarchy_rename_request, std::nullopt);
    if (!scene->Rename(request->first, std::move(request->second)))
      state.hierarchy_error = "Rename rejected because the entity or document generation is stale.";
    else
      state.hierarchy_error.clear();
  }
  if (state.hierarchy_create_request) {
    auto request = std::exchange(state.hierarchy_create_request, std::nullopt);
    const bool stale_parent = request->parent && scene->Key(request->parent->id) != request->parent;
    const bool stale_document =
        request->document_generation != 0 && request->document_generation != scene->Generation();
    const auto parent = request->parent ? request->parent->id : 0;
    const auto created = stale_parent || stale_document ? runtime::Id{}
                         : request->kind == 1
                             ? scene->CreateCamera(std::move(request->name), parent)
                         : request->kind == 2 ? scene->CreateLight(std::move(request->name), parent)
                         : request->kind == 0 ? scene->Create(std::move(request->name), parent)
                                              : runtime::Id{};
    if (created == 0) {
      state.hierarchy_error =
          "Create rejected. Check the single-line name and current scene/parent.";
    } else {
      const std::array selection{created};
      static_cast<void>(scene->Select(selection));
      state.hierarchy_selection_anchor = scene->Key(created);
      if (request->parent && std::ranges::find(state.hierarchy_expanded, *request->parent) ==
                                 state.hierarchy_expanded.end())
        state.hierarchy_expanded.push_back(*request->parent);
      state.hierarchy_filter.fill({});
      state.hierarchy_error.clear();
    }
  }
  state.hierarchy_selection = static_cast<std::uint32_t>(
      std::min<std::size_t>(scene->Selection().size(), std::numeric_limits<std::uint32_t>::max()));
}

template <typename StateT> void CopyHierarchySelection(StateT &state, SceneDocument &scene) {
  if (!scene.CopySelection()) {
    state.hierarchy_error = "Copy rejected because the selection is empty or stale.";
    state.hierarchy_status.clear();
    return;
  }
  state.hierarchy_status = "Copied selected subtrees.";
  state.hierarchy_error.clear();
}

template <typename StateT> void CutHierarchySelection(StateT &state, SceneDocument &scene) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  if (!scene.CutSelection()) {
    state.hierarchy_error = "Cut failed. Select existing Scene entities.";
    state.hierarchy_status.clear();
    return;
  }
  state.hierarchy_selection_anchor.reset();
  state.inspect_play_selection = false;
  state.hierarchy_status = "Cut selected subtrees. Paste or Undo.";
  state.hierarchy_error.clear();
}

template <typename StateT> void PasteHierarchySelection(StateT &state, SceneDocument &scene) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  if (!scene.Paste()) {
    state.hierarchy_error = "Paste failed. Copy a valid scene selection first.";
    state.hierarchy_status.clear();
    return;
  }
  state.hierarchy_selection_anchor =
      scene.Selection().size() == 1 ? scene.Key(scene.Selection().front()) : std::nullopt;
  state.hierarchy_filter.fill({});
  state.inspect_play_selection = false;
  state.hierarchy_status = "Pasted " + std::to_string(scene.Selection().size()) + " roots.";
  state.hierarchy_error.clear();
}

template <typename StateT> void DeleteHierarchySelection(StateT &state, SceneDocument &scene) {
  if (!scene.DeleteSelection()) {
    state.hierarchy_error = "Delete failed because the selection is empty or stale.";
    state.hierarchy_status.clear();
    return;
  }
  state.hierarchy_selection_anchor.reset();
  state.hierarchy_status = "Deleted selected entities. Undo restores them.";
  state.hierarchy_error.clear();
}

template <typename StateT> void DuplicateHierarchySelection(StateT &state, SceneDocument &scene) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  if (!scene.DuplicateSelection()) {
    state.hierarchy_error = "Duplicate failed because the selection is empty or stale.";
    state.hierarchy_status.clear();
    return;
  }
  state.hierarchy_selection_anchor =
      scene.Selection().size() == 1 ? scene.Key(scene.Selection().front()) : std::nullopt;
  state.hierarchy_filter.fill({});
  state.inspect_play_selection = false;
  state.hierarchy_status = "Duplicated " + std::to_string(scene.Selection().size()) + " roots.";
  state.hierarchy_error.clear();
}

// Keep every toolbar control reachable when a dock is narrowed or the font grows.
void ContinueViewportToolbar(float next_width = detail::IconButtonExtent()) {
  const auto right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
  if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + next_width <= right)
    ImGui::SameLine();
}

template <typename StateT>
void DrawHierarchy(StateT &state, SceneDocument *scene, ProductShell &shell,
                   bool interaction_blocked, bool editable, bool rename_editable) {
  ImGui::SetNextItemWidth(-1.0F);
  ImGui::InputTextWithHint("##hierarchy-filter", "Filter entities...",
                           state.hierarchy_filter.data(), state.hierarchy_filter.size());
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Filter entities. Ctrl+A selects all visible Hierarchy rows.");
  if (scene == nullptr) {
    state.hierarchy_context_keys.clear();
    ImGui::TextUnformatted("No scene is open.");
    return;
  }

  const auto capture_create = [&](std::size_t control) {
    const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
    state.hierarchy_create_positions[control] =
        std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
  };
  const auto feedback = [&](const char *action, const char *shortcut = nullptr) {
    const auto item = GImGui->LastItemData;
    if (!state.hierarchy_status.empty() && ImGui::IsItemHovered())
      ImGui::SetTooltip("%s%s%s\nPrevious operation: %s", action, shortcut ? " | " : "",
                        shortcut ? shortcut : "", state.hierarchy_status.c_str());
    GImGui->LastItemData = item;
  };
  ImGui::BeginDisabled(interaction_blocked || !state.app_focused);
  if (detail::SmallIconButton("Create entity...", detail::EditorIcon::Add))
    ImGui::OpenPopup("Create entity");
  capture_create(7);
  feedback("Create entity...");
  ImGui::EndDisabled();
  const auto create_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Create entity")) {
    ImGui::BeginDisabled(interaction_blocked || !state.app_focused);
    const float field_width = std::max(
        1.0F, std::min(ImGui::GetFontSize() * 18, ImGui::GetMainViewport()->WorkSize.x - 80));
    ImGui::SetNextItemWidth(field_width);
    if (ImGui::InputTextWithHint("Name", "New entity name...", state.hierarchy_create_name.data(),
                                 state.hierarchy_create_name.size()))
      state.hierarchy_create_custom_name = true;
    capture_create(6);
    ImGui::BeginDisabled(!editable);
    ImGui::SetNextItemWidth(field_width);
    constexpr std::array kinds{"Empty", "Camera", "Light"};
    const bool kind_open = ImGui::BeginCombo("Type", kinds[state.hierarchy_create_kind]);
    capture_create(0);
    if (kind_open) {
      for (int kind = 0; kind < static_cast<int>(kinds.size()); ++kind) {
        if (ImGui::Selectable(kinds[kind], state.hierarchy_create_kind == kind)) {
          if (!state.hierarchy_create_custom_name)
            std::snprintf(state.hierarchy_create_name.data(), state.hierarchy_create_name.size(),
                          "%s", kind == 0 ? "Entity" : kinds[kind]);
          state.hierarchy_create_kind = kind;
        }
        capture_create(static_cast<std::size_t>(kind + 1));
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::Separator();
    if (ImGui::MenuItem("Create root", "Ctrl+Shift+N", false, editable))
      state.hierarchy_create_request = typename StateT::HierarchyCreateRequest{
          std::string(state.hierarchy_create_name.data()), std::nullopt,
          state.hierarchy_create_kind, scene->Generation()};
    capture_create(4);
    const bool one_selected = scene->Selection().size() == 1;
    if (ImGui::MenuItem("Create child", nullptr, false, editable && one_selected)) {
      if (const auto parent = scene->Key(scene->Selection().front()))
        state.hierarchy_create_request = typename StateT::HierarchyCreateRequest{
            std::string(state.hierarchy_create_name.data()), parent, state.hierarchy_create_kind,
            scene->Generation()};
      else
        state.hierarchy_error = "Create rejected because the selected parent is stale.";
    }
    capture_create(5);
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = create_item;
  ContinueViewportToolbar();
  ImGui::BeginDisabled(scene->Selection().empty() || !editable);
  if (detail::SmallIconButton("Delete selected", detail::EditorIcon::Delete, false, "Delete")) {
    static_cast<void>(shell.RouteCommand("editor.scene.delete"));
    DeleteHierarchySelection(state, *scene);
  }
  capture_create(8);
  feedback("Delete selected", "Delete");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(scene->Selection().empty() || interaction_blocked);
  if (detail::SmallIconButton("Copy", detail::EditorIcon::Copy, false, "Ctrl+C"))
    CopyHierarchySelection(state, *scene);
  capture_create(9);
  feedback("Copy", "Ctrl+C");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(scene->Selection().empty() || !editable);
  if (detail::SmallIconButton("Cut", detail::EditorIcon::Cut, false, "Ctrl+X")) {
    static_cast<void>(shell.RouteCommand("editor.scene.cut"));
    CutHierarchySelection(state, *scene);
  }
  const auto cut_min = ImGui::GetItemRectMin(), cut_max = ImGui::GetItemRectMax();
  state.hierarchy_cut_position =
      std::array{(cut_min.x + cut_max.x) * 0.5F, (cut_min.y + cut_max.y) * 0.5F};
  capture_create(10);
  feedback("Cut", "Ctrl+X");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(!editable);
  if (detail::SmallIconButton("Paste", detail::EditorIcon::Paste, false, "Ctrl+V"))
    PasteHierarchySelection(state, *scene);
  capture_create(11);
  feedback("Paste", "Ctrl+V");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(scene->Selection().empty() || !editable);
  if (detail::SmallIconButton("Duplicate", detail::EditorIcon::Duplicate, false, "Ctrl+D")) {
    static_cast<void>(shell.RouteCommand("editor.scene.duplicate"));
    DuplicateHierarchySelection(state, *scene);
  }
  capture_create(12);
  feedback("Duplicate", "Ctrl+D");
  ImGui::EndDisabled();
  if (editable && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      !ImGui::GetIO().WantTextInput &&
      !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
      ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
    static_cast<void>(shell.RouteCommand("editor.scene.delete"));
    DeleteHierarchySelection(state, *scene);
  }
  const auto nodes = scene->Nodes();
  const std::string_view filter(state.hierarchy_filter.data());
  if (state.hierarchy_navigation_generation != scene->Generation() ||
      state.hierarchy_navigation_filter != filter) {
    state.hierarchy_navigation_cursor.reset();
    state.hierarchy_selection_anchor.reset();
    state.hierarchy_navigation_generation = scene->Generation();
    state.hierarchy_navigation_filter = filter;
  }
  auto rows = BuildHierarchyRows(state, nodes, filter);
  std::vector<SceneDocument::NodeKey> visible;
  visible.reserve(rows.size());
  for (const auto &row : rows)
    visible.push_back(row.node->Key());
  std::optional<SceneDocument::NodeKey> reveal;
  const bool keyboard =
      state.app_focused && !state.game_input_focused && !interaction_blocked &&
      !state.hierarchy_rename_target && !state.scene_drag && !state.native_scene_drag_origin &&
      !state.native_scene_drag && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::GetDragDropPayload() &&
      !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
      !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  if (keyboard && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeySuper) {
    const auto pressed = [&](ImGuiKey key) {
      constexpr auto flags = ImGuiInputFlags_RouteFocused | ImGuiInputFlags_Repeat;
      const bool plain = ImGui::Shortcut(key, flags);
      const bool range = ImGui::Shortcut(ImGuiMod_Shift | key, flags);
      return plain || range;
    };
    const bool first = pressed(ImGuiKey_Home), last = pressed(ImGuiKey_End);
    const bool previous = pressed(ImGuiKey_UpArrow), next = pressed(ImGuiKey_DownArrow);
    constexpr auto flags = ImGuiInputFlags_RouteFocused | ImGuiInputFlags_Repeat;
    const bool left = ImGui::Shortcut(ImGuiKey_LeftArrow, flags);
    const bool right = ImGui::Shortcut(ImGuiKey_RightArrow, flags);
    if (!rows.empty() && (first || last || previous || next ||
                          ((left || right) && !ImGui::GetIO().KeyShift && filter.empty()))) {
      auto cursor = visible.end();
      // A collapsed/filtered multi-selection may contain many hidden entities. Membership
      // must not scan that entire selection for every visible fallback candidate.
      const std::unordered_set<runtime::Id> selected_ids(scene->Selection().begin(),
                                                         scene->Selection().end());
      const auto selected = [&](SceneDocument::NodeKey key) {
        return selected_ids.contains(key.id);
      };
      if (state.hierarchy_navigation_cursor && selected(*state.hierarchy_navigation_cursor))
        cursor = std::ranges::find(visible, *state.hierarchy_navigation_cursor);
      if (cursor == visible.end())
        cursor = std::ranges::find_if(visible, selected);
      auto index = cursor == visible.end() ? (previous || last ? rows.size() - 1 : 0)
                                           : static_cast<std::size_t>(cursor - visible.begin());
      const auto initial = visible[index];
      bool expansion_changed = false;
      if (first)
        index = 0;
      else if (last)
        index = rows.size() - 1;
      else if (previous || next) {
        if (cursor != visible.end())
          index = previous ? (index == 0 ? 0 : index - 1) : std::min(index + 1, rows.size() - 1);
      } else if (!ImGui::GetIO().KeyShift && filter.empty()) {
        const auto expanded = std::ranges::find(state.hierarchy_expanded, initial);
        if (right && rows[index].has_children && expanded == state.hierarchy_expanded.end()) {
          state.hierarchy_expanded.push_back(initial);
          expansion_changed = true;
        } else if (left && rows[index].has_children && expanded != state.hierarchy_expanded.end()) {
          state.hierarchy_expanded.erase(expanded);
          expansion_changed = true;
        } else if (right && rows[index].has_children && index + 1 < rows.size()) {
          ++index;
        } else if (left && rows[index].node->parent) {
          const auto parent = std::ranges::find_if(
              visible, [&](auto key) { return key.id == rows[index].node->parent; });
          if (parent != visible.end())
            index = static_cast<std::size_t>(parent - visible.begin());
        }
      }
      const auto target = visible[index];
      if (first || last || previous || next || !ImGui::GetIO().KeyShift) {
        const bool range = ImGui::GetIO().KeyShift;
        if (range &&
            (!state.hierarchy_selection_anchor ||
             std::ranges::find(visible, *state.hierarchy_selection_anchor) == visible.end()))
          state.hierarchy_selection_anchor = initial;
        CancelSceneGestures(state);
        CancelInspectorDrafts(state);
        if (ApplyHierarchySelection(state, *scene, visible, target, false, range)) {
          state.hierarchy_navigation_cursor = target;
          reveal = target;
        }
      }
      // Expansion changes must be reflected by the same frame's clipper and range snapshot.
      if (expansion_changed) {
        rows = BuildHierarchyRows(state, nodes, filter);
        visible.clear();
        for (const auto &row : rows)
          visible.push_back(row.node->Key());
      }
    }
  }
  state.hierarchy_visible_rows = static_cast<std::uint32_t>(
      std::min<std::size_t>(rows.size(), std::numeric_limits<std::uint32_t>::max()));
  state.hierarchy_rendered_rows = 0;
  if (!interaction_blocked && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      !ImGui::GetIO().WantTextInput &&
      ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, ImGuiInputFlags_RouteFocused)) {
    CancelSceneGestures(state);
    if (scene->Select(visible)) {
      static_cast<void>(shell.RouteCommand("editor.scene.select-all"));
      state.hierarchy_navigation_cursor.reset();
      state.hierarchy_selection_anchor =
          visible.empty() ? std::nullopt : std::optional{visible.front()};
      state.hierarchy_status = "Selected " + std::to_string(visible.size()) + " visible rows.";
      state.hierarchy_error.clear();
    } else {
      state.hierarchy_error = "Selection rejected because entity generations changed.";
      state.hierarchy_status.clear();
    }
  }

  const auto begin_rename = [&](const SceneDocument::NodeView &node) {
    auto count = std::min(node.name.size(), state.hierarchy_rename.size() - 1);
    // Never cut a UTF-8 sequence in half: back up to a code point boundary.
    while (count > 0 && count < node.name.size() &&
           (static_cast<unsigned char>(node.name[count]) & 0xC0U) == 0x80U)
      --count;
    std::memcpy(state.hierarchy_rename.data(), node.name.data(), count);
    state.hierarchy_rename[count] = {};
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    state.hierarchy_rename_target = node.Key();
    state.hierarchy_rename_focus_pending = true;
    static_cast<void>(shell.RouteCommand("editor.scene.rename"));
    state.hierarchy_error.clear();
  };
  const SceneDocument::NodeView *selected_node = nullptr;
  if (scene->Selection().size() == 1) {
    const auto selected =
        std::ranges::find(nodes, scene->Selection().front(), &SceneDocument::NodeView::id);
    if (selected != nodes.end())
      selected_node = &*selected;
  }

  if (selected_node && editable && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      !ImGui::GetIO().WantTextInput && ImGui::Shortcut(ImGuiKey_F2, ImGuiInputFlags_RouteFocused))
    begin_rename(*selected_node);
  ContinueViewportToolbar();
  ImGui::BeginDisabled(selected_node == nullptr || !editable);
  if (detail::SmallIconButton("Rename", detail::EditorIcon::Rename, false, "F2") &&
      selected_node != nullptr)
    begin_rename(*selected_node);
  capture_create(13);
  feedback("Rename", "F2");
  ContinueViewportToolbar();
  if (detail::SmallIconButton("Move up", detail::EditorIcon::Up))
    static_cast<void>(MoveHierarchySelection(*scene, nodes, -1));
  capture_create(14);
  feedback("Move up");
  ContinueViewportToolbar();
  if (detail::SmallIconButton("Move down", detail::EditorIcon::Down))
    static_cast<void>(MoveHierarchySelection(*scene, nodes, 1));
  capture_create(15);
  feedback("Move down");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  if (detail::SmallIconButton("Clear selection", detail::EditorIcon::Clear)) {
    static_cast<void>(scene->Select(std::span<const runtime::Id>{}));
    state.hierarchy_selection_anchor.reset();
    state.hierarchy_navigation_cursor.reset();
  }
  capture_create(16);
  feedback("Clear selection");
  if (!state.hierarchy_error.empty())
    ImGui::TextWrapped("%s", state.hierarchy_error.c_str());
  ImGui::Separator();

  const auto handle_selection = [&](SceneDocument::NodeKey entity) {
    const auto &io = ImGui::GetIO();
    static_cast<void>(
        ApplyHierarchySelection(state, *scene, visible, entity, io.KeyCtrl, io.KeyShift));
    state.hierarchy_navigation_cursor = entity;
  };
  const auto handle_drag = [&](const SceneDocument::NodeView &node) {
    if (!editable)
      return;
    if (ImGui::BeginDragDropSource()) {
      const HierarchyDragData drag{node.id, node.entity_generation, node.document_generation};
      ImGui::SetDragDropPayload(kHierarchyDragType.data(), &drag, sizeof(drag));
      ImGui::Text("Move %.*s", static_cast<int>(node.name.size()), node.name.data());
      ImGui::EndDragDropSource();
    }
    if (!ImGui::BeginDragDropTarget())
      return;
    if (const auto *payload = ImGui::AcceptDragDropPayload(kHierarchyDragType.data());
        payload != nullptr && payload->DataSize == sizeof(HierarchyDragData)) {
      const auto &drag = *static_cast<const HierarchyDragData *>(payload->Data);
      const SceneDocument::NodeKey dragged{drag.entity, drag.entity_generation,
                                           drag.document_generation};
      const auto child_count = static_cast<std::size_t>(
          std::ranges::count(nodes, node.id, &SceneDocument::NodeView::parent));
      static_cast<void>(scene->Move(dragged, node.Key(), child_count));
    }
    ImGui::EndDragDropTarget();
  };

  std::optional<SceneDocument::NodeKey> context_open;
  const bool context_allowed = !interaction_blocked && state.app_focused;
  if (!context_allowed)
    state.hierarchy_context_keys.clear();
  ImGuiStorage tree_storage;
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(rows.size()));
  if (reveal) {
    const auto target = std::ranges::find(visible, *reveal);
    if (target != visible.end())
      clipper.IncludeItemByIndex(static_cast<int>(target - visible.begin()));
  }
  while (clipper.Step()) {
    for (int row_index = clipper.DisplayStart; row_index < clipper.DisplayEnd; ++row_index) {
      const auto &row = rows[static_cast<std::size_t>(row_index)];
      const auto &node = *row.node;
      const auto key = node.Key();
      const float indent = static_cast<float>(row.depth) * ImGui::GetTreeNodeToLabelSpacing();
      if (indent > 0.0F)
        ImGui::Indent(indent);

      const bool is_expanded = row.expanded;
      ImGuiTreeNodeFlags flags =
          ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen;
      if (filter.empty() && row.has_children) {
        flags |= ImGuiTreeNodeFlags_OpenOnArrow;
        ImGui::SetNextItemOpen(is_expanded, ImGuiCond_Always);
      } else {
        flags |= ImGuiTreeNodeFlags_Leaf;
      }
      if (std::ranges::find(scene->Selection(), node.id) != scene->Selection().end())
        flags |= ImGuiTreeNodeFlags_Selected;

      const auto tree_id = "##hierarchy-" + std::to_string(node.id) + "-" +
                           std::to_string(node.entity_generation) + "-" +
                           std::to_string(node.document_generation);
      bool open;
      {
        ScopedHierarchyStorage storage_scope(tree_storage);
        open = ImGui::TreeNodeEx(tree_id.c_str(), flags, "%.*s", static_cast<int>(node.name.size()),
                                 node.name.data());
      }
      const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
      state.hierarchy_row_observations.push_back(
          {key,
           {(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F},
           filter.empty() && row.has_children ? std::optional{open} : std::nullopt});
      if (reveal == key)
        ImGui::SetScrollHereY();
      const bool toggled = ImGui::IsItemToggledOpen();
      if (context_allowed && ImGui::IsItemHovered() &&
          ImGui::IsMouseReleased(ImGuiMouseButton_Right))
        context_open = key;
      if (ImGui::IsItemClicked() && !toggled)
        handle_selection(key);
      if (editable && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        begin_rename(node);
      if (filter.empty() && row.has_children && toggled) {
        if (open && !is_expanded)
          state.hierarchy_expanded.push_back(key);
        else if (!open && is_expanded) {
          const auto expanded = std::ranges::find(state.hierarchy_expanded, key);
          if (expanded != state.hierarchy_expanded.end())
            state.hierarchy_expanded.erase(expanded);
        }
      }
      handle_drag(node);
      if (indent > 0.0F)
        ImGui::Unindent(indent);
      ++state.hierarchy_rendered_rows;
    }
  }
  clipper.End();

  ImGui::Selectable("Drop here to move to scene root", false, ImGuiSelectableFlags_AllowOverlap);
  if (editable && ImGui::BeginDragDropTarget()) {
    if (const auto *payload = ImGui::AcceptDragDropPayload(kHierarchyDragType.data());
        payload != nullptr && payload->DataSize == sizeof(HierarchyDragData)) {
      const auto &drag = *static_cast<const HierarchyDragData *>(payload->Data);
      const SceneDocument::NodeKey dragged{drag.entity, drag.entity_generation,
                                           drag.document_generation};
      const auto root_count = static_cast<std::size_t>(
          std::ranges::count(nodes, runtime::Id{}, &SceneDocument::NodeView::parent));
      static_cast<void>(scene->Move(dragged, std::nullopt, root_count));
    }
    ImGui::EndDragDropTarget();
  }
  if (visible.empty())
    ImGui::TextDisabled("No matching entities.");

  // Mutating commands run only after row/drag traversal has finished borrowing NodeViews.
  // Keep owning keys for the popup lifetime so an external selection or reload cannot retarget it.
  if (context_open) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    ImGui::ClearActiveID();
    const bool selected =
        std::ranges::find(scene->Selection(), context_open->id) != scene->Selection().end();
    if (selected || ApplyHierarchySelection(state, *scene, visible, *context_open, false, false)) {
      state.hierarchy_context_keys.clear();
      for (const auto id : scene->Selection())
        if (const auto key = scene->Key(id))
          state.hierarchy_context_keys.push_back(*key);
      state.hierarchy_navigation_cursor = *context_open;
      state.inspect_play_selection = false;
      ImGui::OpenPopup("Entity actions###editor.hierarchy.context");
    }
  }
  enum class ContextAction { Copy, Cut, Paste, Duplicate, Rename, Delete };
  std::optional<ContextAction> context_action;
  if (ImGui::BeginPopup("Entity actions###editor.hierarchy.context")) {
    bool current = context_allowed && !state.hierarchy_context_keys.empty() &&
                   state.hierarchy_context_keys.size() == scene->Selection().size();
    if (current)
      for (std::size_t index = 0; index < state.hierarchy_context_keys.size(); ++index) {
        const auto key = state.hierarchy_context_keys[index];
        if (scene->Selection()[index] != key.id || scene->Key(key.id) != key) {
          current = false;
          break;
        }
      }
    if (!current) {
      state.hierarchy_context_keys.clear();
      ImGui::CloseCurrentPopup();
    } else {
      const auto action = [&](const char *label, const char *shortcut, ContextAction command,
                              bool enabled) {
        if (ImGui::MenuItem(label, shortcut, false, enabled))
          context_action = command;
        const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
        state.hierarchy_context_positions[static_cast<std::size_t>(command)] =
            std::array{(minimum.x + maximum.x) * .5F, (minimum.y + maximum.y) * .5F};
      };
      action("Copy", "Ctrl+C", ContextAction::Copy, true);
      action("Cut", "Ctrl+X", ContextAction::Cut, editable);
      action("Paste", "Ctrl+V", ContextAction::Paste, editable);
      action("Duplicate", "Ctrl+D", ContextAction::Duplicate, editable);
      ImGui::Separator();
      action("Rename", "F2", ContextAction::Rename,
             editable && state.hierarchy_context_keys.size() == 1);
      action("Delete", "Delete", ContextAction::Delete, editable);
    }
    ImGui::EndPopup();
  }
  if (context_action) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    ImGui::ClearActiveID();
    switch (*context_action) {
    case ContextAction::Copy:
      CopyHierarchySelection(state, *scene);
      break;
    case ContextAction::Cut:
      static_cast<void>(shell.RouteCommand("editor.scene.cut"));
      CutHierarchySelection(state, *scene);
      break;
    case ContextAction::Paste:
      PasteHierarchySelection(state, *scene);
      break;
    case ContextAction::Duplicate:
      static_cast<void>(shell.RouteCommand("editor.scene.duplicate"));
      DuplicateHierarchySelection(state, *scene);
      break;
    case ContextAction::Rename: {
      const auto target = std::ranges::find(nodes, state.hierarchy_context_keys.front().id,
                                            &SceneDocument::NodeView::id);
      if (target != nodes.end())
        begin_rename(*target);
      break;
    }
    case ContextAction::Delete:
      static_cast<void>(shell.RouteCommand("editor.scene.delete"));
      DeleteHierarchySelection(state, *scene);
      break;
    }
  }
  if (!ImGui::IsPopupOpen("Entity actions###editor.hierarchy.context"))
    state.hierarchy_context_keys.clear();

  if (state.hierarchy_rename_target)
    ImGui::OpenPopup("Rename entity###editor.hierarchy.rename");
  if (ImGui::BeginPopupModal("Rename entity###editor.hierarchy.rename", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::BeginDisabled(!rename_editable);
    ImGui::SetNextItemWidth(320.0F);
    if (state.hierarchy_rename_focus_pending) {
      ImGui::SetKeyboardFocusHere();
      state.hierarchy_rename_focus_pending = false;
    }
    const bool entered =
        ImGui::InputText("Name", state.hierarchy_rename.data(), state.hierarchy_rename.size(),
                         ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    const bool clicked = detail::IconButton("Rename", detail::EditorIcon::Rename);
    const auto rename_min = ImGui::GetItemRectMin(), rename_max = ImGui::GetItemRectMax();
    state.hierarchy_rename_position =
        std::array{(rename_min.x + rename_max.x) * 0.5F, (rename_min.y + rename_max.y) * 0.5F};
    const bool submit = entered || clicked || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
                        ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (!state.hierarchy_rename_target) {
      // The target went stale (entity or document replaced) while the modal was open.
      state.hierarchy_error.clear();
      ImGui::CloseCurrentPopup();
    } else if (submit && rename_editable && !cancel) {
      if (scene->Rename(*state.hierarchy_rename_target,
                        std::string(state.hierarchy_rename.data()))) {
        state.hierarchy_rename_target.reset();
        state.hierarchy_error.clear();
        ImGui::CloseCurrentPopup();
      } else {
        state.hierarchy_error =
            "Rename rejected. Use a non-empty single-line name on a current entity.";
      }
    } else if (cancel) {
      state.hierarchy_rename_target.reset();
      state.hierarchy_error.clear();
      ImGui::CloseCurrentPopup();
    }
    if (!state.hierarchy_error.empty())
      ImGui::TextWrapped("%s", state.hierarchy_error.c_str());
    ImGui::EndPopup();
  }
  state.hierarchy_selection = static_cast<std::uint32_t>(
      std::min<std::size_t>(scene->Selection().size(), std::numeric_limits<std::uint32_t>::max()));
}

template <typename StateT>
bool FrameSceneSelection(StateT &state, const SceneDocument &scene, bool all = false,
                         double width = 0, double height = 0) {
  double min_x = std::numeric_limits<double>::infinity();
  double max_x = -min_x;
  double min_z = min_x;
  double max_z = -min_x;
  std::size_t included = 0;
  const auto include = [&](const runtime::Transform &pose) {
    ++included;
    min_x = std::min(min_x, pose.x);
    max_x = std::max(max_x, pose.x);
    min_z = std::min(min_z, pose.z);
    max_z = std::max(max_z, pose.z);
  };
  if (all || scene.Selection().size() > 1) {
    const auto poses = scene.WorldPoses();
    if (!poses)
      return false;
    const std::unordered_set<runtime::Id> selected(scene.Selection().begin(),
                                                   scene.Selection().end());
    for (const auto &pose : *poses)
      if (all || selected.contains(pose.id))
        include(pose.transform);
  } else {
    for (const auto id : scene.Selection()) {
      const auto pose = scene.WorldTransform(id);
      if (!pose)
        return false;
      include(*pose);
    }
  }
  if ((!all && included != scene.Selection().size()) ||
      min_x == std::numeric_limits<double>::infinity())
    return false;
  const double x = min_x * 0.5 + max_x * 0.5;
  const double z = min_z * 0.5 + max_z * 0.5;
  if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) > std::numeric_limits<float>::max() ||
      std::abs(z) > std::numeric_limits<float>::max())
    return false;
  state.scene_center_world = {static_cast<float>(x), static_cast<float>(z)};
  if (all)
    state.scene_pixels_per_unit = static_cast<float>(
        std::clamp(std::min(std::max(1.0, width - 48.0) / std::max(1.0, max_x - min_x),
                            std::max(1.0, height - 48.0) / std::max(1.0, max_z - min_z)),
                   4.0, 256.0));
  return true;
}

template <typename StateT>
bool FrameNativeSceneBounds(StateT &state, const std::array<double, 3> &minimum,
                            const std::array<double, 3> &maximum, double aspect) {
  if (!std::isfinite(aspect) || aspect <= 0)
    return false;
  for (std::size_t axis = 0; axis < 3; ++axis)
    if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) ||
        minimum[axis] > maximum[axis])
      return false;
  std::array<double, 3> center{}, extent{};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    center[axis] = minimum[axis] * 0.5 + maximum[axis] * 0.5;
    extent[axis] = maximum[axis] * 0.5 - minimum[axis] * 0.5;
    if (!std::isfinite(center[axis]) || std::abs(center[axis]) > 100000.0)
      return false;
  }
  const double radius = std::hypot(extent[0], extent[1], extent[2]);
  if (!std::isfinite(radius))
    return false;
  constexpr double kHalfVerticalFov = 0.425;
  const double half_fov =
      std::min(kHalfVerticalFov, std::atan(std::tan(kHalfVerticalFov) * aspect));
  const double distance = std::clamp(1.5 * radius / std::sin(half_fov), 2.0, 100.0);
  state.native_scene_orbit.target_y = center[1];
  state.native_scene_orbit.distance = distance;
  state.scene_center_world = {static_cast<float>(center[0]), static_cast<float>(center[2])};
  return true;
}

template <typename StateT>
bool FrameNativeSceneSelection(StateT &state, const SceneDocument &scene,
                               const ProjectContentSession *content, const MeshAssetCatalog *meshes,
                               double aspect) {
  if (scene.Selection().empty() || !std::isfinite(aspect) || aspect <= 0)
    return false;
  // Frame selected forests once, including children of an empty parent. Geometry
  // is CPU-owned; framing does not perform IO, publish assets, or consume the native upload budget.
  std::unordered_map<runtime::Id, std::vector<runtime::Id>> children;
  for (const auto &node : scene.Nodes())
    children[node.parent].push_back(node.id);
  std::vector<runtime::Id> pending(scene.Selection().begin(), scene.Selection().end());
  std::unordered_set<runtime::Id> visited;
  const auto infinity = std::numeric_limits<double>::infinity();
  std::array<double, 3> minimum{infinity, infinity, infinity};
  std::array<double, 3> maximum{-infinity, -infinity, -infinity};
  for (std::size_t index = 0; index < pending.size(); ++index) {
    const auto id = pending[index];
    if (!visited.insert(id).second)
      continue;
    if (const auto found = children.find(id); found != children.end())
      pending.insert(pending.end(), found->second.begin(), found->second.end());
    const auto key = scene.Key(id);
    const auto pose = scene.WorldTransform(id);
    if (!key || !pose || !runtime::IsValidTransform(*pose))
      return false;
    std::array<double, 3> low{-0.45, -0.45, -0.45}, high{0.45, 0.45, 0.45};
    auto matrix = runtime::ToMatrix(*pose);
    double offset_y = 0.5;
    if (content && meshes) {
      const auto component = scene.MeshRenderer(*key);
      const auto asset = component ? meshes->ResolveResource(component->mesh,
                                                             content->Browser().ProjectGeneration())
                                   : std::nullopt;
      if (asset && asset->geometry && content->Browser().Find(asset->asset)) {
        const auto exact = scene.WorldMatrix(id);
        bool valid = exact.has_value();
        for (std::size_t axis = 0; axis < 3; ++axis)
          valid = valid && std::isfinite(asset->geometry->minimum[axis]) &&
                  std::isfinite(asset->geometry->maximum[axis]) &&
                  asset->geometry->minimum[axis] <= asset->geometry->maximum[axis];
        if (valid) {
          matrix = *exact;
          std::ranges::copy(asset->geometry->minimum, low.begin());
          std::ranges::copy(asset->geometry->maximum, high.begin());
          offset_y = 0;
        }
      }
    }
    for (const double x : {low[0], high[0]})
      for (const double y : {low[1], high[1]})
        for (const double z : {low[2], high[2]}) {
          const std::array point{matrix[0] * x + matrix[4] * y + matrix[8] * z + matrix[12],
                                 matrix[1] * x + matrix[5] * y + matrix[9] * z + matrix[13] +
                                     offset_y,
                                 matrix[2] * x + matrix[6] * y + matrix[10] * z + matrix[14]};
          for (std::size_t axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(point[axis]))
              return false;
            minimum[axis] = std::min(minimum[axis], point[axis]);
            maximum[axis] = std::max(maximum[axis], point[axis]);
          }
        }
  }
  return FrameNativeSceneBounds(state, minimum, maximum, aspect);
}

const char *PauseReasonLabel(runtime::PauseReason reason) {
  switch (reason) {
  case runtime::PauseReason::None:
    return "None";
  case runtime::PauseReason::User:
    return "User pause";
  case runtime::PauseReason::StepComplete:
    return "Step complete";
  case runtime::PauseReason::DebuggerBreak:
    return "Debugger break";
  case runtime::PauseReason::RuntimeFailure:
    return "Runtime callback failed";
  }
  return "Unknown";
}
void DrawPlayEntityInspector(const runtime::RuntimeEntitySnapshot &entity) {
  ImGui::TextUnformatted("Play World (read-only)");
  ImGui::Text("Entity #%llu | Scene #%llu | %s", static_cast<unsigned long long>(entity.id),
              static_cast<unsigned long long>(entity.scene),
              entity.scene_state == runtime::SceneState::Active ? "Active" : "Inactive");
  ImGui::Text("Parent: #%llu", static_cast<unsigned long long>(entity.parent));
  const auto transform = [](const char *label, const runtime::Transform &pose) {
    ImGui::SeparatorText(label);
    ImGui::Text("Position: %.3f, %.3f, %.3f", pose.x, pose.y, pose.z);
    ImGui::Text("Rotation (quaternion): %.3f, %.3f, %.3f, %.3f", pose.qx, pose.qy, pose.qz,
                pose.qw);
    ImGui::Text("Scale: %.3f, %.3f, %.3f", pose.sx, pose.sy, pose.sz);
  };
  transform("Local Transform", entity.transform);
  transform("World Transform", entity.world_transform);
  if (entity.camera_data) {
    const auto &camera = *entity.camera_data;
    ImGui::SeparatorText("Camera");
    ImGui::Text("Vertical FOV: %.3f", camera.vertical_field_of_view);
    ImGui::Text("Near / Far: %.3f / %.3f", camera.near_plane, camera.far_plane);
  }
  if (entity.light_data) {
    ImGui::SeparatorText("Light");
    ImGui::Text("Intensity: %.3f", entity.light_data->intensity);
  }
  if (entity.mesh_data) {
    ImGui::SeparatorText("Mesh Renderer");
    ImGui::Text("Mesh: #%llu", static_cast<unsigned long long>(entity.mesh_data->mesh));
    ImGui::Text("Material shader: #%llu",
                static_cast<unsigned long long>(entity.mesh_data->material.shader));
  }
}

void DrawPlayOverview(const runtime::RuntimeInspectionSnapshot &snapshot) {
  ImGui::TextDisabled("Play World top-down X/Z (inspection snapshot)");
  const ImVec2 available = ImGui::GetContentRegionAvail();
  const ImVec2 size{std::max(available.x, 1.0F), 180.0F};
  ImGui::InvisibleButton("##play-overview", size);
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  auto *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(min, max, IM_COL32(22, 26, 33, 255));
  draw->PushClipRect(min, max, true);
  constexpr std::size_t max_markers = 4096;
  double min_x = 0.0, max_x = 0.0, min_z = 0.0, max_z = 0.0;
  std::size_t valid = 0;
  for (const auto &entity : snapshot.entities) {
    const auto &pose = entity.world_transform;
    if (!std::isfinite(pose.x) || !std::isfinite(pose.z) || std::abs(pose.x) > 1.0e9 ||
        std::abs(pose.z) > 1.0e9)
      continue;
    min_x = std::min(min_x, pose.x);
    max_x = std::max(max_x, pose.x);
    min_z = std::min(min_z, pose.z);
    max_z = std::max(max_z, pose.z);
    ++valid;
  }
  const double center_x = (min_x + max_x) * 0.5;
  const double center_z = (min_z + max_z) * 0.5;
  const double units_x = std::max(max_x - min_x, 1.0);
  const double units_z = std::max(max_z - min_z, 1.0);
  const float scale = static_cast<float>(
      std::clamp(std::min((size.x - 32.0F) / units_x, (size.y - 32.0F) / units_z), 0.001, 64.0));
  const ImVec2 center{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
  const float axis_x = center.x + static_cast<float>(-center_x * scale);
  const float axis_z = center.y + static_cast<float>(-center_z * scale);
  if (axis_x >= min.x && axis_x <= max.x)
    draw->AddLine({axis_x, min.y}, {axis_x, max.y}, IM_COL32(80, 123, 185, 255));
  if (axis_z >= min.y && axis_z <= max.y)
    draw->AddLine({min.x, axis_z}, {max.x, axis_z}, IM_COL32(170, 79, 79, 255));
  std::size_t drawn = 0;
  for (const auto &entity : snapshot.entities) {
    if (drawn >= max_markers)
      break;
    const auto &pose = entity.world_transform;
    if (!std::isfinite(pose.x) || !std::isfinite(pose.z) || std::abs(pose.x) > 1.0e9 ||
        std::abs(pose.z) > 1.0e9)
      continue;
    const ImVec2 point{center.x + static_cast<float>((pose.x - center_x) * scale),
                       center.y + static_cast<float>((pose.z - center_z) * scale)};
    if (point.x < min.x || point.x > max.x || point.y < min.y || point.y > max.y)
      continue;
    const ImU32 color = entity.camera          ? IM_COL32(110, 170, 255, 255)
                        : entity.light         ? IM_COL32(255, 222, 135, 255)
                        : entity.mesh_renderer ? IM_COL32(139, 202, 185, 255)
                                               : IM_COL32(180, 181, 191, 255);
    draw->AddCircleFilled(point, 5.0F, color);
    ++drawn;
  }
  draw->PopClipRect();
  if (valid > max_markers)
    ImGui::TextDisabled("Showing at most %zu of %zu valid entities", max_markers, valid);
  ImGui::TextDisabled("Blue: camera  Yellow: light  Green: mesh  Gray: entity");
}

template <typename DragT>
std::array<double, 2> SceneDragWorldDelta(const DragT &drag, ImVec2 mouse) {
  const double dx =
      drag.axis == DragT::Axis::Z ? 0.0 : (mouse.x - drag.start_mouse.x) / drag.pixels_per_unit;
  const double dz =
      drag.axis == DragT::Axis::X ? 0.0 : (mouse.y - drag.start_mouse.y) / drag.pixels_per_unit;
  if (drag.snap_step <= 0.0F)
    return {dx, dz};
  return {SnapToStep(dx, drag.snap_step), SnapToStep(dz, drag.snap_step)};
}

void CaptureCanvasViewport(std::optional<Nexora::Presentation::SceneViewport> &rectangle,
                           ImVec2 min, ImVec2 max) {
  const auto clip_min = ImGui::GetWindowDrawList()->GetClipRectMin();
  const auto clip_max = ImGui::GetWindowDrawList()->GetClipRectMax();
  const auto &framebuffer = ImGui::GetIO();
  const auto pixel_width = framebuffer.DisplaySize.x * framebuffer.DisplayFramebufferScale.x;
  const auto pixel_height = framebuffer.DisplaySize.y * framebuffer.DisplayFramebufferScale.y;
  const auto left =
      std::clamp(std::floor(std::max(min.x, clip_min.x) * framebuffer.DisplayFramebufferScale.x),
                 0.0F, pixel_width);
  const auto top =
      std::clamp(std::floor(std::max(min.y, clip_min.y) * framebuffer.DisplayFramebufferScale.y),
                 0.0F, pixel_height);
  const auto right =
      std::clamp(std::ceil(std::min(max.x, clip_max.x) * framebuffer.DisplayFramebufferScale.x),
                 0.0F, pixel_width);
  const auto bottom =
      std::clamp(std::ceil(std::min(max.y, clip_max.y) * framebuffer.DisplayFramebufferScale.y),
                 0.0F, pixel_height);
  if (right > left && bottom > top)
    rectangle = {static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(top),
                 static_cast<std::uint32_t>(right - left),
                 static_cast<std::uint32_t>(bottom - top)};
}

template <typename StateT>
bool PlaceContentMesh(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                      const MeshAssetCatalog *meshes, runtime::AssetUuid asset,
                      std::uint64_t generation, runtime::Transform pose, bool editable) {
  const auto *item = content ? content->Browser().Find(asset) : nullptr;
  const auto resolved =
      item && meshes ? meshes->ResolveAsset(asset, generation) : std::optional<MeshAssetSnapshot>{};
  if (!editable || !content || !content->Writable() ||
      content->Browser().ProjectGeneration() != generation || !resolved)
    return false;
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  const auto created = scene.CreateMesh(PathLabel(item->path.stem()),
                                        runtime::MeshComponent{resolved->resource, {}}, pose);
  if (!created) {
    state.content_scene_error =
        "Mesh placement rejected because the name, scene or pose is invalid.";
    return false;
  }
  static_cast<void>(scene.Select(std::array{created}));
  state.inspect_play_selection = false;
  state.content_scene_error.clear();
  return true;
}

template <typename StateT>
std::optional<runtime::Transform> NativeMeshDropPose(const StateT &state) {
  if (!state.scene_canvas_viewport)
    return std::nullopt;
  const auto &viewport = *state.scene_canvas_viewport;
  const auto &io = ImGui::GetIO();
  const auto &orbit = state.native_scene_orbit;
  const float x = std::clamp(state.scene_center_world.x, -100000.0F, 100000.0F);
  const float z = std::clamp(state.scene_center_world.y, -100000.0F, 100000.0F);
  const float y = static_cast<float>(orbit.target_y);
  ViewportCamera camera;
  camera.target = {x, y, z};
  camera.position = {
      x + static_cast<float>(orbit.distance * std::sin(orbit.yaw) * std::cos(orbit.pitch)),
      y + static_cast<float>(orbit.distance * std::sin(orbit.pitch)),
      z + static_cast<float>(orbit.distance * std::cos(orbit.yaw) * std::cos(orbit.pitch))};
  camera.vertical_fov_degrees = static_cast<double>(0.85F) * 180.0 / std::numbers::pi;
  const auto ray = ViewportPickRay(camera, viewport.width, viewport.height,
                                   io.MousePos.x * io.DisplayFramebufferScale.x - viewport.x,
                                   io.MousePos.y * io.DisplayFramebufferScale.y - viewport.y);
  if (!ray || std::abs(ray->direction.y) < 1e-6)
    return std::nullopt;
  const double distance = -ray->origin.y / ray->direction.y;
  if (!std::isfinite(distance) || distance < 0)
    return std::nullopt;
  runtime::Transform pose{ray->origin.x + distance * ray->direction.x, 0,
                          ray->origin.z + distance * ray->direction.z};
  if (!runtime::IsValidTransform(pose) || std::abs(pose.x) > 100000 || std::abs(pose.z) > 100000)
    return std::nullopt;
  const auto dx = camera.target.x - camera.position.x;
  const auto dy = camera.target.y - camera.position.y;
  const auto dz = camera.target.z - camera.position.z;
  const auto depth = ((pose.x - camera.position.x) * dx - camera.position.y * dy +
                      (pose.z - camera.position.z) * dz) /
                     std::hypot(dx, dy, dz);
  // Use the native Scene projection's near/far planes, rather than placing outside its view.
  if (!std::isfinite(depth) || depth < 0.1 || depth > 500)
    return std::nullopt;
  return pose;
}

template <typename StateT>
void AcceptSceneMeshDrop(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                         const MeshAssetCatalog *meshes, bool editable,
                         std::optional<runtime::Transform> pose) {
  if (!ImGui::BeginDragDropTarget())
    return;
  if (const auto *payload = ImGui::AcceptDragDropPayload(AssetDragPayload::kType.data(),
                                                         ImGuiDragDropFlags_AcceptBeforeDelivery);
      payload && payload->DataSize == sizeof(AssetDragData)) {
    AssetDragData copied;
    std::memcpy(&copied, payload->Data, sizeof(copied));
    const auto *item = content ? content->Browser().Find(copied.asset) : nullptr;
    const bool resolved = item && meshes &&
                          content->Browser().ProjectGeneration() == copied.project_generation &&
                          meshes->ResolveAsset(copied.asset, copied.project_generation).has_value();
    const bool allowed = editable && state.app_focused && content && content->Writable();
    if (payload->IsPreview()) {
      if (!allowed)
        ImGui::SetTooltip("Scene editing is currently unavailable.");
      else if (!resolved)
        ImGui::SetTooltip("This mesh is no longer available.");
      else if (!pose)
        ImGui::SetTooltip("No supported ground placement at this point.");
      else
        ImGui::SetTooltip("Place %s at (%.2f, %.2f, %.2f)",
                          PathLabel(item->path.filename()).c_str(), pose->x, pose->y, pose->z);
    }
    if (payload->IsDelivery() && allowed && resolved && pose)
      static_cast<void>(PlaceContentMesh(state, scene, content, meshes, copied.asset,
                                         copied.project_generation, *pose, editable));
  }
  ImGui::EndDragDropTarget();
}

template <typename StateT> void CaptureSceneToolbarControl(StateT &state, std::size_t index) {
  const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
  state.scene_toolbar_positions[index] = std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
}

template <typename StateT> void CaptureGameToolbarControl(StateT &state, std::size_t index) {
  const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
  state.game_toolbar_positions[index] = std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
}

template <typename StateT>
void DrawSceneViewOptions(StateT &state, bool native, bool settings_allowed) {
  ContinueViewportToolbar();
  ImGui::BeginDisabled(!settings_allowed);
  if (detail::IconButton("Scene view settings", detail::EditorIcon::Settings,
                         state.scene_snap_to_grid))
    ImGui::OpenPopup("Scene view settings");
  ImGui::EndDisabled();
  CaptureSceneToolbarControl(state, 1);
  const auto settings_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Scene view settings")) {
    ImGui::BeginDisabled(!settings_allowed);
    if (native) {
      ImGui::BeginDisabled(state.native_scene_tool == NativeSceneTool::Scale);
      ImGui::Checkbox("Local axes (X)", &state.native_scene_local_axes);
      CaptureSceneToolbarControl(state, 3);
      ImGui::EndDisabled();
      ImGui::Checkbox("Center pivot (Z)", &state.native_scene_center_pivot);
      CaptureSceneToolbarControl(state, 4);
    }
    ImGui::Checkbox("Snap movement", &state.scene_snap_to_grid);
    CaptureSceneToolbarControl(state, 5);
    ImGui::BeginDisabled(!state.scene_snap_to_grid);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::Combo("Step (world units)", &state.scene_snap_step_index,
                 "0.25\0"
                 "0.5\0"
                 "1\0"
                 "2\0"
                 "4\0");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = settings_item;
  ContinueViewportToolbar();
  if (detail::IconButton("Scene navigation help", detail::EditorIcon::Info))
    ImGui::OpenPopup("Scene navigation help");
  CaptureSceneToolbarControl(state, 2);
  const auto help_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Scene navigation help")) {
    const float help_width = std::max(
        1.0F, std::min(ImGui::GetFontSize() * 40.0F, ImGui::GetMainViewport()->WorkSize.x - 32.0F));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + help_width);
    ImGui::TextUnformatted("Scene navigation");
    ImGui::Separator();
    ImGui::TextUnformatted("F: frame selection | Home: frame all | Ctrl+A: select all");
    if (native) {
      ImGui::TextUnformatted("Shift+F: follow selection | Alt+Left: orbit");
      ImGui::TextUnformatted("Middle / Space+Left: pan | Right+WASD/QE: fly");
      ImGui::TextUnformatted("Wheel: zoom / flight speed");
      ImGui::Separator();
      ImGui::TextUnformatted("Q: hand | W: move | E: rotate | R: scale");
      ImGui::TextUnformatted("X: local/global | Z: pivot/center | Escape: cancel drag");
      ImGui::TextUnformatted("Ctrl: move snap | Shift: 15-degree / 0.25 scale snap");
      ImGui::TextUnformatted("Ctrl/Shift+click: toggle selection");
#if defined(NEXORA_HAS_2D)
      ImGui::Separator();
      ImGui::TextUnformatted("Sprite source preview");
      ImGui::TextUnformatted("Sprite sources use cutout alpha.");
#endif
    } else {
      ImGui::TextUnformatted("Top-down X/Z | Middle: pan | Wheel: zoom");
      ImGui::TextUnformatted("Drag marker: free move | Red X / blue Z: axis move");
      ImGui::TextUnformatted("Escape: cancel drag | Ctrl+click: toggle selection");
    }
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = help_item;
}

template <typename StateT>
void DrawSceneOverview(StateT &state, SceneDocument &scene, bool editable,
                       ProjectContentSession *content, const MeshAssetCatalog *meshes,
                       bool navigation_allowed) {
  ImGui::BeginDisabled(scene.Selection().empty() || state.scene_drag.has_value());
  const bool frame_selected =
      detail::SmallIconButton("Frame selected", detail::EditorIcon::FrameSelected, false, "F");
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(state.scene_drag.has_value());
  const bool frame_all =
      detail::SmallIconButton("Frame all", detail::EditorIcon::FrameAll, false, "Home");
  const auto frame_min = ImGui::GetItemRectMin(), frame_max = ImGui::GetItemRectMax();
  state.scene_frame_all_position =
      std::array{(frame_min.x + frame_max.x) * 0.5F, (frame_min.y + frame_max.y) * 0.5F};
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  ImGui::BeginDisabled(!navigation_allowed || state.scene_drag.has_value());
  const bool select_all =
      detail::SmallIconButton("Select all", detail::EditorIcon::SelectAll, false, "Ctrl+A");
  const auto select_min = ImGui::GetItemRectMin(), select_max = ImGui::GetItemRectMax();
  state.scene_select_all_position =
      std::array{(select_min.x + select_max.x) * 0.5F, (select_min.y + select_max.y) * 0.5F};
  ImGui::EndDisabled();
  constexpr std::array snap_steps{0.25F, 0.5F, 1.0F, 2.0F, 4.0F};
  DrawSceneViewOptions(state, false, navigation_allowed && !state.scene_drag);
  const auto available = ImGui::GetContentRegionAvail();
  const ImVec2 size{std::max(available.x, 1.0F), std::max(available.y, 160.0F)};
  ImGui::InvisibleButton("##scene-overview", size,
                         ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle |
                             ImGuiButtonFlags_MouseButtonRight);
  const auto min = ImGui::GetItemRectMin();
  const auto max = ImGui::GetItemRectMax();
  CaptureCanvasViewport(state.scene_canvas_viewport, min, max);
  const ImVec2 center{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
  const auto &io = ImGui::GetIO();
  if (navigation_allowed && !state.scene_drag) {
    const bool keyboard =
        !io.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!io.MouseDown[ImGuiMouseButton_Left] &&
        (select_all ||
         (keyboard && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, ImGuiInputFlags_RouteFocused)))) {
      std::vector<SceneDocument::NodeKey> keys;
      for (const auto &node : scene.Nodes())
        keys.push_back(node.Key());
      if (scene.Select(keys)) {
        state.hierarchy_selection_anchor =
            keys.empty() ? std::nullopt : std::optional{keys.front()};
        state.inspect_play_selection = false;
      }
    }
    if (frame_all || (keyboard && ImGui::IsKeyPressed(ImGuiKey_Home, false)))
      static_cast<void>(FrameSceneSelection(state, scene, true, size.x, size.y));
    else if (frame_selected || (keyboard && ImGui::IsKeyPressed(ImGuiKey_F, false)))
      static_cast<void>(FrameSceneSelection(state, scene));
  }
  if (state.scene_drag) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      state.scene_drag.reset();
    } else if (!io.MouseDown[ImGuiMouseButton_Left]) {
      if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        const auto &drag = *state.scene_drag;
        const float raw_dx =
            drag.axis == StateT::SceneDrag::Axis::Z ? 0.0F : io.MousePos.x - drag.start_mouse.x;
        const float raw_dz =
            drag.axis == StateT::SceneDrag::Axis::X ? 0.0F : io.MousePos.y - drag.start_mouse.y;
        if (raw_dx * raw_dx + raw_dz * raw_dz >= 36.0F) {
          const auto [dx, dz] = SceneDragWorldDelta(drag, io.MousePos);
          if ((dx != 0.0 || dz != 0.0) && !scene.TranslateSelectionXZ(drag.entities, dx, dz))
            state.hierarchy_error =
                "Scene drag rejected because an entity changed or the pose is invalid.";
        }
      }
      state.scene_drag.reset();
    }
  }
  const bool overview_navigation =
      navigation_allowed && !io.WantTextInput && (ImGui::IsItemHovered() || ImGui::IsItemActive());
  if (overview_navigation) {
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.KeyCtrl &&
        !io.KeyAlt && !io.KeySuper) {
      if (ImGui::IsKeyPressed(ImGuiKey_Q, false))
        state.native_scene_tool = NativeSceneTool::Hand;
      else if (ImGui::IsKeyPressed(ImGuiKey_W, false))
        state.native_scene_tool = NativeSceneTool::Move;
    }
    const bool hand = state.native_scene_tool == NativeSceneTool::Hand || io.KeyAlt ||
                      ImGui::IsKeyDown(ImGuiKey_Space);
    const bool drag_zoom =
        ImGui::IsItemActive() && io.KeyAlt && ImGui::IsMouseDown(ImGuiMouseButton_Right);
    if (!state.scene_drag && !drag_zoom && ImGui::IsItemActive() &&
        (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
         ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
         (hand && ImGui::IsMouseDown(ImGuiMouseButton_Left)))) {
      state.scene_center_world.x -= io.MouseDelta.x / state.scene_pixels_per_unit;
      state.scene_center_world.y -= io.MouseDelta.y / state.scene_pixels_per_unit;
    }
    if (!state.scene_drag && (io.MouseWheel != 0.0F || drag_zoom)) {
      const auto old_scale = state.scene_pixels_per_unit;
      const auto zoom = drag_zoom ? std::exp(-(io.MouseDelta.x + io.MouseDelta.y) * 0.01F)
                                  : std::pow(1.15F, io.MouseWheel);
      const auto new_scale = std::clamp(old_scale * zoom, 4.0F, 256.0F);
      state.scene_center_world.x +=
          (io.MousePos.x - center.x) * (1.0F / old_scale - 1.0F / new_scale);
      state.scene_center_world.y +=
          (io.MousePos.y - center.y) * (1.0F / old_scale - 1.0F / new_scale);
      state.scene_pixels_per_unit = new_scale;
    }
  }

  auto *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(min, max, IM_COL32(22, 26, 33, 255));
  draw->PushClipRect(min, max, true);
  const ImVec2 origin{center.x - state.scene_center_world.x * state.scene_pixels_per_unit,
                      center.y - state.scene_center_world.y * state.scene_pixels_per_unit};
  float grid_units = 1.0F;
  while (grid_units * state.scene_pixels_per_unit < 24.0F)
    grid_units *= 2.0F;
  const float spacing = grid_units * state.scene_pixels_per_unit;
  const auto first_line = [spacing](float offset) {
    const auto remainder = std::fmod(offset, spacing);
    return remainder < 0.0F ? remainder + spacing : remainder;
  };
  for (float x = min.x + first_line(origin.x - min.x); x < max.x; x += spacing)
    draw->AddLine({x, min.y}, {x, max.y}, IM_COL32(49, 56, 67, 255));
  for (float y = min.y + first_line(origin.y - min.y); y < max.y; y += spacing)
    draw->AddLine({min.x, y}, {max.x, y}, IM_COL32(49, 56, 67, 255));
  if (origin.y >= min.y && origin.y <= max.y)
    draw->AddLine({min.x, origin.y}, {max.x, origin.y}, IM_COL32(170, 79, 79, 255), 1.5F);
  if (origin.x >= min.x && origin.x <= max.x)
    draw->AddLine({origin.x, min.y}, {origin.x, max.y}, IM_COL32(80, 123, 185, 255), 1.5F);

  ImVec2 preview_pixels{};
  if (state.scene_drag && io.MouseDown[ImGuiMouseButton_Left]) {
    const auto &drag = *state.scene_drag;
    const auto raw_dx =
        drag.axis == StateT::SceneDrag::Axis::Z ? 0.0F : io.MousePos.x - drag.start_mouse.x;
    const auto raw_dz =
        drag.axis == StateT::SceneDrag::Axis::X ? 0.0F : io.MousePos.y - drag.start_mouse.y;
    if (raw_dx * raw_dx + raw_dz * raw_dz >= 36.0F) {
      const auto [dx, dz] = SceneDragWorldDelta(drag, io.MousePos);
      preview_pixels = {static_cast<float>(dx * drag.pixels_per_unit),
                        static_cast<float>(dz * drag.pixels_per_unit)};
      if (dx != 0.0 || dz != 0.0)
        draw->AddLine(
            drag.start_mouse,
            {drag.start_mouse.x + preview_pixels.x, drag.start_mouse.y + preview_pixels.y},
            IM_COL32(255, 199, 87, 255), 2.0F);
    }
  }

  state.scene_markers.clear();
  const auto nodes = scene.Nodes();
  const auto poses = scene.WorldPoses();
  std::unordered_map<runtime::Id, const runtime::Transform *> world_poses;
  if (poses) {
    world_poses.reserve(poses->size());
    for (const auto &pose : *poses)
      world_poses.emplace(pose.id, &pose.transform);
  }
  std::unordered_map<runtime::Id, bool> dragged;
  if (poses && state.scene_drag && (preview_pixels.x != 0 || preview_pixels.y != 0)) {
    std::unordered_map<runtime::Id, runtime::Id> parents;
    parents.reserve(nodes.size());
    for (const auto &node : nodes)
      parents.emplace(node.id, node.parent);
    std::unordered_set<runtime::Id> selected;
    for (const auto &key : state.scene_drag->entities)
      selected.insert(key.id);
    dragged.reserve(nodes.size());
    std::vector<runtime::Id> path;
    for (const auto &node : nodes) {
      path.clear();
      auto ancestor = node.id;
      while (ancestor && !dragged.contains(ancestor)) {
        if (selected.contains(ancestor)) {
          dragged.emplace(ancestor, true);
          break;
        }
        path.push_back(ancestor);
        const auto parent = parents.find(ancestor);
        ancestor = parent == parents.end() ? 0 : parent->second;
      }
      const bool moves = ancestor && dragged.at(ancestor);
      for (const auto id : path)
        dragged.emplace(id, moves);
    }
  }
  for (const auto &node : nodes) {
    const auto found = world_poses.find(node.id);
    if (found == world_poses.end())
      continue;
    const auto *pose = found->second;
    ImVec2 position{origin.x + static_cast<float>(pose->x) * state.scene_pixels_per_unit,
                    origin.y + static_cast<float>(pose->z) * state.scene_pixels_per_unit};
    if (const auto moving = dragged.find(node.id); moving != dragged.end() && moving->second) {
      position.x += preview_pixels.x;
      position.y += preview_pixels.y;
    }
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || position.x < min.x - 10.0F ||
        position.x > max.x + 10.0F || position.y < min.y - 10.0F || position.y > max.y + 10.0F)
      continue;
    state.scene_markers.push_back({node.Key(), position});
    const bool selected = std::ranges::find(scene.Selection(), node.id) != scene.Selection().end();
    draw->AddCircleFilled(position, selected ? 7.0F : 5.0F,
                          selected ? IM_COL32(255, 199, 87, 255) : IM_COL32(139, 202, 185, 255));
    if (selected)
      draw->AddCircle(position, 9.0F, IM_COL32(255, 223, 148, 255));
    if (state.scene_pixels_per_unit >= 12.0F)
      draw->AddText({position.x + 11.0F, position.y - 8.0F}, IM_COL32(224, 230, 239, 255),
                    node.name.data(), node.name.data() + node.name.size());
  }
  const auto handle = std::ranges::find_if(state.scene_markers, [&](const auto &marker) {
    return std::ranges::find(scene.Selection(), marker.entity.id) != scene.Selection().end();
  });
  if (handle != state.scene_markers.end() && state.native_scene_tool != NativeSceneTool::Hand) {
    const auto position = handle->position;
    draw->AddLine({position.x + 12.0F, position.y}, {position.x + 42.0F, position.y},
                  IM_COL32(225, 99, 99, 255), 3.0F);
    draw->AddTriangleFilled({position.x + 48.0F, position.y},
                            {position.x + 39.0F, position.y - 5.0F},
                            {position.x + 39.0F, position.y + 5.0F}, IM_COL32(225, 99, 99, 255));
    draw->AddLine({position.x, position.y + 12.0F}, {position.x, position.y + 42.0F},
                  IM_COL32(99, 150, 225, 255), 3.0F);
    draw->AddTriangleFilled({position.x, position.y + 48.0F},
                            {position.x - 5.0F, position.y + 39.0F},
                            {position.x + 5.0F, position.y + 39.0F}, IM_COL32(99, 150, 225, 255));
  }
  draw->PopClipRect();
  if (navigation_allowed && !io.KeyAlt && !ImGui::IsKeyDown(ImGuiKey_Space) &&
      state.native_scene_tool != NativeSceneTool::Hand &&
      ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
    std::optional<SceneDocument::NodeKey> picked;
    auto axis = StateT::SceneDrag::Axis::Free;
    if (handle != state.scene_markers.end()) {
      const auto position = handle->position;
      const float x = io.MousePos.x - position.x;
      const float z = io.MousePos.y - position.y;
      if (x >= 12.0F && x <= 48.0F && std::abs(z) <= 6.0F) {
        picked = handle->entity;
        axis = StateT::SceneDrag::Axis::X;
      } else if (z >= 12.0F && z <= 48.0F && std::abs(x) <= 6.0F) {
        picked = handle->entity;
        axis = StateT::SceneDrag::Axis::Z;
      }
    }
    float nearest = 100.0F;
    for (const auto &marker : state.scene_markers) {
      if (picked)
        break;
      const float dx = marker.position.x - io.MousePos.x;
      const float dy = marker.position.y - io.MousePos.y;
      const float distance = dx * dx + dy * dy;
      if (distance <= nearest) {
        picked = marker.entity;
        nearest = distance;
      }
    }
    if (picked) {
      const bool already_selected =
          std::ranges::find(scene.Selection(), picked->id) != scene.Selection().end();
      std::vector<SceneDocument::NodeKey> visible;
      visible.reserve(state.scene_markers.size());
      for (const auto &marker : state.scene_markers)
        visible.push_back(marker.entity);
      if (!already_selected || io.KeyCtrl || io.KeyShift)
        static_cast<void>(
            ApplyHierarchySelection(state, scene, visible, *picked, io.KeyCtrl, io.KeyShift));
      if (editable && state.native_scene_tool == NativeSceneTool::Move && !io.KeyCtrl &&
          !io.KeyShift) {
        std::vector<SceneDocument::NodeKey> keys;
        for (const auto id : scene.Selection()) {
          const auto key = scene.Key(id);
          if (key)
            keys.push_back(*key);
        }
        if (!keys.empty())
          state.scene_drag = typename StateT::SceneDrag{
              std::move(keys), io.MousePos, state.scene_pixels_per_unit, axis,
              state.scene_snap_to_grid ? snap_steps[state.scene_snap_step_index] : 0.0F};
      }
    } else if (!io.KeyCtrl && !io.KeyShift) {
      static_cast<void>(scene.Select(std::span<const runtime::Id>{}));
      state.hierarchy_selection_anchor.reset();
    }
  }
  const runtime::Transform drop_pose{
      state.scene_center_world.x + (io.MousePos.x - center.x) / state.scene_pixels_per_unit, 0,
      state.scene_center_world.y + (io.MousePos.y - center.y) / state.scene_pixels_per_unit};
  AcceptSceneMeshDrop(state, scene, content, meshes, editable,
                      runtime::IsValidTransform(drop_pose) ? std::optional{drop_pose}
                                                           : std::nullopt);
}

template <typename StateT>
EulerDegrees InspectorAngles(StateT &state, const SceneDocument &scene, SceneDocument::NodeKey key,
                             const runtime::Transform &transform) {
  const auto degrees = scene.EulerAngles(key.id).value_or(EulerDegrees{});
  state.inspector_euler_hints.insert_or_assign(
      key.id, typename StateT::InspectorEulerHint{key, transform, degrees});
  return degrees;
}

template <typename StateT>
void ApplyInspectorEuler(StateT &state, SceneDocument &scene,
                         std::span<const SceneDocument::NodeKey> selection, bool editable) {
  if (!state.inspector_euler_request)
    return;
  const auto request = std::exchange(state.inspector_euler_request, std::nullopt);
  if (!editable || !std::ranges::equal(request->entities, selection)) {
    state.inspector_error = "Rotation edit rejected because access or selection changed.";
    return;
  }
  CancelSceneGestures(state);
  if (!scene.SetEulerField(request->entities, request->axis, request->degrees)) {
    state.inspector_error =
        "Rotation edit rejected because its values or entity generation are stale.";
    return;
  }
  for (const auto key : request->entities)
    static_cast<void>(InspectorAngles(state, scene, key, *scene.Transform(key.id)));
  state.inspector_error.clear();
}

template <typename StateT>
bool ResetInspectorComponent(StateT &state, SceneDocument &scene,
                             std::span<const SceneDocument::NodeKey> keys, std::size_t component) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  ImGui::ClearActiveID();
  const bool reset = component == 0   ? scene.ResetTransforms(keys)
                     : component == 1 ? scene.ResetCameras(keys)
                                      : scene.ResetLights(keys);
  if (reset)
    state.inspector_error.clear();
  else
    state.inspector_error = "Reset rejected because entity generations are stale.";
  return reset;
}

template <typename StateT> void CaptureSceneTabControl(StateT &state, std::size_t control) {
  const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
  state.scene_tab_controls[control] = std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
}
template <typename StateT> void EmitSceneTab(StateT &state, SceneTabRequest request) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  state.scene_tab_status.clear();
  state.scene_tab_output = std::move(request);
}
template <typename StateT> void DrawSceneTabs(StateT &state, bool allowed, bool writable) {
  state.scene_tab_controls = {};
  state.scene_tab_positions.clear();
  if (state.scene_tabs.empty())
    return;
  const auto active =
      std::ranges::find(state.scene_tabs, state.scene_tab_active, &SceneTabItem::id);
  if (active == state.scene_tabs.end())
    return;
  const bool idle =
      allowed && !state.scene_tabs_busy && !state.scene_tab_output && !state.scene_tab_dialog;
  const bool named = std::ranges::all_of(
      state.scene_tabs, [](const auto &item) { return !item.owned || item.path.has_value(); });
  const auto begin_close = [&] {
    SceneTabRequest request{SceneTabAction::Close, state.scene_tab_source, active->id,
                            active->token};
    if (active->dirty) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      state.scene_tab_close = request;
      state.scene_tab_dialog = 3;
      state.scene_tab_popup_pending = true;
      state.scene_tab_status.clear();
    } else
      EmitSceneTab(state, std::move(request));
  };
  if (idle && !ImGui::GetIO().WantTextInput) {
    const auto route = ImGuiInputFlags_RouteGlobal;
    if (writable && state.scene_tabs.size() < 16 &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_N, route))
      EmitSceneTab(state, {SceneTabAction::New, state.scene_tab_source});
    else if (writable && named && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_S, route))
      EmitSceneTab(state, {SceneTabAction::SaveAll, state.scene_tab_source});
    else if (state.scene_tabs.size() < 16 &&
             (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_O, route) ||
              ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_O, route))) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      state.scene_tab_path = {};
      state.scene_tab_dialog = ImGui::GetIO().KeyShift ? 2 : 1;
      state.scene_tab_popup_pending = true;
      state.scene_tab_status.clear();
    } else if (active->closeable &&
               ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_W, route)) {
      begin_close();
    } else {
      const bool previous = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_PageUp, route);
      const bool next = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_PageDown, route);
      if ((previous || next) && state.scene_tabs.size() > 1) {
        const auto index = static_cast<std::size_t>(active - state.scene_tabs.begin());
        const auto target_index =
            previous ? (index + state.scene_tabs.size() - 1) % state.scene_tabs.size()
                     : (index + 1) % state.scene_tabs.size();
        const auto &target = state.scene_tabs[target_index];
        EmitSceneTab(state,
                     {SceneTabAction::Select, state.scene_tab_source, target.id, target.token});
      }
    }
  }
  ImGui::BeginDisabled(!idle || state.scene_tab_output || state.scene_tab_dialog);
  if (ImGui::BeginTabBar("Scene documents")) {
    for (const auto &item : state.scene_tabs) {
      const auto label = item.label + (item.dirty ? " *" : "") +
                         (item.owned ? "" : " [reference]") + "###scene-document-" +
                         std::to_string(item.id);
      const bool visible = ImGui::BeginTabItem(
          label.c_str(), nullptr,
          item.id == state.scene_tab_active ? ImGuiTabItemFlags_SetSelected : 0);
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      state.scene_tab_positions[item.id] =
          std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      if (ImGui::IsItemClicked() && item.id != state.scene_tab_active)
        EmitSceneTab(state, {SceneTabAction::Select, state.scene_tab_source, item.id, item.token});
      if (visible)
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::BeginDisabled(!writable || state.scene_tabs.size() >= 16);
  if (detail::IconButton("New additive", detail::EditorIcon::Add))
    EmitSceneTab(state, {SceneTabAction::New, state.scene_tab_source});
  CaptureSceneTabControl(state, 0);
  ImGui::EndDisabled();
  const auto continue_row = [] {
    const auto &style = ImGui::GetStyle();
    const auto right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + detail::IconButtonExtent() <= right)
      ImGui::SameLine();
  };
  for (int reference = 0; reference != 2; ++reference) {
    continue_row();
    ImGui::BeginDisabled(state.scene_tabs.size() >= 16);
    if (detail::IconButton(reference ? "Open reference..." : "Open additive...",
                           detail::EditorIcon::Open)) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      state.scene_tab_path = {};
      state.scene_tab_dialog = reference ? 2 : 1;
      state.scene_tab_popup_pending = true;
      state.scene_tab_status.clear();
    }
    CaptureSceneTabControl(state, static_cast<std::size_t>(reference + 1));
    ImGui::EndDisabled();
  }
  continue_row();
  ImGui::BeginDisabled(!writable || !named);
  if (detail::IconButton("Save All", detail::EditorIcon::SaveAll))
    EmitSceneTab(state, {SceneTabAction::SaveAll, state.scene_tab_source});
  CaptureSceneTabControl(state, 3);
  ImGui::EndDisabled();
  continue_row();
  ImGui::BeginDisabled(!active->closeable);
  if (detail::IconButton("Close scene", detail::EditorIcon::Close))
    begin_close();
  CaptureSceneTabControl(state, 4);
  ImGui::EndDisabled();
  ImGui::EndDisabled();
  if (active->read_only)
    ImGui::TextDisabled("Read-only scene: resolve the saved scene set before editing.");
  else if (!active->owned)
    ImGui::TextDisabled("Reference scene: editing and file writes disabled.");
  if (!state.scene_tab_status.empty())
    ImGui::TextWrapped("%s", state.scene_tab_status.c_str());
  ImGui::Separator();
}

template <typename StateT> void DrawSceneTabDialog(StateT &state, bool writable, bool cancel) {
  if (cancel) {
    state.scene_tab_dialog = 0;
    state.scene_tab_close.reset();
    state.scene_tab_output.reset();
    state.scene_tab_popup_pending = false;
  }
  const bool opening = state.scene_tab_popup_pending;
  if (opening) {
    ImGui::OpenPopup("Scene documents###editor.scene-tabs");
    state.scene_tab_popup_pending = false;
  }
  const auto size = ImGui::GetMainViewport()->WorkSize;
  ImGui::SetNextWindowSize({std::max(1.0F, std::min(600.0F, size.x - 24)), 0}, ImGuiCond_Always);
  if (!ImGui::BeginPopupModal("Scene documents###editor.scene-tabs", nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize))
    return;
  if (!state.scene_tab_dialog) {
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  const bool closing = state.scene_tab_dialog == 3;
  ImGui::BeginDisabled(state.scene_tabs_busy || state.scene_tab_output.has_value());
  if (closing && state.scene_tab_close) {
    ImGui::TextWrapped("This scene has unsaved changes. Save the owned scenes before closing, "
                       "discard this scene's changes, or keep it open.");
    const auto target =
        std::ranges::find(state.scene_tabs, state.scene_tab_close->target, &SceneTabItem::id);
    ImGui::BeginDisabled(!writable || target == state.scene_tabs.end() || !target->owned);
    if (detail::IconButton("Save all and close", detail::EditorIcon::SaveAll)) {
      auto request = *state.scene_tab_close;
      request.save_before_close = true;
      EmitSceneTab(state, std::move(request));
    }
    CaptureSceneTabControl(state, 8);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (detail::IconButton("Discard and close", detail::EditorIcon::Delete)) {
      auto request = *state.scene_tab_close;
      request.discard_dirty = true;
      EmitSceneTab(state, std::move(request));
    }
    CaptureSceneTabControl(state, 9);
  } else {
    ImGui::TextUnformatted(state.scene_tab_dialog == 2 ? "Open an inspection-only reference scene."
                                                       : "Open another scene in this project.");
    if (opening)
      ImGui::SetKeyboardFocusHere();
    const bool submitted =
        ImGui::InputText("Relative .scene path", state.scene_tab_path.data(),
                         state.scene_tab_path.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    CaptureSceneTabControl(state, 5);
    if (detail::IconButton("Open", detail::EditorIcon::Open) || submitted) {
      const std::string text(state.scene_tab_path.data());
      if (text.empty() || !foundation::IsValidUtf8(text))
        state.scene_tab_status = "Choose a valid project-relative scene path.";
      else {
        SceneTabRequest request{state.scene_tab_dialog == 2 ? SceneTabAction::OpenReference
                                                            : SceneTabAction::OpenOwned,
                                state.scene_tab_source};
        request.path = std::filesystem::path(std::u8string(text.begin(), text.end()));
        EmitSceneTab(state, std::move(request));
      }
    }
    CaptureSceneTabControl(state, 6);
  }
  ImGui::SameLine();
  if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
      ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    state.scene_tab_dialog = 0;
    state.scene_tab_close.reset();
    ImGui::CloseCurrentPopup();
  }
  CaptureSceneTabControl(state, closing ? 10 : 7);
  ImGui::EndDisabled();
  if (!state.scene_tab_status.empty())
    ImGui::TextWrapped("%s", state.scene_tab_status.c_str());
  ImGui::EndPopup();
}

template <typename StateT> void CaptureSceneFileControl(StateT &state, std::size_t control) {
  const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
  state.scene_file_positions[control] =
      std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
}

template <typename StateT> void EmitSceneFile(StateT &state) {
  state.scene_file_output = std::exchange(state.scene_file_intent, std::nullopt);
  state.scene_file_dialog = StateT::FileDialog::None;
}

template <typename StateT> void SetSceneFileDraft(StateT &state) {
  const auto path = state.scene_file_path.value_or(std::filesystem::path("Content/Untitled.scene"));
  const auto text = PathLabel(path);
  std::snprintf(state.scene_file_text.data(), state.scene_file_text.size(), "%s", text.c_str());
}

template <typename StateT>
void BeginSceneFile(StateT &state, SceneDocument &scene, SceneFileAction action) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  ImGui::ClearActiveID();
  state.hierarchy_rename_target.reset();
  state.scene_file_intent = SceneFileRequest{action, state.scene_file_token};
  state.scene_file_save_before_switch = false;
  SetSceneFileDraft(state);
  if (action == SceneFileAction::New) {
    if (!scene.Dirty()) {
      EmitSceneFile(state);
      return;
    }
    state.scene_file_dialog = StateT::FileDialog::Unsaved;
  } else
    state.scene_file_dialog = action == SceneFileAction::Open ? StateT::FileDialog::OpenPath
                                                              : StateT::FileDialog::SavePath;
  state.scene_file_focus_path = true;
  state.scene_file_popup_pending = true;
}

template <typename StateT>
void BeginContentScene(StateT &state, SceneDocument &scene, const std::filesystem::path &path) {
  if (state.scene_file_dialog != StateT::FileDialog::None || state.scene_file_output)
    return;
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  ImGui::ClearActiveID();
  state.hierarchy_rename_target.reset();
  state.scene_file_intent = SceneFileRequest{SceneFileAction::Open, state.scene_file_token, path};
  state.scene_file_save_before_switch = false;
  if (!scene.Dirty()) {
    EmitSceneFile(state);
    return;
  }
  state.scene_file_dialog = StateT::FileDialog::Unsaved;
  state.scene_file_popup_pending = true;
}

template <typename StateT> void CaptureComparisonControl(StateT &state, std::size_t index) {
  const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
  state.scene_comparison_positions[index] =
      std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
}
template <typename StateT> void ClearSceneMergePublication(StateT &state) {
  state.scene_merge_publication_request.reset();
  state.scene_merge_publication_preview.reset();
  state.scene_merge_publication_decision.reset();
  state.scene_merge_publication_popup_pending = false;
}
template <typename StateT> SceneMergeUiRequest CaptureSceneMergeDraft(const StateT &state) {
  SceneMergeUiRequest request{state.scene_file_token,
                              state.scene_comparison.operation,
                              state.scene_merge_draft,
                              {SceneMerge::kSchemaVersion, state.scene_merge_review, {}}};
  for (std::size_t i = 0; i < state.scene_merge_choices.size(); ++i)
    if (state.scene_merge_choices[i])
      request.candidate.choices.push_back({i, *state.scene_merge_choices[i]});
  return request;
}
template <typename StateT> void BeginSceneComparison(StateT &state, bool overwrite = false) {
  CancelSceneGestures(state);
  CancelInspectorDrafts(state);
  state.scene_comparison = {};
  state.scene_merge_request.reset();
  state.scene_merge_status = {};
  ClearSceneMergePublication(state);
  state.scene_merge_review = 0;
  state.scene_merge_choices.clear();
  state.scene_comparison_request = state.scene_file_token;
  state.scene_comparison_in_overwrite = overwrite;
  state.scene_comparison_open = !overwrite;
}
void ComparisonCell(const std::optional<std::string> &value) {
  if (!value) {
    ImGui::TextDisabled("(absent)");
    return;
  }
  if (value->empty()) {
    ImGui::TextDisabled("(empty)");
    return;
  }
  auto preview = value->substr(0, 128);
  while (!foundation::IsValidUtf8(preview))
    preview.pop_back();
  if (preview.size() != value->size())
    preview += "...";
  ImGui::TextUnformatted(preview.c_str());
  if (ImGui::IsItemHovered()) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(600);
    ImGui::TextUnformatted(value->c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}
#include "SceneNavigation.inl"

template <typename StateT> void DrawSceneComparisonPanel(StateT &state) {
  const auto &snapshot = state.scene_comparison;
  ImGui::TextWrapped("%s", snapshot.message.empty() ? "Preparing scene comparison..."
                                                    : snapshot.message.c_str());
  if (state.scene_comparison_busy) {
    if (detail::IconButton("Cancel comparison", detail::EditorIcon::Cancel))
      state.scene_comparison_cancel_requested = true;
    CaptureComparisonControl(state, 2);
  }
  state.scene_comparison_rendered_rows = 0;
  if (!snapshot.result)
    return;
  ImGui::Text("Changed fields: %zu   Unresolved conflicts: %zu", snapshot.result->rows.size(),
              snapshot.result->conflicts);
  const bool editable = snapshot.review &&
                        state.scene_merge_review == snapshot.review->Identity() &&
                        state.scene_merge_draft != std::numeric_limits<std::uint64_t>::max() &&
                        state.scene_merge_choices.size() == snapshot.result->rows.size();
  const auto unresolved = state.scene_merge_unresolved;
  ImGui::TextWrapped(
      "Captured revisions. Validate complete choices before reviewing file publication."
      "");
  const auto frame_scope =
      std::to_string(state.scene_merge_review) + '/' + std::to_string(state.scene_merge_draft);
  ImGui::PushID(frame_scope.c_str());
  ImGui::BeginDisabled(!editable || !state.scene_merge_interaction_allowed ||
                       state.scene_comparison_busy || state.scene_merge_busy || unresolved);
  if (detail::IconButton("Validate candidate", detail::EditorIcon::Confirm)) {
    state.scene_merge_request = CaptureSceneMergeDraft(state);
    state.scene_merge_status = {};
    ClearSceneMergePublication(state);
  }
  const auto position = [] {
    const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
    return std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
  };
  state.scene_merge_positions[0] = position();
  ImGui::EndDisabled();
  if (state.scene_merge_busy) {
    ImGui::SameLine();
    if (detail::IconButton("Cancel candidate", detail::EditorIcon::Cancel))
      state.scene_merge_cancel = true;
    state.scene_merge_positions[1] = position();
  }
  ImGui::PopID();
  ImGui::BeginDisabled(
      !editable || !state.scene_merge_publication_allowed ||
      !state.scene_merge_publication_writable || !state.scene_merge_interaction_allowed ||
      state.scene_merge_busy || state.scene_comparison_busy || !state.scene_merge_status.result ||
      !state.scene_merge_status.result->bytes || state.scene_merge_publication_preview);
  if (detail::IconButton("Review file publication", detail::EditorIcon::Inspect)) {
    state.scene_merge_publication_request = CaptureSceneMergeDraft(state);
    state.scene_merge_publication_message.clear();
  }
  state.scene_merge_publication_positions[0] = position();
  ImGui::EndDisabled();
  if (!state.scene_merge_publication_message.empty())
    ImGui::TextWrapped("%s", state.scene_merge_publication_message.c_str());
  if (editable)
    ImGui::Text("Unresolved choices: %zu", unresolved);
  if (!state.scene_merge_status.message.empty())
    ImGui::TextWrapped("%s", state.scene_merge_status.message.c_str());
  if (state.scene_merge_status.result) {
    if (state.scene_merge_status.result->bytes)
      ImGui::Text("Validated captured bytes: %zu", state.scene_merge_status.result->bytes->size());
    else
      ImGui::TextUnformatted("Validated captured candidate: absent whole scene.");
  }
  if (!ImGui::BeginTable("Semantic fields", editable ? 6 : 5,
                         ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX |
                             ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                         {0, 240}))
    return;
  if (editable)
    ImGui::TableSetupColumn("Candidate choice", ImGuiTableColumnFlags_WidthFixed, 225);
  for (const auto *label : {"Stable field", "Base", "Local", "Disk", "Hint"})
    ImGui::TableSetupColumn(label, ImGuiTableColumnFlags_WidthFixed, 180);
  ImGui::TableSetupScrollFreeze(editable ? 1 : 0, 1);
  ImGui::TableHeadersRow();
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(snapshot.result->rows.size()),
                editable ? ImGui::GetFrameHeightWithSpacing()
                         : ImGui::GetTextLineHeightWithSpacing());
  state.scene_merge_choice_positions.clear();
  constexpr const char *choices[] = {"Shared", "Local", "Disk", "Unresolved"};
  while (clipper.Step())
    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
      const auto &row = snapshot.result->rows[static_cast<std::size_t>(i)];
      ImGui::TableNextRow();
      if (editable) {
        ImGui::TableNextColumn();
        ImGui::PushID(frame_scope.c_str());
        ImGui::PushID(i);
        ImGui::BeginDisabled(!state.scene_merge_interaction_allowed ||
                             state.scene_comparison_busy || state.scene_merge_busy);
        auto &choice = state.scene_merge_choices[static_cast<std::size_t>(i)];
        for (std::size_t option = 0; option < 3; ++option) {
          if (option)
            ImGui::SameLine();
          const std::optional<SceneMergeChoice> selected =
              option == 0
                  ? std::nullopt
                  : std::optional(option == 1 ? SceneMergeChoice::Local : SceneMergeChoice::Remote);
          if (ImGui::RadioButton(option == 0   ? "Hint"
                                 : option == 1 ? "Local"
                                               : "Disk",
                                 choice == selected) &&
              choice != selected) {
            if (row.choice == SceneComparisonChoice::Unresolved) {
              if (!choice && selected)
                --state.scene_merge_unresolved;
              else if (choice && !selected)
                ++state.scene_merge_unresolved;
            }
            choice = selected;
            if (state.scene_merge_draft != std::numeric_limits<std::uint64_t>::max())
              ++state.scene_merge_draft;
            state.scene_merge_request.reset();
            state.scene_merge_status = {};
            ClearSceneMergePublication(state);
          }
          state.scene_merge_choice_positions[static_cast<std::size_t>(i)][option] = position();
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        ImGui::PopID();
      }
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(row.stable_path.c_str());
      ImGui::TableNextColumn();
      ComparisonCell(row.base);
      ImGui::TableNextColumn();
      ComparisonCell(row.local);
      ImGui::TableNextColumn();
      ComparisonCell(row.remote);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(choices[static_cast<unsigned>(row.choice)]);

      ++state.scene_comparison_rendered_rows;
    }
  ImGui::EndTable();
}
template <typename StateT>
void DrawSceneFileDialog(StateT &state, SceneDocument *scene, bool writable, bool cancel) {
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  state.scene_file_path_ready = state.scene_file_path_active = false;
#endif
  if (cancel || !scene || !state.scene_file_context ||
      state.scene_file_token.document_generation != scene->Generation() ||
      (state.scene_file_intent && state.scene_file_intent->token != state.scene_file_token)) {
    state.scene_file_intent.reset();
    state.scene_file_output.reset();
    state.scene_file_dialog = StateT::FileDialog::None;
    state.scene_file_popup_pending = false;
  }
  if (state.scene_file_popup_pending) {
    ImGui::OpenPopup("Scene file###editor.scene-file");
    state.scene_file_popup_pending = false;
  }
  const auto size = ImGui::GetMainViewport()->WorkSize;
  // A fixed available width prevents wrapped diagnostics from measuring at a transient tiny
  // auto-fit width and putting the path field outside the viewport when reopening for retry.
  ImGui::SetNextWindowSize({std::max(1.0F, std::min(640.0F, size.x - 24)), 0}, ImGuiCond_Always);
  ImGui::SetNextWindowSizeConstraints({0, 0},
                                      {std::max(1.0F, size.x - 24), std::max(1.0F, size.y - 24)});
  if (!ImGui::BeginPopupModal("Scene file###editor.scene-file", nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize))
    return;
  const auto cancel_dialog = [&] {
    state.scene_comparison_in_overwrite = false;
    state.scene_file_dialog = StateT::FileDialog::None;
    state.scene_file_intent.reset();
    state.scene_file_close_popup = false;
    ImGui::CloseCurrentPopup();
  };
  if (state.scene_file_dialog == StateT::FileDialog::None || !state.scene_file_intent) {
    cancel_dialog();
    ImGui::EndPopup();
    return;
  }
  if (!state.scene_save_success && !state.scene_save_message.empty())
    ImGui::TextWrapped("%s", state.scene_save_message.c_str());
  bool emit = false;
  auto &request = *state.scene_file_intent;
  if (state.scene_file_dialog == StateT::FileDialog::Unsaved) {
    ImGui::TextUnformatted("Save scene changes before continuing?");
    ImGui::BeginDisabled(!writable || state.scene_file_save_blocked);
    if (detail::IconButton("Save", detail::EditorIcon::Save)) {
      request.save_current = true;
      if (state.scene_file_path) {
        emit = true;
      } else {
        state.scene_file_save_before_switch = true;
        state.scene_file_dialog = StateT::FileDialog::SavePath;
        state.scene_file_focus_path = true;
        SetSceneFileDraft(state);
      }
    }
    CaptureSceneFileControl(state, 7);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (detail::IconButton("Discard changes", detail::EditorIcon::Delete)) {
      request.discard_unsaved = true;
      emit = true;
    }
    CaptureSceneFileControl(state, 8);
  } else if (state.scene_file_dialog == StateT::FileDialog::Overwrite) {
    const auto &path = request.save_path ? *request.save_path : request.path;
    ImGui::TextWrapped("Replace the existing scene at %s?", PathLabel(path).c_str());
    if (state.scene_comparison_in_overwrite) {
      DrawSceneComparisonPanel(state);
      if (detail::IconButton("Back to replacement", detail::EditorIcon::Back))
        state.scene_comparison_in_overwrite = false;
      CaptureComparisonControl(state, 3);
    } else {
      ImGui::BeginDisabled(state.scene_comparison_busy || !state.scene_file_path ||
                           path != *state.scene_file_path);
      if (detail::IconButton("Compare base / local / disk", detail::EditorIcon::Compare))
        BeginSceneComparison(state, true);
      CaptureComparisonControl(state, 1);
      ImGui::EndDisabled();
      ImGui::BeginDisabled(!writable);
      if (detail::IconButton("Replace", detail::EditorIcon::Apply)) {
        request.replace_existing = true;
        emit = true;
      }
      CaptureSceneFileControl(state, 9);
      ImGui::EndDisabled();
    }
  } else {
    const bool opening = state.scene_file_dialog == StateT::FileDialog::OpenPath;
    ImGui::TextUnformatted(opening ? "Open scene" : "Save scene as");
    ImGui::TextWrapped("Choose a .scene path inside this project, such as Content/Level.scene.");
    ImGui::SetNextItemWidth(std::max(1.0F, std::min(520.0F, size.x - 80)));
    if (std::exchange(state.scene_file_focus_path, false))
      ImGui::SetKeyboardFocusHere();
    const bool submit =
        ImGui::InputText("Scene path", state.scene_file_text.data(), state.scene_file_text.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue);
    CaptureSceneFileControl(state, 4);
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
    state.scene_file_path_ready = !ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible() &&
                                  !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled);
    state.scene_file_path_active = state.scene_file_path_ready && ImGui::IsItemActive();
#endif
    ImGui::BeginDisabled(!opening && !writable);
    const bool apply =
        detail::IconButton(opening ? "Open" : "Save As",
                           opening ? detail::EditorIcon::Open : detail::EditorIcon::Save);
    CaptureSceneFileControl(state, 5);
    if (apply || (submit && (opening || writable))) {
      const std::string_view text(state.scene_file_text.data());
      if (!text.empty() && foundation::IsValidUtf8(text)) {
        const std::filesystem::path path(std::u8string(text.begin(), text.end()));
        if (state.scene_file_save_before_switch) {
          request.save_path = path;
          emit = true;
        } else {
          request.path = path;
          if (opening && scene->Dirty())
            state.scene_file_dialog = StateT::FileDialog::Unsaved;
          else {
            emit = true;
          }
        }
      }
    }
    ImGui::EndDisabled();
  }
  ImGui::SameLine();
  if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
      ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    cancel_dialog();
  CaptureSceneFileControl(state, 6);
  // Transfer only after widgets finish using the intent's fields in this frame.
  if (emit && state.scene_file_intent) {
    EmitSceneFile(state);
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

template <typename StateT> void CaptureInspectorReset(StateT &state, std::size_t component) {
  const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
  state.inspector_reset_positions[component] =
      std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
}

// The clipboard owns only committed numeric values. It never borrows a source entity/document.
template <typename StateT>
bool DrawInspectorComponentActions(StateT &state, SceneDocument &scene,
                                   std::span<const SceneDocument::NodeKey> keys,
                                   std::size_t component, bool editable, bool copy_allowed,
                                   std::uint32_t selection_hash) {
  const bool present =
      component == 0 || std::ranges::any_of(keys, [&](const auto key) {
        return component == 1 ? scene.Camera(key).has_value() : scene.Light(key).has_value();
      });
  const bool can_copy = copy_allowed && state.app_focused && keys.size() == 1 && present;
  // Menus belong to this document selection, not the input cancellation generation. Opening a
  // menu discards drafts; that must not invalidate the popup on its next frame.
  ImGui::PushOverrideID(
      ImHashData(&selection_hash, sizeof(selection_hash), ImGui::GetCurrentWindow()->ID));
  ImGui::PushID(static_cast<int>(component));
  const auto capture = [&](std::size_t control) {
    const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
    state.inspector_clipboard_positions[component][control] =
        std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
  };
  constexpr std::array labels{"Transform actions", "Camera actions", "Light actions"};
  const bool allowed = copy_allowed && state.app_focused;
  const bool has_copied_values = state.inspector_component_clipboard &&
                                 state.inspector_component_clipboard->index() == component;
  ImGui::BeginDisabled(!allowed);
  if (detail::SmallIconButton(labels[component], detail::EditorIcon::Settings, has_copied_values)) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    ImGui::ClearActiveID();
    ImGui::OpenPopup("Component actions");
  }
  capture(2);
  ImGui::EndDisabled();
  const auto header_item = GImGui->LastItemData;
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && has_copied_values)
    ImGui::SetTooltip("%s: values copied. Open for Copy, Paste or Reset.", labels[component]);
  bool changed = false;
  if (ImGui::BeginPopup("Component actions")) {
    if (!allowed) {
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
      ImGui::PopID();
      ImGui::PopID();
      GImGui->LastItemData = header_item;
      return false;
    }
    if (state.inspector_component_clipboard) {
      constexpr std::array names{"Transform", "Camera", "Light"};
      ImGui::TextDisabled("Copied values: %s", names[state.inspector_component_clipboard->index()]);
      ImGui::Separator();
    }
    if (ImGui::MenuItem("Copy values", nullptr, false, can_copy)) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      ImGui::ClearActiveID();
      if (component == 0)
        state.inspector_component_clipboard = typename StateT::TransformValues{
            *scene.Transform(keys.front().id), *scene.EulerAngles(keys.front().id)};
      else if (component == 1)
        state.inspector_component_clipboard = *scene.Camera(keys.front());
      else
        state.inspector_component_clipboard = *scene.Light(keys.front());
      state.inspector_error.clear();
    }
    capture(0);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip(
          "Copy committed values from one selected entity. Unsubmitted input is discarded.");
    const bool can_paste = editable && state.app_focused && present &&
                           state.inspector_component_clipboard &&
                           state.inspector_component_clipboard->index() == component;
    if (ImGui::MenuItem("Paste values", nullptr, false, can_paste)) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      ImGui::ClearActiveID();
      const auto &copied = *state.inspector_component_clipboard;
      if (component == 0) {
        const auto &value = std::get<0>(copied);
        changed = scene.SetTransformValues(keys, value.transform, value.degrees);
      } else if (component == 1) {
        std::vector<std::optional<runtime::CameraComponent>> values;
        for (const auto key : keys)
          values.push_back(scene.Camera(key) ? std::optional{std::get<1>(copied)} : std::nullopt);
        changed = scene.SetCameras(keys, values);
      } else {
        std::vector<std::optional<runtime::LightComponent>> values;
        for (const auto key : keys)
          values.push_back(scene.Light(key) ? std::optional{std::get<2>(copied)} : std::nullopt);
        changed = scene.SetLights(keys, values);
      }
      if (changed)
        state.inspector_error.clear();
      else
        state.inspector_error =
            "Paste rejected because the selected entities are no longer available.";
    }
    capture(1);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip(
          component == 0 ? "Paste copied Transform values, including authored Euler turns."
                         : "Paste matching copied values to existing components in the selection.");
    ImGui::Separator();
    if (ImGui::MenuItem("Reset", nullptr, false, editable && present))
      changed = ResetInspectorComponent(state, scene, keys, component);
    CaptureInspectorReset(state, component);
    ImGui::EndPopup();
  }
  ImGui::PopID();
  ImGui::PopID();
  // Popup/tooltip submission must not replace the header's layout item.
  GImGui->LastItemData = header_item;
  return changed;
}

template <typename StateT>
void AcceptInspectorMeshDrop(StateT &state, ProjectContentSession *content,
                             const MeshAssetCatalog *meshes, bool editable,
                             const std::vector<SceneDocument::NodeKey> &keys) {
  if (!ImGui::BeginDragDropTarget())
    return;
  if (const auto *payload = ImGui::AcceptDragDropPayload(AssetDragPayload::kType.data(),
                                                         ImGuiDragDropFlags_AcceptBeforeDelivery);
      payload && payload->DataSize == sizeof(AssetDragData)) {
    AssetDragData copied;
    std::memcpy(&copied, payload->Data, sizeof(copied));
    const auto *item = content ? content->Browser().Find(copied.asset) : nullptr;
    const bool resolved = item && meshes &&
                          content->Browser().ProjectGeneration() == copied.project_generation &&
                          meshes->ResolveAsset(copied.asset, copied.project_generation).has_value();
    const bool allowed = editable && state.app_focused && content && content->Writable();
    if (payload->IsPreview()) {
      if (!allowed)
        ImGui::SetTooltip("Mesh editing is currently unavailable.");
      else if (!resolved)
        ImGui::SetTooltip("This mesh is no longer available.");
      else
        ImGui::SetTooltip("Assign %s to %zu selected entities",
                          PathLabel(item->path.filename()).c_str(), keys.size());
    }
    if (payload->IsDelivery() && allowed && resolved) {
      CancelInspectorDrafts(state);
      state.inspector_mesh_request =
          typename StateT::InspectorMeshRequest{keys, copied.asset, copied.project_generation};
    }
  }
  ImGui::EndDragDropTarget();
}

#include "PrefabPlacementOverridePanel.inl"
#include "PrefabPlacementRebasePanel.inl"
#include "PrefabPlacementSourcePanel.inl"
#include "ReflectedInspectorPanel.inl"
#if defined(NEXORA_HAS_2D)
#include "AnimationGraphFields.inl"
#include "Animator2DInspectorPanel.inl"
#include "Body2DInspectorPanel.inl"
#include "SpriteMaskInspectorPanel.inl"
#include "SpriteRenderInspectorPanel.inl"
#include "SpriteSourceInspectorPanel.inl"
#include "TilemapInspectorPanel.inl"
#endif

template <typename StateT>
void DrawInspector(StateT &state, SceneDocument *scene, ProjectContentSession *content,
                   const MeshAssetCatalog *meshes, const MaterialAssetCatalog *materials,
                   bool editable, bool copy_allowed, bool override_readable, bool override_writable,
                   [[maybe_unused]] bool source_editable) {
  DrawPrefabPlacementSource(state, scene, copy_allowed);
  DrawPrefabPlacementOverrides(state, override_readable, override_writable);
  DrawPrefabPlacementRebase(state, override_readable, override_writable);
  state.inspector_selection =
      scene == nullptr ? 0U : static_cast<std::uint32_t>(scene->Selection().size());
  state.inspector_transform_visible = false;
  state.inspector_transform_field_rects = {};
  state.inspector_camera_presence_mixed = state.inspector_light_presence_mixed = false;
  state.inspector_camera_mixed = {};
  state.inspector_light_mixed = false;
  state.inspector_material_label.clear();
  state.inspector_material_positions = {};
  state.inspector_mesh_label.clear();
  state.inspector_mesh_positions = {};
  state.inspector_reset_positions = {};
  state.inspector_clipboard_positions = {};
  state.inspector_opaque_info.clear();
  state.reflected_choice_positions.clear();
  state.reflected_positions.clear();
  state.reflected_bounds.clear();
  state.reflected_mixed.clear();
  state.reflected_array_controls.clear();
  state.reflected_rendered_types.clear();
  std::unordered_set<runtime::Id> selected_entities;
  if (scene != nullptr)
    selected_entities.insert(scene->Selection().begin(), scene->Selection().end());
  std::erase_if(state.inspector_euler_hints, [&](const auto &entry) {
    const auto &hint = entry.second;
    return scene == nullptr || scene->Key(hint.entity.id) != hint.entity ||
           !selected_entities.contains(hint.entity.id);
  });
  if (scene == nullptr || scene->Selection().empty()) {
    CancelInspectorDrafts(state);
    state.inspector_mesh_request.reset();
    state.inspector_material_request.reset();
    state.inspector_camera_request.reset();
    state.inspector_light_request.reset();
    ImGui::TextUnformatted("Select an entity to inspect it.");
    return;
  }
  std::vector<SceneDocument::NodeKey> keys;
  std::vector<runtime::Transform> transforms;
  keys.reserve(scene->Selection().size());
  transforms.reserve(scene->Selection().size());
  for (const auto entity : scene->Selection()) {
    const auto key = scene->Key(entity);
    const auto transform = scene->Transform(entity);
    if (!key || !transform) {
      CancelInspectorDrafts(state);
      ImGui::TextUnformatted("A selected entity is no longer available.");
      return;
    }
    keys.push_back(*key);
    transforms.push_back(*transform);
  }
  state.inspector_transform_visible = true;
  DrawReflectedInspector(state, *scene, keys, editable);
  if (keys.size() == 1)
    ImGui::Text("%.*s", static_cast<int>(scene->Name(keys.front().id).size()),
                scene->Name(keys.front().id).data());
  else
    ImGui::Text("%zu entities selected", keys.size());
  std::optional<runtime::AssetUuid> material_reference;
  bool has_material_reference = false;
  bool material_reference_mixed = false;
  bool unsupported_material_reference = false;
  for (std::size_t index = 0; index < keys.size(); ++index) {
    bool present = false;
    std::optional<runtime::AssetUuid> reference;
    if (auto info = scene->InspectOpaqueComponents(keys[index])) {
      for (const auto &component : *info)
        if (component.type == kMaterialAssetReferenceType ||
            component.type_name == kMaterialAssetReferenceName) {
          present = true;
          reference = ReadMaterialAssetReference(component);
          unsupported_material_reference |= !reference;
        }
      state.inspector_opaque_info.insert(state.inspector_opaque_info.end(),
                                         std::make_move_iterator(info->begin()),
                                         std::make_move_iterator(info->end()));
    }
    if (index == 0) {
      has_material_reference = present;
      material_reference = reference;
    } else {
      material_reference_mixed |=
          present != has_material_reference || reference != material_reference;
    }
  }
#if defined(NEXORA_HAS_2D)
  DrawSpriteSourceInspector(state, *scene, content, keys, state.inspector_opaque_info,
                            source_editable);
  DrawSpriteRenderInspector(state, *scene, content, keys, state.inspector_opaque_info,
                            source_editable);
  DrawTilemapInspector(state, *scene, content, keys, state.inspector_opaque_info, source_editable);
  DrawAnimator2DInspector(state, *scene, content, keys, state.inspector_opaque_info,
                          source_editable);
  DrawSpriteMaskInspector(state, *scene, content, keys, state.inspector_opaque_info,
                          source_editable);
#if defined(NEXORA_HAS_PHYSICS_2D)
  DrawBody2DInspector(state, *scene, content, keys, state.inspector_opaque_info, source_editable);
#endif
#endif
  std::erase_if(state.inspector_opaque_info, [&](const auto &info) {
#if defined(NEXORA_HAS_2D)
#if defined(NEXORA_HAS_PHYSICS_2D)
    if (info.type == runtime::kGameBody2DType && info.type_name == runtime::kGameBody2DName)
      return true;
#endif
    if ((info.type == runtime::kGameSpriteMaskType &&
         info.type_name == runtime::kGameSpriteMaskName) ||
        (info.type == runtime::kGameMaskReceiverType &&
         info.type_name == runtime::kGameMaskReceiverName))
      return true;
    if (info.type == runtime::kGameAnimator2DType && info.type_name == runtime::kGameAnimator2DName)
      return true;
    if (ReadSpriteSourceReference(info) || ReadSpriteRender(info) || ReadSortingGroup(info) ||
        (info.type == runtime::kGameTilemapType && info.type_name == runtime::kGameTilemapName))
      return true;
#endif
    return ReadMaterialAssetReference(info).has_value() ||
           std::ranges::find(state.reflected_rendered_types, info.type) !=
               state.reflected_rendered_types.end();
  });
  if (!state.inspector_opaque_info.empty() &&
      ImGui::CollapsingHeader("Unavailable component data", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::TextWrapped("Read-only: component data is preserved. Restore a compatible plugin or "
                       "Editor version to edit it.");
    ImGui::BeginChild("##opaque-components", {0, 140}, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(state.inspector_opaque_info.size()),
                  3 * ImGui::GetTextLineHeightWithSpacing());
    while (clipper.Step())
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const auto &info = state.inspector_opaque_info[static_cast<std::size_t>(row)];
        ImGui::TextUnformatted(info.type_name.c_str());
        ImGui::Text("Entity %llu | Type %llu | %zu bytes",
                    static_cast<unsigned long long>(info.entity),
                    static_cast<unsigned long long>(info.type), info.byte_count);
        std::string hex;
        for (const auto byte : info.preview) {
          hex += "0123456789abcdef"[byte >> 4];
          hex += "0123456789abcdef"[byte & 15];
        }
        if (info.byte_count > info.preview.size())
          hex += "...";
        ImGui::TextDisabled("%s", hex.empty() ? "(empty payload)" : hex.c_str());
      }
    ImGui::EndChild();
  }
  if (!editable)
    CancelInspectorDrafts(state);
  if (state.inspector_transform_selection != keys) {
    state.inspector_transform_selection = keys;
    state.inspector_transform_active = {};
  }
  std::uint32_t selection_hash = 2166136261U;
  for (const auto key : keys) {
    for (const auto value :
         {static_cast<std::uint64_t>(key.id), static_cast<std::uint64_t>(key.entity_generation),
          static_cast<std::uint64_t>(key.document_generation)}) {
      selection_hash = (selection_hash ^ static_cast<std::uint32_t>(value)) * 16777619U;
      selection_hash = (selection_hash ^ static_cast<std::uint32_t>(value >> 32U)) * 16777619U;
    }
  }
  ImGui::PushID(static_cast<int>(selection_hash));
  ImGui::PushID(static_cast<int>(state.inspector_draft_generation));
  ImGui::Separator();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Transform");
  ImGui::SameLine();
  if (DrawInspectorComponentActions(state, *scene, keys, 0, editable, copy_allowed, selection_hash))
    for (std::size_t i = 0; i < keys.size(); ++i)
      transforms[i] = *scene->Transform(keys[i].id);
  ImGui::BeginDisabled(!editable);
  struct Field final {
    const char *label;
    double runtime::Transform::*member;
  };
  constexpr std::array fields{
      Field{"Position X", &runtime::Transform::x}, Field{"Position Y", &runtime::Transform::y},
      Field{"Position Z", &runtime::Transform::z}, Field{"Scale X", &runtime::Transform::sx},
      Field{"Scale Y", &runtime::Transform::sy},   Field{"Scale Z", &runtime::Transform::sz}};
  constexpr std::array hidden_labels{"##Position X", "##Position Y", "##Position Z",
                                     "##Scale X",    "##Scale Y",    "##Scale Z"};
  constexpr std::array hidden_rotation_labels{"##Rotation X", "##Rotation Y", "##Rotation Z"};
  std::vector<EulerDegrees> angles;
  angles.reserve(keys.size());
  for (std::size_t i = 0; i < keys.size(); ++i)
    angles.push_back(InspectorAngles(state, *scene, keys[i], transforms[i]));
  if (state.inspector_euler_selection != keys) {
    state.inspector_euler_selection = keys;
    state.inspector_euler_active = {};
  }
  const auto capture_field = [&](std::size_t row, std::size_t axis, const char *description) {
    if (ImGui::IsItemVisible() && !ImGui::GetCurrentWindow()->Hidden &&
        !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) {
      const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
      state.inspector_transform_field_rects[row * 3 + axis] =
          std::array{minimum.x, minimum.y, maximum.x, maximum.y};
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      const auto item = GImGui->LastItemData;
      ImGui::SetTooltip("%s\nEnter applies; Escape cancels.", description);
      GImGui->LastItemData = item;
    }
  };
  // Keep the owning draft/request paths while presenting local TRS as three XYZ rows.
  const auto draw_scalar = [&](std::size_t row, std::size_t axis) {
    const auto &field = fields[axis];
    double value = transforms.front().*(field.member);
    const bool mixed = std::ranges::any_of(
        transforms, [&](const auto &transform) { return transform.*(field.member) != value; });
    state.inspector_transform_mixed[axis] = mixed;
    auto &text = state.inspector_transform_text[axis];
    if (!state.inspector_transform_active[axis]) {
      if (mixed)
        text[0] = '\0';
      else {
        const auto formatted = std::to_chars(text.data(), text.data() + text.size() - 1, value,
                                             std::chars_format::general, 17);
        *formatted.ptr = '\0';
      }
    }
    if (state.inspector_transform_focus_request == axis) {
      ImGui::SetKeyboardFocusHere();
      state.inspector_transform_focus_request.reset();
    }
    const bool submit = ImGui::InputTextWithHint(
        hidden_labels[axis], mixed ? "Mixed" : "Value", text.data(), text.size(),
        ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_EnterReturnsTrue);
    state.inspector_transform_active[axis] = ImGui::IsItemActive();
    capture_field(row, axis % 3, field.label);
    if (submit) {
      const std::string_view entered{text.data()};
      const auto number = entered.starts_with('+') ? entered.substr(1) : entered;
      double next{};
      const auto parsed = std::from_chars(number.data(), number.data() + number.size(), next);
      if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
          !std::isfinite(next))
        state.inspector_error = "Enter a finite position or nonzero scale.";
      else if (mixed || next != value) {
        auto edits = transforms;
        for (auto &transform : edits)
          transform.*(field.member) = next;
        state.inspector_transform_request.emplace(
            typename StateT::InspectorTransformRequest{keys, std::move(edits)});
      } else {
        state.inspector_error.clear();
      }
    }
  };
  const auto draw_rotation = [&](std::size_t axis) {
    double value = angles.front()[axis];
    const bool mixed = std::ranges::any_of(
        angles, [&](const auto &item) { return std::abs(item[axis] - value) > 1e-8; });
    auto &text = state.inspector_euler_text[axis];
    if (!state.inspector_euler_active[axis]) {
      if (mixed)
        text[0] = '\0';
      else
        std::snprintf(text.data(), text.size(), "%.6f", value);
    }
    if (state.inspector_euler_focus_request == axis) {
      ImGui::SetKeyboardFocusHere();
      state.inspector_euler_focus_request.reset();
    }
    const bool submit = ImGui::InputTextWithHint(
        hidden_rotation_labels[axis], mixed ? "Mixed" : "Degrees", text.data(), text.size(),
        ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_EnterReturnsTrue);
    state.inspector_euler_active[axis] = ImGui::IsItemActive();
    capture_field(1, axis, "Local rotation in degrees (Z-X-Y)");
    if (submit) {
      const std::string_view entered{text.data()};
      const auto number = entered.starts_with('+') ? entered.substr(1) : entered;
      const auto parsed = std::from_chars(number.data(), number.data() + number.size(), value);
      if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
          !std::isfinite(value))
        state.inspector_error = "Enter a finite angle in degrees.";
      else
        state.inspector_euler_request.emplace(
            typename StateT::InspectorEulerRequest{keys, axis, value});
    }
  };
  constexpr std::array row_labels{"Position", "Rotation", "Scale"};
  constexpr std::array axis_labels{"X", "Y", "Z"};
  const auto &style = ImGui::GetStyle();
  const float row_width = ImGui::GetContentRegionAvail().x;
  const float label_width = ImGui::CalcTextSize("Rotation").x + style.ItemSpacing.x;
  const float axis_label_width = ImGui::CalcTextSize("X").x;
  const float gap = style.ItemInnerSpacing.x;
  const float minimum_input_width = ImGui::GetFontSize() * 3.0F;
  const bool stacked = row_width < label_width +
                                       3 * (axis_label_width + gap + minimum_input_width) +
                                       2 * style.ItemSpacing.x;
  const float fields_width = row_width - (stacked ? 0 : label_width);
  const float lane_width = std::max(1.0F, (fields_width - 2 * style.ItemSpacing.x) / 3);
  const float input_width = std::max(1.0F, lane_width - axis_label_width - gap);
  for (std::size_t row = 0; row < row_labels.size(); ++row) {
    const float left = ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(row_labels[row]);
    if (!stacked)
      ImGui::SameLine(left + label_width);
    ImGui::BeginGroup();
    for (std::size_t axis = 0; axis < axis_labels.size(); ++axis) {
      if (axis != 0)
        ImGui::SameLine(0, style.ItemSpacing.x);
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(detail::AxisColor(axis), "%s", axis_labels[axis]);
      ImGui::SameLine(0, gap);
      ImGui::SetNextItemWidth(input_width);
      if (row == 1)
        draw_rotation(axis);
      else
        draw_scalar(row, (row == 2 ? 3 : 0) + axis);
    }
    ImGui::EndGroup();
  }
  ImGui::EndDisabled();
  ImGui::PopID();
  ImGui::PopID();

  if (state.inspector_transform_request) {
    const auto request = std::exchange(state.inspector_transform_request, std::nullopt);
    if (editable && request->entities == keys)
      CancelSceneGestures(state);
    if (!editable || request->entities != keys ||
        !scene->SetTransforms(request->entities, request->transforms))
      state.inspector_error =
          "Transform edit rejected because its values or entity generation are stale.";
    else
      state.inspector_error.clear();
  }
  ApplyInspectorEuler(state, *scene, keys, editable);
  if (state.inspector_component_selection != keys) {
    state.inspector_component_selection = keys;
    state.inspector_camera_active = {};
    state.inspector_light_active = false;
  }
  ImGui::PushID(static_cast<int>(selection_hash));
  ImGui::PushID(static_cast<int>(state.inspector_draft_generation));
  std::vector<std::optional<runtime::CameraComponent>> cameras;
  std::vector<std::optional<runtime::LightComponent>> lights;
  for (const auto key : keys) {
    cameras.push_back(scene->Camera(key));
    lights.push_back(scene->Light(key));
  }
  ImGui::Separator();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Camera");
  ImGui::SameLine();
  if (DrawInspectorComponentActions(state, *scene, keys, 1, editable, copy_allowed, selection_hash))
    for (std::size_t i = 0; i < keys.size(); ++i)
      cameras[i] = scene->Camera(keys[i]);
  ImGui::BeginDisabled(!editable);
  bool camera_enabled = cameras.front().has_value();
  const bool camera_presence_mixed = std::ranges::any_of(
      cameras, [&](const auto &camera) { return camera.has_value() != camera_enabled; });
  state.inspector_camera_presence_mixed = camera_presence_mixed;
  state.inspector_camera_mixed = {};
  if (camera_presence_mixed)
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
  const bool camera_toggle =
      ImGui::Checkbox("Enabled###editor.inspector.camera.enabled", &camera_enabled);
  if (camera_presence_mixed)
    ImGui::PopItemFlag();
  if (camera_toggle) {
    state.inspector_camera_active = {};
    if (camera_presence_mixed)
      camera_enabled = true; // first click on mixed presence adds to the whole selection
    for (auto &camera : cameras)
      camera = camera_enabled ? camera.value_or(runtime::CameraComponent{})
                              : std::optional<runtime::CameraComponent>{};
    state.inspector_camera_request = typename StateT::InspectorCameraRequest{keys, cameras};
  }
  if (!camera_presence_mixed && camera_enabled) {
    ImGui::BeginDisabled(keys.size() != 1 || !state.native_scene_preview ||
                         !state.native_scene_preview_available);
    if (detail::SmallIconButton("Use Scene view pose", detail::EditorIcon::Camera)) {
      CancelSceneGestures(state);
      CancelInspectorDrafts(state);
      const auto &orbit = state.native_scene_orbit;
      // Mirror the native preview's float eye calculation. Scene view uses a right-handed -Z
      // camera: its back vector is (sin(yaw)*cos(pitch), sin(pitch), cos(yaw)*cos(pitch)).
      const float center_x = std::clamp(state.scene_center_world.x, -100000.0F, 100000.0F);
      const float center_z = std::clamp(state.scene_center_world.y, -100000.0F, 100000.0F);
      runtime::Transform world_pose;
      world_pose.x = center_x + static_cast<float>(orbit.distance * std::sin(orbit.yaw) *
                                                   std::cos(orbit.pitch));
      world_pose.y = static_cast<float>(orbit.target_y) +
                     static_cast<float>(orbit.distance * std::sin(orbit.pitch));
      world_pose.z = center_z + static_cast<float>(orbit.distance * std::cos(orbit.yaw) *
                                                   std::cos(orbit.pitch));
      constexpr double degrees = 180.0 / std::numbers::pi;
      const auto oriented =
          WithEulerDegrees(world_pose, {-orbit.pitch * degrees, orbit.yaw * degrees, 0});
      if (!oriented || !scene->AlignCameraToWorldPose(keys.front(), *oriented))
        state.inspector_error =
            "Camera alignment rejected because its pose or generation is stale.";
      else
        state.inspector_error.clear();
    }
    const auto align_min = ImGui::GetItemRectMin(), align_max = ImGui::GetItemRectMax();
    state.camera_align_position =
        std::array{(align_min.x + align_max.x) * 0.5F, (align_min.y + align_max.y) * 0.5F};
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip(
          "Select one Camera and enable Scene 3D. Aligns position/rotation; keeps lens and scale.");
    ImGui::EndDisabled();
    struct CameraField final {
      const char *label;
      double runtime::CameraComponent::*member;
    };
    constexpr std::array camera_fields{
        CameraField{"Vertical FOV", &runtime::CameraComponent::vertical_field_of_view},
        CameraField{"Near plane", &runtime::CameraComponent::near_plane},
        CameraField{"Far plane", &runtime::CameraComponent::far_plane}};
    for (std::size_t axis = 0; axis < camera_fields.size(); ++axis) {
      const auto &field = camera_fields[axis];
      double value = (*cameras.front()).*(field.member);
      const bool mixed = std::ranges::any_of(
          cameras, [&](const auto &camera) { return (*camera).*(field.member) != value; });
      state.inspector_camera_mixed[axis] = mixed;
      if (mixed)
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
      if (state.inspector_camera_focus_request == axis) {
        ImGui::SetKeyboardFocusHere();
        state.inspector_camera_focus_request.reset();
      }
      auto &text = state.inspector_camera_text[axis];
      if (!state.inspector_camera_active[axis]) {
        if (mixed)
          text[0] = '\0';
        else {
          const auto formatted = std::to_chars(text.data(), text.data() + text.size() - 1, value,
                                               std::chars_format::general, 17);
          *formatted.ptr = '\0';
        }
      }
      const bool submit = ImGui::InputTextWithHint(
          field.label, mixed ? "Mixed" : "Value", text.data(), text.size(),
          ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_EnterReturnsTrue);
      state.inspector_camera_active[axis] = ImGui::IsItemActive();
      if (mixed)
        ImGui::PopItemFlag();
      if (submit) {
        const std::string_view entered{text.data()};
        const auto number = entered.starts_with('+') ? entered.substr(1) : entered;
        const auto parsed = std::from_chars(number.data(), number.data() + number.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
            !std::isfinite(value))
          state.inspector_error = "Enter a finite camera value.";
        else {
          for (auto &camera : cameras)
            (*camera).*(field.member) = value;
          state.inspector_camera_request = typename StateT::InspectorCameraRequest{keys, cameras};
        }
      }
    }
  } else {
    state.inspector_camera_active = {};
    if (camera_presence_mixed)
      ImGui::TextDisabled("Enable Camera for all selected entities to edit its fields.");
  }
  if (state.inspector_camera_request) {
    const auto request = std::exchange(state.inspector_camera_request, std::nullopt);
    if (editable && request->entities == keys)
      CancelSceneGestures(state);
    if (!editable || request->entities != keys ||
        !scene->SetCameras(request->entities, request->values))
      state.inspector_error =
          "Camera edit rejected because values, access or entity generations are invalid.";
    else
      state.inspector_error.clear();
  }
  ImGui::EndDisabled();
  ImGui::Separator();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Light");
  ImGui::SameLine();
  if (DrawInspectorComponentActions(state, *scene, keys, 2, editable, copy_allowed, selection_hash))
    for (std::size_t i = 0; i < keys.size(); ++i)
      lights[i] = scene->Light(keys[i]);
  ImGui::BeginDisabled(!editable);
  bool light_enabled = lights.front().has_value();
  const bool light_presence_mixed = std::ranges::any_of(
      lights, [&](const auto &light) { return light.has_value() != light_enabled; });
  state.inspector_light_presence_mixed = light_presence_mixed;
  state.inspector_light_mixed = false;
  if (light_presence_mixed)
    ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
  const bool light_toggle =
      ImGui::Checkbox("Enabled###editor.inspector.light.enabled", &light_enabled);
  if (light_presence_mixed)
    ImGui::PopItemFlag();
  if (light_toggle) {
    state.inspector_light_active = false;
    if (light_presence_mixed)
      light_enabled = true;
    for (auto &light : lights)
      light = light_enabled ? light.value_or(runtime::LightComponent{})
                            : std::optional<runtime::LightComponent>{};
    state.inspector_light_request = typename StateT::InspectorLightRequest{keys, lights};
  }
  if (!light_presence_mixed && light_enabled) {
    float intensity = lights.front()->intensity;
    const bool mixed = std::ranges::any_of(
        lights, [&](const auto &light) { return light->intensity != intensity; });
    state.inspector_light_mixed = mixed;
    if (mixed)
      ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
    auto &text = state.inspector_light_text;
    if (!state.inspector_light_active) {
      if (mixed)
        text[0] = '\0';
      else {
        const auto formatted = std::to_chars(text.data(), text.data() + text.size() - 1, intensity,
                                             std::chars_format::general, 9);
        *formatted.ptr = '\0';
      }
    }
    if (state.inspector_light_focus_request) {
      ImGui::SetKeyboardFocusHere();
      state.inspector_light_focus_request = false;
    }
    const bool submit = ImGui::InputTextWithHint(
        "Intensity", mixed ? "Mixed" : "Value", text.data(), text.size(),
        ImGuiInputTextFlags_CharsScientific | ImGuiInputTextFlags_EnterReturnsTrue);
    state.inspector_light_active = ImGui::IsItemActive();
    if (mixed)
      ImGui::PopItemFlag();
    if (submit) {
      const std::string_view entered{text.data()};
      const auto number = entered.starts_with('+') ? entered.substr(1) : entered;
      const auto parsed = std::from_chars(number.data(), number.data() + number.size(), intensity);
      if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
          !std::isfinite(intensity))
        state.inspector_error = "Enter a finite light intensity.";
      else {
        for (auto &light : lights)
          light->intensity = intensity;
        state.inspector_light_request = typename StateT::InspectorLightRequest{keys, lights};
      }
    }
  } else {
    state.inspector_light_active = false;
    if (light_presence_mixed)
      ImGui::TextDisabled("Enable Light for all selected entities to edit intensity.");
  }
  if (state.inspector_light_request) {
    const auto request = std::exchange(state.inspector_light_request, std::nullopt);
    if (editable && request->entities == keys)
      CancelSceneGestures(state);
    if (!editable || request->entities != keys ||
        !scene->SetLights(request->entities, request->values))
      state.inspector_error =
          "Light edit rejected because intensity, access or entity generations are invalid.";
    else
      state.inspector_error.clear();
  }
  ImGui::EndDisabled();
  ImGui::PopID();
  ImGui::PopID();
  {
    const auto first = scene->MeshRenderer(keys.front());
    bool mixed = false;
    bool any_mesh = false;
    bool missing_mesh = false;
    const auto generation = content ? content->Browser().ProjectGeneration() : 0;
    for (const auto key : keys) {
      const auto mesh = scene->MeshRenderer(key);
      any_mesh |= mesh.has_value();
      mixed |=
          mesh.has_value() != first.has_value() || (mesh && first && mesh->mesh != first->mesh);
      const auto resolved =
          mesh && meshes ? meshes->ResolveResource(mesh->mesh, generation) : std::nullopt;
      missing_mesh |= mesh && (!resolved || !content || !content->Browser().Find(resolved->asset));
    }
    const auto resolved =
        first && meshes ? meshes->ResolveResource(first->mesh, generation) : std::nullopt;
    const auto *item = resolved && content ? content->Browser().Find(resolved->asset) : nullptr;
    state.inspector_mesh_label = mixed   ? "Mixed"
                                 : item  ? PathLabel(item->path)
                                 : first ? "Missing mesh"
                                         : "None";
    ImGui::SeparatorText("Mesh Renderer");
    ImGui::BeginDisabled(!editable || content == nullptr || !content->Writable() ||
                         meshes == nullptr);
    const bool mesh_combo_open =
        ImGui::BeginCombo("Mesh###editor.inspector.mesh.asset", state.inspector_mesh_label.c_str());
    const auto combo_min = ImGui::GetItemRectMin();
    const auto combo_max = ImGui::GetItemRectMax();
    state.inspector_mesh_positions[0] =
        std::array{(combo_min.x + combo_max.x) * 0.5F, (combo_min.y + combo_max.y) * 0.5F};
    if (!mesh_combo_open)
      AcceptInspectorMeshDrop(state, content, meshes, editable, keys);
    if (mesh_combo_open) {
      for (const auto &candidate : content->Browser().Items()) {
        if (!meshes->ResolveAsset(candidate.id, generation))
          continue;
        const auto identity = candidate.id.ToString();
        ImGui::PushID(identity.c_str());
        if (ImGui::Selectable(PathLabel(candidate.path).c_str(),
                              !mixed && resolved && resolved->asset == candidate.id))
          state.inspector_mesh_request =
              typename StateT::InspectorMeshRequest{keys, candidate.id, generation};
        if (!state.inspector_mesh_positions[1]) {
          const auto item_min = ImGui::GetItemRectMin();
          const auto item_max = ImGui::GetItemRectMax();
          state.inspector_mesh_positions[1] =
              std::array{(item_min.x + item_max.x) * 0.5F, (item_min.y + item_max.y) * 0.5F};
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!editable || !any_mesh || content == nullptr || !content->Writable());
    if (detail::IconButton("Remove Mesh Renderer###editor.inspector.mesh.remove",
                           detail::EditorIcon::Delete))
      state.inspector_mesh_request =
          typename StateT::InspectorMeshRequest{keys, std::nullopt, generation};
    const auto remove_min = ImGui::GetItemRectMin();
    const auto remove_max = ImGui::GetItemRectMax();
    state.inspector_mesh_positions[2] =
        std::array{(remove_min.x + remove_max.x) * 0.5F, (remove_min.y + remove_max.y) * 0.5F};
    ImGui::EndDisabled();
    if (missing_mesh)
      ImGui::TextWrapped("Some referenced meshes are unavailable. Their references are preserved.");
  }
  if (state.inspector_mesh_request) {
    const auto request = std::exchange(state.inspector_mesh_request, std::nullopt);
    const auto resolved = request->asset && meshes
                              ? meshes->ResolveAsset(*request->asset, request->generation)
                              : std::nullopt;
    const bool valid = editable && content && content->Writable() && request->entities == keys &&
                       content->Browser().ProjectGeneration() == request->generation &&
                       (!request->asset || (resolved && content->Browser().Find(*request->asset)));
    std::vector<std::optional<runtime::MeshComponent>> components;
    if (valid) {
      components.reserve(request->entities.size());
      for (const auto key : request->entities) {
        auto component = scene->MeshRenderer(key);
        if (request->asset) {
          if (!component)
            component.emplace();
          component->mesh = resolved->resource;
        } else {
          component.reset();
        }
        components.push_back(component);
      }
      CancelSceneGestures(state);
    }
    if (!valid || !scene->SetMeshRenderers(request->entities, components))
      state.inspector_error =
          "Mesh edit rejected because its selection, asset, project or entity is unavailable.";
    else
      state.inspector_error.clear();
  }
  ImGui::SeparatorText("Material asset");
  if (!std::ranges::all_of(keys,
                           [&](const auto key) { return scene->MeshRenderer(key).has_value(); })) {
    state.inspector_material_label = "No Mesh Renderer";
    ImGui::TextDisabled("Add a Mesh Renderer before assigning a material asset.");
  } else {
    const auto generation = content ? content->Browser().ProjectGeneration() : 0;
    const auto reference = material_reference;
    const auto resolved =
        reference && materials ? materials->ResolveAsset(*reference, generation) : std::nullopt;
    const auto *item = resolved && content ? content->Browser().Find(*reference) : nullptr;
    const bool has_reference = has_material_reference;
    state.inspector_material_label = material_reference_mixed ? "Mixed"
                                     : item                   ? PathLabel(item->path)
                                     : reference              ? "Missing material"
                                     : has_reference          ? "Unsupported material reference"
                                                              : "Unassigned";
    ImGui::BeginDisabled(!editable || !content || !content->Writable() ||
                         unsupported_material_reference);
    const bool open = ImGui::BeginCombo("Material###editor.inspector.material.asset",
                                        state.inspector_material_label.c_str());
    const auto combo_min = ImGui::GetItemRectMin();
    const auto combo_max = ImGui::GetItemRectMax();
    state.inspector_material_positions[0] =
        std::array{(combo_min.x + combo_max.x) * 0.5F, (combo_min.y + combo_max.y) * 0.5F};
    if (open) {
      if (ImGui::Selectable("Unassigned", !material_reference_mixed && !has_reference))
        state.inspector_material_request =
            typename StateT::InspectorMaterialRequest{keys, std::nullopt, generation};
      const auto clear_min = ImGui::GetItemRectMin();
      const auto clear_max = ImGui::GetItemRectMax();
      state.inspector_material_positions[2] =
          std::array{(clear_min.x + clear_max.x) * 0.5F, (clear_min.y + clear_max.y) * 0.5F};
      if (content && materials)
        for (const auto &candidate : content->Browser().Items()) {
          if (!candidate.material || !materials->ResolveAsset(candidate.id, generation))
            continue;
          const auto identity = candidate.id.ToString();
          ImGui::PushID(identity.c_str());
          if (ImGui::Selectable(PathLabel(candidate.path).c_str(), !material_reference_mixed &&
                                                                       reference &&
                                                                       *reference == candidate.id))
            state.inspector_material_request =
                typename StateT::InspectorMaterialRequest{keys, candidate.id, generation};
          if (!state.inspector_material_positions[1]) {
            const auto min = ImGui::GetItemRectMin();
            const auto max = ImGui::GetItemRectMax();
            state.inspector_material_positions[1] =
                std::array{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
          }
          ImGui::PopID();
        }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (has_reference && !item)
      ImGui::TextWrapped(
          "The material reference is unavailable or unsupported. Its data is preserved.");
  }
  if (state.inspector_material_request) {
    const auto request = std::exchange(state.inspector_material_request, std::nullopt);
    const bool valid =
        editable && content && request->entities == keys && (!request->asset || materials);
    if (valid)
      CancelSceneGestures(state);
    const bool applied =
        valid &&
        (request->asset ? AssignMaterialAssets(*scene, request->entities, *request->asset,
                                               request->generation, *content, *materials, editable)
                        : ClearMaterialAssets(*scene, request->entities, request->generation,
                                              *content, editable));
    if (!applied)
      state.inspector_error = "Material edit rejected because its selection, asset, access or "
                              "generation is unavailable.";
    else
      state.inspector_error.clear();
  }
  if (!state.inspector_error.empty())
    ImGui::TextWrapped("%s", state.inspector_error.c_str());
}

#include "BuildAnimationPicker.inl"

template <typename StateT>
void DrawProjectBuildSettings(StateT &state, const ProjectWorkspace *workspace,
                              const SceneDocument *scene, ProjectContentSession *content,
                              bool blocked) {
  state.build_animation_positions = {};
  state.build_animation_add_positions.clear();
  state.build_animation_remove_positions.clear();
  for (std::size_t i = 2; i < state.build_settings_positions.size(); ++i)
    state.build_settings_positions[i].reset();
  if (!state.build_settings_open) {
    state.build_animation_picker.reset();
    return;
  }
  if (!workspace || workspace->Root() != state.build_settings_root ||
      workspace->Project().id != state.build_settings_project) {
    state.build_settings_open = false;
    state.build_settings_request.reset();
    state.build_animation_picker.reset();
    return;
  }
  const auto capture = [&](std::size_t index) {
    if (!ImGui::IsItemVisible())
      return;
    const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
    state.build_settings_positions[index] =
        std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
  };
  const auto request = [&](ProjectBuildSettingsAction action, std::string path = {}) {
    state.build_settings_request = ProjectBuildSettingsRequest{
        workspace->Project().id, workspace->Root(), action, state.build_settings, std::move(path)};
  };
  ImGui::SetNextWindowSize(ImVec2(700, 680), ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Project Build Settings", &state.build_settings_open)) {
    ImGui::TextUnformatted("Game startup scene and scenes included in the build");
    ImGui::TextDisabled("Opening another scene does not change the startup scene.");
    if (!state.build_settings_status.empty())
      ImGui::TextWrapped("%s", state.build_settings_status.c_str());
    const bool editable = workspace->Writable() && state.build_settings_ready && !blocked;
    ImGui::BeginDisabled(!editable);
    ImGui::BeginDisabled(!state.scene_file_path || !scene || scene->Dirty());
    if (detail::IconButton("Add Current Scene", detail::EditorIcon::Add))
      request(ProjectBuildSettingsAction::AddScene, PathLabel(*state.scene_file_path));
    capture(2);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Save the current scene before adding it.");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputText("##BuildScenePath", state.build_settings_path.data(),
                     state.build_settings_path.size());
    capture(3);
    if (detail::IconButton("Add Scene Path", detail::EditorIcon::AddChild))
      request(ProjectBuildSettingsAction::AddScene, state.build_settings_path.data());
    capture(4);
    ImGui::SameLine();
    ImGui::TextDisabled("Project-relative .scene path");
    ImGui::Separator();
    if (ImGui::BeginChild("BuildSceneList", ImVec2(0, 220), true)) {
      for (std::size_t i = 0; i < state.build_settings.scenes.size(); ++i) {
        auto &entry = state.build_settings.scenes[i];
        ImGui::PushID(static_cast<int>(i));
        const bool startup = entry.id == state.build_settings.start_scene;
        ImGui::BeginDisabled(startup);
        ImGui::Checkbox("##Included", &entry.enabled);
        capture(16 + i * 3);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (detail::IconButton(startup ? "Startup" : "Set Startup", detail::EditorIcon::Startup,
                               startup)) {
          state.build_settings.start_scene = entry.id;
          entry.enabled = true;
        }
        capture(17 + i * 3);
        ImGui::SameLine();
        if (ImGui::Selectable("##Scene", state.build_settings_selected == i)) {
          state.build_settings_selected = i;
          std::fill(state.build_settings_path.begin(), state.build_settings_path.end(), '\0');
          std::copy(entry.path.begin(), entry.path.end(), state.build_settings_path.begin());
        }
        capture(18 + i * 3);
        ImGui::GetWindowDrawList()->AddText(ImGui::GetItemRectMin(),
                                            ImGui::GetColorU32(ImGuiCol_Text), entry.path.c_str());
        ImGui::PopID();
      }
    }
    ImGui::EndChild();
    const bool selected = state.build_settings_selected &&
                          *state.build_settings_selected < state.build_settings.scenes.size();
    ImGui::BeginDisabled(
        !selected || (selected && state.build_settings.scenes[*state.build_settings_selected].id ==
                                      state.build_settings.start_scene));
    if (detail::IconButton("Remove Selected", detail::EditorIcon::Delete)) {
      state.build_settings.scenes.erase(
          state.build_settings.scenes.begin() +
          static_cast<std::ptrdiff_t>(*state.build_settings_selected));
      state.build_settings_selected.reset();
    }
    capture(8);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!selected || !state.build_settings_selected);
    if (detail::IconButton("Update Selected Path", detail::EditorIcon::Rename) &&
        state.build_settings_selected)
      state.build_settings.scenes[*state.build_settings_selected].path =
          state.build_settings_path.data();
    capture(9);
    ImGui::EndDisabled();
    if (detail::IconButton("Save Build Settings", detail::EditorIcon::Save))
      request(ProjectBuildSettingsAction::Save);
    capture(5);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked);
    if (detail::IconButton("Reload Saved Settings", detail::EditorIcon::Reload))
      request(ProjectBuildSettingsAction::Reload);
    capture(6);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (detail::IconButton("Close", detail::EditorIcon::Close))
      state.build_settings_open = false;
    capture(7);
    ImGui::TextDisabled(
        "Startup scene must remain enabled. Reload discards unsaved setting edits.");
    ImGui::Separator();
    ImGui::TextUnformatted("Build standalone game");
    if (!state.game_build_status.empty() || !state.game_run_status.empty()) {
      ImGui::BeginChild("Game build status", {0, 64}, ImGuiChildFlags_Borders);
      if (!state.game_build_status.empty())
        ImGui::TextWrapped("%s", state.game_build_status.c_str());
      if (!state.game_run_status.empty())
        ImGui::TextWrapped("%s", state.game_run_status.c_str());
      ImGui::EndChild();
    }
    ImGui::BeginDisabled(state.game_build_busy || state.game_run_busy || blocked ||
                         !workspace->Writable());
    if (ImGui::InputText("Output folder (project-relative)", state.game_build_output,
                         sizeof(state.game_build_output)))
      state.build_settings.build.output = state.game_build_output;
    capture(10);
    if (ImGui::Checkbox("Include gameplay script", &state.game_build_script))
      state.build_settings.build.mode =
          state.game_build_script ? GameBuildMode::ScriptProject : GameBuildMode::SceneOnly;
    capture(11);
    if (state.game_build_script) {
      if (ImGui::InputText("Script manifest", state.game_build_manifest,
                           sizeof(state.game_build_manifest)))
        state.build_settings.build.script_manifest = state.game_build_manifest;
      capture(12);
    }
    if (detail::IconButton("Build Game", detail::EditorIcon::Build)) {
      request(state.game_build_script ? ProjectBuildSettingsAction::BuildScript
                                      : ProjectBuildSettingsAction::BuildSceneOnly,
              state.game_build_script ? state.game_build_manifest : "");
      state.build_settings_request->output = state.game_build_output;
    }
    capture(13);
    ImGui::SameLine();
    if (detail::IconButton("Build & Run", detail::EditorIcon::Play)) {
      request(state.game_build_script ? ProjectBuildSettingsAction::BuildScript
                                      : ProjectBuildSettingsAction::BuildSceneOnly,
              state.game_build_script ? state.game_build_manifest : "");
      state.build_settings_request->output = state.game_build_output;
      state.build_settings_request->run_after_build = true;
    }
    capture(15);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!state.game_build_busy && !state.game_run_busy);
    if (detail::IconButton(state.game_run_busy ? "Stop Game" : "Cancel Build",
                           detail::EditorIcon::Cancel))
      request(state.game_run_busy ? ProjectBuildSettingsAction::StopGame
                                  : ProjectBuildSettingsAction::CancelBuild);
    capture(14);
    ImGui::EndDisabled();
    ImGui::SameLine();
    DrawBuildAnimationPicker(state, *workspace, content, blocked);
    ImGui::TextDisabled("Build uses saved settings and scenes; output contains no project source.");
    if (state.game_build_progress_available) {
      const auto label = GameBuildStageLabel(state.game_build_progress.stage);
      ImGui::Text("Phase: %.*s", static_cast<int>(label.size()), label.data());
      if (!state.game_build_progress.diagnostics.empty()) {
        ImGui::BeginChild("Build diagnostics", {0, 100}, ImGuiChildFlags_Borders);
        for (const auto &diagnostic : state.game_build_progress.diagnostics) {
          const auto color = diagnostic.severity == GameBuildDiagnosticSeverity::Error
                                 ? detail::ErrorColor()
                             : diagnostic.severity == GameBuildDiagnosticSeverity::Warning
                                 ? detail::WarningColor()
                                 : ImGui::GetStyleColorVec4(ImGuiCol_Text);
          if (!diagnostic.file.empty())
            ImGui::TextColored(color, "%s:%u:%u", diagnostic.file.c_str(), diagnostic.line,
                               diagnostic.column);
          ImGui::TextWrapped("%s", diagnostic.message.c_str());
        }
        if (state.game_build_progress.diagnostics_truncated)
          ImGui::TextDisabled("Additional diagnostics omitted.");
        ImGui::EndChild();
      }
      if (!state.game_build_progress.output.empty() && ImGui::CollapsingHeader("Build output")) {
        ImGui::BeginChild("Build output text", {0, 120}, ImGuiChildFlags_Borders);
        ImGui::TextUnformatted(state.game_build_progress.output.c_str());
        if (state.game_build_progress.output_truncated)
          ImGui::TextDisabled("Showing the most recent output.");
        ImGui::EndChild();
      }
    }
  } else
    state.build_animation_picker.reset();
  ImGui::End();
}

template <typename StateT>
void DrawProjectPanel(StateT &state, const ProjectWorkspace *workspace,
                      const RecentProjectStore *recent_projects, SceneDocument *scene,
                      bool scene_openable) {
  state.project_writable = workspace != nullptr && workspace->Writable();
  state.project_upgrade_required =
      workspace != nullptr && workspace->UpgradeState() == ProjectUpgradeState::Required;
  state.recent_projects =
      recent_projects == nullptr
          ? 0
          : static_cast<std::uint32_t>(std::min<std::size_t>(
                recent_projects->Entries().size(), std::numeric_limits<std::uint32_t>::max()));

  const auto draw_export_status = [&](bool details) {
    if (state.static_export.message.empty())
      return;
    const auto phase = state.static_export.phase;
    if (!details &&
        (phase == StaticExportPhase::Published || phase == StaticExportPhase::Cancelled))
      return;
    ImGui::SeparatorText("StaticView export");
    ImGui::TextWrapped("%s", state.static_export.message.c_str());
    if (details && phase == StaticExportPhase::Published) {
      ImGui::TextWrapped("%s", state.static_export.relative_path.c_str());
      ImGui::TextWrapped("Verify: %s", state.static_export.verify_command.c_str());
      ImGui::Text("Bytes: %llu / FNV-1a: %s",
                  static_cast<unsigned long long>(state.static_export.bytes),
                  state.static_export.checksum.c_str());
    }
  };
  const auto window = PanelWindowName("nexora.project");
  state.project_file_positions.clear();
  state.project_file_ids.clear();
  state.project_toolbar_rects = {};
  if (!ImGui::Begin(window.c_str(), nullptr, PanelWindowFlags(state))) {
    ImGui::End();
    return;
  }
  const auto capture = [&](std::size_t index) {
    if (ImGui::GetCurrentWindow()->Hidden || !ImGui::IsItemVisible())
      return;
    const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
    state.project_toolbar_rects[index] = std::array{low.x, low.y, high.x, high.y};
  };
  const bool indexed = workspace && state.project_files_root == workspace->Root();
  ImGui::BeginDisabled(!indexed);
  if (detail::IconButton("Refresh project files", detail::EditorIcon::Refresh, false, "Ctrl+R"))
    state.project_files_refresh = true;
  capture(0);
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  const bool read_only = workspace && !workspace->Writable();
  if (detail::IconButton(read_only ? "Project view options (read-only)###project-view-options"
                                   : "Project view options###project-view-options",
                         read_only ? detail::EditorIcon::Lock : detail::EditorIcon::Settings,
                         state.project_files_show_internal))
    ImGui::OpenPopup("Project view options");
  capture(1);
  const auto options_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Project view options")) {
    ImGui::Checkbox("Show internal files", &state.project_files_show_internal);
    capture(3);
    ImGui::Separator();
    const float width = std::max(
        1.0F, std::min(ImGui::GetFontSize() * 36.0F, ImGui::GetMainViewport()->WorkSize.x - 32.0F));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    if (workspace) {
      ImGui::TextWrapped("Project: %s", workspace->Project().name.c_str());
      ImGui::TextWrapped("Root: %s", PathLabel(workspace->Root()).c_str());
      ImGui::TextWrapped("UUID: %s", workspace->Project().id.ToString().c_str());
      ImGui::Text("Schema: %u / %u", workspace->Project().schema_version,
                  ProjectDescriptor::kSchemaVersion);
      ImGui::TextColored(read_only ? detail::WarningColor() : detail::SuccessColor(), "Access: %s",
                         read_only ? "Read-only" : "Read-write");
      if (workspace->UpgradeState() == ProjectUpgradeState::Applied)
        ImGui::TextWrapped("Project descriptor upgraded during this session.");
    }
    if (recent_projects && !recent_projects->Entries().empty()) {
      ImGui::SeparatorText("Recent projects");
      for (const auto &recent : recent_projects->Entries())
        ImGui::TextWrapped("%s: %s", recent.name.c_str(), PathLabel(recent.root).c_str());
    }
    draw_export_status(true);
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = options_item;
  ContinueViewportToolbar();
  if (detail::IconButton("Project browser help", detail::EditorIcon::Info))
    ImGui::OpenPopup("Project browser help");
  capture(2);
  if (ImGui::BeginPopup("Project browser help")) {
    const float width = std::max(
        1.0F, std::min(ImGui::GetFontSize() * 32.0F, ImGui::GetMainViewport()->WorkSize.x - 32.0F));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextUnformatted("Double-click a scene to open it.");
    ImGui::TextWrapped("Scenes contains the project's managed scenes. Expand folders with their "
                       "arrows or a double-click. Scene changes offer Save, Discard or Cancel.");
    ImGui::TextWrapped("Use Project view options > Show internal files to browse workspace data. "
                       "Project information and the last StaticView export are also in that menu.");
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  if (workspace && workspace->UpgradeState() == ProjectUpgradeState::Required)
    ImGui::TextWrapped(
        "This legacy project is open read-only. Reopen it for writing to upgrade safely.");
  if (indexed && !state.project_files_error.empty())
    ImGui::TextWrapped("%s", state.project_files_error.c_str());
  draw_export_status(false);
  if (indexed) {
    const auto root_label = PathLabel(state.project_files_root);
    const auto project_scope =
        ContentIdentity(ImGui::GetID("editor.project.files"), "root", root_label);
    ImGui::PushOverrideID(project_scope);
    ImGui::BeginChild("Project files", {0, 0});
    for (std::size_t index = 0; index < state.project_files.size(); ++index) {
      const auto &item = state.project_files[index];
      const auto relative = PathLabel(item.path);
      const bool managed_scene =
          relative == ".nexora/scenes" || relative.starts_with(".nexora/scenes/");
      if (!state.project_files_show_internal &&
          (relative == ".nexora" || (relative.starts_with(".nexora/") && !managed_scene)))
        continue;
      const auto depth =
          static_cast<float>(std::distance(item.path.begin(), item.path.end()) - 1 -
                             (!state.project_files_show_internal && managed_scene ? 1 : 0));
      if (depth > 0)
        ImGui::Indent(depth * 16.0F);
      ImGui::PushOverrideID(ContentIdentity(project_scope, "file", PathLabel(item.path)));
      if (item.path == "Content" || item.path == ".nexora" || item.path == ".nexora/scenes")
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
      auto flags = ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth |
                   ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
      if (!item.directory)
        flags |= ImGuiTreeNodeFlags_Leaf;
      if (state.project_file_selection == item.path)
        flags |= ImGuiTreeNodeFlags_Selected;
      const bool expanded = ImGui::TreeNodeEx("##entry", flags, "%s", "");
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      if (ImGui::IsItemVisible()) {
        state.project_file_positions.push_back(
            {item.path, {(low.x + high.x) * .5F, (low.y + high.y) * .5F}});
        state.project_file_ids.push_back({item.path, ImGui::GetItemID()});
      }
      if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        state.project_file_selection = item.path;
      if (scene && scene_openable && !item.directory && !item.symbolic_link &&
          item.path.extension() == ".scene" && ImGui::IsItemHovered() &&
          ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && state.scene_file_path != item.path)
        BeginContentScene(state, *scene, item.path);
      const auto label = !state.project_files_show_internal && relative == ".nexora/scenes"
                             ? std::string("Scenes")
                             : PathLabel(item.path.filename());
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", relative.c_str());
      ImGui::GetWindowDrawList()->AddText({low.x + ImGui::GetTreeNodeToLabelSpacing(), low.y},
                                          ImGui::GetColorU32(ImGuiCol_Text), label.data(),
                                          label.data() + label.size());
      ImGui::PopID();
      if (depth > 0)
        ImGui::Unindent(depth * 16.0F);
      if (item.directory && !expanded) {
        const auto prefix = PathLabel(item.path) + "/";
        while (index + 1 < state.project_files.size() &&
               PathLabel(state.project_files[index + 1].path).starts_with(prefix))
          ++index;
      }
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::End();
    return;
  }
  if (workspace == nullptr)
    ImGui::TextUnformatted("No project is open.");
  else
    ImGui::TextDisabled("Loading project files...");

  ImGui::End();
}

template <typename StateT>
void DrawContentBrowser(StateT &state, ProjectContentSession &content, AssetImportQueue *imports,
                        SceneDocument *scene, const MeshAssetCatalog *meshes, bool scene_editable,
                        bool scene_openable, bool commands_allowed,
                        bool selection_commands_allowed) {
  static_cast<void>(content.PollReimport());
  auto &browser = content.Browser();
  const auto import_status = content.ReimportStatus();
  state.content_visible_items = 0;
  state.content_visible_folders = 0;
  state.content_rendered_folders = 0;
  state.content_selection = static_cast<std::uint32_t>(browser.Selection().size());
  state.content_forward_dependencies = 0;
  state.content_reverse_dependencies = 0;
  state.content_dependency_cycle = 0;
  state.content_import_active = content.ReimportBusy();
  state.content_import_diagnostics = 0;
  state.content_conflicts = static_cast<std::uint32_t>(std::min<std::size_t>(
      std::ranges::count_if(content.Conflicts().Conflicts(), ActionableConflict),
      std::numeric_limits<std::uint32_t>::max()));
  state.content_conflict_visible = false;
  state.content_conflict_compare_visible = false;
  state.content_conflict_choice = DirtyConflictChoice::Pending;
  if (const auto &status = import_status) {
    state.content_import_state = status->state;
    state.content_import_diagnostics = static_cast<std::uint32_t>(std::min<std::size_t>(
        status->diagnostics.size(), std::numeric_limits<std::uint32_t>::max()));
  }

  const auto window = PanelWindowName("nexora.content");
  state.content_rename_positions = {};
  state.content_context_positions = {};
  state.content_undo_position.reset();
  state.content_reimport_position.reset();
  state.content_search_position.reset();
  state.content_toolbar_rects = {};
  state.content_focused_folder.reset();
  state.content_focused_asset.reset();
  for (auto &positions : state.content_path_positions)
    positions.clear();
  if (!ImGui::Begin(window.c_str(), nullptr, PanelWindowFlags(state))) {
    state.content_reveal.reset();
    state.content_rename_target.reset();
    if (ImGui::BeginPopupModal("Rename asset###editor.content.rename", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
      ImGui::ClearActiveID();
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    ImGui::End();
    return;
  }

  // SetFolder rebuilds the breadcrumb span being iterated, so defer navigation until the loop ends.
  std::optional<std::filesystem::path> navigate_to;
  const auto root_label = PathLabel(content.Root());
  auto content_scope =
      ImHashData(root_label.data(), root_label.size(), ImGui::GetID("editor.content.identity"));
  const auto generation = browser.ProjectGeneration();
  content_scope = ImHashData(&generation, sizeof(generation), content_scope);
  for (const auto &breadcrumb : browser.Breadcrumbs()) {
    ImGui::PushOverrideID(ContentIdentity(content_scope, "breadcrumb", PathLabel(breadcrumb.path)));
    const auto position = ImGui::GetCursorScreenPos();
    const auto padding = ImGui::GetStyle().FramePadding;
    const auto size = ImGui::CalcTextSize(breadcrumb.label.data(),
                                          breadcrumb.label.data() + breadcrumb.label.size(), false);
    if (ImGui::Button("##breadcrumb", ImVec2(size.x + padding.x * 2, size.y + padding.y * 2)))
      navigate_to = breadcrumb.path;
    ImGui::GetWindowDrawList()->AddText(ImVec2(position.x + padding.x, position.y + padding.y),
                                        ImGui::GetColorU32(ImGuiCol_Text), breadcrumb.label.data(),
                                        breadcrumb.label.data() + breadcrumb.label.size());
    const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
    state.content_path_positions[1].push_back(
        {breadcrumb.path, {(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F}});
    static_cast<void>(AcceptAssetDrop(content, breadcrumb.path));
    ImGui::PopID();
    ImGui::SameLine();
    ImGui::TextUnformatted("/");
    ImGui::SameLine();
  }
  ImGui::NewLine();
  if (navigate_to) {
    static_cast<void>(browser.SetFolder(*navigate_to));
    navigate_to.reset();
  }

  const auto capture = [&](std::size_t index) {
    if (ImGui::GetCurrentWindow()->Hidden || !ImGui::IsItemVisible())
      return;
    const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
    state.content_toolbar_rects[index] = std::array{low.x, low.y, high.x, high.y};
  };
  ImGui::SetNextItemWidth(std::max(1.0F, ImGui::GetContentRegionAvail().x));
  bool filter_changed = ImGui::InputTextWithHint(
      "##content-search", "Search assets", state.content_query.data(), state.content_query.size());
  capture(0);
  if (state.content_toolbar_rects[0]) {
    const auto &rect = *state.content_toolbar_rects[0];
    state.content_search_position =
        std::array{(rect[0] + rect[2]) * .5F, (rect[1] + rect[3]) * .5F};
  }
  if (detail::IconButton("Filter asset type", detail::EditorIcon::Settings,
                         state.content_type[0] != '\0'))
    ImGui::OpenPopup("Content type filter");
  capture(1);
  const auto filter_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Content type filter")) {
    ImGui::SetNextItemWidth(std::max(1.0F, std::min(ImGui::GetFontSize() * 18.0F,
                                                    ImGui::GetMainViewport()->WorkSize.x - 48.0F)));
    filter_changed |= ImGui::InputTextWithHint("##content-type", "Type", state.content_type.data(),
                                               state.content_type.size());
    capture(5);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                           std::max(1.0F, std::min(ImGui::GetFontSize() * 32.0F,
                                                   ImGui::GetMainViewport()->WorkSize.x - 48.0F)));
    ImGui::TextUnformatted("For example: .scene or .nx2sprite. Clear to show all types.");
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = filter_item;
  if (filter_changed)
    browser.SetFilter(state.content_query.data(), state.content_type.data());
  ContinueViewportToolbar();
  ImGui::BeginDisabled(!commands_allowed || !content.CanUndo());
  if (detail::IconButton("Undo content", detail::EditorIcon::Undo))
    static_cast<void>(content.Undo());
  capture(2);
  if (state.content_toolbar_rects[2]) {
    const auto &rect = *state.content_toolbar_rects[2];
    state.content_undo_position = std::array{(rect[0] + rect[2]) * .5F, (rect[1] + rect[3]) * .5F};
  }
  ImGui::EndDisabled();
  ContinueViewportToolbar();
  if (detail::IconButton("Asset information", detail::EditorIcon::Inspect))
    ImGui::OpenPopup("Content asset information");
  capture(3);
  ContinueViewportToolbar();
  if (detail::IconButton("Content browser help", detail::EditorIcon::Info))
    ImGui::OpenPopup("Content browser help");
  capture(4);
  const auto help_item = GImGui->LastItemData;
  if (ImGui::BeginPopup("Content browser help")) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                           std::max(1.0F, std::min(ImGui::GetFontSize() * 32.0F,
                                                   ImGui::GetMainViewport()->WorkSize.x - 48.0F)));
    ImGui::TextUnformatted("Search names or choose Filter asset type to narrow the browser.");
    ImGui::TextWrapped(
        "Inspect a selected asset with Asset information. Dependencies and Referenced "
        "by reveal their actual files without editing them.");
    ImGui::TextWrapped("Double-click a scene to open it. F2 renames one asset; Delete removes the "
                       "selection in a writable project. Alt+Up opens the parent folder.");
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  GImGui->LastItemData = help_item;
  ContinueViewportToolbar();
  ImGui::BeginDisabled(!import_status);
  if (detail::IconButton("Import details", detail::EditorIcon::Import, content.ReimportBusy()))
    ImGui::OpenPopup("Content import details");
  capture(6);
  ImGui::EndDisabled();
  ContinueViewportToolbar();

  const bool popup_owns_keyboard =
      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  const bool keyboard = selection_commands_allowed && !state.content_rename_target &&
                        ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                        !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
                        !ImGui::GetDragDropPayload() &&
                        !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !popup_owns_keyboard;
  // Register the Alt route before its modifier transition. Parent navigation never escapes
  // the first breadcrumb, and uses the same inspection-only ownership gates as asset selection.
  if (keyboard && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift && !ImGui::GetIO().KeySuper &&
      ImGui::Shortcut(ImGuiMod_Alt | ImGuiKey_UpArrow, ImGuiInputFlags_RouteFocused)) {
    const auto breadcrumbs = browser.Breadcrumbs();
    if (breadcrumbs.size() > 1) {
      const auto parent = breadcrumbs[breadcrumbs.size() - 2].path;
      static_cast<void>(browser.SetFolder(parent));
      ImGui::SetScrollY(0);
    }
  }
  const auto navigation_folder =
      browser.Breadcrumbs().empty() ? std::filesystem::path{} : browser.Breadcrumbs().back().path;
  // A retired row must not strand Tab navigation. Wait for keyboard navigation before
  // reinitializing, so a scope transition cannot move the mouse or scroll before its next click.
  const bool navigation_scope_changed =
      state.content_navigation_generation != browser.ProjectGeneration() ||
      state.content_navigation_root != content.Root() ||
      state.content_navigation_folder != navigation_folder;
  if (navigation_scope_changed)
    state.content_navigation_reinit =
        ImGui::GetCurrentContext()->NavWindow != ImGui::GetCurrentWindow() ||
        !ImGui::GetCurrentContext()->NavIdIsAlive;
  if (state.content_navigation_reinit && keyboard && ImGui::IsKeyPressed(ImGuiKey_Tab, false) &&
      ImGui::GetCurrentContext()->NavWindow == ImGui::GetCurrentWindow()) {
    ImGui::NavInitWindow(ImGui::GetCurrentWindow(), true);
    state.content_navigation_reinit = false;
  }
  if (filter_changed || navigation_scope_changed ||
      state.content_navigation_revision != browser.Revision()) {
    state.content_navigation_cursor.reset();
    state.content_navigation_anchor.reset();
    state.content_navigation_generation = browser.ProjectGeneration();
    state.content_navigation_revision = browser.Revision();
    state.content_navigation_root = content.Root();
    state.content_navigation_folder = navigation_folder;
  }
  std::optional<std::size_t> reveal_row;
  std::optional<runtime::AssetUuid> reveal_asset;
  if (const auto request = std::exchange(state.content_reveal, std::nullopt)) {
    if (selection_commands_allowed && request->generation == browser.ProjectGeneration() &&
        request->revision == browser.Revision() && request->root == content.Root() &&
        request->folder == navigation_folder && browser.Selection().size() == 1 &&
        browser.IsSelected(request->asset)) {
      const auto rows = browser.Visible(0, browser.Items().size());
      const auto found =
          std::ranges::find(rows, request->asset, [](const ContentItem *item) { return item->id; });
      if (found != rows.end()) {
        reveal_row = static_cast<std::size_t>(found - rows.begin());
        reveal_asset = request->asset;
        state.content_navigation_cursor = request->asset;
        state.content_navigation_anchor = request->asset;
      }
    }
  }
  if (keyboard && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeySuper) {
    const auto pressed = [&](ImGuiKey key) {
      constexpr auto flags = ImGuiInputFlags_RouteFocused | ImGuiInputFlags_Repeat;
      // Register both routes before a modifier transition, so the first Shift press is owned.
      const bool plain = ImGui::Shortcut(key, flags);
      const bool extend = ImGui::Shortcut(ImGuiMod_Shift | key, flags);
      return plain || extend;
    };
    const bool first = pressed(ImGuiKey_Home), last = pressed(ImGuiKey_End);
    const bool previous = pressed(ImGuiKey_UpArrow), next = pressed(ImGuiKey_DownArrow);
    if (first || last || previous || next) {
      const auto rows = browser.Visible(0, browser.Items().size());
      if (!rows.empty()) {
        auto cursor = rows.end();
        if (state.content_navigation_cursor && browser.IsSelected(*state.content_navigation_cursor))
          cursor = std::ranges::find(rows, *state.content_navigation_cursor,
                                     [](const ContentItem *item) { return item->id; });
        if (cursor == rows.end())
          cursor = std::ranges::find_if(
              rows, [&](const ContentItem *item) { return browser.IsSelected(item->id); });
        auto index = cursor == rows.end() ? (previous || last ? rows.size() - 1 : 0)
                                          : static_cast<std::size_t>(cursor - rows.begin());
        if (first)
          index = 0;
        else if (last)
          index = rows.size() - 1;
        else if (cursor != rows.end())
          index = previous ? (index == 0 ? 0 : index - 1) : std::min(index + 1, rows.size() - 1);
        const auto target = rows[index]->id;
        if (ImGui::GetIO().KeyShift) {
          auto anchor = state.content_navigation_anchor;
          if (!anchor || !browser.SelectVisibleRange(*anchor, target)) {
            anchor = cursor == rows.end() ? target : (*cursor)->id;
            static_cast<void>(browser.SelectVisibleRange(*anchor, target));
          }
          state.content_navigation_anchor = anchor;
        } else {
          static_cast<void>(browser.Select(target));
          state.content_navigation_anchor = target;
        }
        state.content_navigation_cursor = target;
        reveal_row = index;
        reveal_asset = target;
      }
    }
  }
  if (keyboard && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, ImGuiInputFlags_RouteFocused)) {
    browser.SelectVisible();
    state.content_navigation_cursor.reset();
    state.content_navigation_anchor.reset();
  }
  std::vector<runtime::AssetUuid> delete_assets;
  if (keyboard && commands_allowed && content.Writable() && !ImGui::GetIO().KeyCtrl &&
      !ImGui::GetIO().KeyShift && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().KeySuper &&
      ImGui::IsKeyPressed(ImGuiKey_Delete, false))
    delete_assets = browser.Selection();

  // Drag/drop may replace the model during this loop; retain the immutable projection.
  const auto folder_snapshot = browser.ChildFolderSnapshot();
  const auto &folders = *folder_snapshot;
  const bool folder_activation =
      keyboard && std::ranges::any_of(folders, [&](const Breadcrumb &entry) {
        return ImGui::GetCurrentContext()->NavActivateId ==
               ContentRowId(content_scope, "folder", PathLabel(entry.path));
      });
  const auto selected_assets = browser.Selection();
  const auto *selected_mesh =
      selected_assets.size() == 1 ? browser.Find(selected_assets.front()) : nullptr;
  const auto resolved_mesh =
      selected_mesh && meshes ? meshes->ResolveAsset(selected_mesh->id, browser.ProjectGeneration())
                              : std::optional<MeshAssetSnapshot>{};
  ImGui::BeginDisabled(!scene || !scene_editable || !content.Writable() || !resolved_mesh);
  if (detail::SmallIconButton("Add mesh to Scene", detail::EditorIcon::Mesh)) {
    const bool native_placement =
        state.native_scene_preview && state.native_scene_preview_available;
    const runtime::Transform position{
        native_placement ? std::clamp(state.scene_center_world.x, -100000.0F, 100000.0F)
                         : state.scene_center_world.x,
        native_placement ? state.native_scene_orbit.target_y : 0,
        native_placement ? std::clamp(state.scene_center_world.y, -100000.0F, 100000.0F)
                         : state.scene_center_world.y};
    static_cast<void>(PlaceContentMesh(state, *scene, &content, meshes, selected_mesh->id,
                                       browser.ProjectGeneration(), position, scene_editable));
  }
  const auto add_min = ImGui::GetItemRectMin(), add_max = ImGui::GetItemRectMax();
  state.content_add_mesh_position =
      std::array{(add_min.x + add_max.x) * 0.5F, (add_min.y + add_max.y) * 0.5F};
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("Select one resolved mesh in a writable project. One Scene Undo removes it.");
  ImGui::EndDisabled();
  if (!state.content_scene_error.empty())
    ImGui::TextWrapped("%s", state.content_scene_error.c_str());

  ContinueViewportToolbar();
  const auto *selected_scene =
      selected_assets.size() == 1 ? browser.Find(selected_assets.front()) : nullptr;
  const bool selected_scene_file = selected_scene && selected_scene->type == ".scene" &&
                                   selected_scene->path.extension() == ".scene";
  ImGui::BeginDisabled(!scene_openable || !selected_scene_file);
  if (detail::SmallIconButton("Open scene", detail::EditorIcon::Open))
    BeginContentScene(state, *scene, selected_scene->path);
  const auto open_min = ImGui::GetItemRectMin(), open_max = ImGui::GetItemRectMax();
  state.content_open_scene_position =
      std::array{(open_min.x + open_max.x) * 0.5F, (open_min.y + open_max.y) * 0.5F};
  ImGui::EndDisabled();
  const auto activation = ImGui::GetCurrentContext()->NavActivateId;
  const bool asset_activation =
      activation == 0 ||
      (selected_scene &&
       activation == ContentRowId(content_scope, "asset", selected_scene->id.ToString()));
  if (!popup_owns_keyboard && !folder_activation && asset_activation && scene_openable &&
      selected_scene_file && !ImGui::GetIO().WantTextInput &&
      ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      ImGui::IsKeyPressed(ImGuiKey_Enter, false))
    BeginContentScene(state, *scene, selected_scene->path);

  std::optional<runtime::AssetUuid> reimport_asset;
  bool open_rename = false;
  const auto begin_rename = [&](const ContentItem &item) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    ImGui::ClearActiveID();
    state.content_rename.fill(0);
    const auto filename = PathLabel(item.path.filename());
    auto count = std::min(filename.size(), state.content_rename.size() - 1);
    while (count > 0 && count < filename.size() &&
           (static_cast<unsigned char>(filename[count]) & 0xC0U) == 0x80U)
      --count;
    std::memcpy(state.content_rename.data(), filename.data(), count);
    state.content_rename_target = item.id;
    state.content_rename_generation = browser.ProjectGeneration();
    state.content_rename_root = content.Root();
    state.content_rename_path = item.path;
    state.content_rename_focus = true;
    open_rename = true;
  };
  if (!popup_owns_keyboard && commands_allowed && content.Writable() &&
      !state.content_rename_target && selected_assets.size() == 1 &&
      !ImGui::GetIO().WantTextInput &&
      ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
    if (const auto *item = browser.Find(selected_assets.front()))
      begin_rename(*item);
  }
  state.content_visible_folders = static_cast<std::uint32_t>(folders.size());
  ImGuiListClipper folder_clipper;
  folder_clipper.Begin(
      static_cast<int>(std::min<std::size_t>(
          folders.size(), static_cast<std::size_t>(std::numeric_limits<int>::max()))),
      ImGui::GetTextLineHeightWithSpacing());
  while (folder_clipper.Step()) {
    for (int row = folder_clipper.DisplayStart; row < folder_clipper.DisplayEnd; ++row) {
      const auto &folder = folders[static_cast<std::size_t>(row)];
      ++state.content_rendered_folders;
      ImGui::PushOverrideID(ContentIdentity(content_scope, "folder", PathLabel(folder.path)));
      const bool activated = LiteralContentRow("[Folder] " + folder.label, false);
      const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
      if (ImGui::IsItemVisible())
        state.content_path_positions[0].push_back(
            {folder.path, {(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F}});
      if (ImGui::IsItemFocused()) {
        state.content_focused_folder = folder.path;
        state.content_navigation_reinit = false;
      }
      const bool keyboard_activation =
          keyboard && ImGui::GetCurrentContext()->NavActivateId == ImGui::GetItemID();
      if (activated && (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || keyboard_activation))
        navigate_to = folder.path;
      static_cast<void>(AcceptAssetDrop(content, folder.path));
      ImGui::PopID();
    }
  }
  if (navigate_to && browser.Breadcrumbs().back().path != *navigate_to &&
      browser.SetFolder(*navigate_to)) {
    ImGui::SetScrollY(0);
  }

  const auto visible_count = browser.VisibleCount();
  state.content_visible_items = static_cast<std::uint32_t>(
      std::min<std::size_t>(visible_count, std::numeric_limits<std::uint32_t>::max()));
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(std::min<std::size_t>(
      visible_count, static_cast<std::size_t>(std::numeric_limits<int>::max()))));
  if (reveal_row && *reveal_row < static_cast<std::size_t>(std::numeric_limits<int>::max()))
    clipper.IncludeItemByIndex(static_cast<int>(*reveal_row));
  while (clipper.Step()) {
    const auto visible =
        browser.Visible(static_cast<std::size_t>(clipper.DisplayStart),
                        static_cast<std::size_t>(clipper.DisplayEnd - clipper.DisplayStart));
    for (const auto *item : visible) {
      ImGui::PushOverrideID(ContentIdentity(content_scope, "asset", item->id.ToString()));
      const auto label =
          std::string(ThumbnailLabel(item->thumbnail)) + " " + PathLabel(item->path.filename());
      if (LiteralContentRow(label, browser.IsSelected(item->id))) {
        if (ImGui::GetIO().KeyShift && state.content_navigation_anchor &&
            browser.SelectVisibleRange(*state.content_navigation_anchor, item->id)) {
          // Keep the original anchor when extending or shrinking the visible interval.
        } else if (ImGui::GetIO().KeyCtrl) {
          static_cast<void>(browser.Toggle(item->id));
          state.content_navigation_anchor = item->id;
        } else {
          static_cast<void>(browser.Select(item->id));
          state.content_navigation_anchor = item->id;
        }
        state.content_navigation_cursor = item->id;
        if (scene_openable && item->type == ".scene" && item->path.extension() == ".scene" &&
            ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
          BeginContentScene(state, *scene, item->path);
      }
      if (ImGui::IsItemFocused()) {
        state.content_focused_asset = item->id;
        state.content_navigation_reinit = false;
      }
      const auto asset_min = ImGui::GetItemRectMin(), asset_max = ImGui::GetItemRectMax();
      state.content_asset_positions.push_back(
          {item->id, {(asset_min.x + asset_max.x) * 0.5F, (asset_min.y + asset_max.y) * 0.5F}});
      if (reveal_asset == item->id)
        ImGui::SetScrollHereY(0.5F);
      if (ImGui::BeginDragDropSource()) {
        const AssetDragData payload{browser.ProjectGeneration(), item->id};
        ImGui::SetDragDropPayload(AssetDragPayload::kType.data(), &payload, sizeof(payload),
                                  ImGuiCond_Once);
        ImGui::TextUnformatted(PathLabel(item->path.filename()).c_str());
        ImGui::EndDragDropSource();
      }
      if (ImGui::BeginPopupContextItem()) {
        const auto capture_context = [&](std::size_t control) {
          if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible() &&
              !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) {
            const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
            state.content_context_positions[control] =
                std::array{(lo.x + hi.x) * 0.5F, (lo.y + hi.y) * 0.5F};
          }
        };
        if (ImGui::MenuItem("Open scene", nullptr, false,
                            scene_openable && item->type == ".scene" &&
                                item->path.extension() == ".scene")) {
          BeginContentScene(state, *scene, item->path);
          ImGui::CloseCurrentPopup();
        }
        if (ImGui::MenuItem("Rename", "F2", false,
                            commands_allowed && content.Writable() && !state.content_rename_target))
          begin_rename(*item);
        capture_context(0);
        if (ImGui::MenuItem("Reimport", nullptr, false,
                            commands_allowed && content.Writable() && imports != nullptr &&
                                !content.ReimportBusy()))
          reimport_asset = item->id;
        {
          const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
          state.content_reimport_position = std::array{(lo.x + hi.x) * 0.5F, (lo.y + hi.y) * 0.5F};
        }
        if (ImGui::MenuItem("Delete", "Delete", false, commands_allowed && content.Writable()))
          delete_assets = {item->id};
        capture_context(1);
#if defined(NEXORA_HAS_2D)
        if (item->twod && (item->twod->Atlas() || item->twod->Clip())) {
          const bool atlas = bool(item->twod->Atlas());
          if (ImGui::MenuItem(atlas ? "Edit Atlas slices..." : "Edit Clip...", nullptr, false,
                              state.sprite_creator_allowed))
            state.asset_editor_open = item->id;
          const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
          if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible())
            (atlas ? state.atlas_editor_menu : state.clip_editor_menu) =
                std::array{(lo.x + hi.x) * .5F, (lo.y + hi.y) * .5F};
        }
        if (item->twod && item->twod->Atlas()) {
          if (ImGui::MenuItem("Create Sprite source...", nullptr, false,
                              state.sprite_creator_allowed))
            state.sprite_creator_open = item->id;
          const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
          if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible())
            state.sprite_creator_menu = std::array{(lo.x + hi.x) * .5F, (lo.y + hi.y) * .5F};
        }
        if (item->twod && item->twod->SpriteSource()) {
          if (ImGui::MenuItem("Edit Sprite source...", nullptr, false,
                              state.sprite_creator_allowed))
            state.sprite_editor_open = item->id;
          const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
          if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible())
            state.sprite_editor_menu = std::array{(lo.x + hi.x) * .5F, (lo.y + hi.y) * .5F};
        }
#endif
        ImGui::EndPopup();
      }
      ImGui::PopID();
    }
  }

  if (reimport_asset && imports != nullptr)
    static_cast<void>(content.BeginReimport(*imports, *reimport_asset));
  if (!delete_assets.empty() && !state.content_rename_target) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    static_cast<void>(content.Delete(delete_assets));
  }
  if (open_rename)
    ImGui::OpenPopup("Rename asset###editor.content.rename");
  if (ImGui::BeginPopupModal("Rename asset###editor.content.rename", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    const auto *item =
        state.content_rename_target ? browser.Find(*state.content_rename_target) : nullptr;
    const bool valid = commands_allowed && content.Writable() && item &&
                       state.content_rename_generation == browser.ProjectGeneration() &&
                       state.content_rename_root == content.Root() &&
                       state.content_rename_path == item->path;
    const auto capture_rename_control = [&](std::size_t control) {
      if (valid && !ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible() &&
          !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) {
        const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
        state.content_rename_positions[control] =
            std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
      }
    };
    if (std::exchange(state.content_rename_focus, false))
      ImGui::SetKeyboardFocusHere();
    const bool submit =
        ImGui::InputText("Filename", state.content_rename.data(), state.content_rename.size(),
                         ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    capture_rename_control(0);
    const bool apply = detail::IconButton("Apply", detail::EditorIcon::Apply);
    capture_rename_control(1);
    if (valid && (apply || submit)) {
      if (content.Rename(*state.content_rename_target, state.content_rename.data())) {
        state.content_rename_target.reset();
        ImGui::ClearActiveID();
        ImGui::CloseCurrentPopup();
      } else {
        state.content_rename_focus = true;
      }
    }
    ImGui::SameLine();
    const bool cancel = detail::IconButton("Cancel", detail::EditorIcon::Cancel);
    capture_rename_control(2);
    if (!valid || cancel || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      state.content_rename_target.reset();
      ImGui::ClearActiveID();
      ImGui::CloseCurrentPopup();
    }
    if (valid && !content.LastError().empty())
      ImGui::TextWrapped("%s", std::string(content.LastError()).c_str());
    ImGui::EndPopup();
  }

  std::optional<runtime::AssetUuid> dependency_reveal;
  const auto selection = browser.Selection();
  state.content_selection = static_cast<std::uint32_t>(selection.size());
  if (selection.size() == 1) {
    if (const auto *item = browser.Find(selection.front())) {
      state.content_forward_dependencies =
          static_cast<std::uint32_t>(content.Dependencies().Forward(item->id).size());
      state.content_reverse_dependencies =
          static_cast<std::uint32_t>(content.Dependencies().Reverse(item->id).size());
      if (!item->import_diagnostic.empty()) {
        ImGui::TextUnformatted("Import failure:");
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextUnformatted(item->import_diagnostic.data(),
                               item->import_diagnostic.data() + item->import_diagnostic.size());
        ImGui::PopTextWrapPos();
        state.content_asset_diagnostic = item->import_diagnostic;
      }
    }
  }
  ImGui::SetNextWindowSizeConstraints(
      {0, 0}, {std::max(1.0F, ImGui::GetMainViewport()->WorkSize.x - 32.0F),
               std::max(1.0F, ImGui::GetMainViewport()->WorkSize.y - 32.0F)});
  if (ImGui::BeginPopup("Content asset information")) {
    ImGui::PushOverrideID(content_scope);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                           std::max(1.0F, std::min(ImGui::GetFontSize() * 40.0F,
                                                   ImGui::GetMainViewport()->WorkSize.x - 64.0F)));
    ImGui::SeparatorText("Asset details");
    if (selection.size() == 1) {
      if (const auto *item = browser.Find(selection.front())) {
        ImGui::Text("Path: %s", PathLabel(item->path).c_str());
        ImGui::Text("UUID: %s", item->id.ToString().c_str());
        ImGui::Text("Type: %s", item->type.c_str());
        ImGui::Text("Artifact: %s", item->artifact_hash.c_str());
        const auto forward = content.Dependencies().Forward(item->id);
        const auto reverse = content.Dependencies().Reverse(item->id);
        const auto references = [&](const char *label, const auto &ids, std::size_t direction) {
          const bool open = ImGui::TreeNode(label);
          const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
          if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible())
            state.content_dependency_headers[direction] =
                std::array{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
          if (!open)
            return;
          if (ids.empty())
            ImGui::TextUnformatted("None");
          for (const auto dependency : ids) {
            const auto *target = browser.Find(dependency);
            const auto uuid = dependency.ToString();
            ImGui::PushID(uuid.c_str());
            ImGui::BeginDisabled(!target || !selection_commands_allowed ||
                                 state.content_rename_target);
            if (detail::SmallIconButton("Reveal", detail::EditorIcon::Browse))
              dependency_reveal = dependency;
            const auto button_min = ImGui::GetItemRectMin(), button_max = ImGui::GetItemRectMax();
            if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible())
              state.content_dependency_controls[direction].push_back(
                  {dependency,
                   {(button_min.x + button_max.x) * 0.5F, (button_min.y + button_max.y) * 0.5F},
                   ImGui::GetItemID(),
                   ImGui::GetCurrentWindow()->ID});
            ImGui::EndDisabled();
            ImGui::SameLine();
            const auto text = target ? PathLabel(target->path) : "Unavailable: " + uuid;
            ImGui::TextUnformatted(text.data(), text.data() + text.size());
            ImGui::PopID();
          }
          ImGui::TreePop();
        };
        references("Dependencies", forward, 0);
        references("Referenced by", reverse, 1);
      }
    } else {
      ImGui::Text("%zu assets selected", selection.size());
    }
    ImGui::PopTextWrapPos();
    ImGui::PopID();
    if (dependency_reveal)
      ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  // Consume the current-frame UUID only after all borrowed details/rows have been rendered.
  if (dependency_reveal && selection_commands_allowed && !state.content_rename_target &&
      browser.RevealAsset(*dependency_reveal)) {
    state.content_query.fill(0);
    state.content_type.fill(0);
    state.content_navigation_cursor.reset();
    state.content_navigation_anchor.reset();
    state.content_reveal = typename StateT::ContentReveal{
        *dependency_reveal, browser.ProjectGeneration(), browser.Revision(), content.Root(),
        browser.Breadcrumbs().back().path};
    ImGui::SetScrollY(0);
  }
  const auto dependency_cycle = content.Dependencies().FindCycle();
  state.content_dependency_cycle = static_cast<std::uint32_t>(
      std::min<std::size_t>(dependency_cycle.size(), std::numeric_limits<std::uint32_t>::max()));
  if (!dependency_cycle.empty()) {
    ImGui::SeparatorText("Dependency cycle");
    ImGui::TextColored(detail::ErrorColor(), "Cyclic dependencies block artifact publication.");
    for (const auto asset : dependency_cycle) {
      const auto *item = browser.Find(asset);
      const auto asset_label = item != nullptr ? PathLabel(item->path) : asset.ToString();
      ImGui::BulletText("%s", asset_label.c_str());
    }
  }
  const auto conflicts = content.Conflicts().Conflicts();
  const auto active_conflict = std::ranges::find_if(conflicts, ActionableConflict);
  if (active_conflict != conflicts.end()) {
    const auto conflict = *active_conflict;
    state.content_conflict_visible = true;
    state.content_conflict_compare_visible = conflict.choice == DirtyConflictChoice::Compare;
    state.content_conflict_choice = conflict.choice;
    ImGui::OpenPopup("External asset change###editor.content.dirty-conflict");

    std::optional<DirtyConflictChoice> requested_choice;
    if (state.content_conflict_choice_request) {
      const auto request = std::exchange(state.content_conflict_choice_request, std::nullopt);
      if (request->first == conflict.asset && request->second != DirtyConflictChoice::Pending)
        requested_choice = request->second;
    }

    if (ImGui::BeginPopupModal("External asset change###editor.content.dirty-conflict", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
      const auto *item = browser.Find(conflict.asset);
      const auto asset_label = item != nullptr ? PathLabel(item->path) : conflict.asset.ToString();
      ImGui::TextUnformatted("This asset changed on disk while the Editor has unsaved changes.");
      ImGui::TextUnformatted("Automatic reload is blocked until you choose how to continue.");
      ImGui::Separator();
      ImGui::Text("Asset: %s", asset_label.c_str());

      if (conflict.choice == DirtyConflictChoice::Compare ||
          requested_choice == DirtyConflictChoice::Compare) {
        state.content_conflict_compare_visible = true;
        if (ImGui::BeginTable("##dirty-conflict-compare", 2,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
          ImGui::TableSetupColumn("Editor version");
          ImGui::TableSetupColumn("Disk version");
          ImGui::TableHeadersRow();
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::TextWrapped("%s", conflict.editor_hash.c_str());
          ImGui::TableSetColumnIndex(1);
          ImGui::TextWrapped("%s", conflict.disk_hash.c_str());
          ImGui::EndTable();
        }
      } else {
        ImGui::TextDisabled("Choose Compare to inspect the editor and disk hashes first.");
      }

      if (detail::IconButton("Reload from disk", detail::EditorIcon::Reload))
        requested_choice = DirtyConflictChoice::Reload;
      ImGui::SameLine();
      if (detail::IconButton("Keep editor version", detail::EditorIcon::Confirm))
        requested_choice = DirtyConflictChoice::Keep;
      ImGui::SameLine();
      if (detail::IconButton("Compare", detail::EditorIcon::Compare))
        requested_choice = DirtyConflictChoice::Compare;

      if (requested_choice && content.Conflicts().Resolve(conflict.asset, *requested_choice)) {
        state.content_conflict_choice = *requested_choice;
        state.content_conflict_compare_visible = *requested_choice == DirtyConflictChoice::Compare;
        if (*requested_choice != DirtyConflictChoice::Compare) {
          state.content_conflict_visible = false;
          if (state.content_conflicts != 0)
            --state.content_conflicts;
          ImGui::CloseCurrentPopup();
        }
      }
      ImGui::EndPopup();
    }
  } else {
    state.content_conflict_choice_request.reset();
  }
  if (const auto &status = import_status) {
    const auto draw_progress = [&] {
      if (!status->progress.empty()) {
        const auto &progress = status->progress.back();
        const float fraction = progress.total == 0 ? 0.0F
                                                   : static_cast<float>(progress.completed) /
                                                         static_cast<float>(progress.total);
        ImGui::ProgressBar(std::clamp(fraction, 0.0F, 1.0F));
      }
    };
    if (content.ReimportBusy()) {
      ImGui::SeparatorText("Importing assets");
      draw_progress();
      if (detail::IconButton("Cancel import", detail::EditorIcon::Cancel))
        static_cast<void>(content.CancelReimport());
    }
    for (const auto &diagnostic : status->diagnostics)
      if (diagnostic.severity != ImportDiagnosticSeverity::Info)
        ImGui::TextWrapped("[%s] %s", diagnostic.code.c_str(), diagnostic.message.c_str());
    if (status->state == ImportOperationState::Failed ||
        status->state == ImportOperationState::Stale)
      ImGui::TextWrapped(
          "Asset import did not publish. Open Import details or reimport to try again.");
    if (ImGui::BeginPopup("Content import details")) {
      ImGui::Text("Operation: %llu", static_cast<unsigned long long>(status->operation));
      draw_progress();
      ImGui::PushTextWrapPos(
          ImGui::GetCursorPosX() +
          std::max(1.0F, std::min(ImGui::GetFontSize() * 32.0F,
                                  ImGui::GetMainViewport()->WorkSize.x - 48.0F)));
      for (const auto &diagnostic : status->diagnostics)
        ImGui::TextWrapped("[%s] %s", diagnostic.code.c_str(), diagnostic.message.c_str());
      if (status->dropped_progress != 0 || status->dropped_diagnostics != 0)
        ImGui::TextWrapped("Bounded history dropped %zu progress and %zu diagnostic events.",
                           status->dropped_progress, status->dropped_diagnostics);
      ImGui::PopTextWrapPos();
      ImGui::EndPopup();
    }
  }
  if (!content.LastError().empty())
    ImGui::TextWrapped("Content error: %.*s", static_cast<int>(content.LastError().size()),
                       content.LastError().data());
#if defined(NEXORA_HAS_2D)
  if (!state.asset_editor_status.empty())
    ImGui::TextWrapped("%s", state.asset_editor_status.c_str());
  if (!state.sprite_creator_status.empty())
    ImGui::TextWrapped("%s", state.sprite_creator_status.c_str());
#endif
  ImGui::End();
}

ImGuiKey ToImGuiKey(Nexora::Window::Key key) {
  using Key = Nexora::Window::Key;
  if (key >= Key::Digit0 && key <= Key::Digit9)
    return static_cast<ImGuiKey>(ImGuiKey_0 + static_cast<int>(key) -
                                 static_cast<int>(Key::Digit0));
  if (key >= Key::A && key <= Key::Z)
    return static_cast<ImGuiKey>(ImGuiKey_A + static_cast<int>(key) - static_cast<int>(Key::A));
  if (key >= Key::F1 && key <= Key::F12)
    return static_cast<ImGuiKey>(ImGuiKey_F1 + static_cast<int>(key) - static_cast<int>(Key::F1));
  if (key >= Key::Keypad0 && key <= Key::Keypad9)
    return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + static_cast<int>(key) -
                                 static_cast<int>(Key::Keypad0));
#define NEXORA_KEY(native, imgui)                                                                  \
  case Key::native:                                                                                \
    return ImGuiKey_##imgui
  switch (key) {
    NEXORA_KEY(Tab, Tab);
    NEXORA_KEY(LeftArrow, LeftArrow);
    NEXORA_KEY(RightArrow, RightArrow);
    NEXORA_KEY(UpArrow, UpArrow);
    NEXORA_KEY(DownArrow, DownArrow);
    NEXORA_KEY(PageUp, PageUp);
    NEXORA_KEY(PageDown, PageDown);
    NEXORA_KEY(Home, Home);
    NEXORA_KEY(End, End);
    NEXORA_KEY(Insert, Insert);
    NEXORA_KEY(Delete, Delete);
    NEXORA_KEY(Backspace, Backspace);
    NEXORA_KEY(Space, Space);
    NEXORA_KEY(Enter, Enter);
    NEXORA_KEY(Escape, Escape);
    NEXORA_KEY(Apostrophe, Apostrophe);
    NEXORA_KEY(Comma, Comma);
    NEXORA_KEY(Minus, Minus);
    NEXORA_KEY(Period, Period);
    NEXORA_KEY(Slash, Slash);
    NEXORA_KEY(Semicolon, Semicolon);
    NEXORA_KEY(Equal, Equal);
    NEXORA_KEY(LeftBracket, LeftBracket);
    NEXORA_KEY(Backslash, Backslash);
    NEXORA_KEY(RightBracket, RightBracket);
    NEXORA_KEY(GraveAccent, GraveAccent);
    NEXORA_KEY(CapsLock, CapsLock);
    NEXORA_KEY(ScrollLock, ScrollLock);
    NEXORA_KEY(NumLock, NumLock);
    NEXORA_KEY(PrintScreen, PrintScreen);
    NEXORA_KEY(Pause, Pause);
    NEXORA_KEY(KeypadDecimal, KeypadDecimal);
    NEXORA_KEY(KeypadDivide, KeypadDivide);
    NEXORA_KEY(KeypadMultiply, KeypadMultiply);
    NEXORA_KEY(KeypadSubtract, KeypadSubtract);
    NEXORA_KEY(KeypadAdd, KeypadAdd);
    NEXORA_KEY(KeypadEnter, KeypadEnter);
    NEXORA_KEY(KeypadEqual, KeypadEqual);
    NEXORA_KEY(LeftShift, LeftShift);
    NEXORA_KEY(LeftControl, LeftCtrl);
    NEXORA_KEY(LeftAlt, LeftAlt);
    NEXORA_KEY(LeftSuper, LeftSuper);
    NEXORA_KEY(RightShift, RightShift);
    NEXORA_KEY(RightControl, RightCtrl);
    NEXORA_KEY(RightAlt, RightAlt);
    NEXORA_KEY(RightSuper, RightSuper);
    NEXORA_KEY(Menu, Menu);
  default:
    return ImGuiKey_None;
  }
#undef NEXORA_KEY
}
// Arbitrary callbacks have no backend-neutral encoder contract. Reject the complete packet
// before allocating/uploading or recording anything; inspect callback-only draw lists as well.
bool HasUnsupportedDrawCallbacks(const ImDrawData &draw, bool sampleBounds = false) {
  for (const auto *list : draw.CmdLists)
    for (const auto &command : list->CmdBuffer)
      if (command.UserCallback != nullptr &&
          command.UserCallback != ImDrawCallback_ResetRenderState &&
          !(sampleBounds &&
            (detail::ReadSpriteSampleBounds(command) || detail::ReadSpriteMask(command))))
        return true;
  return false;
}
} // namespace

EditorImGuiHost::EditorImGuiHost() : state_(std::make_unique<State>()) {
  state_->context = ImGui::CreateContext();
  Activate(state_->context);
  auto &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
  // Keep the supported prebuilt-atlas path: the engine owns bounded DPI rebuilds and
  // completion-based texture retirement, so do not advertise RendererHasTextures.
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  io.IniFilename = nullptr;
  io.BackendPlatformUserData = state_.get();
  io.UserData = &state_->theme_output;
  ImGui::GetPlatformIO().Platform_SetImeDataFn = &State::SetImeData;
  constexpr std::string_view default_project_name = "New Project";
  std::ranges::copy(default_project_name, state_->selector_name.begin());
  detail::ApplyTheme(state_->color_theme);
}

EditorImGuiHost::~EditorImGuiHost() = default;
EditorImGuiHost::EditorImGuiHost(EditorImGuiHost &&) noexcept = default;
EditorImGuiHost &EditorImGuiHost::operator=(EditorImGuiHost &&) noexcept = default;

void EditorImGuiHost::SetUiOutputSrgb(bool target_encodes_srgb) {
  if (state_->theme_output.targetEncodesSrgb == target_encodes_srgb)
    return;
  Activate(state_->context);
  state_->theme_output.targetEncodesSrgb = target_encodes_srgb;
  detail::ApplyTheme(state_->color_theme);
}

void EditorImGuiHost::SetColorTheme(EditorColorTheme theme, std::string status) {
  if (theme != EditorColorTheme::Dark && theme != EditorColorTheme::Light)
    return;
  Activate(state_->context);
  state_->color_theme = theme;
  state_->color_theme_status = std::move(status);
  detail::ApplyTheme(theme);
}

EditorColorTheme EditorImGuiHost::GetColorTheme() const noexcept { return state_->color_theme; }

std::optional<EditorColorTheme> EditorImGuiHost::TakeColorThemeRequest() {
  return std::exchange(state_->color_theme_request, std::nullopt);
}

void EditorImGuiHost::SetDisplay(float width, float height, float dpi_scale) {
  Activate(state_->context);
  ImGui::GetIO().DisplaySize = {std::isfinite(width) ? std::max(width, 1.0F) : 1.0F,
                                std::isfinite(height) ? std::max(height, 1.0F) : 1.0F};
  dpi_scale = std::isfinite(dpi_scale) ? std::max(dpi_scale, 0.25F) : 1.0F;
  if (dpi_scale != state_->dpi_scale)
    CancelSceneGestures(*state_);
  if (state_->native_pointer && dpi_scale != state_->dpi_scale)
    ImGui::GetIO().AddMousePosEvent(static_cast<float>((*state_->native_pointer)[0]) / dpi_scale,
                                    static_cast<float>((*state_->native_pointer)[1]) / dpi_scale);
  ImGui::GetIO().DisplayFramebufferScale = {dpi_scale, dpi_scale};
  const float bucket = DpiBucket(dpi_scale);
  if (bucket != state_->dpi_bucket) {
    Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("display-fonts-begin");
    state_->dpi_bucket = bucket;
    auto &fonts = *ImGui::GetIO().Fonts;
    fonts.Clear();
    fonts.TexMinWidth = 4096;
    ImFontConfig config;
    config.SizePixels = 13.0F * bucket;
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    fonts.AddFontDefaultBitmap(&config);
    if (!state_->font_plan) {
      Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("profile-begin");
      const auto *simplified = fonts.GetGlyphRangesChineseSimplifiedCommon();
      std::size_t length = 0;
      while (simplified[length] != 0)
        ++length;
      state_->font_profile = Nexora::EditorImGuiDetail::BuildFontProfile(
          std::span<const std::uint32_t>{simplified, length});
      Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("profile-end");
      // Planning subtracts the built-in atlas's actual configured glyphs, never an assumed
      // Latin range. Keep the complete profile for truthful final-atlas missing diagnostics.
      state_->font_plan = state_->font_sources
                              ? Nexora::EditorImGuiDetail::PrepareFontPlan(state_->font_profile,
                                                                           *state_->font_sources)
                              : Nexora::EditorImGuiDetail::InstalledFontPlan(state_->font_profile);
      Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("plan-end");
    }
    const auto started = std::chrono::steady_clock::now();
    state_->font_atlas_fallback = state_->font_plan->faces.empty();
    for (const auto &face : state_->font_plan->faces) {
      ImFontConfig merged;
      merged.FontDataOwnedByAtlas = false;
      merged.MergeMode = true;
      merged.FontNo = face.index;
      merged.SizePixels = 13.0F * bucket;
      merged.OversampleH = merged.OversampleV = 1;
      merged.PixelSnapH = true;
      if (!fonts.AddFontFromMemoryTTF(const_cast<std::byte *>(face.bytes->data()),
                                      static_cast<int>(face.bytes->size()), merged.SizePixels,
                                      &merged, face.ranges.data())) {
        state_->font_atlas_fallback = true;
        break;
      }
    }
    Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("atlas-build-begin");
    const bool built = !state_->font_atlas_fallback && fonts.Build();
    Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("atlas-build-end");
    if (!built || fonts.TexData->Width <= 0 || fonts.TexData->Height <= 0 ||
        fonts.TexData->Width > 4096 || fonts.TexData->Height > 4096 ||
        std::uint64_t(fonts.TexData->Width) * fonts.TexData->Height * 4 >
            Nexora::EditorImGuiDetail::FontAtlasMaximumBytes) {
      // Admission and post-build checks are separate. Never send an oversized atlas to RenderUi.
      // Clear the borrowed configs before replacing them with the bounded Latin-only fallback.
      fonts.Clear();
      fonts.TexMinWidth = 512;
      fonts.AddFontDefaultBitmap(&config);
      Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("fallback-atlas-begin");
      if (!fonts.Build())
        throw std::runtime_error("Default Editor font atlas could not be built");
      Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("fallback-atlas-end");
      state_->font_atlas_fallback = true;
    }
    state_->missing_font_scalars.clear();
    for (const auto scalar : state_->font_profile)
      if (!fonts.Fonts[0]->GetFontBaked(config.SizePixels)->FindGlyphNoFallback(scalar))
        state_->missing_font_scalars.push_back(scalar);
    state_->font_build_microseconds =
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                       std::chrono::steady_clock::now() - started)
                                       .count());
    if (Nexora::EditorImGuiDetail::FontDiagnosticsEnabled())
      std::fprintf(
          stderr,
          "editor font coverage: profile=%zu missing=%zu fallback=%d sources=%zu "
          "source_bytes=%zu atlas=%dx%d sample_1f600=%d sample_1f642=%d "
          "probe_us=%llu build_us=%llu\n",
          state_->font_profile.size(), state_->missing_font_scalars.size(),
          state_->font_atlas_fallback, state_->font_plan->faces.size(), state_->font_plan->bytes,
          fonts.TexData->Width, fonts.TexData->Height,
          fonts.Fonts[0]->GetFontBaked(config.SizePixels)->FindGlyphNoFallback(0x1F600) != nullptr,
          fonts.Fonts[0]->GetFontBaked(config.SizePixels)->FindGlyphNoFallback(0x1F642) != nullptr,
          static_cast<unsigned long long>(state_->font_plan->probe_microseconds),
          static_cast<unsigned long long>(state_->font_build_microseconds));
    fonts.SetTexID(static_cast<ImTextureID>(TextureId(0, 1)));
    ImGui::GetStyle().FontScaleMain = 1.0F / bucket;
    ++state_->font_generation;
    Nexora::EditorImGuiDetail::FontDiagnosticCheckpoint("display-fonts-end");
  }
  state_->dpi_scale = dpi_scale;
  detail::ApplyTheme(state_->color_theme);
}

void EditorImGuiHost::ProcessEvents(std::span<const Nexora::Window::WindowEvent> events) {
  Activate(state_->context);
  auto &io = ImGui::GetIO();
  for (const auto &event : events) {
    switch (event.type) {
    case Nexora::Window::WindowEventType::Pointer:
      state_->native_pointer = std::array{event.value0, event.value1};
      io.AddMousePosEvent(static_cast<float>(event.value0) / state_->dpi_scale,
                          static_cast<float>(event.value1) / state_->dpi_scale);
      break;
    case Nexora::Window::WindowEventType::Wheel:
      // Window uses right-positive horizontal deltas; ImGui uses left-positive deltas.
      io.AddMouseWheelEvent(-static_cast<float>(event.value0) / 120.0F,
                            static_cast<float>(event.value1) / 120.0F);
      break;
    case Nexora::Window::WindowEventType::PointerButton:
      if (event.value0 >= 0 && event.value0 < ImGuiMouseButton_COUNT)
        io.AddMouseButtonEvent(event.value0, event.value1 != 0);
      break;
    case Nexora::Window::WindowEventType::Key: {
      const auto physical_key = static_cast<Nexora::Window::Key>(event.value0);
      if (state_->game_input_focused) {
        if (physical_key == Nexora::Window::Key::Escape) {
          state_->game_input_focused = false;
          break;
        }
        if (physical_key != Nexora::Window::Key::F5 && physical_key != Nexora::Window::Key::F6 &&
            physical_key != Nexora::Window::Key::F10 &&
            physical_key != Nexora::Window::Key::LeftControl &&
            physical_key != Nexora::Window::Key::RightControl &&
            physical_key != Nexora::Window::Key::LeftShift &&
            physical_key != Nexora::Window::Key::RightShift &&
            physical_key != Nexora::Window::Key::LeftAlt &&
            physical_key != Nexora::Window::Key::RightAlt &&
            physical_key != Nexora::Window::Key::LeftSuper &&
            physical_key != Nexora::Window::Key::RightSuper &&
            !(physical_key == Nexora::Window::Key::P &&
              ((static_cast<unsigned>(event.modifiers) &
                (static_cast<unsigned>(Nexora::Window::KeyModifiers::Control) |
                 static_cast<unsigned>(Nexora::Window::KeyModifiers::Super))) != 0 ||
               ImGui::IsKeyDown(ImGuiKey_P))))
          break;
      }
      const auto modifiers = static_cast<unsigned>(event.modifiers);
      io.AddKeyEvent(ImGuiMod_Ctrl, (modifiers & static_cast<unsigned>(
                                                     Nexora::Window::KeyModifiers::Control)) != 0);
      io.AddKeyEvent(ImGuiMod_Shift,
                     (modifiers & static_cast<unsigned>(Nexora::Window::KeyModifiers::Shift)) != 0);
      io.AddKeyEvent(ImGuiMod_Alt,
                     (modifiers & static_cast<unsigned>(Nexora::Window::KeyModifiers::Alt)) != 0);
      io.AddKeyEvent(ImGuiMod_Super,
                     (modifiers & static_cast<unsigned>(Nexora::Window::KeyModifiers::Super)) != 0);
      const auto key = ToImGuiKey(static_cast<Nexora::Window::Key>(event.value0));
      if (key != ImGuiKey_None)
        io.AddKeyEvent(key, event.value1 != 0);
      break;
    }
    case Nexora::Window::WindowEventType::Text:
      if (state_->game_input_focused)
        break;
      if (event.value0 > 0 && event.value0 <= 0x10ffff &&
          !(event.value0 >= 0xd800 && event.value0 <= 0xdfff))
        io.AddInputCharacter(static_cast<unsigned int>(event.value0));
      break;
    case Nexora::Window::WindowEventType::FocusChanged:
      state_->app_focused = event.value0 != 0;
      // Dear ImGui releases held inputs on focus loss. Cancel before that synthetic release
      // can be interpreted as a completed authoring gesture.
      if (!state_->app_focused) {
#if defined(NEXORA_HAS_2D)
        state_->sprite_creator_request.reset();
        state_->sprite_editor_request.reset();
        state_->asset_editor_request.reset();
        state_->asset_editor_open.reset();
        state_->sprite_creator_open.reset();
        state_->sprite_editor_open.reset();
        if (state_->sprite_creator)
          state_->sprite_creator->submitted = 0;
        if (state_->asset_editor)
          state_->asset_editor->submitted = 0;
#endif
        state_->prefab_override_request.reset();
        state_->prefab_override_consent.reset();
        state_->prefab_override_confirm = state_->prefab_override_popup = false;
        state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
        state_->prefab_rebase_consent.reset();
        state_->prefab_rebase_request.reset();
        state_->game_input_binding_open = false;
        state_->game_input_binding_pending = false;
        if (state_->game_input_save_requested)
          state_->game_input_binding_status.clear();
        state_->game_input_save_requested.reset();
        state_->mesh_memory_export_request.reset();
        state_->mesh_memory_import_request.reset();
        state_->mesh_capture_allowed = state_->mesh_export_allowed = false;
        state_->native_pointer.reset();
        state_->game_input_focused = false;
        CancelSceneGestures(*state_);
        CancelInspectorDrafts(*state_);
        state_->hierarchy_rename_target.reset();
        state_->hierarchy_context_keys.clear();
        state_->hierarchy_rename_focus_pending = false;
        state_->content_rename_target.reset();
        state_->content_rename_focus = false;
        state_->content_rename_positions = {};
      }
      io.AddFocusEvent(event.value0 != 0);
      break;
    case Nexora::Window::WindowEventType::DpiChanged:
      SetDisplay(io.DisplaySize.x, io.DisplaySize.y, event.scale);
      break;
    default:
      break;
    }
  }
}

void EditorImGuiHost::BeginFrame(float delta_seconds) {
  Activate(state_->context);
  state_->scene_tool_shortcuts_allowed = false;
  state_->scene_file_positions = {};
  state_->hierarchy_create_positions = {};
  state_->hierarchy_context_positions = {};
  state_->scene_canvas_viewport.reset();
  state_->scene_frame_position.reset();
  state_->scene_frame_all_position.reset();
  state_->scene_select_all_position.reset();
  state_->native_scene_select_all_request.reset();
  state_->native_scene_tool_positions = {};
  state_->scene_toolbar_positions = {};
  state_->scene_frame_token.reset();
  state_->native_scene_frame_all_request.reset();
  state_->native_scene_frame_all_apply.reset();
  state_->close_positions = {};
  state_->inspector_transform_field_rects = {};
  state_->inspector_reset_positions = {};
  state_->inspector_clipboard_positions = {};
  state_->native_game_viewport.reset();
  state_->game_two_d_viewport.reset();
  state_->game_two_d_draw_list = nullptr;
  state_->game_native_draw_list = nullptr;
  state_->game_native_composed = false;
  state_->game_scene_image.reset();
  state_->authoring_scene_image.reset();
  state_->authoring_scene_draw_list = nullptr;
  state_->game_two_d_frame_open = true;
  state_->game_two_d_drawn = false;
  state_->game_view_combo.reset();
  state_->game_view_options = {};
  state_->overlapping_native_views = false;
  state_->native_scene_pick.reset();
  state_->native_scene_drag.reset();
  state_->native_scene_drag_preview.reset();
  ImGui::GetIO().DeltaTime =
      std::isfinite(delta_seconds) ? std::max(delta_seconds, 0.0001F) : 0.0001F;
  detail::BeginModifierSafeFrame();
}

void EditorImGuiHost::DrawProjectSelector(const RecentProjectStore *recent_projects,
                                          ProjectAccess default_access) {
  Activate(state_->context);
  state_->selector_visible = true;
  state_->selector_upgrade_positions = {};
  state_->selector_error_visible = false;
  state_->selector_recent_projects =
      recent_projects == nullptr
          ? 0
          : static_cast<std::uint32_t>(std::min<std::size_t>(
                recent_projects->Entries().size(), std::numeric_limits<std::uint32_t>::max()));
  if (!state_->selector_initialized) {
    state_->selector_read_only = default_access == ProjectAccess::ReadOnly;
    state_->selector_initialized = true;
  }

  const auto *viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  constexpr auto flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
  if (!ImGui::Begin("Project Browser###nexora.project-selector", nullptr, flags)) {
    ImGui::End();
    return;
  }

  ImGui::TextUnformatted("Nexora Editor");
  ImGui::SeparatorText("Create or open a project");
  ImGui::BeginDisabled(state_->selector_busy);
  if (state_->selector_location_picker) {
    DrawPickedProjectControls(*state_);
  } else {
    ImGui::SetNextItemWidth(std::clamp(viewport->WorkSize.x - 32.0F, 1.0F, 720.0F));
    const bool focus_root = state_->selector_focus_root && state_->app_focused;
    if (focus_root)
      ImGui::SetWindowFocus();
    if (ImGui::InputText("Project root", state_->selector_root.data(),
                         state_->selector_root.size())) {
      state_->selector_upgrade.reset();
      state_->selector_request.reset();
    }
    if (focus_root) {
      ImGui::FocusItem();
      ImGui::ActivateItemByID(ImGui::GetItemID());
      state_->selector_focus_root = false;
    }
    state_->selector_root_active = ImGui::IsItemActive();
    state_->selector_upgrade_positions[0] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
    ImGui::SetNextItemWidth(std::clamp(viewport->WorkSize.x - 32.0F, 1.0F, 420.0F));
    ImGui::InputText("Project name", state_->selector_name.data(), state_->selector_name.size());
    state_->selector_upgrade_positions[3] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
    ImGui::Checkbox("Open read-only", &state_->selector_read_only);
    state_->selector_upgrade_positions[2] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};

    const auto typed_root = PathFromLabel(state_->selector_root.data());
    if (state_->selector_upgrade &&
        (!typed_root || *typed_root != state_->selector_upgrade->requested_root))
      state_->selector_upgrade.reset();
    // BeginDisabled does not suppress key chords, so gate the shortcuts on the same conditions that
    // disable their buttons: no new request while an import runs, and no Create when read-only.
    const bool open_requested =
        detail::IconButton("Open project (Ctrl+O)", detail::EditorIcon::Open) ||
        (!state_->selector_busy && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O));
    if (open_requested) {
      if (typed_root)
        QueueProjectSelection(*state_, ProjectSelectorAction::Open, *typed_root, {},
                              state_->selector_read_only ? ProjectAccess::ReadOnly
                                                         : ProjectAccess::ReadWrite);
      else
        state_->selector_error = "Project root must be non-empty valid UTF-8.";
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(state_->selector_read_only);
    const bool create_requested =
        detail::IconButton("Create project (Ctrl+N)", detail::EditorIcon::Add) ||
        (!state_->selector_busy && !state_->selector_read_only &&
         ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N));
    if (create_requested) {
      if (typed_root)
        QueueProjectSelection(*state_, ProjectSelectorAction::Create, *typed_root,
                              state_->selector_name.data(), ProjectAccess::ReadWrite);
      else
        state_->selector_error = "Project root must be non-empty valid UTF-8.";
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool preview_clicked =
        detail::IconButton("Preview upgrade (Ctrl+Alt+M)", detail::EditorIcon::Preview);
    state_->selector_upgrade_positions[1] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
    const bool preview_requested =
        preview_clicked || (!state_->selector_busy &&
                            ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_M));
    if (preview_requested) {
      if (typed_root)
        QueueProjectSelection(*state_, ProjectSelectorAction::Preview, *typed_root, {},
                              state_->selector_read_only ? ProjectAccess::ReadOnly
                                                         : ProjectAccess::ReadWrite);
      else
        state_->selector_error = "Project root must be non-empty valid UTF-8.";
    }
    if (state_->selector_read_only)
      ImGui::TextDisabled("Creating a project requires read-write access.");
    if (const auto &preview = state_->selector_upgrade) {
      ImGui::SeparatorText("Captured project upgrade preview");
      ImGui::TextWrapped("%s", preview->name.c_str());
      ImGui::Text("Schema: %u -> %u (%s)", preview->from, preview->to,
                  preview->required ? "upgrade required" : "current");
      ImGui::Text("Project UUID: %s", preview->project.ToString().c_str());
      ImGui::Text("Descriptor: %zu bytes; workspace: %zu documents", preview->source_bytes,
                  preview->documents);
      ImGui::TextWrapped("Root: %s", PathLabel(preview->canonical_root).c_str());
      if (preview->required)
        ImGui::TextWrapped(
            "Read-write Open retains the exact original at .nexora/project-upgrade.schema1.backup "
            "and a plan report at .nexora/project-upgrade.schema1.report before upgrading. "
            "Read-only Open leaves the project unchanged.");
      ImGui::TextWrapped(
          "Preview wrote no files. Open checks the current source and writer access again.");
    }
  }
  if (!state_->selector_error.empty()) {
    ImGui::TextWrapped("%s", state_->selector_error.c_str());
    state_->selector_error_visible = ImGui::IsItemVisible();
  }
  ImGui::SeparatorText("Recent projects");
  if (recent_projects == nullptr || recent_projects->Entries().empty()) {
    ImGui::TextUnformatted("No recent projects.");
  } else {
    for (const auto &recent : recent_projects->Entries()) {
      ImGui::PushID(recent.id.ToString().c_str());
      if (detail::IconButton("Open", detail::EditorIcon::Open))
        QueueProjectSelection(*state_, ProjectSelectorAction::Open, recent.root, {},
                              state_->selector_read_only ? ProjectAccess::ReadOnly
                                                         : ProjectAccess::ReadWrite);
      ImGui::SameLine();
      ImGui::Text("%s", recent.name.c_str());
      ImGui::SameLine();
      ImGui::TextDisabled("%s", PathLabel(recent.root).c_str());
      ImGui::PopID();
    }
  }
  ImGui::EndDisabled();
  if (!state_->selector_status.empty())
    ImGui::TextWrapped("%s", state_->selector_status.c_str());
  if (state_->selector_busy && detail::IconButton("Cancel import", detail::EditorIcon::Cancel))
    state_->selector_cancel_requested = true;
  ImGui::End();
}

void EditorImGuiHost::SetProjectLocationPicker(ProjectLocationPicker picker) {
  state_->selector_location_picker = std::move(picker);
  state_->selector_request.reset();
  state_->selector_upgrade.reset();
  state_->selector_root.fill(0);
  state_->selector_root_active = false;
  state_->selector_create_open = false;
  state_->selector_error.clear();
  state_->selector_focus_root = true;
}

std::optional<ProjectSelectorRequest> EditorImGuiHost::TakeProjectSelectorRequest() {
  auto request = std::move(state_->selector_request);
  state_->selector_request.reset();
  if (state_->selector_busy)
    return std::nullopt;
  if (request && request->action == ProjectSelectorAction::Preview) {
    const auto current = PathFromLabel(state_->selector_root.data());
    if (!current || *current != request->root)
      return std::nullopt;
  }
  return request;
}

bool EditorImGuiHost::TakeProjectSelectorCancel() noexcept {
  const bool requested = state_->selector_cancel_requested;
  state_->selector_cancel_requested = false;
  return requested;
}

void EditorImGuiHost::SetProjectSelectorError(std::string error) {
  state_->selector_error = std::move(error);
}

void EditorImGuiHost::SetProjectSelectorStatus(std::string status, bool busy) {
  state_->selector_status = std::move(status);
  state_->selector_busy = busy;
  if (busy) {
    state_->selector_create_open = false;
    state_->selector_upgrade.reset();
    state_->selector_request.reset();
  }
}

std::string_view EditorImGuiHost::ProjectSelectorError() const noexcept {
  return state_->selector_error;
}
bool EditorImGuiHost::SetReflectedInspector(const ReflectedInspector &catalog) {
  Activate(state_->context);
  state_->reflected_positions.clear();
  state_->reflected_bounds.clear();
  state_->reflected_mixed.clear();
  return state_->reflected_inspector.SetComponents(catalog.Components());
}
bool EditorImGuiHost::TakeReflectedMetadataReloadRequest() noexcept {
  return std::exchange(state_->reflected_metadata_reload, false);
}

void EditorImGuiHost::DrawDiagnosticPrivacy(TelemetryConsent &diagnostics,
                                            foundation::Uuid project) {
  Activate(state_->context);
  state_->diagnostic_positions = {};
  state_->diagnostic_visible_events = state_->diagnostic_excluded_events = 0;
  if (!state_->diagnostic_scope_initialized || state_->diagnostic_scope != project) {
    diagnostics.Set(false);
    state_->diagnostic_scope = project;
    state_->diagnostic_scope_initialized = true;
  }
  if (project.IsNil())
    diagnostics.Set(false);
  if (state_->app_focused && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_T))
    state_->diagnostic_privacy_open = !state_->diagnostic_privacy_open;
  if (!state_->diagnostic_privacy_open)
    return;
  ImGui::SetNextWindowSize({560, 340}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Privacy diagnostics###editor.diagnostic-privacy",
                   &state_->diagnostic_privacy_open, ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::TextWrapped("Keep a bounded local diagnostic queue for this project session. "
                       "Consent is off at startup and resets when the project changes.");
    ImGui::TextWrapped(
        "Storage: none. Network transport: none. Built-in events use fixed operational "
        "labels, without names, paths, source text or commands.");
    bool enabled = diagnostics.Enabled();
    ImGui::BeginDisabled(project.IsNil());
    if (ImGui::Checkbox("Retain local diagnostics for this session", &enabled))
      diagnostics.Set(enabled);
    ImGui::SetItemDefaultFocus();
    state_->diagnostic_positions[0] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
    ImGui::EndDisabled();
    if (detail::IconButton("Clear retained events", detail::EditorIcon::Clear)) {
      diagnostics.Set(false);
      if (enabled && !project.IsNil())
        diagnostics.Set(true);
    }
    state_->diagnostic_positions[1] =
        std::array{(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * .5F,
                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5F};
    ImGui::Text("Retained: %zu / %zu", diagnostics.Events().size(),
                TelemetryConsent::kMaximumEvents);
    ImGui::TextWrapped("Turning consent off immediately forgets every retained event. "
                       "Re-enabling starts an empty queue.");
    ImGui::BeginChild("diagnostic-events", {0, 100}, ImGuiChildFlags_Borders);
    // Keep display allowlisting as defense in depth around the fixed-code intake contract.
    // Unknown records never become text, tooltips, logs or a persisted UI snapshot here.
    for (const auto &event : diagnostics.Events()) {
      if (event == "frame.presented") {
        ++state_->diagnostic_visible_events;
        if (state_->diagnostic_visible_events <= 128)
          ImGui::TextUnformatted("Rendered frame presented");
      } else
        ++state_->diagnostic_excluded_events;
    }
    ImGui::EndChild();
    if (state_->diagnostic_excluded_events)
      ImGui::TextDisabled("%zu unrecognized events excluded from display.",
                          state_->diagnostic_excluded_events);
  }
  ImGui::End();
}

bool EditorImGuiHost::SetProjectUpgradePreview(
    std::optional<ProjectUpgradeObservation> observation) {
  if (!observation) {
    state_->selector_upgrade.reset();
    return true;
  }
  const auto &value = *observation;
  const auto safe = [](std::string_view text, std::size_t maximum) {
    if (text.empty() || text.size() > maximum || !foundation::IsValidUtf8(text) ||
        std::ranges::any_of(text, [](unsigned char c) { return c < 32 || c == 127; }))
      return false;
    for (std::size_t i = 0; i + 1 < text.size(); ++i)
      if (static_cast<unsigned char>(text[i]) == 0xc2 &&
          static_cast<unsigned char>(text[i + 1]) >= 0x80 &&
          static_cast<unsigned char>(text[i + 1]) <= 0x9f)
        return false;
    return true;
  };
  const auto current = PathFromLabel(state_->selector_root.data());
  if (state_->selector_busy || !current || *current != value.requested_root ||
      value.project.IsNil() || (value.from != 1 && value.from != 2) || value.to != 2 ||
      value.required != (value.from == 1) || !value.source_bytes ||
      value.source_bytes > ProjectWorkspace::kMaximumProjectDescriptorBytes ||
      value.documents > ProjectWorkspace::kMaximumDocuments || !safe(value.name, 1024) ||
      !value.canonical_root.is_absolute() || value.canonical_root.native().size() > 4096 ||
      value.requested_root.native().size() > 1024)
    return false;
  try {
    if (!safe(PathLabel(value.canonical_root), 4096) ||
        !safe(PathLabel(value.requested_root), 1024))
      return false;
  } catch (const std::exception &) {
    return false;
  }
  state_->selector_upgrade = std::move(observation);
  return true;
}
std::optional<ProjectUpgradeObservation> EditorImGuiHost::ProjectUpgradePreview() const {
  return state_->selector_upgrade;
}

#include "ExtensionManagerPanel.inl"
#include "SpriteSourceCreatorPanel.inl"
#include "TwoDAssetEditorPanel.inl"

void EditorImGuiHost::DrawProductShell(ProductShell &shell, SceneDocument *scene,
                                       ProjectWorkspace *workspace, ProjectContentSession *content,
                                       RecentProjectStore *recent_projects,
                                       AssetImportQueue *imports, runtime::RuntimeConsole *console,
                                       runtime::PlaySession *play, ProfileSession *profile,
                                       const MeshAssetCatalog *meshes,
                                       const MaterialAssetCatalog *materials) {
  Activate(state_->context);
#if defined(NEXORA_HAS_2D)
  state_->inspector_sprite_label.clear();
  state_->inspector_sprite_details.clear();
  state_->inspector_sprite_positions = {};
  state_->inspector_sprite_choices.clear();
  state_->sprite_creator_controls = {};
  state_->sprite_creator_menu.reset();
  state_->sprite_editor_menu.reset();
  state_->asset_editor_controls = {};
  state_->atlas_editor_menu.reset();
  state_->clip_editor_menu.reset();
#endif
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  state_->game_canvas_hovered = state_->game_canvas_clicked = state_->game_capture_allowed = false;
  state_->recovery_discard_position.reset();
#endif
  const bool game_running = play && play->State() != runtime::PlayState::Stopped;
  const auto play_snapshot = play ? play->Inspect() : runtime::RuntimeInspectionSnapshot{};
  state_->game_camera_combo_position.reset();
  state_->game_camera_positions.clear();
  state_->game_input_binding_positions = {};
  state_->game_input_user_positions = {};
  state_->play_memory_button.reset();
  state_->game_toolbar_positions = {};
  state_->game_diagnostics_rect.reset();
  state_->play_memory_text.clear();
  state_->game_input_choice_positions.clear();
  if (!game_running || state_->game_camera_generation != play->Generation())
    state_->game_camera_selection = 0;
  state_->game_camera_generation = play ? play->Generation() : 0;
  std::vector<runtime::Id> game_cameras;
  if (game_running) {
    for (const auto &entity : play_snapshot.entities)
      if (entity.camera && entity.scene_state == runtime::SceneState::Active &&
          runtime::CameraView(*play->PlayWorld(), entity.id, 1.0F))
        game_cameras.push_back(entity.id);
    if (state_->game_camera_selection &&
        std::ranges::find(game_cameras, state_->game_camera_selection) == game_cameras.end())
      state_->game_camera_selection = 0;
  }
  state_->hierarchy_cut_position.reset();
  state_->hierarchy_rename_position.reset();
  state_->content_add_mesh_position.reset();
  state_->content_open_scene_position.reset();
  if (!content)
    state_->content_reveal.reset();
  state_->content_toolbar_rects = {};
  state_->content_search_position.reset();
  state_->content_dependency_controls = {};
  state_->content_dependency_headers = {};
  state_->content_asset_positions.clear();
  state_->content_focused_asset.reset();
  for (auto &positions : state_->content_path_positions)
    positions.clear();
  state_->content_asset_diagnostic.clear();
  state_->camera_align_position.reset();
  state_->play_inspector_rendered = 0;
  state_->inspector_opaque_info.clear();
  state_->memory_control_positions = {};
  state_->profile_export_position.reset();
  state_->profile_json_export_position.reset();
  state_->profile_csv_import_position.reset();
  state_->profile_json_import_position.reset();
  state_->profile_import_clear_position.reset();
  state_->profile_capture_position.reset();
  state_->profile_clear_position.reset();
  state_->profile_memory = profile ? profile->ProcessMemory() : ProcessMemoryObservation{};
  state_->profile_mesh_memory = profile ? profile->MeshMemory() : MeshMemoryObservation{};
  state_->profile_gpu = profile ? profile->GpuTiming() : GpuProfileObservation{};
  state_->mesh_memory_control_positions = {};
  state_->gpu_control_positions = {};
  state_->chrome_positions = {};
  const auto cancel_mesh_gesture = [&] {
    const auto active = ImGui::GetCurrentContext()->ActiveId;
    if (active &&
        std::find(state_->mesh_memory_control_ids.begin(), state_->mesh_memory_control_ids.end(),
                  active) != state_->mesh_memory_control_ids.end())
      ImGui::ClearActiveID();
  };
  const auto profile_root = workspace ? workspace->Root() : std::filesystem::path{};
  const auto profile_id = workspace ? workspace->Project().id.ToString() : std::string{};
  SynchronizeRecoveryScope(*state_, profile_root,
                           workspace ? workspace->Project().id : foundation::Uuid{});
  const auto memory_generation = content ? content->Browser().ProjectGeneration() : 0;
  if (profile_root != state_->profile_project_root || profile_id != state_->profile_project_id ||
      memory_generation != state_->play_memory_scope_generation) {
    const auto *window = ImGui::FindWindowByName("Play host memory###nexora.play.memory");
    if (ImGui::GetActiveID() == state_->play_memory_button_id ||
        (window && ImGui::GetCurrentContext()->ActiveIdWindow == window))
      ImGui::ClearActiveID();
    state_->play_memory_open = false;
    state_->play_memory_scope_generation = memory_generation;
  }
  if (state_->play_memory &&
      (!workspace || !play || state_->play_memory->project != workspace->Project().id ||
       state_->play_memory->root != profile_root ||
       state_->play_memory->project_generation != memory_generation ||
       state_->play_memory->play_generation != play->Generation() ||
       (state_->play_memory->current && !game_running)))
    state_->play_memory.reset();
  if (profile_root != state_->profile_project_root || profile_id != state_->profile_project_id) {
    cancel_mesh_gesture();
    state_->profile_project_root = profile_root;
    state_->profile_project_id = profile_id;
    state_->imported_chrome_trace.reset();
    state_->chrome_trace_request.reset();
    state_->chrome_trace_open = false;
    state_->chrome_event_name = {'F', 'r', 'a', 'm', 'e', 0};
    state_->chrome_process = state_->chrome_thread = {'0', 0};
    const auto *chrome_window = ImGui::FindWindowByName("Chrome Trace###editor.profiler.chrome");
    if (chrome_window && ImGui::GetCurrentContext()->ActiveIdWindow == chrome_window)
      ImGui::ClearActiveID();
    state_->imported_memory.reset();
    state_->imported_mesh_memory.reset();
    state_->mesh_memory_export_request.reset();
    state_->mesh_memory_import_request.reset();
    state_->imported_gpu.reset();
    state_->gpu_export_requested = false;
    state_->gpu_import_requested = false;
    state_->memory_export_requested = false;
    state_->memory_import_requested = false;
    state_->imported_profile.reset();
    state_->profile_csv_import_requested = false;
    state_->profile_json_import_requested = false;
    state_->profile_export_requested = false;
    state_->profile_json_export_requested = false;
    state_->profile_export_status.clear();
  }
  state_->console_control_positions = {};
  state_->console_visible_count = 0;
  state_->console_first_visible_sequence.reset();
  if (state_->console_scope != console) {
    state_->console_scope = console;
    state_->console_display_paused = false;
    state_->console_clear_sequence = 0;
    state_->console_frozen_records.clear();
  }
  state_->build_settings_positions[1].reset();
  state_->play_apply_position.reset();
  state_->play_apply_confirm_position.reset();
  if (!game_running) {
    state_->play_apply_open = false;
    state_->play_apply_popup_pending = false;
    state_->play_apply_review = {};
    state_->play_apply_requested.reset();
    state_->play_inspection_entity = 0;
    state_->inspect_play_selection = false;
  }
  const auto scene_generation = scene == nullptr ? 0 : scene->Generation();
  if (scene_generation != state_->scene_gesture_document_generation) {
    CancelSceneGestures(*state_);
    state_->native_scene_follow_selection = false;
  }
  state_->scene_gesture_document_generation = scene_generation;
  if (scene)
    state_->scene_frame_token =
        SceneFileToken{workspace ? workspace->Project().id : foundation::Uuid{}, scene_generation};
  state_->selector_visible = false;
  const bool recovery_available = workspace != nullptr && workspace->HasRecoveryJournal();
  const auto input_root = workspace ? workspace->Root() : std::filesystem::path{};
  const auto input_project = workspace ? workspace->Project().id : foundation::Uuid{};
  if (state_->game_input_root != input_root || state_->game_input_project != input_project) {
    state_->game_input_bindings = {};
    state_->game_input_user = 0;
    state_->game_input_focused = false;
    state_->game_input_binding_status.clear();
    state_->game_input_save_requested.reset();
    state_->game_input_root = input_root;
    state_->game_input_project = input_project;
    state_->game_input_binding_open = false;
    state_->game_input_binding_pending = false;
  }
  if (!state_->app_focused || !play || play->State() != runtime::PlayState::Stopped ||
      recovery_available || state_->close_prompt_requested || state_->play_apply_open ||
      state_->scene_file_dialog != State::FileDialog::None || state_->scene_file_output ||
      state_->hierarchy_rename_target || state_->content_rename_target) {
    state_->game_input_binding_open = false;
    state_->game_input_binding_pending = false;
    if (state_->game_input_save_requested)
      state_->game_input_binding_status.clear();
    state_->game_input_save_requested.reset();
  }
  // Query from the same root ID scope that opens the modal, before entering a panel window.
  const bool close_confirmation_open =
      state_->close_prompt_requested || ImGui::IsPopupOpen("Unsaved scene###editor.close");
  const bool file_context_valid =
      scene && workspace && state_->scene_file_context &&
      state_->scene_file_token.project == workspace->Project().id &&
      state_->scene_file_token.document_generation == scene->Generation();
  const bool file_external_block = recovery_available || state_->play_apply_open ||
                                   close_confirmation_open || state_->game_input_binding_open ||
                                   state_->build_settings_open;
  const auto active_tab =
      std::ranges::find(state_->scene_tabs, state_->scene_tab_active, &SceneTabItem::id);
  const bool tab_context_valid = file_context_valid && active_tab != state_->scene_tabs.end() &&
                                 active_tab->token == state_->scene_file_token;
  const bool reference_scene = tab_context_valid && (!active_tab->owned || active_tab->read_only);
  const bool tab_modal = state_->scene_tab_dialog || state_->scene_tab_output;
  const bool merge_allowed = file_context_valid && !file_external_block && !tab_modal &&
                             !game_running && !state_->static_export_busy &&
                             (state_->scene_file_dialog == State::FileDialog::None ||
                              (state_->scene_file_dialog == State::FileDialog::Overwrite &&
                               state_->scene_comparison_in_overwrite));
  if (!merge_allowed) {
    state_->scene_merge_request.reset();
    state_->scene_merge_status = {};
    ClearSceneMergePublication(*state_);
    if (state_->scene_merge_interaction_allowed &&
        state_->scene_merge_draft != std::numeric_limits<std::uint64_t>::max())
      ++state_->scene_merge_draft;
  }
  state_->scene_merge_interaction_allowed = merge_allowed;
  state_->scene_merge_publication_positions.fill(std::nullopt);
  state_->scene_merge_publication_writable = merge_allowed && workspace && workspace->Writable() &&
                                             !reference_scene && !state_->scene_file_save_blocked;
  if (!state_->scene_merge_publication_writable)
    ClearSceneMergePublication(*state_);
  state_->build_console_interaction_blocked = file_external_block || tab_modal;
  state_->extension_input_blocked = file_external_block || tab_modal || !workspace;
  const bool writable = workspace && workspace->Writable() && !reference_scene;
  const bool file_busy = state_->scene_file_dialog != State::FileDialog::None ||
                         state_->scene_file_output || tab_modal;
  if (ImGui::BeginMainMenuBar()) {
    if (state_->app_focused && !ImGui::GetIO().WantTextInput &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiMod_Shift | ImGuiKey_P,
                        ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused))
      state_->prefab_isolation_open = !state_->prefab_isolation_open;
    if (state_->app_focused && !ImGui::GetIO().WantTextInput &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_E,
                        ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused))
      state_->extension_manager_open = !state_->extension_manager_open;
    const bool menu = ImGui::BeginMenu("File", file_context_valid && !file_external_block &&
                                                   !file_busy && !state_->content_rename_target);
    CaptureSceneFileControl(*state_, 0);
    if (menu) {
      if (ImGui::MenuItem("New Scene", "Ctrl+N", false, writable && !game_running))
        BeginSceneFile(*state_, *scene, SceneFileAction::New);
      CaptureSceneFileControl(*state_, 1);
      if (ImGui::MenuItem("Open Scene...", "Ctrl+O", false, !game_running))
        BeginSceneFile(*state_, *scene, SceneFileAction::Open);
      CaptureSceneFileControl(*state_, 2);
      if (ImGui::MenuItem("Save", "Ctrl+S", false, writable && !state_->scene_file_save_blocked))
        state_->scene_save_requested = true;
      CaptureSceneFileControl(*state_, 10);
      if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S", false, writable))
        BeginSceneFile(*state_, *scene, SceneFileAction::SaveAs);
      CaptureSceneFileControl(*state_, 3);
      if (ImGui::MenuItem("Compare scene revisions", "Ctrl+Alt+D", false,
                          !game_running && state_->scene_file_path &&
                              !state_->scene_comparison_busy))
        BeginSceneComparison(*state_);
      CaptureComparisonControl(*state_, 0);
      ImGui::EndMenu();
    }
    state_->static_export_positions = {};
    if (ImGui::BeginMenu("Build", file_context_valid && !file_external_block && !file_busy)) {
      const auto capture_position = [&](std::size_t index) {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->static_export_positions[index] =
            std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      };
      if (ImGui::MenuItem("Export StaticView package", nullptr, false,
                          writable && !game_running && !state_->scene_file_save_blocked &&
                              state_->scene_file_path && content && content->Writable() &&
                              !content->ReimportBusy() && !state_->static_export_busy))
        state_->static_export_request = StaticExportRequest{state_->scene_file_token, false};
      capture_position(1);
      if (ImGui::MenuItem("Cancel StaticView export", nullptr, false, state_->static_export_busy))
        state_->static_export_request = StaticExportRequest{state_->scene_file_token, true};
      capture_position(2);
      if (ImGui::MenuItem("Project Build Settings...", "Ctrl+Shift+B", false, !game_running))
        state_->build_settings_open = true;
      {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->build_settings_positions[1] =
            std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      }
      ImGui::Separator();
      ImGui::MenuItem("Process console", "Ctrl+Alt+B", &state_->build_console_open);
      ImGui::EndMenu();
    } else {
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      state_->static_export_positions[0] =
          std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
    }
    if (ImGui::BeginMenu("Window")) {
      if (ImGui::MenuItem("Project", "Ctrl+Alt+J", false, workspace != nullptr))
        state_->project_window_requested = true;
      ImGui::EndMenu();
    }
    const auto observe_appearance = [&](std::size_t index) {
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      state_->appearance_positions[index] =
          std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
    };
    state_->appearance_positions = {};
    const bool settings_open = ImGui::BeginMenu("Settings");
    observe_appearance(0);
    if (settings_open) {
      const bool appearance_open = ImGui::BeginMenu("Appearance");
      observe_appearance(1);
      if (appearance_open) {
        if (ImGui::MenuItem("Dark", nullptr, state_->color_theme == EditorColorTheme::Dark))
          state_->color_theme_request = EditorColorTheme::Dark;
        observe_appearance(2);
        if (ImGui::MenuItem("Light", nullptr, state_->color_theme == EditorColorTheme::Light))
          state_->color_theme_request = EditorColorTheme::Light;
        observe_appearance(3);
        if (!state_->color_theme_status.empty())
          ImGui::TextWrapped("%s", state_->color_theme_status.c_str());
        ImGui::EndMenu();
      }
      ImGui::MenuItem("Prefab isolation", "Ctrl+Alt+Shift+P", &state_->prefab_isolation_open);
      ImGui::MenuItem("Privacy diagnostics", "Ctrl+Alt+T", &state_->diagnostic_privacy_open);
      ImGui::MenuItem("Extensions", "Ctrl+Alt+E", &state_->extension_manager_open);
      ImGui::MenuItem("Source control", "Ctrl+Alt+G", &state_->git_status_open);
      ImGui::EndMenu();
    }
    if (file_context_valid)
      ImGui::TextDisabled("%s%s",
                          state_->scene_file_path
                              ? PathLabel(state_->scene_file_path->filename()).c_str()
                              : "Untitled",
                          scene->Dirty() ? " *" : "");
    ImGui::EndMainMenuBar();
  }
  state_->build_settings_positions[0] = state_->static_export_positions[0];
  DrawProjectBuildSettings(*state_, workspace, scene, content,
                           recovery_available || game_running || state_->static_export_busy ||
                               close_confirmation_open || state_->play_apply_open);
  if (state_->saved_game_decision_pending && !ImGui::IsPopupOpen("Saved project scenes"))
    ImGui::OpenPopup("Saved project scenes");
  if (ImGui::BeginPopupModal("Saved project scenes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("The current scene has unsaved changes.");
    ImGui::TextUnformatted("Save it, or use the saved project scenes and keep your edits open.");
    const auto decide = [&](SavedGameDecision decision) {
      state_->saved_game_decision = decision;
      state_->saved_game_decision_pending = false;
      ImGui::CloseCurrentPopup();
    };
    const auto capture_decision = [&](std::size_t index) {
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      state_->saved_game_decision_positions[index] =
          std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
    };
    if (detail::IconButton("Save Scene", detail::EditorIcon::Save, scene && scene->Dirty(),
                           "Ctrl+S"))
      decide(SavedGameDecision::Save);
    capture_decision(0);
    ImGui::SameLine();
    if (detail::IconButton("Use Saved Scenes", detail::EditorIcon::Open))
      decide(SavedGameDecision::UseSaved);
    capture_decision(1);
    ImGui::SameLine();
    if (detail::IconButton("Cancel", detail::EditorIcon::Cancel))
      decide(SavedGameDecision::Cancel);
    capture_decision(2);
    ImGui::EndPopup();
  }
  const bool sprite_creation_open =
#if defined(NEXORA_HAS_2D)
      (state_->sprite_creator.has_value() || state_->asset_editor.has_value());
#else
      false;
#endif
  const bool file_shortcuts_allowed =
      !sprite_creation_open && !state_->saved_game_decision_pending && file_context_valid &&
      state_->app_focused && !file_external_block && !tab_modal &&
      !state_->prefab_override_confirm && !state_->prefab_rebase_confirm &&
      state_->scene_file_dialog == State::FileDialog::None && !state_->scene_file_output &&
      !state_->content_rename_target && !ImGui::GetIO().WantTextInput;
  const bool comparison_shortcut_allowed = file_shortcuts_allowed && !game_running &&
                                           state_->scene_file_path &&
                                           !state_->scene_comparison_busy;
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  state_->scene_comparison_shortcut_allowed = comparison_shortcut_allowed;
  state_->scene_file_open_shortcut_allowed = file_shortcuts_allowed && !game_running;
#endif
  if (file_shortcuts_allowed) {
    if (writable && !game_running &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, ImGuiInputFlags_RouteGlobal))
      BeginSceneFile(*state_, *scene, SceneFileAction::New);
    else if (!game_running &&
             ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) {
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
      ++state_->scene_file_open_shortcut_requests;
#endif
      BeginSceneFile(*state_, *scene, SceneFileAction::Open);
    } else if (comparison_shortcut_allowed &&
               ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_D,
                               ImGuiInputFlags_RouteGlobal))
      BeginSceneComparison(*state_);
    else if (writable && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S,
                                         ImGuiInputFlags_RouteGlobal))
      BeginSceneFile(*state_, *scene, SceneFileAction::SaveAs);
  }
  const bool external_modal_open =
      file_external_block || tab_modal || state_->scene_file_dialog != State::FileDialog::None ||
      state_->scene_file_output || ImGui::IsPopupOpen("Scene file###editor.scene-file");
  if (!content)
    state_->content_rename_target.reset();
  const bool rename_editable = !reference_scene && (!workspace || workspace->Writable()) &&
                               !external_modal_open && !state_->content_rename_target;
  const bool rename_open = state_->hierarchy_rename_target.has_value();
  const bool other_interaction_blocked =
      external_modal_open || rename_open || state_->content_rename_target ||
      state_->prefab_override_confirm || state_->prefab_rebase_confirm;
  const bool interaction_blocked = other_interaction_blocked || sprite_creation_open;
  state_->mesh_capture_allowed = profile && workspace && !workspace->Root().empty() &&
                                 state_->app_focused && !interaction_blocked &&
                                 !state_->close_prompt_requested;
  state_->mesh_export_allowed = state_->mesh_capture_allowed && workspace->Writable() &&
                                !profile->MeshMemorySamples().empty();
  if (!state_->mesh_export_allowed) {
    if (const auto active = ImGui::GetCurrentContext()->ActiveId;
        active && active == state_->mesh_memory_control_ids[0])
      ImGui::ClearActiveID();
    state_->mesh_memory_export_request.reset();
  }
  if (!state_->mesh_capture_allowed) {
    cancel_mesh_gesture();
    state_->mesh_memory_export_request.reset();
    state_->mesh_memory_import_request.reset();
  }

  const bool scene_editable = rename_editable && !rename_open && !state_->prefab_override_confirm &&
                              !state_->prefab_rebase_confirm;
  if (const auto *payload = ImGui::GetDragDropPayload();
      payload && payload->IsDataType(AssetDragPayload::kType.data()) &&
      (!state_->app_focused || !scene_editable || (content && !content->Writable()) ||
       ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
    ImGui::ClearDragDrop();
    ImGui::ClearActiveID(); // Held mouse buttons cannot recreate the canceled source on later
                            // frames.
  }

  if (!scene_editable) {
    CancelSceneGestures(*state_);
    state_->scene_save_requested = false;
  }
  if (!state_->app_focused || interaction_blocked)
    state_->native_scene_follow_selection = false;
  if (interaction_blocked) {
    state_->game_input_focused = false;
    CancelSceneGestures(*state_);
  }
  if (workspace && state_->app_focused && !interaction_blocked && !ImGui::GetIO().WantTextInput &&
      ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_J, ImGuiInputFlags_RouteGlobal))
    state_->project_window_requested = true;
  if (scene_editable &&
      (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal) ||
       (state_->scene_tabs.empty() &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)))) {
    static_cast<void>(shell.RouteCommand("editor.scene.save"));
    state_->scene_save_requested = true;
  }
  const bool play_shortcuts_allowed = play != nullptr && state_->app_focused &&
                                      !interaction_blocked && !ImGui::GetIO().WantTextInput;
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  state_->play_shortcut_allowed = play_shortcuts_allowed;
#endif
  std::string focus_panel;
  if (state_->app_focused && !interaction_blocked && !ImGui::GetIO().WantTextInput &&
      !state_->game_input_focused) {
    constexpr std::array keys{ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5};
    constexpr std::array panels{"nexora.scene", "nexora.game", "nexora.inspector",
                                "nexora.hierarchy", "nexora.project"};
    for (std::size_t i = 0; i < keys.size(); ++i)
      if (ImGui::Shortcut(ImGuiMod_Ctrl | keys[i], ImGuiInputFlags_RouteGlobal))
        focus_panel = PanelWindowName(panels[i]);
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_C, ImGuiInputFlags_RouteGlobal))
      focus_panel = PanelWindowName("nexora.console");
    if (workspace && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_R, ImGuiInputFlags_RouteGlobal))
      state_->project_files_refresh = true;
    if (file_context_valid && !game_running &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B, ImGuiInputFlags_RouteGlobal))
      state_->build_settings_open = true;
    if (file_context_valid && writable && !game_running && state_->build_settings_ready &&
        workspace->Root() == state_->build_settings_root &&
        workspace->Project().id == state_->build_settings_project && !state_->game_build_busy &&
        !state_->game_run_busy && !state_->static_export_busy && !state_->build_settings_request &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_B, ImGuiInputFlags_RouteGlobal)) {
      const auto script = state_->build_settings.build.mode == GameBuildMode::ScriptProject;
      state_->build_settings_request = ProjectBuildSettingsRequest{
          workspace->Project().id, workspace->Root(),
          script ? ProjectBuildSettingsAction::BuildScript
                 : ProjectBuildSettingsAction::BuildSceneOnly,
          state_->build_settings, script ? state_->build_settings.build.script_manifest : ""};
      state_->build_settings_request->output = state_->build_settings.build.output;
      state_->build_settings_request->run_after_build = true;
    }
  }
  if (play_shortcuts_allowed) {
    const auto request_shortcut = [&](PlayCommand command) {
      state_->play_command = command;
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
      ++state_->play_shortcut_requests;
      state_->last_play_shortcut_command = command;
#endif
    };
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, ImGuiInputFlags_RouteGlobal) ||
        ImGui::Shortcut(ImGuiKey_F5, ImGuiInputFlags_RouteGlobal))
      request_shortcut(play->State() == runtime::PlayState::Stopped ? PlayCommand::Start
                                                                    : PlayCommand::Stop);
    else if (play->State() != runtime::PlayState::Stopped &&
             (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P,
                              ImGuiInputFlags_RouteGlobal) ||
              ImGui::Shortcut(ImGuiKey_F6, ImGuiInputFlags_RouteGlobal)))
      request_shortcut(play->State() == runtime::PlayState::Playing ? PlayCommand::Pause
                                                                    : PlayCommand::Resume);
    else if ((ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_P,
                              ImGuiInputFlags_RouteGlobal) ||
              ImGui::Shortcut(ImGuiKey_F10, ImGuiInputFlags_RouteGlobal)) &&
             play->State() == runtime::PlayState::Paused)
      request_shortcut(PlayCommand::Step);
  }
  if (scene != nullptr && scene_editable && !ImGui::GetIO().WantTextInput &&
      ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N, ImGuiInputFlags_RouteGlobal)) {
    CancelSceneGestures(*state_);
    static_cast<void>(shell.RouteCommand("editor.scene.create"));
    state_->hierarchy_create_request = State::HierarchyCreateRequest{
        std::string(state_->hierarchy_create_name.data()), std::nullopt,
        state_->hierarchy_create_kind, scene->Generation()};
  }
  const bool history_shortcuts_allowed =
      scene != nullptr && scene_editable && !ImGui::GetIO().WantTextInput;
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
  state_->scene_history_shortcut_allowed = history_shortcuts_allowed;
#endif
  if (history_shortcuts_allowed) {
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal) ||
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_RouteGlobal)) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.redo"));
      state_->scene_save_message = scene->Redo() ? "Redo complete." : "Nothing to redo.";
      state_->scene_save_success = true;
      state_->hierarchy_selection_anchor.reset();
    } else if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal)) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.undo"));
      state_->scene_save_message =
          ApplySceneUndo(*state_, scene) ? "Undo complete." : "Nothing to undo.";
      state_->scene_save_success = true;
      state_->hierarchy_selection_anchor.reset();
    }
  }
  if (scene != nullptr && !interaction_blocked && !ImGui::GetIO().WantTextInput) {
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C, ImGuiInputFlags_RouteGlobal)) {
      static_cast<void>(shell.RouteCommand("editor.scene.copy"));
      CopyHierarchySelection(*state_, *scene);
    }
    if (scene_editable &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_X, ImGuiInputFlags_RouteGlobal)) {
      static_cast<void>(shell.RouteCommand("editor.scene.cut"));
      CutHierarchySelection(*state_, *scene);
    }
    if (scene_editable &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_V, ImGuiInputFlags_RouteGlobal)) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.paste"));
      PasteHierarchySelection(*state_, *scene);
    }
    if (scene_editable &&
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, ImGuiInputFlags_RouteGlobal)) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.duplicate"));
      DuplicateHierarchySelection(*state_, *scene);
    }
  }
  const auto *viewport = ImGui::GetMainViewport();
  const ImGuiID dockspace =
      ImGui::DockSpaceOverViewport(0, viewport, ImGuiDockNodeFlags_PassthruCentralNode);
  if (!state_->initial_dock_layout_built) {
    BuildInitialDockLayout(dockspace, *viewport);
    state_->initial_dock_layout_built = true;
    state_->focus_initial_content = true;
    state_->focus_initial_scene = true;
  }
  const auto hierarchy_window = PanelWindowName("nexora.hierarchy");
  // A restored layout owns initial selection; a new layout retains normal appearing-panel focus.
  // Explicit keyboard/menu/Play focus requests still select their intended panel.
  const bool hierarchy_visible =
      ImGui::Begin(hierarchy_window.c_str(), nullptr, PanelWindowFlags(*state_));
  ApplyPendingHierarchyRequests(*state_, scene, scene_editable, rename_open && rename_editable,
                                !hierarchy_visible);
  if (hierarchy_visible)
    DrawHierarchy(*state_, scene, shell, interaction_blocked, scene_editable, rename_editable);
  ImGui::End();
  const auto inspector_window = PanelWindowName("nexora.inspector");
  if (ImGui::Begin(inspector_window.c_str(), nullptr, PanelWindowFlags(*state_))) {
    if (game_running) {
      if (ImGui::RadioButton("Editor", !state_->inspect_play_selection))
        state_->inspect_play_selection = false;
      ImGui::SameLine();
      if (ImGui::RadioButton("Play (read-only)", state_->inspect_play_selection))
        state_->inspect_play_selection = true;
    }
    if (state_->inspect_play_selection) {
      CancelInspectorDrafts(*state_);
      const auto selected =
          std::ranges::find(play_snapshot.entities, state_->play_inspection_entity,
                            &runtime::RuntimeEntitySnapshot::id);
      if (selected == play_snapshot.entities.end()) {
        state_->play_inspection_entity = 0;
        ImGui::TextDisabled("Select a Play entity in the Game panel.");
      } else {
        state_->play_inspector_rendered = selected->id;
        DrawPlayEntityInspector(*selected);
      }
    } else {
      DrawInspector(*state_, scene, content, meshes, materials, scene_editable,
                    !interaction_blocked,
                    !external_modal_open && !rename_open && !state_->content_rename_target,
                    rename_editable && !rename_open,
                    scene_editable && writable && !game_running && !recovery_available &&
                        !state_->close_prompt_requested && state_->app_focused && content &&
                        workspace && content->Root() == workspace->Root());
    }
  } else {
    CancelInspectorDrafts(*state_);
  }
  ImGui::End();
  const auto scene_window = PanelWindowName("nexora.scene");
  if (ImGui::Begin(scene_window.c_str(), nullptr, PanelWindowFlags(*state_))) {
    if (state_->scene_tabs.empty() && scene && workspace) {
      ImGui::BeginDisabled(!file_context_valid || file_external_block || file_busy ||
                           game_running || state_->content_rename_target);
      ImGui::BeginDisabled(!writable);
      if (detail::IconButton("New Scene", detail::EditorIcon::Add, false, "Ctrl+N"))
        BeginSceneFile(*state_, *scene, SceneFileAction::New);
      ImGui::EndDisabled();
      ContinueViewportToolbar();
      if (detail::IconButton("Open Scene...", detail::EditorIcon::Open, false, "Ctrl+O"))
        BeginSceneFile(*state_, *scene, SceneFileAction::Open);
      ImGui::EndDisabled();
    }
    DrawSceneTabs(*state_,
                  tab_context_valid && !file_external_block && !game_running &&
                      state_->scene_file_dialog == State::FileDialog::None &&
                      !state_->scene_file_output && !state_->content_rename_target,
                  workspace && workspace->Writable());
    if (state_->scene_tabs.empty() && scene && workspace)
      ContinueViewportToolbar();
    ImGui::BeginDisabled(scene == nullptr || !scene_editable);
    if (detail::IconButton("Undo", detail::EditorIcon::Undo, false, "Ctrl+Z")) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.undo"));
      state_->scene_save_message =
          ApplySceneUndo(*state_, scene) ? "Undo complete." : "Nothing to undo.";
      state_->scene_save_success = true;
      state_->hierarchy_selection_anchor.reset();
    }
    ContinueViewportToolbar();
    if (detail::IconButton("Redo", detail::EditorIcon::Redo, false, "Ctrl+Shift+Z")) {
      CancelSceneGestures(*state_);
      static_cast<void>(shell.RouteCommand("editor.scene.redo"));
      state_->scene_save_message =
          scene != nullptr && scene->Redo() ? "Redo complete." : "Nothing to redo.";
      state_->scene_save_success = true;
      state_->hierarchy_selection_anchor.reset();
    }
    ContinueViewportToolbar();
    // Dirty computes the document signature; share one observation after Undo/Redo.
    const bool scene_header_dirty = scene && scene->Dirty();
    if (detail::IconButton("Save Scene", detail::EditorIcon::Save, scene_header_dirty, "Ctrl+S") &&
        scene != nullptr) {
      static_cast<void>(shell.RouteCommand("editor.scene.save"));
      state_->scene_save_requested = true;
    }
    ImGui::EndDisabled();
    CaptureSceneToolbarControl(*state_, 6);
    const auto save_item = GImGui->LastItemData;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("Save Scene (Ctrl+S)\n%s%s%s",
                        scene ? (scene_header_dirty ? "Unsaved changes" : "Saved") : "No scene",
                        state_->scene_save_message.empty() ? "" : "\nLast action: ",
                        state_->scene_save_message.c_str());
    GImGui->LastItemData = save_item;
    if (workspace && !workspace->Writable()) {
      ContinueViewportToolbar();
      static_cast<void>(detail::IconButton("Read-only project: scene editing disabled",
                                           detail::EditorIcon::Lock));
    }
    if (scene && state_->scene_tabs.empty()) {
      ContinueViewportToolbar();
      ImGui::AlignTextToFramePadding();
      const auto label = (state_->scene_file_path ? PathLabel(state_->scene_file_path->filename())
                                                  : std::string("Untitled Scene")) +
                         (scene_header_dirty ? " *" : "");
      const auto pos = ImGui::GetCursorScreenPos();
      const auto end = ImVec2(pos.x + std::max(1.0F, ImGui::GetContentRegionAvail().x),
                              pos.y + ImGui::GetTextLineHeight());
      ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, end, end.x, label.c_str(), nullptr,
                                nullptr);
      ImGui::Dummy({std::max(1.0F, end.x - pos.x), ImGui::GetTextLineHeight()});
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", label.c_str());
    }
    if (!state_->scene_save_success && !state_->scene_save_message.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text, detail::ErrorColor());
      ImGui::TextWrapped("%s", state_->scene_save_message.c_str());
      ImGui::PopStyleColor();
    }
    ImGui::Separator();
    ImGui::BeginDisabled(!state_->app_focused || interaction_blocked || state_->scene_drag ||
                         state_->native_scene_drag_origin || state_->native_scene_drag);
    if (detail::IconButton("3D Preview", detail::EditorIcon::Mesh, state_->native_scene_preview)) {
      state_->native_scene_preview = !state_->native_scene_preview;
      CancelSceneGestures(*state_);
    }
    CaptureSceneToolbarControl(*state_, 0);
    ImGui::EndDisabled();
    ContinueViewportToolbar();
    if (scene != nullptr) {
      if (state_->native_scene_preview) {
        state_->scene_markers.clear();
        ImGui::BeginDisabled(scene->Selection().empty() ||
                             state_->native_scene_drag_origin.has_value());
        const bool frame_clicked = detail::SmallIconButton(
            "Frame selected", detail::EditorIcon::FrameSelected, false, "F");
        const auto frame_min = ImGui::GetItemRectMin(), frame_max = ImGui::GetItemRectMax();
        state_->scene_frame_position =
            std::array{(frame_min.x + frame_max.x) * 0.5F, (frame_min.y + frame_max.y) * 0.5F};
        ImGui::EndDisabled();
        ContinueViewportToolbar();
        ImGui::BeginDisabled(state_->native_scene_drag_origin.has_value());
        const bool frame_all_clicked =
            detail::SmallIconButton("Frame all", detail::EditorIcon::FrameAll, false, "Home");
        const auto all_min = ImGui::GetItemRectMin(), all_max = ImGui::GetItemRectMax();
        state_->scene_frame_all_position =
            std::array{(all_min.x + all_max.x) * 0.5F, (all_min.y + all_max.y) * 0.5F};
        ImGui::EndDisabled();
        ContinueViewportToolbar();
        ImGui::BeginDisabled(!state_->app_focused || interaction_blocked ||
                             !state_->native_scene_preview_available ||
                             state_->native_scene_drag_origin || state_->native_scene_drag);
        const bool select_all_clicked =
            detail::SmallIconButton("Select all", detail::EditorIcon::SelectAll, false, "Ctrl+A");
        const auto select_min = ImGui::GetItemRectMin(), select_max = ImGui::GetItemRectMax();
        state_->scene_select_all_position =
            std::array{(select_min.x + select_max.x) * 0.5F, (select_min.y + select_max.y) * 0.5F};
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!state_->app_focused || interaction_blocked ||
                             state_->native_scene_drag_origin || state_->native_scene_drag);
        constexpr std::array tools{NativeSceneTool::Hand, NativeSceneTool::Select,
                                   NativeSceneTool::Move, NativeSceneTool::Rotate,
                                   NativeSceneTool::Scale};
        constexpr std::array tool_labels{"Hand (Q)", "Select", "Move (W)", "Rotate (E)",
                                         "Scale (R)"};
        constexpr std::array tool_icons{detail::EditorIcon::Hand, detail::EditorIcon::Select,
                                        detail::EditorIcon::Move, detail::EditorIcon::Rotate,
                                        detail::EditorIcon::Scale};
        for (std::size_t index = 0; index < tools.size(); ++index) {
          ContinueViewportToolbar();
          if (detail::IconRadioButton(tool_labels[index], tool_icons[index],
                                      state_->native_scene_tool == tools[index])) {
            state_->native_scene_tool = tools[index];
            if (tools[index] == NativeSceneTool::Scale)
              state_->native_scene_local_axes = true;
          }
          const auto tool_min = ImGui::GetItemRectMin(), tool_max = ImGui::GetItemRectMax();
          state_->native_scene_tool_positions[static_cast<std::size_t>(tools[index])] =
              std::array{(tool_min.x + tool_max.x) * 0.5F, (tool_min.y + tool_max.y) * 0.5F};
        }
        ImGui::EndDisabled();
        constexpr std::array snap_steps{0.25, 0.5, 1.0, 2.0, 4.0};
        DrawSceneViewOptions(*state_, true,
                             state_->app_focused && !interaction_blocked &&
                                 !state_->native_scene_drag_origin && !state_->native_scene_drag);
        if (!state_->native_scene_preview_available)
          ImGui::TextUnformatted("Native 3D preview is unavailable on this backend.");
        if (!state_->scene_sprite_status.empty())
          ImGui::TextWrapped("%s", state_->scene_sprite_status.c_str());
        const auto available = ImGui::GetContentRegionAvail();
        ImGui::InvisibleButton(
            "##scene-native-preview", {std::max(available.x, 1.0F), std::max(available.y, 160.0F)},
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                ImGuiButtonFlags_MouseButtonMiddle);
        CaptureCanvasViewport(state_->scene_canvas_viewport, ImGui::GetItemRectMin(),
                              ImGui::GetItemRectMax());
        if (!ImGui::GetCurrentWindow()->Hidden) {
          state_->authoring_scene_draw_list = ImGui::GetWindowDrawList();
          state_->authoring_scene_clip_min = state_->authoring_scene_draw_list->GetClipRectMin();
          state_->authoring_scene_clip_max = state_->authoring_scene_draw_list->GetClipRectMax();
        }
        const auto &io = ImGui::GetIO();
        // Resolve tool input before picking/starting a drag in the same input frame.
        if (state_->app_focused && !interaction_blocked &&
            ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            (ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride) || ImGui::IsItemActive()) &&
            !state_->native_scene_drag_origin && !state_->native_scene_drag && !io.WantTextInput &&
            !io.KeyCtrl && !io.KeyAlt && !io.KeyShift && !io.KeySuper &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
          ApplySceneToolKeys(*state_);
        }
        if (scene_editable && !scene->Selection().empty() && !io.WantTextInput &&
            (ImGui::IsItemHovered() || ImGui::IsItemActive()) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
          static_cast<void>(shell.RouteCommand("editor.scene.delete"));
          DeleteHierarchySelection(*state_, *scene);
          state_->native_scene_drag_origin.reset();
          state_->native_scene_drag_preview.reset();
        }
        if (state_->app_focused && !interaction_blocked && state_->scene_canvas_viewport &&
            !io.KeyAlt && !ImGui::IsKeyDown(ImGuiKey_Space) &&
            state_->native_scene_tool != NativeSceneTool::Hand &&
            ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
          const auto x = static_cast<std::uint32_t>(io.MousePos.x * io.DisplayFramebufferScale.x);
          const auto y = static_cast<std::uint32_t>(io.MousePos.y * io.DisplayFramebufferScale.y);
          const auto &view = *state_->scene_canvas_viewport;
          if (x >= view.x && y >= view.y && x < view.x + view.width && y < view.y + view.height) {
            state_->native_scene_pick = NativeScenePickRequest{x, y, io.KeyCtrl || io.KeyShift};
            if (scene_editable && state_->native_scene_tool != NativeSceneTool::Select)
              state_->native_scene_drag_origin =
                  std::array{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)};
            state_->native_scene_drag_snap_step =
                state_->scene_snap_to_grid ? snap_steps[state_->scene_snap_step_index] : 0.0;
            state_->native_scene_drag_vertical = io.KeyShift;
          }
        }
        const auto drag_snap = io.KeyCtrl ? snap_steps[state_->scene_snap_step_index]
                                          : state_->native_scene_drag_snap_step;
        const auto drag_snap_rotation_scale =
            state_->native_scene_drag_vertical ||
            (io.KeyCtrl && state_->native_scene_tool != NativeSceneTool::Move);
        if (state_->native_scene_drag_origin && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
          CancelSceneGestures(*state_);
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && state_->native_scene_drag_origin) {
          const auto start = *state_->native_scene_drag_origin;
          const auto end_x =
              static_cast<std::int32_t>(io.MousePos.x * io.DisplayFramebufferScale.x);
          const auto end_y =
              static_cast<std::int32_t>(io.MousePos.y * io.DisplayFramebufferScale.y);
          if (std::abs(end_x - start[0]) >= 4 || std::abs(end_y - start[1]) >= 4)
            state_->native_scene_drag = {start[0], start[1],  end_x,
                                         end_y,    drag_snap, drag_snap_rotation_scale};
          state_->native_scene_drag_origin.reset();
        }
        if (state_->native_scene_drag_origin && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          const auto start = *state_->native_scene_drag_origin;
          const auto end_x =
              static_cast<std::int32_t>(io.MousePos.x * io.DisplayFramebufferScale.x);
          const auto end_y =
              static_cast<std::int32_t>(io.MousePos.y * io.DisplayFramebufferScale.y);
          if (std::abs(end_x - start[0]) >= 4 || std::abs(end_y - start[1]) >= 4)
            state_->native_scene_drag_preview = {start[0], start[1],  end_x,
                                                 end_y,    drag_snap, drag_snap_rotation_scale};
        }
        if (state_->app_focused && !interaction_blocked &&
            (ImGui::IsItemHovered() || ImGui::IsItemActive()) &&
            !state_->native_scene_drag_origin && !state_->native_scene_drag && !io.WantTextInput) {
          if (io.MouseWheel != 0.0F || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
              ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
              ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsKeyDown(ImGuiKey_UpArrow) ||
              ImGui::IsKeyDown(ImGuiKey_DownArrow) || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ||
              ImGui::IsKeyDown(ImGuiKey_RightArrow))
            state_->native_scene_follow_selection = false;
          NavigateNativeScene(*state_);
        }
        const bool frame_keyboard =
            !io.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        const bool frame_all =
            frame_all_clicked || (frame_keyboard && ImGui::IsKeyPressed(ImGuiKey_Home, false));
        if (state_->app_focused && !interaction_blocked && !state_->native_scene_drag_origin &&
            !state_->native_scene_drag && state_->native_scene_preview_available &&
            !io.MouseDown[ImGuiMouseButton_Left] && state_->scene_canvas_viewport &&
            (select_all_clicked ||
             (frame_keyboard &&
              ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, ImGuiInputFlags_RouteFocused)))) {
          state_->native_scene_select_all_request = state_->scene_frame_token;
        }
        if (state_->app_focused && !interaction_blocked && !state_->native_scene_drag_origin &&
            !state_->native_scene_drag && !state_->native_scene_select_all_request &&
            state_->native_scene_preview_available && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper &&
            !io.MouseDown[ImGuiMouseButton_Left] && state_->scene_canvas_viewport &&
            (frame_all || frame_clicked ||
             (frame_keyboard && ImGui::IsKeyPressed(ImGuiKey_F, false)))) {
          const auto &view = *state_->scene_canvas_viewport;
          state_->native_scene_follow_selection = !frame_all && !frame_clicked && io.KeyShift;
          if (frame_all) {
            state_->native_scene_frame_all_request = state_->scene_frame_token;
            state_->native_scene_frame_all_apply = state_->scene_frame_token;
          } else {
            static_cast<void>(FrameNativeSceneSelection(
                *state_, *scene, content, meshes, static_cast<double>(view.width) / view.height));
          }
        }
        if (state_->native_scene_follow_selection && state_->app_focused && !interaction_blocked &&
            !state_->native_scene_drag_origin && !state_->native_scene_drag &&
            state_->scene_canvas_viewport) {
          const auto distance = state_->native_scene_orbit.distance;
          const auto &view = *state_->scene_canvas_viewport;
          if (!FrameNativeSceneSelection(*state_, *scene, content, meshes,
                                         static_cast<double>(view.width) / view.height))
            state_->native_scene_follow_selection = false;
          state_->native_scene_orbit.distance = distance;
        }
        AcceptSceneMeshDrop(*state_, *scene, content, meshes, scene_editable,
                            NativeMeshDropPose(*state_));
      } else {
        CancelNativeSceneGesture(*state_);
        DrawSceneOverview(*state_, *scene, scene_editable, content, meshes,
                          state_->app_focused && !interaction_blocked);
      }
    }
  }
  ImGui::End();
  if (!state_->scene_canvas_viewport)
    CancelSceneGestures(*state_);
  bool game_canvas_visible = false;
  if (!play || play->State() != runtime::PlayState::Playing || !state_->app_focused)
    state_->game_input_focused = false;
  const auto game_window = PanelWindowName("nexora.game");
  if (game_running && !state_->game_was_running && !state_->play_memory_open)
    ImGui::SetNextWindowFocus();
  state_->game_was_running = game_running;
  if (ImGui::Begin(game_window.c_str(), nullptr, PanelWindowFlags(*state_))) {
    if (play == nullptr) {
      ImGui::TextDisabled("Play session unavailable.");
    } else {
      if (content &&
          state_->gameplay_project_generation != content->Browser().ProjectGeneration()) {
        if (state_->gameplay_project_generation != 0) {
          state_->gameplay_library.fill(0);
          state_->gameplay_status.clear();
        }
        state_->gameplay_project_generation = content->Browser().ProjectGeneration();
      }
      const auto state = play->State();
      if (state == runtime::PlayState::Stopped) {
        if (detail::IconButton("Play", detail::EditorIcon::Play, false, "Ctrl+P (F5)"))
          state_->play_command = PlayCommand::Start;
        CaptureGameToolbarControl(*state_, 2);
      } else {
        if (detail::IconButton("Stop", detail::EditorIcon::Stop, false, "Ctrl+P (F5)"))
          state_->play_command = PlayCommand::Stop;
        CaptureGameToolbarControl(*state_, 2);
        ContinueViewportToolbar();
        if (state == runtime::PlayState::Playing) {
          if (detail::IconButton("Pause", detail::EditorIcon::Pause, false, "Ctrl+Shift+P (F6)"))
            state_->play_command = PlayCommand::Pause;
          CaptureGameToolbarControl(*state_, 3);
        } else {
          if (detail::IconButton("Resume", detail::EditorIcon::Play, false, "Ctrl+Shift+P (F6)"))
            state_->play_command = PlayCommand::Resume;
          CaptureGameToolbarControl(*state_, 3);
          ContinueViewportToolbar();
          if (detail::IconButton("Step", detail::EditorIcon::Step, false, "Ctrl+Alt+P (F10)"))
            state_->play_command = PlayCommand::Step;
          CaptureGameToolbarControl(*state_, 4);
        }
        ContinueViewportToolbar();
        ImGui::BeginDisabled(scene == nullptr || !writable || !play->CanApplyTransforms() ||
                             interaction_blocked || state_->close_prompt_requested);
        if (detail::IconButton("Apply Changes", detail::EditorIcon::Apply)) {
          state_->play_apply_review = CapturePlayTransformReview(*scene, *play);
          state_->play_apply_open = true;
          state_->game_input_focused = false;
          CancelSceneGestures(*state_);
          state_->play_command =
              state == runtime::PlayState::Playing ? PlayCommand::Pause : PlayCommand::None;
          state_->play_apply_popup_pending = true;
        }
        const auto apply_min = ImGui::GetItemRectMin();
        const auto apply_max = ImGui::GetItemRectMax();
        const ImVec2 apply_center{(apply_min.x + apply_max.x) * 0.5F,
                                  (apply_min.y + apply_max.y) * 0.5F};
        const auto *apply_window = ImGui::GetCurrentWindow();
        if (ImGui::IsItemVisible() && !apply_window->Hidden &&
            apply_window->ClipRect.Contains(apply_center))
          state_->play_apply_position = std::array{apply_center.x, apply_center.y};
        ImGui::EndDisabled();
      }
      ContinueViewportToolbar();
      ImGui::BeginDisabled(state != runtime::PlayState::Stopped || interaction_blocked ||
                           !state_->app_focused);
      if (detail::IconButton("Input bindings###game.input.bindings",
                             detail::EditorIcon::Settings)) {
        state_->game_input_draft = state_->game_input_bindings;
        state_->game_input_binding_error.clear();
        state_->game_input_binding_open = state_->game_input_binding_pending = true;
        state_->play_command = PlayCommand::None;
        CancelSceneGestures(*state_);
        CancelInspectorDrafts(*state_);
      }
      const auto binding_min = ImGui::GetItemRectMin(), binding_max = ImGui::GetItemRectMax();
      state_->game_input_binding_positions[0] = std::array{(binding_min.x + binding_max.x) * 0.5F,
                                                           (binding_min.y + binding_max.y) * 0.5F};
      ImGui::EndDisabled();
      ContinueViewportToolbar(85);
      ImGui::BeginDisabled(interaction_blocked || !state_->app_focused);
      ImGui::SetNextItemWidth(85);
      constexpr std::array labels{"User 0", "User 1", "User 2", "User 3"};
      static_assert(labels.size() == PlayInputBindings::kMaximumUsers);
      const bool users_open =
          ImGui::BeginCombo("###game.input.user", labels[state_->game_input_user]);
      const auto user_min = ImGui::GetItemRectMin(), user_max = ImGui::GetItemRectMax();
      state_->game_input_user_positions[0] =
          std::array{(user_min.x + user_max.x) * .5F, (user_min.y + user_max.y) * .5F};
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Keyboard/mouse owner for this Play session.");
      if (users_open) {
        for (std::uint32_t user = 0; user < labels.size(); ++user) {
          if (ImGui::Selectable(labels[user], user == state_->game_input_user))
            static_cast<void>(SetGameInputUser(user));
          const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
          state_->game_input_user_positions[user + 1] =
              std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
        }
        ImGui::EndCombo();
      }
      ImGui::EndDisabled();
      ContinueViewportToolbar();
      if (detail::SmallIconButton("Host memory###game.host.memory", detail::EditorIcon::Inspect)) {
        state_->play_memory_open = true;
        state_->game_input_focused = false;
      }
      const auto memory_min = ImGui::GetItemRectMin(), memory_max = ImGui::GetItemRectMax();
      state_->play_memory_button =
          std::array{(memory_min.x + memory_max.x) * .5F, (memory_min.y + memory_max.y) * .5F};
      state_->play_memory_button_id = ImGui::GetItemID();
      ContinueViewportToolbar();
      ImGui::BeginDisabled(interaction_blocked || !state_->app_focused);
      if (detail::IconButton("Gameplay library settings", detail::EditorIcon::File)) {
        state_->game_input_focused = false;
        ImGui::OpenPopup("Gameplay library settings");
      }
      ImGui::EndDisabled();
      CaptureGameToolbarControl(*state_, 1);
      const auto library_item = GImGui->LastItemData;
      if (ImGui::BeginPopup("Gameplay library settings")) {
        ImGui::BeginDisabled(game_running || interaction_blocked || !state_->app_focused);
        ImGui::SetNextItemWidth(std::max(
            1.0F, std::min(ImGui::GetFontSize() * 24, ImGui::GetMainViewport()->WorkSize.x - 48)));
        ImGui::InputTextWithHint("Gameplay library", "Optional path within this project",
                                 state_->gameplay_library.data(), state_->gameplay_library.size());
        CaptureGameToolbarControl(*state_, 6);
        ImGui::EndDisabled();
        ImGui::TextWrapped("Relative to this project. Leave blank for inspection-only Play.");
        ImGui::EndPopup();
      }
      GImGui->LastItemData = library_item;
      ContinueViewportToolbar();
      const bool script_build_failed =
          std::string_view(state_->gameplay_status).starts_with("Game build tool failed:");
      ImGui::BeginDisabled(interaction_blocked || !state_->app_focused);
      if (detail::IconButton(
              state_->game_input_focused ? "Play diagnostics: input captured###game.diagnostics"
              : script_build_failed
                  ? "Play diagnostics: script build error details###game.diagnostics"
                  : "Play diagnostics and input help###game.diagnostics",
              detail::EditorIcon::Info, state_->game_input_focused, "Escape: release input")) {
        state_->game_input_focused = false;
        ImGui::OpenPopup("Play diagnostics and input help");
      }
      ImGui::EndDisabled();
      CaptureGameToolbarControl(*state_, 0);
      ContinueViewportToolbar(ImGui::GetFontSize() * 9);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(state == runtime::PlayState::Stopped   ? "Stopped"
                             : state == runtime::PlayState::Playing ? "Playing"
                                                                    : "Paused");
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip(
            "%s", state == runtime::PlayState::Paused ? PauseReasonLabel(play->LastPauseReason())
                  : state_->game_input_focused        ? "Game input captured; Escape releases"
                                                      : "Click the Game canvas to capture input");
      if (game_running && state_->game_two_d_available) {
        ContinueViewportToolbar(ImGui::GetFontSize() * 4);
        ImGui::BeginDisabled(interaction_blocked);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
        const bool open =
            ImGui::BeginCombo("###game.view", state_->game_two_d_selected ? "2D" : "3D");
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->game_view_combo = std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Game view: 3D / 2D");
        if (open) {
          for (unsigned choice = 0; choice < 2; ++choice) {
            if (ImGui::Selectable(choice ? "2D" : "3D",
                                  state_->game_two_d_selected == bool(choice))) {
              state_->game_two_d_selected = choice != 0;
              state_->game_input_focused = false;
            }
            const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            // A newly opened combo submits items during its hidden size-measurement frame.
            // Those temporary coordinates are not interactive and may move before first render.
            if (!ImGui::GetCurrentWindow()->Hidden && ImGui::IsItemVisible() &&
                !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled))
              state_->game_view_options[choice] = std::array{(a.x + b.x) * .5F, (a.y + b.y) * .5F};
          }
          ImGui::EndCombo();
        }
        ImGui::EndDisabled();
      }
      const bool two_d = state_->game_two_d_available && state_->game_two_d_selected;
      if (game_running && !two_d) {
        const auto label = [](runtime::Id camera) {
          return camera ? "Camera #" + std::to_string(camera) : std::string("Automatic");
        };
        ImGui::BeginDisabled(interaction_blocked);
        ImGui::PushID(std::to_string(state_->game_camera_generation).c_str());
        const float camera_width = ImGui::GetFontSize() * 12;
        ContinueViewportToolbar(camera_width);
        ImGui::SetNextItemWidth(camera_width);
        const bool open =
            ImGui::BeginCombo("###game.camera", label(state_->game_camera_selection).c_str());
        const auto minimum = ImGui::GetItemRectMin(), maximum = ImGui::GetItemRectMax();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Preview camera");
        state_->game_camera_combo_position =
            std::array{(minimum.x + maximum.x) * 0.5F, (minimum.y + maximum.y) * 0.5F};
        if (open) {
          ImGuiListClipper cameras;
          cameras.Begin(static_cast<int>(game_cameras.size() + 1));
          while (cameras.Step())
            for (int index = cameras.DisplayStart; index < cameras.DisplayEnd; ++index) {
              const auto camera =
                  index == 0 ? 0 : game_cameras[static_cast<std::size_t>(index - 1)];
              ImGui::PushID(std::to_string(camera).c_str());
              if (ImGui::Selectable(label(camera).c_str(), state_->game_camera_selection == camera))
                state_->game_camera_selection = camera;
              const auto item_min = ImGui::GetItemRectMin(), item_max = ImGui::GetItemRectMax();
              state_->game_camera_positions.push_back(
                  {camera, {(item_min.x + item_max.x) * 0.5F, (item_min.y + item_max.y) * 0.5F}});
              ImGui::PopID();
            }
          ImGui::EndCombo();
        }
        ImGui::PopID();
        ImGui::EndDisabled();
      }
      const auto &snapshot = play_snapshot;
      const auto toolbar_item = GImGui->LastItemData;
      if (ImGui::BeginPopup("Play diagnostics and input help")) {
        const auto popup_position = ImGui::GetWindowPos(), popup_size = ImGui::GetWindowSize();
        state_->game_diagnostics_rect =
            std::array{popup_position.x, popup_position.y, popup_position.x + popup_size.x,
                       popup_position.y + popup_size.y};
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() +
                               std::max(1.0F, std::min(ImGui::GetFontSize() * 28,
                                                       ImGui::GetMainViewport()->WorkSize.x - 48)));
        ImGui::TextUnformatted("Play diagnostics");
        if (script_build_failed) {
          ImGui::SeparatorText("Script build error");
          ImGui::TextWrapped("Complete compiler output is also available in Console.");
          const float width = std::max(
              1.0F, std::min(ImGui::GetFontSize() * 36, ImGui::GetMainViewport()->WorkSize.x - 48));
          ImGui::BeginChild("##play-script-build-error",
                            {width, ImGui::GetTextLineHeightWithSpacing() * 8},
                            ImGuiChildFlags_Borders);
          ImGui::TextWrapped("%s", state_->gameplay_status.c_str());
          ImGui::EndChild();
        }
        ImGui::Text("Fixed ticks: %llu | Steps: %llu | Callback failures: %llu",
                    static_cast<unsigned long long>(play->Stats().fixed_ticks),
                    static_cast<unsigned long long>(play->Stats().manual_steps),
                    static_cast<unsigned long long>(play->Stats().crashes));
        ImGui::Text("Play World entities: %zu", snapshot.entities.size());
        ImGui::TextWrapped("Click a playing Game canvas to capture input. Escape releases input.");
        ImGui::TextWrapped("F5: Play/Stop | F6: Pause/Resume | F10: Step while paused");
        if (state_->game_two_d_available && state_->game_two_d_selected)
          ImGui::TextWrapped("2D Play camera; assets frozen at Play start.");
        if (state == runtime::PlayState::Paused)
          ImGui::TextWrapped("Paused: %s", PauseReasonLabel(play->LastPauseReason()));
        ImGui::SeparatorText("Inspect Play entities");
        ImGui::BeginChild("##play-diagnostic-entities",
                          {0, ImGui::GetTextLineHeightWithSpacing() * 7}, ImGuiChildFlags_Borders);
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(snapshot.entities.size()));
        while (clipper.Step())
          for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
            const auto &entity = snapshot.entities[static_cast<std::size_t>(index)];
            char text[192];
            std::snprintf(text, sizeof(text), "#%llu  world (%.2f, %.2f, %.2f)%s%s%s",
                          static_cast<unsigned long long>(entity.id), entity.world_transform.x,
                          entity.world_transform.y, entity.world_transform.z,
                          entity.camera ? " Camera" : "", entity.light ? " Light" : "",
                          entity.mesh_renderer ? " Mesh" : "");
            const auto label = std::string(text) + "###play.entity";
            ImGui::PushID(std::to_string(entity.id).c_str());
            if (ImGui::Selectable(label.c_str(), state_->play_inspection_entity == entity.id)) {
              state_->play_inspection_entity = entity.id;
              state_->inspect_play_selection = true;
            }
            if (index == 0)
              CaptureGameToolbarControl(*state_, 5);
            ImGui::PopID();
          }
        ImGui::EndChild();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
      }
      GImGui->LastItemData = toolbar_item;
      if (script_build_failed)
        ImGui::TextWrapped("Script build failed. See the information button for details.");
      else if (!state_->gameplay_status.empty())
        ImGui::TextWrapped("%s", state_->gameplay_status.c_str());
      if (!state_->game_input_binding_status.empty())
        ImGui::TextWrapped("%s", state_->game_input_binding_status.c_str());
      ImGui::Separator();
      if (game_running && two_d) {
        if (!state_->game_two_d_status.empty())
          ImGui::TextWrapped("%s", state_->game_two_d_status.c_str());
        const auto position = ImGui::GetCursorScreenPos();
        const ImVec2 size{std::max(ImGui::GetContentRegionAvail().x, 1.0F), 180.0F};
        CaptureCanvasViewport(state_->game_two_d_viewport, position,
                              {position.x + size.x, position.y + size.y});
        auto *list = ImGui::GetWindowDrawList();
        state_->game_two_d_draw_list = list;
        state_->game_two_d_clip_min = {std::max(position.x, list->GetClipRectMin().x),
                                       std::max(position.y, list->GetClipRectMin().y)};
        state_->game_two_d_clip_max = {std::min(position.x + size.x, list->GetClipRectMax().x),
                                       std::min(position.y + size.y, list->GetClipRectMax().y)};
        if (const auto scene_view = NativeScenePreviewViewport();
            scene_view && state_->game_two_d_viewport &&
            Nexora::Presentation::SceneViewportsOverlap(*scene_view, *state_->game_two_d_viewport))
          state_->overlapping_native_views = true;
        list->AddRectFilled(position, {position.x + size.x, position.y + size.y},
                            IM_COL32(10, 20, 41, 255));
        ImGui::InvisibleButton("##game-2d-preview", size);
      } else if (game_running && state_->native_game_available &&
                 (!NativeScenePreviewViewport() || state_->concurrent_native_views)) {
        if (!state_->native_game_status.empty())
          ImGui::TextWrapped("%s", state_->native_game_status.c_str());
        const auto available = ImGui::GetContentRegionAvail();
        const auto position = ImGui::GetCursorScreenPos();
        const ImVec2 size{std::max(available.x, 1.0F), 180.0F};
        std::optional<Nexora::Presentation::SceneViewport> candidate;
        CaptureCanvasViewport(candidate, position, {position.x + size.x, position.y + size.y});
        const auto scene_view = NativeScenePreviewViewport();
        if (candidate && scene_view &&
            Nexora::Presentation::SceneViewportsOverlap(*candidate, *scene_view)) {
          // Suppress both native draws so one cannot overwrite the other window's UI fallback.
          state_->overlapping_native_views = true;
          ImGui::TextWrapped("Separate the Scene and Game previews to display both in 3D.");
          DrawPlayOverview(snapshot);
        } else {
          ImGui::InvisibleButton("##game-native-preview", size);
          // First-use sizing can submit widgets while excluding this hidden window's draw list.
          // An owning Scene image must never be published for that measurement-only canvas.
          if (!ImGui::GetCurrentWindow()->Hidden) {
            state_->native_game_viewport = candidate;
            state_->game_native_draw_list = ImGui::GetWindowDrawList();
            state_->game_native_clip_min = state_->game_native_draw_list->GetClipRectMin();
            state_->game_native_clip_max = state_->game_native_draw_list->GetClipRectMax();
          }
        }
      } else {
        if (game_running)
          ImGui::TextWrapped("%s",
                             !state_->native_game_available
                                 ? "Native Game View is unavailable on this backend."
                                 : "Hide the Scene 3D canvas to render Game View in this window.");
        DrawPlayOverview(snapshot);
      }
      game_canvas_visible = game_running;
      const bool capture_allowed = play->State() == runtime::PlayState::Playing &&
                                   state_->app_focused && !interaction_blocked &&
                                   !state_->close_prompt_requested;
      const bool canvas_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
      const bool canvas_hovered = ImGui::IsItemHovered();
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
      state_->game_canvas_hovered = canvas_hovered;
      state_->game_canvas_clicked = canvas_clicked;
      state_->game_capture_allowed = capture_allowed;
#endif
      if (capture_allowed) {
        if (canvas_clicked) {
          state_->game_input_focused = true;
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
          ++state_->game_capture_requests;
#endif
          ImGui::GetIO().ClearInputKeys();
        } else if (!canvas_hovered) {
          state_->game_input_focused = false;
        }
      }
    }
  }
  ImGui::End();
  if (!game_canvas_visible)
    state_->game_input_focused = false;
  if (state_->play_memory_open) {
    ImGui::SetNextWindowSize({590, 330}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {.5F, .5F});
    if (ImGui::Begin("Play host memory###nexora.play.memory", &state_->play_memory_open,
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking)) {
      auto &text = state_->play_memory_text;
      text = "Play host allocation payload (bytes)\n";
      text +=
          "Excludes allocator/map overhead, process RSS, native/GPU and non-host resources.\n\n";
      if (!state_->play_memory)
        text += "Observation unavailable for the current project/session.";
      else {
        const auto &value = *state_->play_memory;
        text += "Play session: " + std::to_string(value.play_generation) + "\n";
        text += game_running
                    ? (play->State() == runtime::PlayState::Paused ? "Paused\n" : "Playing\n")
                    : "Stopped\n";
        const auto counters = [&](const PlayHostAllocationCounters &c, bool completed) {
          text += completed ? "Reclaimed: " : "Live: ";
          text += std::to_string(completed ? c.reclaimed_allocations : c.live_allocations) +
                  " allocations | " + std::to_string(completed ? c.reclaimed_bytes : c.live_bytes) +
                  " payload bytes\nPeak: " + std::to_string(c.peak_allocations) +
                  " allocations | " + std::to_string(c.peak_bytes) +
                  " payload bytes\nRejected: " + std::to_string(c.rejected_allocations) +
                  " allocations | " + std::to_string(c.rejected_deallocations) + " deallocations\n";
        };
        if (value.current)
          counters(*value.current, false);
        else
          text += "Current: no loaded gameplay module.\n";
        text += "\nLast teardown: ";
        if (value.last_teardown) {
          text += "completed\n";
          counters(*value.last_teardown, true);
        } else
          text += "unavailable for this project.\n";
      }
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(text.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::End();
  }
  const auto console_window = PanelWindowName("nexora.console");
  if (ImGui::Begin(console_window.c_str(), nullptr, PanelWindowFlags(*state_))) {
    if (console == nullptr) {
      ImGui::Text("Last command: %.*s", static_cast<int>(shell.LastCommand().size()),
                  shell.LastCommand().data());
    } else {
      state_->console_filter.Draw("Filter###editor.console.filter", 220.0F);
      ImGui::SameLine();
      constexpr const char *levels[] = {"All", "Info+", "Warning+", "Error+"};
      ImGui::SetNextItemWidth(110.0F);
      ImGui::Combo("Severity###editor.console.severity", &state_->console_min_severity, levels, 4);
      auto live_records = state_->console_display_paused ? std::vector<runtime::RuntimeLogRecord>{}
                                                         : console->Snapshot();
      const auto control_position = [&](std::size_t control) {
        const auto min = ImGui::GetItemRectMin();
        const auto max = ImGui::GetItemRectMax();
        state_->console_control_positions[control] =
            std::array{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
      };
      if (detail::IconButton(
              state_->console_display_paused ? "Resume display###editor.console.pause"
                                             : "Pause display###editor.console.pause",
              state_->console_display_paused ? detail::EditorIcon::Play : detail::EditorIcon::Pause,
              state_->console_display_paused)) {
        state_->console_display_paused = !state_->console_display_paused;
        if (state_->console_display_paused)
          state_->console_frozen_records = std::move(live_records);
        else {
          state_->console_frozen_records.clear();
          live_records = console->Snapshot();
        }
      }
      control_position(0);
      ImGui::SameLine();
      if (detail::IconButton("Clear view###editor.console.clear", detail::EditorIcon::Clear)) {
        // Capture every record present at the click, including records hidden by filters/pause.
        const auto current = console->Snapshot();
        if (!current.empty())
          state_->console_clear_sequence = current.back().sequence;
        state_->console_frozen_records.clear();
      }
      control_position(1);
      const auto &records =
          state_->console_display_paused ? state_->console_frozen_records : live_records;
      std::vector<const runtime::RuntimeLogRecord *> visible;
      visible.reserve(records.size());
      const auto minimum = static_cast<runtime::RuntimeLogSeverity>(state_->console_min_severity);
      for (const auto &record : records) {
        if (record.sequence <= state_->console_clear_sequence || record.severity < minimum)
          continue;
        const std::string searchable = record.category + " " + record.source + " " + record.message;
        if (state_->console_filter.PassFilter(searchable.c_str()))
          visible.push_back(&record);
      }
      state_->console_visible_count = visible.size();
      if (!visible.empty())
        state_->console_first_visible_sequence = visible.front()->sequence;
      ImGui::Text("%zu visible | %zu %s | %llu dropped", visible.size(), records.size(),
                  state_->console_display_paused ? "captured (paused)" : "retained",
                  static_cast<unsigned long long>(console->DroppedCount()));
      ImGui::BeginChild("Records###editor.console.records", ImVec2(0, 0), ImGuiChildFlags_Borders);
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(visible.size()));
      while (clipper.Step()) {
        for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
          const auto &record = *visible[static_cast<std::size_t>(index)];
          const char *label = "Info";
          if (record.severity == runtime::RuntimeLogSeverity::Trace)
            label = "Trace";
          else if (record.severity == runtime::RuntimeLogSeverity::Warning)
            label = "Warning";
          else if (record.severity == runtime::RuntimeLogSeverity::Error)
            label = "Error";
          else if (record.severity == runtime::RuntimeLogSeverity::Fatal)
            label = "Fatal";
          std::string row = "[" + std::to_string(record.timestamp_nanoseconds / 1000000) + " ms] " +
                            label + " " + record.category + " (" + record.source +
                            "): " + record.message;
          std::replace(row.begin(), row.end(), '\n', ' ');
          std::replace(row.begin(), row.end(), '\r', ' ');
          ImGui::PushID(static_cast<int>(record.sequence));
          if (record.severity >= runtime::RuntimeLogSeverity::Error)
            ImGui::PushStyleColor(ImGuiCol_Text, detail::ErrorColor());
          else if (record.severity == runtime::RuntimeLogSeverity::Warning)
            ImGui::PushStyleColor(ImGuiCol_Text, detail::WarningColor());
          ImGui::Selectable(row.c_str());
          if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", row.c_str());
          if (record.severity >= runtime::RuntimeLogSeverity::Warning)
            ImGui::PopStyleColor();
          ImGui::PopID();
        }
      }
      ImGui::EndChild();
    }
  }
  ImGui::End();
  const auto profiler_window = PanelWindowName("nexora.profiler");
  if (ImGui::Begin(profiler_window.c_str(), nullptr, PanelWindowFlags(*state_))) {
    if (profile == nullptr) {
      ImGui::TextDisabled("Frame capture unavailable.");
    } else {
      ImGui::SeparatorText("Live capture");
      bool capturing = profile->Capturing();
      if (ImGui::Checkbox("Capture", &capturing))
        profile->SetCapturing(capturing);
      const auto capture_min = ImGui::GetItemRectMin(), capture_max = ImGui::GetItemRectMax();
      state_->profile_capture_position = std::array{(capture_min.x + capture_max.x) * 0.5F,
                                                    (capture_min.y + capture_max.y) * 0.5F};
      ImGui::SameLine();
      if (detail::IconButton("Clear", detail::EditorIcon::Clear))
        profile->Clear();
      const auto memory_clear_min = ImGui::GetItemRectMin(),
                 memory_clear_max = ImGui::GetItemRectMax();
      state_->profile_clear_position = std::array{(memory_clear_min.x + memory_clear_max.x) * 0.5F,
                                                  (memory_clear_min.y + memory_clear_max.y) * 0.5F};
      state_->profile_memory = profile->ProcessMemory();
      state_->profile_mesh_memory = profile->MeshMemory();
      state_->profile_gpu = profile->GpuTiming();
      const auto samples = profile->Samples();
      ImGui::SameLine();
      ImGui::BeginDisabled(samples.empty() || !workspace || !workspace->Writable() ||
                           interaction_blocked || state_->close_prompt_requested);
      if (detail::IconButton("Export CSV", detail::EditorIcon::Export))
        state_->profile_export_requested = true;
      const auto export_min = ImGui::GetItemRectMin();
      const auto export_max = ImGui::GetItemRectMax();
      state_->profile_export_position =
          std::array{(export_min.x + export_max.x) * 0.5F, (export_min.y + export_max.y) * 0.5F};
      ImGui::SameLine();
      if (detail::IconButton("Export JSON###editor.profiler.export-json",
                             detail::EditorIcon::Export))
        state_->profile_json_export_requested = true;
      const auto json_min = ImGui::GetItemRectMin();
      const auto json_max = ImGui::GetItemRectMax();
      state_->profile_json_export_position =
          std::array{(json_min.x + json_max.x) * 0.5F, (json_min.y + json_max.y) * 0.5F};
      ImGui::EndDisabled();
      ImGui::BeginDisabled(!workspace || interaction_blocked || state_->close_prompt_requested);
      if (detail::IconButton("Import CSV###editor.profiler.import-csv", detail::EditorIcon::Import))
        state_->profile_csv_import_requested = true;
      const auto import_min = ImGui::GetItemRectMin(), import_max = ImGui::GetItemRectMax();
      state_->profile_csv_import_position =
          std::array{(import_min.x + import_max.x) * 0.5F, (import_min.y + import_max.y) * 0.5F};
      ImGui::SameLine();
      if (detail::IconButton("Import JSON###editor.profiler.import-json",
                             detail::EditorIcon::Import))
        state_->profile_json_import_requested = true;
      const auto json_import_min = ImGui::GetItemRectMin();
      const auto json_import_max = ImGui::GetItemRectMax();
      state_->profile_json_import_position =
          std::array{(json_import_min.x + json_import_max.x) * 0.5F,
                     (json_import_min.y + json_import_max.y) * 0.5F};
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->imported_profile);
      if (detail::IconButton("Clear imported###editor.profiler.clear-import",
                             detail::EditorIcon::Clear))
        state_->imported_profile.reset();
      const auto clear_min = ImGui::GetItemRectMin(), clear_max = ImGui::GetItemRectMax();
      state_->profile_import_clear_position =
          std::array{(clear_min.x + clear_max.x) * 0.5F, (clear_min.y + clear_max.y) * 0.5F};
      ImGui::EndDisabled();
      ImGui::EndDisabled();
      const auto memory_position = [&](std::size_t index) {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->memory_control_positions[index] =
            std::array{(low.x + high.x) * 0.5F, (low.y + high.y) * 0.5F};
      };
      ImGui::BeginDisabled(!workspace || !workspace->Writable() || interaction_blocked ||
                           state_->close_prompt_requested || profile->MemorySamples().empty());
      if (detail::IconButton("Export memory", detail::EditorIcon::Export))
        state_->memory_export_requested = true;
      memory_position(0);
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(!workspace || interaction_blocked || state_->close_prompt_requested);
      if (detail::IconButton("Import memory", detail::EditorIcon::Import))
        state_->memory_import_requested = true;
      memory_position(1);
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->imported_memory);
      if (detail::IconButton("Clear memory import", detail::EditorIcon::Clear))
        state_->imported_memory.reset();
      memory_position(2);
      ImGui::EndDisabled();
      ImGui::EndDisabled();
      if (!state_->profile_export_status.empty())
        ImGui::TextWrapped("%s", state_->profile_export_status.c_str());
      ImGui::Text("%zu frames retained | %llu older frames dropped", samples.size(),
                  static_cast<unsigned long long>(profile->DroppedCount()));
      ImGui::TextDisabled("Editor frame processing: wall time after BeginFrame, before Present.");
      ImGui::TextDisabled("Wall-time exports remain separate from native GPU measurements.");
      const auto plot = [](std::span<const FrameSample> values_to_plot, const char *label) {
        if (values_to_plot.empty())
          return;
        std::vector<float> values;
        values.reserve(values_to_plot.size());
        double average = 0.0;
        double peak = 0.0;
        float maximum = 1.0F;
        for (const auto &sample : values_to_plot) {
          values.push_back(static_cast<float>(
              std::min(sample.cpu_ms, static_cast<double>(std::numeric_limits<float>::max()))));
          average += (sample.cpu_ms - average) / static_cast<double>(values.size());
          peak = std::max(peak, sample.cpu_ms);
          maximum = std::max(maximum, values.back());
        }
        ImGui::Text("Latest %.2f ms | Average %.2f ms | Peak %.2f ms", values_to_plot.back().cpu_ms,
                    average, peak);
        ImGui::PlotLines(label, values.data(), static_cast<int>(values.size()), 0, nullptr, 0.0F,
                         maximum, ImVec2(-1.0F, 120.0F));
      };
      plot(samples, "Frame processing (ms)");
      ImGui::SeparatorText("Completed native GPU timing (live)");
      const auto gpu = state_->profile_gpu;
      const auto gpu_source_name = [](GpuProfileSource source) {
        if (source == GpuProfileSource::VulkanTimestamps)
          return "Vulkan timestamp queries";
        if (source == GpuProfileSource::Dx12Timestamps)
          return "DX12 timestamp queries";
        if (source == GpuProfileSource::MetalCommandBuffer)
          return "Metal command-buffer timings";
        return "Unavailable";
      };
      const auto gpu_position = [&](std::size_t index) {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->gpu_control_positions[index] =
            std::array{(low.x + high.x) * 0.5F, (low.y + high.y) * 0.5F};
      };
      ImGui::BeginDisabled(!workspace || !workspace->Writable() || interaction_blocked ||
                           state_->close_prompt_requested || profile->GpuSamples().empty());
      if (detail::IconButton("Export GPU", detail::EditorIcon::Export))
        state_->gpu_export_requested = true;
      gpu_position(0);
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(!workspace || interaction_blocked || state_->close_prompt_requested);
      if (detail::IconButton("Import GPU", detail::EditorIcon::Import))
        state_->gpu_import_requested = true;
      gpu_position(1);
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->imported_gpu);
      if (detail::IconButton("Clear GPU import", detail::EditorIcon::Clear))
        state_->imported_gpu.reset();
      gpu_position(2);
      ImGui::EndDisabled();
      ImGui::EndDisabled();
      state_->mesh_export_allowed = state_->mesh_capture_allowed && workspace->Writable() &&
                                    !profile->MeshMemorySamples().empty();
      if (!state_->mesh_export_allowed)
        state_->mesh_memory_export_request.reset();
      const auto mesh_position = [&](std::size_t index) {
        state_->mesh_memory_control_ids[index] = ImGui::GetItemID();
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->mesh_memory_control_positions[index] =
            std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      };
      ImGui::BeginDisabled(!state_->mesh_export_allowed);
      if (detail::IconButton("Export mesh memory", detail::EditorIcon::Export))
        state_->mesh_memory_export_request =
            MeshMemoryCaptureRequest{workspace->Project().id, workspace->Root()};
      mesh_position(0);
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->mesh_capture_allowed);
      if (detail::IconButton("Import mesh memory", detail::EditorIcon::Import))
        state_->mesh_memory_import_request =
            MeshMemoryCaptureRequest{workspace->Project().id, workspace->Root()};
      mesh_position(1);
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->imported_mesh_memory);
      if (detail::IconButton("Clear mesh import", detail::EditorIcon::Clear))
        state_->imported_mesh_memory.reset();
      mesh_position(2);
      ImGui::EndDisabled();
      ImGui::EndDisabled();
      ImGui::Text("Source: %s%s", gpu_source_name(gpu.source),
                  gpu.software_rasterizer ? " (software rasterizer)" : "");
      if (gpu.milliseconds)
        ImGui::Text("Completed submission %llu: %.3f ms",
                    static_cast<unsigned long long>(gpu.completed_submission), *gpu.milliseconds);
      else
        ImGui::TextDisabled("Latest completed timing unavailable.");
      if (gpu.observed_peak_ms)
        ImGui::Text("Observed peak since Clear: %.3f ms", *gpu.observed_peak_ms);
      ImGui::Text("%zu GPU intervals retained | %llu older intervals dropped",
                  profile->GpuSamples().size(),
                  static_cast<unsigned long long>(profile->GpuDroppedCount()));
      ImGui::TextDisabled(
          "Native command-buffer interval; delayed completion, not display latency or CPU time.");
      ImGui::TextDisabled("Capture pauses recording; Clear starts a fresh GPU history.");
      const auto gpu_plot = [](std::span<const GpuProfileSample> gpu_samples, const char *label) {
        if (gpu_samples.empty())
          return;
        double maximum = 1;
        for (const auto &sample : gpu_samples)
          if (sample.milliseconds)
            maximum = std::max(maximum, *sample.milliseconds);
        const auto low = ImGui::GetCursorScreenPos();
        const ImVec2 size(std::max(1.0F, ImGui::GetContentRegionAvail().x), 90);
        ImGui::InvisibleButton(label, size);
        auto *draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y),
                            ImGui::GetColorU32(ImGuiCol_FrameBg));
        const auto first = gpu_samples.front().submission;
        const double range =
            static_cast<double>(std::max<std::uint64_t>(1, gpu_samples.back().submission - first));
        std::optional<ImVec2> previous;
        for (const auto &sample : gpu_samples) {
          if (!sample.milliseconds) {
            previous.reset();
            continue;
          }
          const ImVec2 point(
              low.x + static_cast<float>(static_cast<double>(sample.submission - first) / range) *
                          (size.x - 1),
              low.y + (1 - static_cast<float>(*sample.milliseconds / maximum)) * (size.y - 1));
          if (previous)
            draw->AddLine(*previous, point, ImGui::GetColorU32(ImGuiCol_PlotLines));
          draw->AddCircleFilled(point, 2, ImGui::GetColorU32(ImGuiCol_PlotLines));
          previous = point;
        }
      };
      gpu_plot(profile->GpuSamples(), "GPU intervals###editor.profiler.gpu-plot");
      if (state_->imported_gpu) {
        const auto &imported = *state_->imported_gpu;
        ImGui::SeparatorText("Imported GPU timing (static)");
        ImGui::Text("Source: %s%s", gpu_source_name(imported.source),
                    imported.software_rasterizer ? " (software rasterizer)" : "");
        ImGui::Text("%zu intervals retained | %llu older intervals dropped",
                    imported.samples.size(),
                    static_cast<unsigned long long>(imported.older_samples_dropped));
        std::optional<double> peak;
        for (const auto &sample : imported.samples)
          if (sample.milliseconds)
            peak = std::max(peak.value_or(0), *sample.milliseconds);
        if (peak)
          ImGui::Text("Retained peak: %.3f ms", *peak);
        else
          ImGui::TextDisabled("Retained GPU timing unavailable.");
        ImGui::TextDisabled("Native command-buffer interval; export project is a destination.");
        gpu_plot(imported.samples, "Imported GPU intervals###editor.profiler.imported-gpu-plot");
      }
      ImGui::SeparatorText("Process resident memory (live)");
      const auto memory = state_->profile_memory;
      if (memory.resident_bytes)
        ImGui::Text("Latest %llu bytes", static_cast<unsigned long long>(*memory.resident_bytes));
      else
        ImGui::TextDisabled("Latest unavailable: no successful current observation.");
      if (memory.observed_peak_bytes)
        ImGui::Text("Observed peak %llu bytes",
                    static_cast<unsigned long long>(*memory.observed_peak_bytes));
      ImGui::TextDisabled("Current process RSS / working set, including shared resident pages.");
      ImGui::TextDisabled(
          "250 ms sampling; Capture pauses observations; Clear resets observed peak.");
      ImGui::TextDisabled("Process-wide across projects; excludes GPU/allocator accounting.");
      const auto memory_plot = [](std::span<const ProcessMemorySample> history,
                                  std::uint64_t dropped, const char *label) {
        ImGui::Text("%zu memory attempts retained | %llu older attempts dropped", history.size(),
                    static_cast<unsigned long long>(dropped));
        if (history.empty())
          return;
        std::optional<double> retained_peak;
        std::size_t unavailable = 0;
        for (const auto &sample : history) {
          if (sample.resident_bytes)
            retained_peak =
                std::max(retained_peak.value_or(0), static_cast<double>(*sample.resident_bytes));
          else
            ++unavailable;
        }
        ImGui::Text("%.0f ms since first observation | %zu unavailable attempts",
                    history.back().elapsed_ms, unavailable);
        if (retained_peak)
          ImGui::Text("%s | peak in retained samples %.2f MiB", label,
                      *retained_peak / (1024 * 1024));
        else
          ImGui::TextDisabled("%s | retained peak unavailable", label);
        const double maximum = std::max(1.0, retained_peak.value_or(0));
        ImGui::TextDisabled(
            "Horizontal axis: elapsed time, including pause gaps. Missing reads break the line.");
        ImGui::PushID(label);
        const auto low = ImGui::GetCursorScreenPos();
        const ImVec2 size(std::max(1.0F, ImGui::GetContentRegionAvail().x), 90);
        ImGui::InvisibleButton("memory-plot", size);
        auto *draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(low, ImVec2(low.x + size.x, low.y + size.y),
                            ImGui::GetColorU32(ImGuiCol_FrameBg));
        const double first = history.front().elapsed_ms;
        const double range = std::max(1.0, history.back().elapsed_ms - first);
        std::optional<ImVec2> previous;
        for (const auto &sample : history) {
          if (!sample.resident_bytes) {
            previous.reset();
            continue;
          }
          const ImVec2 point(
              low.x + static_cast<float>((sample.elapsed_ms - first) / range) * (size.x - 1),
              low.y +
                  (1 - static_cast<float>(static_cast<double>(*sample.resident_bytes) / maximum)) *
                      (size.y - 1));
          if (previous)
            draw->AddLine(*previous, point, ImGui::GetColorU32(ImGuiCol_PlotLines));
          draw->AddCircleFilled(point, 2, ImGui::GetColorU32(ImGuiCol_PlotLines));
          previous = point;
        }
        ImGui::PopID();
      };
      memory_plot(profile->MemorySamples(), profile->MemoryDroppedCount(), "Resident memory (MiB)");
      ImGui::SeparatorText("Retained mesh memory (live)");
      const auto mesh_memory = state_->profile_mesh_memory;
      if (mesh_memory.native_allocation_bytes) {
        ImGui::Text("Native allocations: %llu bytes | CPU key payloads: %llu bytes",
                    static_cast<unsigned long long>(*mesh_memory.native_allocation_bytes),
                    static_cast<unsigned long long>(*mesh_memory.cpu_key_payload_bytes));
        ImGui::Text("Observed peaks: native %llu bytes | CPU keys %llu bytes",
                    static_cast<unsigned long long>(*mesh_memory.observed_peak_native_bytes),
                    static_cast<unsigned long long>(*mesh_memory.observed_peak_cpu_bytes));
      } else {
        ImGui::TextDisabled("Latest unavailable: no retained-mesh observation.");
        if (mesh_memory.observed_peak_native_bytes)
          ImGui::Text("Observed peak native allocation: %llu bytes",
                      static_cast<unsigned long long>(*mesh_memory.observed_peak_native_bytes));
      }
      ImGui::TextDisabled("Source: Presentation allocations owned by the current native surface.");
      ImGui::TextDisabled("Includes retained mesh buffers; excludes textures, frame uploads and "
                          "total device VRAM.");
      ImGui::TextDisabled(
          "CPU key payloads exclude allocator overhead; separate from process resident memory.");
      ImGui::TextDisabled("250 ms sampling; Capture/Clear affect live observations; mesh file "
                          "actions are explicit.");
      const auto mesh_plot = [](std::span<const MeshMemorySample> mesh_history,
                                std::uint64_t dropped, const char *id) {
        ImGui::PushID(id);
        ImGui::Text("%zu mesh-memory observations retained | %llu older observations dropped",
                    mesh_history.size(), static_cast<unsigned long long>(dropped));
        if (!mesh_history.empty()) {
          std::uint64_t maximum_bytes = 1;
          for (const auto &sample : mesh_history)
            if (sample.native_allocation_bytes)
              maximum_bytes = std::max(
                  {maximum_bytes, *sample.native_allocation_bytes, *sample.cpu_key_payload_bytes});
          ImGui::TextDisabled("Plot scale: 0-%llu bytes",
                              static_cast<unsigned long long>(maximum_bytes));
          const auto low = ImGui::GetCursorScreenPos();
          const ImVec2 size(std::max(1.F, ImGui::GetContentRegionAvail().x), 90);
          ImGui::InvisibleButton("mesh-memory-plot", size);
          auto *draw = ImGui::GetWindowDrawList();
          draw->AddRectFilled(low, {low.x + size.x, low.y + size.y},
                              ImGui::GetColorU32(ImGuiCol_FrameBg));
          const auto first = mesh_history.front().elapsed_ms;
          const auto range = std::max(1., mesh_history.back().elapsed_ms - first);
          std::array<std::optional<ImVec2>, 2> previous;
          for (const auto &sample : mesh_history) {
            if (!sample.native_allocation_bytes) {
              previous = {};
              continue;
            }
            const std::array values{*sample.native_allocation_bytes, *sample.cpu_key_payload_bytes};
            for (std::size_t series = 0; series < values.size(); ++series) {
              const ImVec2 point(
                  low.x + static_cast<float>((sample.elapsed_ms - first) / range) * (size.x - 1),
                  low.y + (1 - static_cast<float>(static_cast<double>(values[series]) /
                                                  static_cast<double>(maximum_bytes))) *
                              (size.y - 1));
              const auto color =
                  ImGui::GetColorU32(series == 0 ? ImGuiCol_PlotLines : ImGuiCol_PlotHistogram);
              if (previous[series])
                draw->AddLine(*previous[series], point, color);
              draw->AddCircleFilled(point, 2, color);
              previous[series] = point;
            }
          }
          ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotLines), "Native allocations");
          ImGui::SameLine();
          ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "CPU key payloads");
          ImGui::TextDisabled("Elapsed time including pause gaps; shared byte scale, missing "
                              "observations break lines.");
        }
        ImGui::PopID();
      };
      mesh_plot(profile->MeshMemorySamples(), profile->MeshMemoryDroppedCount(), "live");
      if (state_->imported_mesh_memory) {
        ImGui::SeparatorText("Imported retained mesh memory (static)");
        ImGui::TextDisabled(
            "Saved surface geometry allocations and CPU keys, not current RSS/VRAM.");
        ImGui::TextDisabled("Export project denotes destination, not allocation ownership.");
        const auto &last = state_->imported_mesh_memory->samples.back();
        if (last.native_allocation_bytes)
          ImGui::Text("Latest saved: native %llu bytes | CPU keys %llu bytes",
                      static_cast<unsigned long long>(*last.native_allocation_bytes),
                      static_cast<unsigned long long>(*last.cpu_key_payload_bytes));
        else
          ImGui::TextDisabled("Latest saved allocation/key observation unavailable.");
        mesh_plot(state_->imported_mesh_memory->samples,
                  state_->imported_mesh_memory->older_samples_dropped, "import");
      }
      if (state_->imported_memory) {
        ImGui::SeparatorText("Imported process memory (static)");
        ImGui::TextDisabled("Process-wide trace; project identity denotes export destination, not "
                            "allocation ownership.");
        memory_plot(state_->imported_memory->samples,
                    state_->imported_memory->older_samples_dropped,
                    "Imported resident memory (MiB)");
      }
      if (state_->imported_profile) {
        ImGui::SeparatorText("Imported capture (static)");
        ImGui::Text(
            "%zu saved frames | %llu older frames dropped",
            state_->imported_profile->samples.size(),
            static_cast<unsigned long long>(state_->imported_profile->older_frames_dropped));
        ImGui::TextDisabled(
            "Saved Editor wall timing; GPU/memory unavailable. CSV has no project provenance.");
        plot(state_->imported_profile->samples, "Imported frame processing (ms)");
      }
      ImGui::BeginDisabled(!workspace || interaction_blocked || !state_->app_focused ||
                           state_->close_prompt_requested);
      if (detail::IconButton("Inspect Chrome trace", detail::EditorIcon::Inspect))
        OpenChromeTraceImport();
      ImGui::EndDisabled();
    }
  }
  ImGui::End();
  if (state_->chrome_trace_open) {
    ImGui::SetNextWindowPos({80, 80}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({600, 500}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Chrome Trace###editor.profiler.chrome", &state_->chrome_trace_open)) {
      ImGui::TextUnformatted("Import .nexora/chrome-trace.json from this project.");
      ImGui::TextWrapped(
          "Select X, synchronous B/E or async b/e events by name, process and begin thread. "
          "External intervals "
          "use their own trace clock; CPU/GPU classification and memory are unavailable.");
      const auto position = [&](std::size_t index) {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        state_->chrome_positions[index] =
            std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      };
      ImGui::SetNextItemWidth(350);
      ImGui::InputText("Event name", state_->chrome_event_name.data(),
                       state_->chrome_event_name.size());
      position(0);
      ImGui::SetNextItemWidth(200);
      ImGui::InputText("Process ID", state_->chrome_process.data(), state_->chrome_process.size(),
                       ImGuiInputTextFlags_CharsDecimal);
      position(1);
      ImGui::SetNextItemWidth(200);
      ImGui::InputText("Thread ID", state_->chrome_thread.data(), state_->chrome_thread.size(),
                       ImGuiInputTextFlags_CharsDecimal);
      position(2);
      ChromeTraceSelection selection;
      selection.event_name = state_->chrome_event_name.data();
      const auto integer = [](const auto &text, std::uint64_t &value) {
        const auto size = std::strlen(text.data());
        const auto result = std::from_chars(text.data(), text.data() + size, value);
        return size && result.ec == std::errc{} && result.ptr == text.data() + size &&
               value <= 9007199254740991ULL;
      };
      const bool valid = integer(state_->chrome_process, selection.process) &&
                         integer(state_->chrome_thread, selection.thread) &&
                         !selection.event_name.empty();
      ImGui::BeginDisabled(!valid || !workspace || interaction_blocked || !state_->app_focused ||
                           state_->close_prompt_requested || workspace->HasRecoveryJournal() ||
                           workspace->HasExternalChange());
      if (detail::IconButton("Import selected events", detail::EditorIcon::Import))
        state_->chrome_trace_request = ChromeTraceImportRequest{
            workspace->Project().id, workspace->Root(), std::move(selection)};
      position(3);
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(!state_->imported_chrome_trace);
      if (detail::IconButton("Clear external import", detail::EditorIcon::Clear))
        state_->imported_chrome_trace.reset();
      position(4);
      ImGui::EndDisabled();
      if (!state_->profile_export_status.empty())
        ImGui::TextWrapped("%s", state_->profile_export_status.c_str());
      if (state_->imported_chrome_trace) {
        const auto &capture = *state_->imported_chrome_trace;
        ImGui::SeparatorText("External Chrome intervals (static)");
        ImGui::Text("Process %llu | Thread %llu | %zu intervals | %llu older dropped",
                    static_cast<unsigned long long>(capture.selection.process),
                    static_cast<unsigned long long>(capture.selection.thread),
                    capture.samples.size(),
                    static_cast<unsigned long long>(capture.older_samples_dropped));
        ImGui::TextWrapped("Event: %s", capture.selection.event_name.c_str());
        ImGui::TextWrapped(
            "Self elapsed excludes observed synchronous children. "
            "Async or ambiguous intervals show unavailable; CPU execution is unmeasured.");
        ImGui::BeginChild("External intervals", {0, 150}, ImGuiChildFlags_Borders);
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(capture.samples.size()));
        while (clipper.Step())
          for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const auto &sample = capture.samples[static_cast<std::size_t>(i)];
            if (sample.self_duration_milliseconds)
              ImGui::Text("%llu | external %.6f us | duration %.6f ms | self %.6f ms",
                          static_cast<unsigned long long>(sample.sequence),
                          sample.start_microseconds, sample.duration_milliseconds,
                          *sample.self_duration_milliseconds);
            else
              ImGui::Text("%llu | external %.6f us | duration %.6f ms | self unavailable",
                          static_cast<unsigned long long>(sample.sequence),
                          sample.start_microseconds, sample.duration_milliseconds);
          }
        ImGui::EndChild();
      }
    }
    ImGui::End();
    if (!state_->chrome_trace_open)
      state_->chrome_trace_request.reset();
  }
#if defined(NEXORA_HAS_2D)
  state_->sprite_creator_allowed =
      workspace && workspace->Writable() && content && content->Writable() &&
      !content->ReimportBusy() && state_->app_focused && !game_running &&
      !other_interaction_blocked && !file_busy && !state_->close_prompt_requested &&
      !state_->static_export_busy && !state_->game_build_busy && !state_->game_run_busy;
#endif
  if (content != nullptr)
    DrawContentBrowser(*state_, *content, imports, scene, meshes, scene_editable,
                       file_context_valid && state_->app_focused && !game_running &&
                           !interaction_blocked && !file_busy && !state_->content_rename_target,
                       state_->app_focused && !external_modal_open && !rename_open &&
                           (!workspace || workspace->Writable()),
                       state_->app_focused && !interaction_blocked && !state_->game_input_focused);
#if defined(NEXORA_HAS_2D)
  DrawSpriteSourceCreator(*state_, workspace, content);
  DrawTwoDAssetEditor(*state_, workspace, content);
#endif
  DrawProjectPanel(*state_, workspace, recent_projects, scene,
                   file_context_valid && state_->app_focused && !game_running &&
                       !interaction_blocked && !file_busy && !state_->content_rename_target);
  if (std::exchange(state_->project_window_requested, false) && !interaction_blocked)
    ImGui::SetWindowFocus(PanelWindowName("nexora.project").c_str());
  if (std::exchange(state_->game_input_binding_pending, false))
    ImGui::OpenPopup("Game input bindings###game.input.binding-dialog");
  ImGui::SetNextWindowSize({620.0F, 440.0F}, ImGuiCond_Always);
  if (ImGui::BeginPopupModal("Game input bindings###game.input.binding-dialog", nullptr,
                             ImGuiWindowFlags_NoResize)) {
    if (!state_->game_input_binding_open) {
      ImGui::ClearActiveID();
      ImGui::CloseCurrentPopup();
    } else {
      ImGui::TextWrapped("Apply uses this profile for the current session. Apply and save also "
                         "stores it in this project for the next open.");
      constexpr const char *actions[] = {"Left (-X)",     "Right (+X)", "Forward (+Y)",
                                         "Back (-Y)",     "Action (1)", "Primary (2)",
                                         "Secondary (4)", "Sprint (8)", "Modifier (16)"};
      const auto label = [](PlayInputControl control) -> std::string {
        if (control >= PlayInputControl::A && control <= PlayInputControl::Z)
          return std::string(1, static_cast<char>('A' + static_cast<int>(control) -
                                                  static_cast<int>(PlayInputControl::A)));
        constexpr const char *names[] = {
            "Left arrow",  "Right arrow",  "Up arrow",   "Down arrow",   "Space",
            "Left Shift",  "Right Shift",  "Left Ctrl",  "Right Ctrl",   "Left mouse",
            "Right mouse", "Middle mouse", "Back mouse", "Forward mouse"};
        if (control >= PlayInputControl::Left && control < PlayInputControl::Count)
          return names[static_cast<std::size_t>(control) -
                       static_cast<std::size_t>(PlayInputControl::Left)];
        return "Unbound";
      };
      const auto capture = [&](std::size_t index) {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        state_->game_input_binding_positions[index] =
            std::array{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
      };
      if (ImGui::BeginTable("##input-bindings", 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("Action");
        ImGui::TableSetupColumn("Primary");
        ImGui::TableSetupColumn("Alternate");
        ImGui::TableHeadersRow();
        for (std::size_t action = 0; action < PlayInputBindings::kActions; ++action) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(actions[action]);
          for (std::size_t slot = 0; slot < 2; ++slot) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(action * 2 + slot));
            auto &binding = state_->game_input_draft.controls[action][slot];
            ImGui::SetNextItemWidth(-1);
            const bool open = ImGui::BeginCombo("##control", label(binding).c_str());
            capture(1 + action * 2 + slot);
            if (open) {
              const int count = static_cast<int>(action < 4 ? PlayInputControl::MouseLeft
                                                            : PlayInputControl::Count);
              ImGuiListClipper controls;
              controls.Begin(count);
              while (controls.Step())
                for (int value = controls.DisplayStart; value < controls.DisplayEnd; ++value) {
                  const auto control = static_cast<PlayInputControl>(value);
                  if (ImGui::Selectable(label(control).c_str(), binding == control)) {
                    binding = control;
                    state_->game_input_binding_error.clear();
                  }
                  if (ImGui::IsItemVisible()) {
                    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                    state_->game_input_choice_positions.push_back(
                        {control, {(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F}});
                  }
                }
              ImGui::EndCombo();
            }
            ImGui::PopID();
          }
        }
        ImGui::EndTable();
      }
      if (!state_->game_input_binding_error.empty())
        ImGui::TextWrapped("%s", state_->game_input_binding_error.c_str());
      if (detail::IconButton("Apply", detail::EditorIcon::Apply)) {
        if (state_->game_input_draft.Valid()) {
          state_->game_input_bindings = state_->game_input_draft;
          state_->game_input_binding_status =
              "Session bindings applied; project settings unchanged.";
          state_->game_input_binding_open = false;
          ImGui::CloseCurrentPopup();
        } else
          state_->game_input_binding_error = "Each control can be bound only once. Choose Unbound "
                                             "to release a duplicate.";
      }
      capture(19);
      ImGui::SameLine();
      ImGui::BeginDisabled(!workspace || !workspace->Writable() || recovery_available);
      if (detail::IconButton("Apply and save", detail::EditorIcon::Save)) {
        if (state_->game_input_draft.Valid()) {
          state_->game_input_bindings = state_->game_input_draft;
          state_->game_input_binding_status = "Saving project input bindings...";
          state_->game_input_save_requested = GameInputBindingsSaveRequest{
              workspace->Project().id, workspace->Root(), state_->game_input_draft};
          state_->game_input_binding_open = false;
          ImGui::CloseCurrentPopup();
        } else
          state_->game_input_binding_error = "Each control can be bound only once. Choose Unbound "
                                             "to release a duplicate.";
      }
      capture(22);
      ImGui::EndDisabled();
      ImGui::SameLine();
      if (detail::IconButton("Reset defaults", detail::EditorIcon::Reset)) {
        state_->game_input_draft = {};
        state_->game_input_binding_error.clear();
      }
      capture(20);
      ImGui::SameLine();
      if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
          ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        state_->game_input_binding_open = false;
        ImGui::CloseCurrentPopup();
      }
      capture(21);
    }
    ImGui::EndPopup();
  }
  if (state_->focus_initial_scene) {
    auto *initial_scene_window = ImGui::FindWindowByName(
        PanelWindowName(game_running ? "nexora.game" : "nexora.scene").c_str());
    if (initial_scene_window != nullptr && initial_scene_window->DockNode != nullptr &&
        initial_scene_window->DockNode->TabBar != nullptr) {
      initial_scene_window->DockNode->SelectedTabId = initial_scene_window->TabId;
      initial_scene_window->DockNode->TabBar->SelectedTabId = initial_scene_window->TabId;
      initial_scene_window->DockNode->TabBar->NextSelectedTabId = initial_scene_window->TabId;
      state_->focus_initial_scene = false;
    }
  }
  if (state_->focus_initial_content) {
    const auto content_window_name = PanelWindowName("nexora.content");
    auto *content_window = ImGui::FindWindowByName(content_window_name.c_str());
    if (content_window != nullptr && content_window->DockNode != nullptr &&
        content_window->DockNode->TabBar != nullptr) {
      content_window->DockNode->SelectedTabId = content_window->TabId;
      content_window->DockNode->TabBar->SelectedTabId = content_window->TabId;
      content_window->DockNode->TabBar->NextSelectedTabId = content_window->TabId;
      state_->focus_initial_content = false;
    }
  }

  if (state_->play_apply_popup_pending) {
    ImGui::OpenPopup("Apply Play transforms###editor.play-apply");
    state_->play_apply_popup_pending = false;
  }
  const auto review_work_size = ImGui::GetMainViewport()->WorkSize;
  if (ImGui::IsPopupOpen("Apply Play transforms###editor.play-apply"))
    ImGui::SetNextWindowSizeConstraints({0, 0}, {std::max(review_work_size.x - 24.0F, 1.0F),
                                                 std::max(review_work_size.y - 24.0F, 1.0F)});
  if (ImGui::BeginPopupModal("Apply Play transforms###editor.play-apply", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    if (!game_running || !state_->play_apply_open || recovery_available) {
      state_->play_apply_open = false;
      state_->play_apply_review = {};
      ImGui::CloseCurrentPopup();
    } else {
      const auto &review = state_->play_apply_review;
      const bool conflicts =
          std::ranges::any_of(review.diffs, &runtime::TransformApplyDiff::conflict);
      ImGui::Text("%zu changed transforms", review.diffs.size());
      ImGui::TextWrapped("%s", conflicts ? "Conflicts must be resolved before applying"
                                         : "Review before applying");
      ImGui::TextWrapped("Only transforms are copied. Apply stops Play and creates one Undo step.");
      ImGui::BeginChild("##play-transform-diffs",
                        {std::max(1.0F, std::min(700.0F, review_work_size.x - 64.0F)),
                         std::max(40.0F, std::min(300.0F, review_work_size.y - 170.0F))},
                        true, ImGuiWindowFlags_HorizontalScrollbar);
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(review.diffs.size()),
                    ImGui::GetTextLineHeightWithSpacing() * 10);
      while (clipper.Step())
        for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index) {
          const auto &diff = review.diffs[static_cast<std::size_t>(index)];
          ImGui::Text("Entity #%llu%s", static_cast<unsigned long long>(diff.entity),
                      diff.conflict ? " | CONFLICT" : "");
          const auto pose = [](const char *label, const runtime::Transform &value) {
            ImGui::Text("%s position: %.17g, %.17g, %.17g", label, value.x, value.y, value.z);
            ImGui::Text("%s rotation: %.17g, %.17g, %.17g, %.17g", label, value.qx, value.qy,
                        value.qz, value.qw);
            ImGui::Text("%s scale: %.17g, %.17g, %.17g", label, value.sx, value.sy, value.sz);
          };
          pose("Original", diff.original);
          pose("Editor", diff.editor);
          pose("Play", diff.runtime);
        }
      ImGui::EndChild();
      ImGui::BeginDisabled(conflicts || review.diffs.empty() ||
                           play->State() != runtime::PlayState::Paused || !workspace || !writable ||
                           state_->close_prompt_requested);
      if (detail::IconButton("Apply and Stop", detail::EditorIcon::Apply)) {
        state_->play_apply_requested = state_->play_apply_review;
        state_->play_apply_open = false;
        ImGui::CloseCurrentPopup();
      }
      const auto confirm_min = ImGui::GetItemRectMin();
      const auto confirm_max = ImGui::GetItemRectMax();
      const ImVec2 confirm_center{(confirm_min.x + confirm_max.x) * 0.5F,
                                  (confirm_min.y + confirm_max.y) * 0.5F};
      const auto *confirm_window = ImGui::GetCurrentWindow();
      if (ImGui::IsItemVisible() && !confirm_window->Hidden &&
          confirm_window->ClipRect.Contains(confirm_center))
        state_->play_apply_confirm_position = std::array{confirm_center.x, confirm_center.y};
      ImGui::EndDisabled();
      ImGui::SameLine();
      if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
          ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        state_->play_apply_open = false;
        state_->play_apply_review = {};
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::EndPopup();
  }

  if (recovery_available && !state_->recovery_prompt_opened) {
    state_->recovery_activation_quarantined = true;
    ImGui::OpenPopup("Recover workspace###editor.recovery");
    state_->recovery_prompt_opened = true;
  }
  if (!recovery_available) {
    CancelRecoveryPopup(*state_);
    state_->recovery_error.clear();
    // A successful same-scope operation removes the journal; its result remains consumable.
  }
  if (ImGui::BeginPopupModal("Recover workspace###editor.recovery", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("A recovery journal is available.");
    if (!state_->recovery_error.empty())
      ImGui::TextWrapped("%s", state_->recovery_error.c_str());
    if (detail::IconButton("Recover", detail::EditorIcon::Restore) && workspace &&
        recovery_available && !state_->recovery_activation_quarantined) {
      if (ApplyRecoveryChoice(*workspace, RecoveryChoice::Recover))
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (detail::IconButton("Discard recovery data", detail::EditorIcon::Delete) && workspace &&
        recovery_available && !state_->recovery_activation_quarantined) {
      if (ApplyRecoveryChoice(*workspace, RecoveryChoice::Discard))
        ImGui::CloseCurrentPopup();
    }
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
    if (ImGui::IsItemVisible()) {
      const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
      state_->recovery_discard_position =
          std::array{(low.x + high.x) * 0.5F, (low.y + high.y) * 0.5F};
    }
#endif
    ImGui::EndPopup();
  }
  if (state_->recovery_activation_quarantined && !RecoveryActivationPending())
    state_->recovery_activation_quarantined = false;
  if (state_->close_prompt_requested) {
    ImGui::OpenPopup("Unsaved scene###editor.close");
    state_->close_prompt_requested = false;
  }
  if (ImGui::BeginPopupModal("Unsaved work###editor.close", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    if (state_->scene_file_close_popup) {
      state_->scene_file_close_popup = false;
      ImGui::CloseCurrentPopup();
    } else {
      ImGui::TextUnformatted(state_->prefab_isolation && state_->prefab_isolation->dirty
                                 ? "Save your prefab in Prefab Isolation before exiting."
                             : state_->scene_tabs.empty()
                                 ? "Save scene changes before closing?"
                                 : "Save all owned scene changes before closing?");
      const auto capture_close = [&](std::size_t control) {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        const ImVec2 center{(low.x + high.x) * 0.5F, (low.y + high.y) * 0.5F};
        const auto *window = ImGui::GetCurrentWindow();
        if (ImGui::IsItemVisible() && !window->Hidden && window->ClipRect.Contains(center) &&
            !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled))
          state_->close_positions[control] = std::array{center.x, center.y};
      };
      if (detail::IconButton("Save and Exit", detail::EditorIcon::Save))
        state_->close_choice = CloseChoice::SaveAndExit;
      capture_close(0);
      ImGui::SameLine();
      if (detail::IconButton("Discard and Exit", detail::EditorIcon::Delete))
        state_->close_choice = CloseChoice::DiscardAndExit;
      capture_close(1);
      ImGui::SameLine();
      if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
          ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        state_->close_choice = CloseChoice::Cancel;
        ImGui::CloseCurrentPopup();
      }
      capture_close(2);
      if (!state_->scene_save_success && !state_->scene_save_message.empty())
        ImGui::TextWrapped("%s", state_->scene_save_message.c_str());
    }
    ImGui::EndPopup();
  }
  DrawSceneFileDialog(
      *state_, scene, writable,
      recovery_available || state_->play_apply_open || !file_context_valid ||
          (close_confirmation_open && !state_->scene_file_close_popup &&
           !state_->scene_file_intent.value_or(SceneFileRequest{}).close_after_save));
  DrawSceneTabDialog(*state_, workspace && workspace->Writable(),
                     !tab_context_valid || recovery_available || state_->play_apply_open ||
                         close_confirmation_open || game_running ||
                         state_->scene_file_dialog != State::FileDialog::None ||
                         state_->scene_file_output || state_->game_input_binding_open);
  if (state_->scene_comparison_open && file_context_valid && !file_external_block) {
    const auto size = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(
        {std::min(state_->scene_comparison.review ? 1280.0F : 960.0F, std::max(1.0F, size.x - 24)),
         std::min(440.0F, std::max(1.0F, size.y - 24))},
        ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Scene comparison###editor.scene-comparison", &state_->scene_comparison_open))
      DrawSceneComparisonPanel(*state_);
    ImGui::End();
  }
  if (state_->scene_merge_publication_popup_pending && state_->scene_merge_publication_preview) {
    ImGui::OpenPopup("Publish merged scene file?###editor.scene-merge-publish");
    state_->scene_merge_publication_popup_pending = false;
  }
  const auto publish_size = ImGui::GetMainViewport()->WorkSize;
  ImGui::SetNextWindowSize({std::max(1.0F, std::min(600.0F, publish_size.x - 24)), 0},
                           ImGuiCond_Always);
  if (ImGui::BeginPopupModal("Publish merged scene file?###editor.scene-merge-publish", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    if (!state_->scene_merge_publication_preview || !state_->scene_merge_publication_allowed ||
        !state_->scene_merge_publication_writable || !SceneMergeInteractionAllowed()) {
      ImGui::CloseCurrentPopup();
    } else {
      const auto preview = *state_->scene_merge_publication_preview;
      const auto identity = std::to_string(preview.identity) + '/' +
                            std::to_string(preview.review) + '/' + std::to_string(preview.draft);
      ImGui::PushID(identity.c_str());
      ImGui::TextWrapped("Publish the merged scene file: %s", PathLabel(preview.source).c_str());
      ImGui::TextWrapped("A backup of both versions is kept. Your open document and local edits "
                         "stay unchanged. Reopen the scene to use the merged version.");
      const auto position = [] {
        const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        return std::array{(low.x + high.x) * .5F, (low.y + high.y) * .5F};
      };
      if (detail::IconButton("Publish file", detail::EditorIcon::Publish)) {
        state_->scene_merge_publication_decision = SceneMergePublicationDecision{preview, true};
        ImGui::CloseCurrentPopup();
      }
      state_->scene_merge_publication_positions[1] = position();
      ImGui::SameLine();
      if (detail::IconButton("Cancel", detail::EditorIcon::Cancel) ||
          ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        state_->scene_merge_publication_decision = SceneMergePublicationDecision{preview, false};
        ImGui::CloseCurrentPopup();
      }
      state_->scene_merge_publication_positions[2] = position();
      ImGui::PopID();
    }
    ImGui::EndPopup();
  }
  // No scene/document borrow survives this call. EndFrame resolves global tools only
  // after auxiliary windows have also established their text/item ownership.
  state_->scene_tool_shortcuts_allowed = scene != nullptr && !interaction_blocked;
  if (!focus_panel.empty())
    ImGui::SetWindowFocus(focus_panel.c_str());
}

bool EditorImGuiHost::SetSceneTabs(std::span<const SceneTabItem> items, std::uint64_t active,
                                   bool busy) {
  if (items.size() > 16 || (items.empty() && active))
    return false;
  const auto selected = std::ranges::find(items, active, &SceneTabItem::id);
  if (!items.empty() && selected == items.end())
    return false;
  std::unordered_set<std::uint64_t> ids, generations;
  for (const auto &item : items) {
    if (!item.id || !item.token.document_generation || item.token.project == foundation::Uuid{} ||
        item.token.project != selected->token.project || !ids.insert(item.id).second ||
        !generations.insert(item.token.document_generation).second || item.label.empty() ||
        item.label.size() > 256 || !foundation::IsValidUtf8(item.label) ||
        std::ranges::any_of(item.label, [](unsigned char c) { return c < 32 || c == 127; }))
      return false;
    if (item.path) {
      const auto bytes = item.path->generic_u8string();
      if (bytes.empty() || bytes.size() >= 1024 ||
          !foundation::IsValidUtf8(
              std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size())))
        return false;
    }
  }
  std::vector<SceneTabItem> next(items.begin(), items.end());
  const auto source = items.empty() ? SceneFileToken{} : selected->token;
  const auto live_target = [&](const std::optional<SceneTabRequest> &request) {
    if (!request || !request->target)
      return true;
    const auto target = std::ranges::find(items, request->target, &SceneTabItem::id);
    return target != items.end() && target->token == request->target_token;
  };
  if (source != state_->scene_tab_source || !live_target(state_->scene_tab_close) ||
      !live_target(state_->scene_tab_output)) {
    CancelSceneGestures(*state_);
    CancelInspectorDrafts(*state_);
    state_->scene_tab_dialog = 0;
    state_->scene_tab_close.reset();
    state_->scene_tab_output.reset();
    state_->scene_tab_popup_pending = false;
    state_->scene_tab_path = {};
    state_->scene_tab_status.clear();
    state_->scene_save_requested = false;
  }
  state_->scene_tabs = std::move(next);
  state_->scene_tab_active = active;
  state_->scene_tab_source = source;
  state_->scene_tabs_busy = busy;
  return true;
}
std::optional<SceneTabRequest> EditorImGuiHost::TakeSceneTabRequest() {
  return std::exchange(state_->scene_tab_output, std::nullopt);
}
void EditorImGuiHost::SetSceneTabStatus(std::string message, bool success) {
  state_->scene_tab_status = message.size() <= 4096 && foundation::IsValidUtf8(message)
                                 ? std::move(message)
                                 : "The scene action returned an invalid diagnostic.";
  if (success) {
    state_->scene_tab_dialog = 0;
    state_->scene_tab_close.reset();
    state_->scene_tab_popup_pending = false;
  }
}

bool EditorImGuiHost::TakeSceneSaveRequest() noexcept {
  // ImGui can trickle a queued mouse release into a later frame than a shortcut.
  // Retain Save until the authoring gesture has committed or been cancelled.
  if (state_->native_scene_drag_origin || state_->scene_drag)
    return false;
  return std::exchange(state_->scene_save_requested, false);
}

void EditorImGuiHost::SetSceneSaveResult(std::string message, bool success) {
  state_->scene_save_message = std::move(message);
  state_->scene_save_success = success;
}

void EditorImGuiHost::SetSceneFileContext(SceneFileToken token,
                                          std::optional<std::filesystem::path> path,
                                          bool save_blocked) {
  if (state_->scene_file_context &&
      (state_->scene_file_token != token || state_->scene_file_path != path)) {
    state_->scene_comparison = {};
    state_->scene_merge_request.reset();
    state_->scene_merge_status = {};
    ClearSceneMergePublication(*state_);
    state_->scene_merge_choices.clear();
    state_->scene_merge_review = 0;
    state_->scene_comparison_request.reset();
    state_->scene_comparison_open = false;
    state_->scene_comparison_in_overwrite = false;
    state_->static_export_request.reset();
    state_->static_export = {};
    state_->static_export_busy = false;
    state_->scene_file_intent.reset();
    state_->scene_file_output.reset();
    state_->scene_file_dialog = State::FileDialog::None;
    state_->scene_file_popup_pending = false;
    state_->scene_file_save_before_switch = false;
    state_->scene_file_close_popup = false;
  }
  state_->scene_file_context = true;
  state_->scene_file_token = token;
  state_->scene_file_path = std::move(path);
  state_->scene_file_save_blocked = save_blocked;
}
std::optional<SceneFileRequest> EditorImGuiHost::TakeSceneFileRequest() {
  return std::exchange(state_->scene_file_output, std::nullopt);
}

void EditorImGuiHost::SetProjectFiles(std::filesystem::path root,
                                      std::vector<ProjectFileItem> items, std::string error) {
  if (state_->project_files_root != root)
    state_->project_file_selection.clear();
  state_->project_files_root = std::move(root);
  state_->project_files = std::move(items);
  state_->project_files_error = std::move(error);
}

bool EditorImGuiHost::TakeProjectFilesRefresh() noexcept {
  return std::exchange(state_->project_files_refresh, false);
}
void EditorImGuiHost::SetPrefabPlacementSourceContext(const std::filesystem::path &root,
                                                      bool read_allowed) {
  if (state_->prefab_source_root != root) {
    state_->prefab_source_scope.reset();
    state_->prefab_source_report.reset();
    state_->prefab_source_request.reset();
    state_->prefab_source_root = root;
    state_->prefab_override_report.reset();
    state_->prefab_rebase_report.reset();
    state_->prefab_rebase_choices.clear();
    state_->prefab_rebase_error.clear();
    state_->prefab_override_request.reset();
    state_->prefab_override_error.clear();
    state_->prefab_override_confirm = state_->prefab_override_popup = false;
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_request.reset();
    state_->prefab_override_consent.reset();
    state_->prefab_override_selected.clear();
  }
  state_->prefab_source_read_allowed = read_allowed;
  if (!read_allowed) {
    state_->prefab_source_request.reset();
    state_->prefab_override_request.reset();
    state_->prefab_override_consent.reset();
    state_->prefab_override_confirm = state_->prefab_override_popup = false;
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_request.reset();
  }
}
std::optional<PrefabPlacementSourceRequest> EditorImGuiHost::TakePrefabPlacementSourceRequest() {
  ImGui::SetCurrentContext(state_->context);
  if (!state_->prefab_source_read_allowed || !state_->app_focused ||
      state_->prefab_source_frame != ImGui::GetFrameCount() || state_->close_prompt_requested ||
      state_->play_apply_open || state_->scene_file_dialog != State::FileDialog::None ||
      state_->scene_file_output || state_->hierarchy_rename_target ||
      state_->content_rename_target || state_->scene_tab_dialog || !state_->scene_file_context ||
      (state_->prefab_source_scope &&
       state_->prefab_source_scope->source != state_->scene_file_token))
    state_->prefab_source_request.reset();
  return std::exchange(state_->prefab_source_request, std::nullopt);
}
bool EditorImGuiHost::SetPrefabPlacementSourceReport(PrefabPlacementSourceReport report) {
  if (!state_->prefab_source_scope || report.scope != *state_->prefab_source_scope ||
      !state_->scene_file_context || report.scope.source != state_->scene_file_token ||
      !report.mapped_nodes || report.mapped_nodes > SceneDocument::kMaximumPrefabPlacementNodes ||
      report.resolved != report.scoped_source.has_value() ||
      (report.published_revision && !*report.published_revision) ||
      (report.scoped_source &&
       (report.scoped_source->asset.IsNil() || !report.scoped_source->revision)))
    return false;
  state_->prefab_source_report = std::move(report);
  // A new explicit source observation revokes decisions captured against an older observation.
  state_->prefab_override_report.reset();
  state_->prefab_override_request.reset();
  state_->prefab_override_consent.reset();
  state_->prefab_override_selected.clear();
  state_->prefab_override_confirm = state_->prefab_override_popup = false;
  state_->prefab_rebase_report.reset();
  state_->prefab_rebase_choices.clear();
  state_->prefab_rebase_consent.reset();
  state_->prefab_rebase_request.reset();
  state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  return true;
}
void EditorImGuiHost::SetPrefabPlacementOverrideContext(bool authoring_allowed) {
  state_->prefab_override_authoring = authoring_allowed;
  if (!authoring_allowed) {
    state_->prefab_override_confirm = state_->prefab_override_popup = false;
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_request.reset();
    state_->prefab_override_consent.reset();
    if (state_->prefab_override_request &&
        state_->prefab_override_request->action != PrefabPlacementOverrideAction::Review)
      state_->prefab_override_request.reset();
  }
}
std::optional<PrefabPlacementOverrideRequest>
EditorImGuiHost::TakePrefabPlacementOverrideRequest() {
  ImGui::SetCurrentContext(state_->context);
  if (!state_->prefab_source_read_allowed || !state_->app_focused ||
      state_->prefab_source_frame != ImGui::GetFrameCount() || state_->close_prompt_requested ||
      state_->play_apply_open || state_->scene_file_dialog != State::FileDialog::None ||
      state_->scene_file_output || state_->hierarchy_rename_target ||
      state_->content_rename_target || state_->scene_tab_dialog || !state_->scene_file_context ||
      !state_->prefab_source_scope) {
    state_->prefab_override_request.reset();
    state_->prefab_override_confirm = state_->prefab_override_popup = false;
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_request.reset();
    state_->prefab_override_consent.reset();
    return {};
  }
  if (state_->prefab_override_request &&
      ((state_->prefab_override_request->action != PrefabPlacementOverrideAction::Review &&
        state_->prefab_override_request->action != PrefabPlacementOverrideAction::Revert &&
        state_->prefab_override_request->action != PrefabPlacementOverrideAction::RevertSelected &&
        state_->prefab_override_request->action !=
            PrefabPlacementOverrideAction::ApplySelectedToSource) ||
       state_->prefab_override_request->scope != *state_->prefab_source_scope ||
       state_->prefab_override_request->scope.source != state_->scene_file_token ||
       (state_->prefab_override_request->action != PrefabPlacementOverrideAction::Review &&
        (!state_->prefab_override_authoring || !state_->prefab_override_report ||
         state_->prefab_override_request->review != state_->prefab_override_report->review)) ||
       (state_->prefab_override_request->action ==
            PrefabPlacementOverrideAction::ApplySelectedToSource &&
        (!state_->prefab_override_report ||
         !PrefabSourceSelectionAllowed(*state_->prefab_override_report,
                                       state_->prefab_override_request->rows))))) {
    state_->prefab_override_request.reset();
    state_->prefab_override_confirm = state_->prefab_override_popup = false;
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_request.reset();
    state_->prefab_override_consent.reset();
  }
  return std::exchange(state_->prefab_override_request, std::nullopt);
}
bool EditorImGuiHost::SetPrefabPlacementOverrideReport(PrefabPlacementOverrideReport report) {
  if (!state_->prefab_source_scope || report.scope != *state_->prefab_source_scope ||
      report.scope.source != state_->scene_file_token || !report.review ||
      (report.published_revision && !*report.published_revision) ||
      report.rows.size() > PrefabPlacementOverrides::kMaximumRows)
    return false;
  std::size_t bytes{};
  for (const auto &row : report.rows) {
    if (row.source.asset.IsNil() || !row.source.revision || row.node.IsNil() || !row.target.id ||
        !row.target.entity_generation || !row.target.document_generation ||
        (row.property && row.property->IsNil()) || row.scope.size() > PrefabAssets::kMaximumDepth ||
        row.field.empty() || row.field.size() > SceneComparison::kMaximumValueBytes ||
        (row.retained && row.retained->size() > SceneComparison::kMaximumValueBytes) ||
        (row.local && row.local->size() > SceneComparison::kMaximumValueBytes) ||
        !foundation::IsValidUtf8(row.field) ||
        (row.retained && !foundation::IsValidUtf8(*row.retained)) ||
        (row.local && !foundation::IsValidUtf8(*row.local)))
      return false;
    const auto size = row.field.size() + row.scope.size() * sizeof(foundation::Uuid) +
                      (row.retained ? row.retained->size() : 0) +
                      (row.local ? row.local->size() : 0);
    if (size > PrefabPlacementOverrides::kMaximumReportBytes - bytes)
      return false;
    bytes += size;
  }
  state_->prefab_override_selected.assign(report.rows.size(), false);
  state_->prefab_override_consent.reset();
  state_->prefab_override_report = std::move(report);
  state_->prefab_override_request.reset();
  state_->prefab_override_error.clear();
  state_->prefab_override_confirm = state_->prefab_override_popup = false;
  state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  state_->prefab_rebase_consent.reset();
  state_->prefab_rebase_request.reset();
  return true;
}
void EditorImGuiHost::SetPrefabPlacementOverrideError(std::string error) {
  state_->prefab_override_report.reset();
  state_->prefab_override_request.reset();
  state_->prefab_override_confirm = state_->prefab_override_popup = false;
  state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  state_->prefab_rebase_consent.reset();
  state_->prefab_rebase_request.reset();
  state_->prefab_override_consent.reset();
  state_->prefab_override_selected.clear();
  state_->prefab_override_error = error.substr(0, 1024);
}
std::optional<PrefabPlacementRebaseRequest> EditorImGuiHost::TakePrefabPlacementRebaseRequest() {
  ImGui::SetCurrentContext(state_->context);
  const bool current =
      state_->prefab_source_read_allowed && state_->app_focused &&
      state_->prefab_source_frame == ImGui::GetFrameCount() && !state_->close_prompt_requested &&
      !state_->play_apply_open && state_->scene_file_dialog == State::FileDialog::None &&
      !state_->scene_file_output && !state_->hierarchy_rename_target &&
      !state_->content_rename_target && !state_->scene_tab_dialog && state_->scene_file_context &&
      state_->prefab_source_scope && !state_->prefab_override_confirm;
  bool valid = current;
  if (state_->prefab_rebase_request) {
    const auto &request = *state_->prefab_rebase_request;
    valid = valid && request.scope == *state_->prefab_source_scope &&
            request.scope.source == state_->scene_file_token;
    if (request.action == PrefabPlacementRebaseAction::Apply) {
      valid = valid && state_->prefab_override_authoring && state_->prefab_rebase_report &&
              request.review == state_->prefab_rebase_report->review;
      std::set<std::size_t> seen;
      if (valid) {
        for (const auto &choice : request.choices)
          valid = valid && choice.row < state_->prefab_rebase_report->rows.size() &&
                  state_->prefab_rebase_report->rows[choice.row].conflict &&
                  (choice.decision == PrefabPlacementRebaseDecision::KeepLocal ||
                   choice.decision == PrefabPlacementRebaseDecision::TakeSource) &&
                  seen.insert(choice.row).second;
        valid = valid && seen.size() == static_cast<std::size_t>(std::ranges::count_if(
                                            state_->prefab_rebase_report->rows,
                                            &PrefabPlacementRebaseRow::conflict));
      }
    }
  }
  if (!valid) {
    state_->prefab_rebase_request.reset();
    state_->prefab_rebase_consent.reset();
    state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  }
  return std::exchange(state_->prefab_rebase_request, std::nullopt);
}
bool EditorImGuiHost::SetPrefabPlacementRebaseReport(PrefabPlacementRebaseReport report) {
  if (!state_->prefab_source_scope || report.scope != *state_->prefab_source_scope ||
      report.scope.source != state_->scene_file_token || !report.review ||
      report.published_revision <= report.scope.retained.revision ||
      report.rows.size() > PrefabPlacementRebase::kMaximumRows)
    return false;
  std::size_t bytes{};
  const auto valid_text = [](std::string_view text) {
    return text.size() <= SceneComparison::kMaximumValueBytes && foundation::IsValidUtf8(text);
  };
  for (const auto &row : report.rows) {
    if (row.retained_source.asset.IsNil() || !row.retained_source.revision ||
        row.published_source.asset != row.retained_source.asset || !row.published_source.revision ||
        row.node.IsNil() || !row.target.id || !row.target.entity_generation ||
        !row.target.document_generation || (row.property && row.property->IsNil()) ||
        row.scope.size() > PrefabAssets::kMaximumDepth || row.group.empty() ||
        !valid_text(row.group) || row.values.empty() || row.values.size() > 64)
      return false;
    std::size_t size = row.group.size() + row.scope.size() * sizeof(foundation::Uuid) + 128;
    for (const auto &value : row.values) {
      if (value.field.empty() || !valid_text(value.field) ||
          (value.retained && !valid_text(*value.retained)) ||
          (value.local && !valid_text(*value.local)) ||
          (value.published && !valid_text(*value.published)))
        return false;
      size += value.field.size() + (value.retained ? value.retained->size() : 0) +
              (value.local ? value.local->size() : 0) +
              (value.published ? value.published->size() : 0);
    }
    if (size > PrefabPlacementRebase::kMaximumReportBytes - bytes)
      return false;
    bytes += size;
  }
  state_->prefab_rebase_choices.assign(report.rows.size(), 0);
  state_->prefab_rebase_report = std::move(report);
  state_->prefab_rebase_request.reset();
  state_->prefab_rebase_consent.reset();
  state_->prefab_rebase_error.clear();
  state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  return true;
}
void EditorImGuiHost::SetPrefabPlacementRebaseError(std::string error) {
  state_->prefab_rebase_report.reset();
  state_->prefab_rebase_request.reset();
  state_->prefab_rebase_consent.reset();
  state_->prefab_rebase_choices.clear();
  state_->prefab_rebase_confirm = state_->prefab_rebase_popup = false;
  state_->prefab_rebase_error = error.substr(0, 1024);
}
std::optional<SceneFileToken> EditorImGuiHost::TakeSceneComparisonRequest() {
  return std::exchange(state_->scene_comparison_request, std::nullopt);
}
bool EditorImGuiHost::TakeSceneComparisonCancelRequest() noexcept {
  return std::exchange(state_->scene_comparison_cancel_requested, false);
}
void EditorImGuiHost::SetSceneComparisonStatus(SceneComparisonSnapshot snapshot, bool busy) {
  if (snapshot.operation &&
      (!state_->scene_file_context || snapshot.token != state_->scene_file_token ||
       state_->scene_file_path != snapshot.path)) {
    snapshot = {};
    snapshot.message = busy ? "Previous scene comparison is draining."
                            : "Previous scene comparison was discarded.";
  }
  const auto safe = [](std::string_view value) {
    return foundation::IsValidUtf8(value) &&
           std::ranges::none_of(value, [](unsigned char c) { return c < 32 || c == 127; });
  };
  if (snapshot.message.size() > 1024 || !safe(snapshot.message))
    return;
  if (snapshot.result && (!snapshot.operation || snapshot.phase != SceneComparisonPhase::Ready))
    snapshot.result.reset();
  if (snapshot.result && snapshot.result != state_->scene_comparison.result) {
    bool valid = snapshot.result->rows.size() <= SceneComparison::kMaximumRows;
    std::size_t bytes = 0, conflicts = 0;
    for (const auto &row : snapshot.result->rows) {
      if (!valid)
        break;
      valid = row.stable_path.size() <= 1024 && safe(row.stable_path) &&
              static_cast<unsigned>(row.choice) <=
                  static_cast<unsigned>(SceneComparisonChoice::Unresolved);
      std::size_t count = row.stable_path.size();
      for (const auto *value : {&row.base, &row.local, &row.remote})
        if (*value) {
          valid = valid && (*value)->size() <= SceneComparison::kMaximumValueBytes && safe(**value);
          count += (*value)->size();
        }
      valid = valid && count <= SceneComparison::kMaximumResultBytes - bytes;
      if (!valid)
        break;
      bytes += count;
      conflicts += row.choice == SceneComparisonChoice::Unresolved;
    }
    valid = valid && conflicts == snapshot.result->conflicts;
    if (!valid) {
      snapshot.result.reset();
      snapshot.phase = SceneComparisonPhase::Failed;
      snapshot.message = "Scene comparison observation exceeds safe display limits.";
    }
  }
  if (!snapshot.result || !snapshot.review || !snapshot.review->Identity() ||
      snapshot.result.get() != &snapshot.review->Comparison())
    snapshot.review.reset();
  const auto identity = snapshot.review ? snapshot.review->Identity() : 0;
  if (identity != state_->scene_merge_review ||
      snapshot.operation != state_->scene_comparison.operation) {
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
    if (identity && !snapshot.result->rows.empty() &&
        std::exchange(state_->scene_merge_fail_choice_allocation, false))
      throw std::bad_alloc{};
#endif
    std::vector<std::optional<SceneMergeChoice>> choices(identity ? snapshot.result->rows.size()
                                                                  : 0);
    state_->scene_merge_request.reset();
    state_->scene_merge_status = {};
    ClearSceneMergePublication(*state_);
    state_->scene_merge_review = identity;
    if (state_->scene_merge_draft != std::numeric_limits<std::uint64_t>::max())
      ++state_->scene_merge_draft;
    state_->scene_merge_choices = std::move(choices);
    state_->scene_merge_unresolved = identity ? snapshot.result->conflicts : 0;
  }
  state_->scene_comparison = std::move(snapshot);
  state_->scene_comparison_busy = busy;
}
std::optional<SceneMergeUiRequest> EditorImGuiHost::TakeSceneMergeCandidateRequest() {
  auto request = std::exchange(state_->scene_merge_request, std::nullopt);
  if (!request || !SceneMergeInteractionAllowed() || request->token != state_->scene_file_token ||
      request->comparison_operation != state_->scene_comparison.operation ||
      request->draft != state_->scene_merge_draft ||
      request->candidate.review != state_->scene_merge_review)
    return {};
  return request;
}
bool EditorImGuiHost::TakeSceneMergeCandidateCancelRequest() noexcept {
  return std::exchange(state_->scene_merge_cancel, false);
}
bool EditorImGuiHost::SceneMergeInteractionAllowed() const noexcept {
  return state_->scene_merge_interaction_allowed &&
         (state_->scene_comparison_open || state_->scene_comparison_in_overwrite);
}
void EditorImGuiHost::SetSceneMergeCandidateStatus(SceneMergeCandidateSnapshot snapshot, bool busy,
                                                   std::uint64_t draft) {
  state_->scene_merge_busy = busy;
  if (!state_->scene_merge_review || draft != state_->scene_merge_draft ||
      snapshot.review != state_->scene_merge_review) {
    state_->scene_merge_status = {};
    ClearSceneMergePublication(*state_);
    return;
  }
  const auto safe = [](std::string_view value) {
    return value.size() <= 1024 && foundation::IsValidUtf8(value) &&
           std::ranges::none_of(value, [](unsigned char c) { return c < 32 || c == 127; });
  };
  if (!safe(snapshot.message) ||
      static_cast<unsigned>(snapshot.phase) >
          static_cast<unsigned>(SceneMergeCandidatePhase::Failed) ||
      (snapshot.result &&
       (!snapshot.operation || snapshot.phase != SceneMergeCandidatePhase::Ready ||
        (snapshot.result->bytes &&
         (snapshot.result->bytes->empty() ||
          snapshot.result->bytes->size() > SceneComparison::kMaximumSourceBytes))))) {
    snapshot.result.reset();
    snapshot.phase = SceneMergeCandidatePhase::Failed;
    snapshot.message = "Candidate observation exceeds safe display limits.";
  }
  state_->scene_merge_status = std::move(snapshot);
}
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneComparisonPosition(const EditorImGuiHost &host, std::size_t index) {
  return index < host.state_->scene_comparison_positions.size()
             ? host.state_->scene_comparison_positions[index]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ExtensionManagerPosition(const EditorImGuiHost &host, std::string_view key) {
  const auto found =
      std::ranges::find(host.state_->extension_positions, key,
                        [](const auto &entry) -> std::string_view { return entry.first; });
  return found == host.state_->extension_positions.end() ? std::nullopt
                                                         : std::optional(found->second);
}
SceneComparisonSnapshot EditorImGuiTestAccess::SceneComparisonStatus(const EditorImGuiHost &host) {
  return host.state_->scene_comparison;
}
std::uint32_t EditorImGuiTestAccess::SceneComparisonRenderedRows(const EditorImGuiHost &host) {
  return host.state_->scene_comparison_rendered_rows;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneMergePosition(const EditorImGuiHost &host, std::size_t control) {
  return control < host.state_->scene_merge_positions.size()
             ? host.state_->scene_merge_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneMergeChoicePosition(const EditorImGuiHost &host, std::size_t row,
                                                std::size_t option) {
  const auto found = host.state_->scene_merge_choice_positions.find(row);
  return found != host.state_->scene_merge_choice_positions.end() && option < found->second.size()
             ? found->second[option]
             : std::nullopt;
}
SceneMergeCandidateSnapshot EditorImGuiTestAccess::SceneMergeStatus(const EditorImGuiHost &host) {
  return host.state_->scene_merge_status;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneMergePublicationPosition(const EditorImGuiHost &host,
                                                     std::size_t control) {
  return control < host.state_->scene_merge_publication_positions.size()
             ? host.state_->scene_merge_publication_positions[control]
             : std::nullopt;
}
void EditorImGuiTestAccess::FailNextSceneMergeChoiceAllocation(EditorImGuiHost &host) {
  host.state_->scene_merge_fail_choice_allocation = true;
}
#endif
void EditorImGuiHost::SetSceneMergePublicationAllowed(bool allowed) noexcept {
  state_->scene_merge_publication_allowed = allowed;
  if (!allowed)
    ClearSceneMergePublication(*state_);
}
std::optional<SceneMergeUiRequest> EditorImGuiHost::TakeSceneMergePublicationRequest() {
  auto request = std::exchange(state_->scene_merge_publication_request, std::nullopt);
  if (!request || !state_->scene_merge_publication_allowed ||
      !state_->scene_merge_publication_writable || !SceneMergeInteractionAllowed() ||
      request->token != state_->scene_file_token || request->draft != state_->scene_merge_draft ||
      request->comparison_operation != state_->scene_comparison.operation ||
      request->candidate.review != state_->scene_merge_review ||
      !state_->scene_merge_status.result || !state_->scene_merge_status.result->bytes)
    return {};
  return request;
}
bool EditorImGuiHost::SetSceneMergePublicationPreview(
    std::optional<SceneMergePublicationPreview> preview) {
  if (!preview) {
    ClearSceneMergePublication(*state_);
    return true;
  }
  const auto encoded = preview->source.generic_u8string();
  const std::string path(encoded.begin(), encoded.end());
  if (preview->schema != 1 || !preview->identity || !state_->scene_merge_publication_allowed ||
      !state_->scene_merge_publication_writable || !SceneMergeInteractionAllowed() ||
      preview->token != state_->scene_file_token || preview->review != state_->scene_merge_review ||
      preview->draft != state_->scene_merge_draft ||
      preview->comparison_operation != state_->scene_comparison.operation ||
      preview->source != state_->scene_file_path || !preview->candidate_bytes ||
      preview->candidate_bytes > SceneComparison::kMaximumSourceBytes ||
      !state_->scene_merge_status.result || !state_->scene_merge_status.result->bytes ||
      state_->scene_merge_status.result->bytes->size() != preview->candidate_bytes ||
      path.empty() || path.size() >= 1024 || !foundation::IsValidUtf8(path) ||
      std::ranges::any_of(path, [](unsigned char c) { return c < 32 || c == 127; }))
    return false;
  state_->scene_merge_publication_preview = std::move(preview);
  state_->scene_merge_publication_decision.reset();
  state_->scene_merge_publication_popup_pending = true;
  if (state_->scene_comparison_in_overwrite) {
    // Explicit review enters a separate publication flow; discard the original overwrite intent.
    state_->scene_file_dialog = State::FileDialog::None;
    state_->scene_file_intent.reset();
    state_->scene_file_output.reset();
    state_->scene_file_popup_pending = false;
    state_->scene_file_close_popup = false;
    state_->scene_comparison_in_overwrite = false;
    state_->scene_comparison_open = true;
  }
  return true;
}
bool EditorImGuiHost::SceneMergePublicationPreviewCurrent(
    const SceneMergePublicationPreview &preview) const noexcept {
  return state_->scene_merge_publication_allowed && state_->scene_merge_publication_writable &&
         SceneMergeInteractionAllowed() && state_->scene_merge_publication_preview &&
         preview.schema == 1 &&
         preview.identity == state_->scene_merge_publication_preview->identity &&
         preview.token == state_->scene_file_token &&
         preview.review == state_->scene_merge_review &&
         preview.comparison_operation == state_->scene_comparison.operation &&
         preview.draft == state_->scene_merge_draft;
}
std::optional<SceneMergePublicationDecision> EditorImGuiHost::TakeSceneMergePublicationDecision() {
  auto decision = std::exchange(state_->scene_merge_publication_decision, std::nullopt);
  if (!decision || !state_->scene_merge_publication_preview ||
      decision->scope != *state_->scene_merge_publication_preview ||
      !state_->scene_merge_publication_allowed || !state_->scene_merge_publication_writable ||
      !SceneMergeInteractionAllowed() || decision->scope.token != state_->scene_file_token ||
      decision->scope.review != state_->scene_merge_review ||
      decision->scope.draft != state_->scene_merge_draft ||
      decision->scope.comparison_operation != state_->scene_comparison.operation)
    return {};
  ClearSceneMergePublication(*state_);
  return decision;
}
void EditorImGuiHost::SetSceneMergePublicationStatus(std::string message) {
  if (message.size() > 1024 || !foundation::IsValidUtf8(message) ||
      std::ranges::any_of(message, [](unsigned char c) { return c < 32 || c == 127; }))
    message = "Scene publication status is unavailable.";
  state_->scene_merge_publication_message = std::move(message);
}
void EditorImGuiHost::RequestSceneSaveAs(bool close_after_save,
                                         std::optional<std::filesystem::path> suggested_path) {
  Activate(state_->context);
  CancelSceneGestures(*state_);
  CancelInspectorDrafts(*state_);
  ImGui::ClearActiveID();
  state_->scene_file_intent = SceneFileRequest{SceneFileAction::SaveAs, state_->scene_file_token};
  state_->scene_file_intent->close_after_save = close_after_save;
  state_->scene_file_close_popup = close_after_save;
  state_->scene_file_save_before_switch = false;
  SetSceneFileDraft(*state_);
  if (suggested_path) {
    const auto text = PathLabel(*suggested_path);
    std::snprintf(state_->scene_file_text.data(), state_->scene_file_text.size(), "%s",
                  text.c_str());
  }
  state_->scene_file_dialog = State::FileDialog::SavePath;
  state_->scene_file_focus_path = true;
  state_->scene_file_popup_pending = true;
}
bool EditorImGuiHost::SceneFileDialogBusy() const noexcept {
  return state_->scene_file_dialog != State::FileDialog::None ||
         state_->scene_file_output.has_value();
}

void EditorImGuiHost::RequestSceneOverwrite(SceneFileRequest request) {
  Activate(state_->context);
  CancelSceneGestures(*state_);
  CancelInspectorDrafts(*state_);
  ImGui::ClearActiveID();
  state_->scene_file_close_popup = request.close_after_save;
  state_->scene_file_intent = std::move(request);
  state_->scene_file_dialog = State::FileDialog::Overwrite;
  state_->scene_file_popup_pending = true;
}

void EditorImGuiHost::RequestSceneUnsavedChoice(SceneFileRequest request) {
  state_->scene_file_intent = std::move(request);
  state_->scene_file_dialog = State::FileDialog::Unsaved;
  state_->scene_file_popup_pending = true;
}

void EditorImGuiHost::RequestCloseConfirmation() noexcept {
  if (state_->game_input_save_requested)
    state_->game_input_binding_status.clear();
  state_->game_input_save_requested.reset();
  state_->game_input_binding_open = state_->game_input_binding_pending = false;
  state_->scene_file_close_popup = false;
  state_->scene_file_intent.reset();
  state_->scene_file_output.reset();
  state_->scene_file_dialog = State::FileDialog::None;
  state_->scene_file_popup_pending = false;
  state_->play_apply_open = false;
  state_->play_apply_popup_pending = false;
  state_->game_input_focused = false;
  state_->close_prompt_requested = true;
}

CloseChoice EditorImGuiHost::TakeCloseChoice() noexcept {
  return std::exchange(state_->close_choice, CloseChoice::None);
}

bool EditorImGuiHost::GameInputFocused() const noexcept { return state_->game_input_focused; }
std::uint32_t EditorImGuiHost::GameInputUser() const noexcept { return state_->game_input_user; }
bool EditorImGuiHost::SetGameInputUser(std::uint32_t user) noexcept {
  if (user >= PlayInputBindings::kMaximumUsers)
    return false;
  if (state_->game_input_user != user) {
    state_->game_input_user = user;
    state_->game_input_focused = false;
  }
  return true;
}
PlayInputBindings EditorImGuiHost::GameInputBindings() const noexcept {
  return state_->game_input_bindings;
}
bool EditorImGuiHost::SetGameInputBindings(const PlayInputBindings &bindings,
                                           const ProjectWorkspace &workspace) {
  if (!bindings.Valid() || workspace.Root().empty())
    return false;
  if (state_->game_input_root != workspace.Root() ||
      state_->game_input_project != workspace.Project().id) {
    state_->game_input_user = 0;
    state_->game_input_focused = false;
  }
  state_->game_input_bindings = bindings;
  state_->game_input_binding_status.clear();
  state_->game_input_root = workspace.Root();
  state_->game_input_project = workspace.Project().id;
  state_->game_input_binding_open = state_->game_input_binding_pending = false;
  state_->game_input_save_requested.reset();
  return true;
}
std::optional<GameInputBindingsSaveRequest> EditorImGuiHost::TakeGameInputBindingsSaveRequest() {
  return std::exchange(state_->game_input_save_requested, std::nullopt);
}
void EditorImGuiHost::SetGameInputBindingsStatus(std::string message) {
  state_->game_input_binding_status = std::move(message);
}
std::string_view EditorImGuiHost::GameplayLibrary() const noexcept {
  return state_->gameplay_library.data();
}
void EditorImGuiHost::SetGameplayLibrary(std::string_view library,
                                         std::uint64_t project_generation) {
  if (state_->game_was_running)
    return;
  if (project_generation != 0)
    state_->gameplay_project_generation = project_generation;
  const auto count = std::min(library.size(), state_->gameplay_library.size() - 1);
  if (count)
    std::memcpy(state_->gameplay_library.data(), library.data(), count);
  state_->gameplay_library[count] = 0;
}
void EditorImGuiHost::SetGameplayStatus(std::string message) {
  state_->gameplay_status = std::move(message);
}
bool EditorImGuiHost::SetPlayHostMemory(std::optional<PlayHostMemoryObservation> observation) {
  if (!observation) {
    state_->play_memory.reset();
    state_->play_memory_text.clear();
    state_->play_memory_open = false;
    return true;
  }
  const auto valid = [](const PlayHostAllocationCounters &c) {
    return c.live_allocations <= c.peak_allocations && c.live_bytes <= c.peak_bytes &&
           c.reclaimed_allocations <= c.peak_allocations && c.reclaimed_bytes <= c.peak_bytes &&
           (!c.live_allocations == !c.live_bytes) && (!c.peak_allocations == !c.peak_bytes) &&
           (!c.reclaimed_allocations == !c.reclaimed_bytes);
  };
  const auto &value = *observation;
  if (value.project.IsNil() || !value.root.is_absolute() || value.root.native().size() > 4096 ||
      !value.project_generation ||
      (value.current && (!valid(*value.current) || value.current->reclaimed_allocations ||
                         value.current->reclaimed_bytes)) ||
      (value.last_teardown &&
       (!valid(*value.last_teardown) || value.last_teardown->live_allocations ||
        value.last_teardown->live_bytes)))
    return false;
  state_->play_memory = std::move(observation);
  return true;
}

std::optional<PlayTransformReview> EditorImGuiHost::TakePlayApplyRequest() {
  return std::exchange(state_->play_apply_requested, std::nullopt);
}

bool EditorImGuiHost::TakeProfileExportRequest() noexcept {
  return std::exchange(state_->profile_export_requested, false);
}
bool EditorImGuiHost::TakeProfileJsonExportRequest() noexcept {
  return std::exchange(state_->profile_json_export_requested, false);
}
bool EditorImGuiHost::TakeProfileCsvImportRequest() noexcept {
  return std::exchange(state_->profile_csv_import_requested, false);
}
bool EditorImGuiHost::TakeProfileJsonImportRequest() noexcept {
  return std::exchange(state_->profile_json_import_requested, false);
}
bool EditorImGuiHost::SetImportedProfileCapture(FrameProcessingCapture capture) {
  if (state_->profile_project_root.empty() || capture.samples.empty() ||
      capture.samples.size() > 600)
    return false;
  std::uint64_t previous = 0;
  for (const auto &sample : capture.samples) {
    if (sample.frame == 0 || sample.frame <= previous || !std::isfinite(sample.cpu_ms) ||
        sample.cpu_ms < 0 || sample.gpu_ms != 0 || sample.memory_bytes != 0)
      return false;
    previous = sample.frame;
  }
  state_->imported_profile = std::move(capture);
  return true;
}
bool EditorImGuiHost::TakeMemoryExportRequest() noexcept {
  return std::exchange(state_->memory_export_requested, false);
}
bool EditorImGuiHost::TakeMemoryImportRequest() noexcept {
  return std::exchange(state_->memory_import_requested, false);
}
bool EditorImGuiHost::SetImportedMemoryCapture(ProcessMemoryCapture capture) {
  if (state_->profile_project_root.empty() || !ValidateProcessMemorySamples(capture.samples))
    return false;
  state_->imported_memory = std::move(capture);
  return true;
}
bool EditorImGuiHost::TakeGpuExportRequest() noexcept {
  return std::exchange(state_->gpu_export_requested, false);
}
bool EditorImGuiHost::TakeGpuImportRequest() noexcept {
  return std::exchange(state_->gpu_import_requested, false);
}
bool EditorImGuiHost::SetImportedGpuCapture(GpuTimingCapture capture) {
  if (state_->profile_project_root.empty() ||
      !ValidateGpuTimingSamples(capture.source, capture.samples))
    return false;
  state_->imported_gpu = std::move(capture);
  return true;
}
std::optional<MeshMemoryCaptureRequest> EditorImGuiHost::TakeMeshMemoryExportRequest() {
  auto request = std::exchange(state_->mesh_memory_export_request, std::nullopt);
  return state_->mesh_export_allowed && state_->app_focused && !state_->close_prompt_requested
             ? request
             : std::nullopt;
}
std::optional<MeshMemoryCaptureRequest> EditorImGuiHost::TakeMeshMemoryImportRequest() {
  auto request = std::exchange(state_->mesh_memory_import_request, std::nullopt);
  return state_->mesh_capture_allowed && state_->app_focused && !state_->close_prompt_requested
             ? request
             : std::nullopt;
}
bool EditorImGuiHost::SetImportedMeshMemoryCapture(const MeshMemoryCaptureRequest &request,
                                                   MeshMemoryCapture capture) {
  if (!state_->mesh_capture_allowed || !state_->app_focused || state_->close_prompt_requested ||
      request.root.empty() || request.root != state_->profile_project_root ||
      request.project.ToString() != state_->profile_project_id ||
      !ValidateMeshMemorySamples(capture.samples))
    return false;
  state_->imported_mesh_memory = std::move(capture);
  return true;
}
void EditorImGuiHost::OpenChromeTraceImport() noexcept { state_->chrome_trace_open = true; }
std::optional<ChromeTraceImportRequest> EditorImGuiHost::TakeChromeTraceImportRequest() {
  return std::exchange(state_->chrome_trace_request, std::nullopt);
}
bool EditorImGuiHost::SetImportedChromeTrace(ChromeTraceCapture capture) {
  if (state_->profile_project_root.empty() || !ChromeTraceImporter::Validate(capture))
    return false;
  state_->imported_chrome_trace = std::move(capture);
  return true;
}
void EditorImGuiHost::SetProfileExportStatus(std::string message) {
  state_->profile_export_status = std::move(message);
}

std::optional<StaticExportRequest> EditorImGuiHost::TakeStaticExportRequest() {
  return std::exchange(state_->static_export_request, std::nullopt);
}
void EditorImGuiHost::SetProjectBuildSettings(const ProjectWorkspace &workspace,
                                              ProjectBuildSettings settings, bool ready,
                                              std::string status) {
  if (settings.build.output.size() > ProjectBuildSettings::kMaximumPathBytes ||
      settings.build.script_manifest.size() > ProjectBuildSettings::kMaximumPathBytes ||
      !foundation::IsValidUtf8(settings.build.output) ||
      !foundation::IsValidUtf8(settings.build.script_manifest) ||
      settings.animation_clips.size() > 4096 ||
      settings.scenes.size() > ProjectBuildSettings::kMaximumScenes || status.size() > 4096 ||
      !foundation::IsValidUtf8(status) ||
      std::ranges::any_of(settings.scenes, [](const auto &entry) {
        return entry.path.size() > ProjectBuildSettings::kMaximumPathBytes ||
               !foundation::IsValidUtf8(entry.path);
      }))
    return;
  if (workspace.Project().id != state_->build_settings_project ||
      workspace.Root() != state_->build_settings_root) {
    state_->build_settings_open = false;
    state_->build_settings_request.reset();
    state_->build_settings_selected.reset();
    state_->build_settings_path.fill('\0');
    state_->game_build_status.clear();
    state_->game_run_status.clear();
    state_->game_build_progress = {};
    state_->game_build_progress_available = false;
    state_->saved_game_decision_pending = false;
    state_->saved_game_decision.reset();
  }
  state_->build_settings_project = workspace.Project().id;
  state_->build_settings_root = workspace.Root();
  state_->game_build_script = settings.build.mode == GameBuildMode::ScriptProject;
  std::fill(std::begin(state_->game_build_output), std::end(state_->game_build_output), '\0');
  std::copy(settings.build.output.begin(), settings.build.output.end(),
            std::begin(state_->game_build_output));
  std::fill(std::begin(state_->game_build_manifest), std::end(state_->game_build_manifest), '\0');
  std::copy(settings.build.script_manifest.begin(), settings.build.script_manifest.end(),
            std::begin(state_->game_build_manifest));
  state_->build_settings = std::move(settings);
  state_->build_animation_picker.reset();
  state_->build_settings_ready = ready;
  state_->build_settings_status = std::move(status);
}
std::optional<ProjectBuildSettingsRequest> EditorImGuiHost::TakeProjectBuildSettingsRequest() {
  return std::exchange(state_->build_settings_request, std::nullopt);
}
void EditorImGuiHost::SetGameBuildStatus(bool busy, std::string message) {
  state_->game_build_busy = busy;
  if (foundation::IsValidUtf8(message) && message.size() <= 8192)
    state_->game_build_status = std::move(message);
}
void EditorImGuiHost::SetGameBuildProgress(GameBuildProgress progress) {
  const auto valid = [](const std::string &value, std::size_t maximum) {
    return value.size() <= maximum && foundation::IsValidUtf8(value) &&
           value.find('\0') == value.npos && value.find('\x1b') == value.npos;
  };
  if (progress.stage > GameBuildStage::Cancelled ||
      !valid(progress.output, GameBuildProgress::kMaximumOutputBytes) ||
      progress.diagnostics.size() > GameBuildProgress::kMaximumDiagnostics ||
      std::ranges::any_of(progress.diagnostics, [&](const auto &value) {
        return value.severity > GameBuildDiagnosticSeverity::Error ||
               !valid(value.file, GameBuildProgress::kMaximumDiagnosticBytes) ||
               !valid(value.message, GameBuildProgress::kMaximumDiagnosticBytes);
      }))
    return;
  state_->game_build_progress = std::move(progress);
  state_->game_build_progress_available = true;
}
void EditorImGuiHost::SetGameRunStatus(bool running, std::string message) {
  state_->game_run_busy = running;
  if (foundation::IsValidUtf8(message) && message.size() <= 8192)
    state_->game_run_status = std::move(message);
}
void EditorImGuiHost::RequestSavedGameDecision() {
  state_->saved_game_decision_pending = true;
  state_->saved_game_decision.reset();
  state_->game_input_focused = false;
}
std::optional<SavedGameDecision> EditorImGuiHost::TakeSavedGameDecision() {
  return std::exchange(state_->saved_game_decision, std::nullopt);
}
#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
ProjectBuildSettingsTestState
EditorImGuiTestAccess::ProjectBuildSettingsSnapshot(const EditorImGuiHost &host) {
  const auto &state = *host.state_;
  return {state.build_settings_open,
          state.build_settings_ready,
          state.build_settings.build,
          {state.game_build_script ? GameBuildMode::ScriptProject : GameBuildMode::SceneOnly,
           state.game_build_manifest, state.game_build_output},
          state.build_settings_status};
}
bool EditorImGuiTestAccess::ProjectGameBuildBusy(const EditorImGuiHost &host) {
  return host.state_->game_build_busy;
}
bool EditorImGuiTestAccess::ProjectGameRunBusy(const EditorImGuiHost &host) {
  return host.state_->game_run_busy;
}
std::optional<GameBuildStage>
EditorImGuiTestAccess::ProjectGameBuildStage(const EditorImGuiHost &host) {
  return host.state_->game_build_progress_available
             ? std::optional{host.state_->game_build_progress.stage}
             : std::nullopt;
}
std::size_t EditorImGuiTestAccess::ProjectGameBuildDiagnosticCount(const EditorImGuiHost &host) {
  return host.state_->game_build_progress.diagnostics.size();
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProjectBuildSettingsPosition(const EditorImGuiHost &host,
                                                    std::size_t index) {
  return index < host.state_->build_settings_positions.size()
             ? host.state_->build_settings_positions[index]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::BuildAnimationPosition(const EditorImGuiHost &host, std::size_t index) {
  return index < host.state_->build_animation_positions.size()
             ? host.state_->build_animation_positions[index]
             : std::nullopt;
}
std::vector<std::pair<runtime::AssetUuid, std::array<float, 2>>>
EditorImGuiTestAccess::BuildAnimationAssetPositions(const EditorImGuiHost &host, bool remove) {
  return remove ? host.state_->build_animation_remove_positions
                : host.state_->build_animation_add_positions;
}
std::vector<runtime::AssetUuid>
EditorImGuiTestAccess::BuildAnimationRoots(const EditorImGuiHost &host) {
  return host.state_->build_settings.animation_clips;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SavedGameDecisionPosition(const EditorImGuiHost &host, std::size_t index) {
  return index < host.state_->saved_game_decision_positions.size()
             ? host.state_->saved_game_decision_positions[index]
             : std::nullopt;
}
#endif
void EditorImGuiHost::SetStaticExportStatus(StaticExportSnapshot snapshot, bool busy) {
  if (snapshot.operation &&
      (!state_->scene_file_context || snapshot.source_project != state_->scene_file_token.project ||
       snapshot.document_generation != state_->scene_file_token.document_generation)) {
    snapshot = {};
    if (busy)
      snapshot.message = "A previous-scene export is pending; cancel or wait for its state check.";
  }
  if (snapshot.message.size() > 1024 || snapshot.relative_path.size() > 1024 ||
      snapshot.verify_command.size() > 1024 || snapshot.checksum.size() > 64 ||
      !foundation::IsValidUtf8(snapshot.message) ||
      !foundation::IsValidUtf8(snapshot.relative_path) ||
      !foundation::IsValidUtf8(snapshot.verify_command) ||
      !foundation::IsValidUtf8(snapshot.checksum))
    return;
  state_->static_export = std::move(snapshot);
  state_->static_export_busy = busy;
}

PlayCommand EditorImGuiHost::TakePlayCommand() noexcept {
  return std::exchange(state_->play_command, PlayCommand::None);
}

std::uint32_t EditorImGuiHost::Render(nexora::rhi::Device &device,
                                      nexora::rhi::TextureHandle target, std::uint32_t width,
                                      std::uint32_t height, nexora::rhi::ResourceState before,
                                      bool prepare_for_present) {
  Activate(state_->context);
  if (state_->game_scene_image || state_->authoring_scene_image)
    return 0; // Typed acquired-frame Scene images require the native RenderSurface owner.
  const auto *draw = ImGui::GetDrawData();
  if (draw == nullptr || draw->CmdListsCount == 0 || width == 0 || height == 0 ||
      HasUnsupportedDrawCallbacks(*draw))
    return 0;
  auto &renderer = state_->renderer;
  if (renderer.device != nullptr && renderer.device != &device)
    throw std::logic_error("Editor ImGui renderer is already bound to another device");
  renderer.device = &device;
  renderer.DiscardStaged();
  const auto completed = device.CompletedSubmissionValue();
  auto collect_fonts = [&] {
    for (auto it = renderer.retired_textures.begin(); it != renderer.retired_textures.end();) {
      if (it->completion > completed) {
        ++it;
        continue;
      }
      device.RetireTexture(it->texture);
      it = renderer.retired_textures.erase(it);
    }
  };
  collect_fonts();
  const auto memory = device.GpuMemoryUsage();
  if (memory.pending_texture.IsValid()) {
    if (memory.pending_texture == target || (memory.pending_texture == renderer.font_texture &&
                                             renderer.font_generation == state_->font_generation))
      return 0;
    for (const auto *list : draw->CmdLists)
      for (const auto &command : list->CmdBuffer) {
        if (command.UserCallback || !command.ElemCount)
          continue;
        const auto id = static_cast<std::uint64_t>(command.GetTexID());
        const auto index = static_cast<std::uint32_t>(id);
        if (index && index < renderer.textures.size()) {
          const auto &slot = renderer.textures[index];
          if (slot.live && slot.generation == (id >> 32U) && slot.texture == memory.pending_texture)
            return 0;
        }
      }
  }
  auto slot_index = renderer.upload_slot;
  auto available = [&](const auto &slot) {
    return !memory.pending_buffer.IsValid() ||
           (slot.vertices != memory.pending_buffer && slot.indices != memory.pending_buffer);
  };
  for (std::size_t i = 0; i < renderer.upload_slots.size(); ++i) {
    const auto index = (renderer.upload_slot + i) % renderer.upload_slots.size();
    const auto &slot = renderer.upload_slots[index];
    if (!available(slot))
      continue;
    if (!available(renderer.upload_slots[slot_index]))
      slot_index = index;
    if (slot.completion <= completed) {
      slot_index = index;
      break;
    }
  }
  auto &upload = renderer.upload_slots[slot_index];
  if (!available(upload))
    return 0;
  // Only completed, unselected ring entries may be sacrificed under pressure.
  auto reclaim = [&] {
    bool freed = false;
    for (auto &slot : renderer.upload_slots)
      if (&slot != &upload && slot.completion <= completed && available(slot) &&
          (slot.vertices.IsValid() || slot.indices.IsValid())) {
        renderer.ReleaseSlot(slot);
        freed = true;
      }
    if (freed)
      device.TrimGpuMemory();
    return freed;
  };
  if (!renderer.pipeline.IsValid())
    renderer.pipeline =
        device.CreatePipeline({0x494d4755494c4159ULL, 0x494d475549534844ULL,
                               nexora::rhi::TextureFormat::Rgba8Unorm, "Editor ImGui"});
  if (!renderer.font_texture.IsValid() || renderer.font_generation != state_->font_generation) {
    if (renderer.font_texture.IsValid())
      renderer.retired_textures.reserve(renderer.retired_textures.size() + 1);
    unsigned char *pixels = nullptr;
    int atlas_width = 0, atlas_height = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &atlas_width, &atlas_height);
    if (!pixels || atlas_width <= 0 || atlas_height <= 0 ||
        static_cast<std::uint64_t>(atlas_width) > UINT32_MAX / 4 ||
        static_cast<std::uint64_t>(atlas_width) * atlas_height > SIZE_MAX / 4)
      throw std::runtime_error("invalid ImGui font pixels");
    const nexora::rhi::TextureDescriptor descriptor{
        static_cast<std::uint32_t>(atlas_width), static_cast<std::uint32_t>(atlas_height),
        nexora::rhi::TextureFormat::Rgba8Unorm, nexora::rhi::ResourceState::ShaderRead,
        "Editor ImGui font atlas"};
    try {
      renderer.staged_font = device.CreateTexture(descriptor);
    } catch (const nexora::rhi::GpuBudgetExceeded &) {
      if (!reclaim())
        throw;
      renderer.staged_font = device.CreateTexture(descriptor);
    }
    try {
      device.WriteTextureRgba8(renderer.staged_font,
                               std::span{reinterpret_cast<const std::byte *>(pixels),
                                         static_cast<std::size_t>(atlas_width) * atlas_height * 4U},
                               static_cast<std::uint32_t>(atlas_width) * 4U);
    } catch (...) {
      renderer.DiscardStaged();
      throw;
    }
    if (renderer.font_texture.IsValid()) {
      std::uint64_t last_use = 0;
      for (const auto &slot : renderer.upload_slots)
        last_use = std::max(last_use, slot.completion);
      renderer.retired_textures.push_back({renderer.font_texture, last_use});
    }
    renderer.font_texture = std::exchange(renderer.staged_font, {});
    renderer.textures[0].texture = renderer.font_texture;
    renderer.textures[0].live = true;
    ImGui::GetIO().Fonts->SetTexID(static_cast<ImTextureID>(TextureId(0, 1)));
    renderer.font_generation = state_->font_generation;
    ++state_->renderer_metrics.font_rebuilds;
    collect_fonts();
  }
  if (upload.completion > device.CompletedSubmissionValue()) {
    device.WaitForSubmission(upload.completion);
    ++state_->renderer_metrics.completion_waits;
  }
  std::size_t total_vertex_bytes = 0, total_index_bytes = 0;
  for (int index = 0; index < draw->CmdListsCount; ++index) {
    total_vertex_bytes +=
        static_cast<std::size_t>(draw->CmdLists[index]->VtxBuffer.Size) * sizeof(ImDrawVert);
    total_index_bytes +=
        static_cast<std::size_t>(draw->CmdLists[index]->IdxBuffer.Size) * sizeof(ImDrawIdx);
  }
  const auto ensure_buffer = [&](nexora::rhi::BufferHandle &buffer, std::uint64_t &capacity,
                                 std::uint64_t required, std::string_view name) {
    if (capacity >= required && (buffer.IsValid() || !required))
      return;
    auto size = GrownCapacity(required);
    for (;;) {
      try {
        renderer.staged_buffer = device.CreateBuffer({size, std::string(name)});
        break;
      } catch (const nexora::rhi::GpuBudgetExceeded &) {
        if (size != required) {
          size = required;
          continue;
        }
        if (!reclaim())
          throw;
      }
    }
    try {
      if (buffer.IsValid())
        device.RetireBuffer(buffer);
    } catch (...) {
      renderer.DiscardStaged();
      throw;
    }
    buffer = std::exchange(renderer.staged_buffer, {});
    capacity = size;
    ++state_->renderer_metrics.buffer_reallocations;
  };
  ensure_buffer(upload.vertices, upload.vertex_capacity, total_vertex_bytes,
                "Editor ImGui vertex ring");
  ensure_buffer(upload.indices, upload.index_capacity, total_index_bytes,
                "Editor ImGui index ring");
  auto commands = device.CreateCommandList(nexora::rhi::QueueType::Graphics);
  commands->Transition({target, before, nexora::rhi::ResourceState::RenderTarget});
  commands->BeginRendering({target, width, height});
  commands->BindPipeline(renderer.pipeline);
  std::uint32_t submitted = 0;
  std::uint64_t vertex_offset_bytes = 0, index_offset_bytes = 0;
  for (int list_index = 0; list_index < draw->CmdListsCount; ++list_index) {
    const auto *list = draw->CmdLists[list_index];
    if (list->VtxBuffer.empty() || list->IdxBuffer.empty())
      continue;
    const auto vertex_bytes = std::as_bytes(
        std::span{list->VtxBuffer.Data, static_cast<std::size_t>(list->VtxBuffer.Size)});
    const auto index_bytes = std::as_bytes(
        std::span{list->IdxBuffer.Data, static_cast<std::size_t>(list->IdxBuffer.Size)});
    device.WriteBuffer(upload.vertices, vertex_offset_bytes, vertex_bytes);
    device.WriteBuffer(upload.indices, index_offset_bytes, index_bytes);
    commands->BindVertexBuffer(upload.vertices, vertex_offset_bytes);
    commands->BindIndexBuffer(upload.indices,
                              sizeof(ImDrawIdx) == 2 ? nexora::rhi::IndexFormat::Uint16
                                                     : nexora::rhi::IndexFormat::Uint32,
                              index_offset_bytes);
    for (const auto &draw_command : list->CmdBuffer) {
      if (draw_command.UserCallback == ImDrawCallback_ResetRenderState) {
        commands->BindPipeline(renderer.pipeline);
        commands->BindVertexBuffer(upload.vertices, vertex_offset_bytes);
        commands->BindIndexBuffer(upload.indices,
                                  sizeof(ImDrawIdx) == 2 ? nexora::rhi::IndexFormat::Uint16
                                                         : nexora::rhi::IndexFormat::Uint32,
                                  index_offset_bytes);
        // Each following draw independently restores its texture and scissor.
        continue;
      }
      if (draw_command.ElemCount > 0) {
        const auto texture_id = static_cast<std::uint64_t>(draw_command.GetTexID());
        const auto texture_index = static_cast<std::uint32_t>(texture_id);
        const auto texture_generation = static_cast<std::uint32_t>(texture_id >> 32U);
        nexora::rhi::TextureHandle texture = renderer.font_texture;
        if (texture_index < renderer.textures.size() && renderer.textures[texture_index].live &&
            renderer.textures[texture_index].generation == texture_generation) {
          texture = renderer.textures[texture_index].texture;
        } else {
          ++state_->renderer_metrics.rejected_textures;
        }
        commands->BindTexture(0, texture);
        const auto left = std::max(0.0F, (draw_command.ClipRect.x - draw->DisplayPos.x) *
                                             draw->FramebufferScale.x);
        const auto top = std::max(0.0F, (draw_command.ClipRect.y - draw->DisplayPos.y) *
                                            draw->FramebufferScale.y);
        const auto right =
            std::min(static_cast<float>(width),
                     (draw_command.ClipRect.z - draw->DisplayPos.x) * draw->FramebufferScale.x);
        const auto bottom =
            std::min(static_cast<float>(height),
                     (draw_command.ClipRect.w - draw->DisplayPos.y) * draw->FramebufferScale.y);
        if (right <= left || bottom <= top)
          continue;
        commands->SetScissor({static_cast<std::int32_t>(left), static_cast<std::int32_t>(top),
                              static_cast<std::uint32_t>(right - left),
                              static_cast<std::uint32_t>(bottom - top)});
        commands->DrawIndexed(draw_command.ElemCount, 1, draw_command.IdxOffset,
                              static_cast<std::int32_t>(draw_command.VtxOffset));
        ++submitted;
      }
    }
    vertex_offset_bytes += vertex_bytes.size();
    index_offset_bytes += index_bytes.size();
  }
  commands->EndRendering();
  commands->Transition({target, nexora::rhi::ResourceState::RenderTarget,
                        prepare_for_present ? nexora::rhi::ResourceState::Present
                                            : nexora::rhi::ResourceState::ShaderRead});
  upload.completion = device.Submit(*commands);
  renderer.upload_slot = (slot_index + 1) % renderer.upload_slots.size();
  ++state_->renderer_metrics.frames;
  state_->renderer_metrics.draw_calls += submitted;
  return submitted;
}

void EditorImGuiHost::ReleaseRenderer(nexora::rhi::Device &device) {
  auto &renderer = state_->renderer;
  if (renderer.device == nullptr)
    return;
  if (renderer.device != &device)
    throw std::logic_error("Editor ImGui renderer belongs to another device");
  device.WaitIdle();
  renderer.DiscardStaged();
  for (auto &upload : renderer.upload_slots)
    renderer.ReleaseSlot(upload);
  while (!renderer.retired_textures.empty()) {
    device.RetireTexture(renderer.retired_textures.back().texture);
    renderer.retired_textures.pop_back();
  }
  if (renderer.font_texture.IsValid()) {
    device.RetireTexture(renderer.font_texture);
    renderer.font_texture = {};
    renderer.textures[0] = {};
  }
  if (renderer.pipeline.IsValid())
    device.DestroyPipeline(renderer.pipeline);
  renderer = {};
}

RendererMetrics EditorImGuiHost::GetRendererMetrics() const noexcept {
  return state_->renderer_metrics;
}

std::uint64_t EditorImGuiHost::RegisterTexture(nexora::rhi::Device &device,
                                               nexora::rhi::TextureHandle texture) {
  auto &renderer = state_->renderer;
  if (!texture.IsValid() || (renderer.device != nullptr && renderer.device != &device) ||
      state_->next_texture_generation > std::numeric_limits<std::uint32_t>::max())
    return 0;
  const auto generation = static_cast<std::uint32_t>(state_->next_texture_generation++);
  renderer.device = &device;
  for (std::uint32_t index = 1; index < renderer.textures.size(); ++index) {
    auto &slot = renderer.textures[index];
    if (!slot.live) {
      slot.texture = texture;
      slot.generation = generation;
      slot.live = true;
      return TextureId(index, generation);
    }
  }
  if (renderer.textures.size() >= std::numeric_limits<std::uint32_t>::max())
    return 0;
  renderer.textures.push_back({texture, generation, true});
  return TextureId(static_cast<std::uint32_t>(renderer.textures.size() - 1), generation);
}

std::uint64_t EditorImGuiHost::RegisterNativeTexture(std::uint32_t width, std::uint32_t height,
                                                     std::span<const std::byte> pixels,
                                                     bool nearest) {
  constexpr std::size_t maximum_bytes = 16U * 1024U * 1024U;
  if (width == 0 || height == 0 || width > 1024 || height > 1024 ||
      pixels.size() != static_cast<std::size_t>(width) * height * 4U ||
      pixels.size() > maximum_bytes - state_->native_texture_bytes ||
      state_->next_texture_generation > std::numeric_limits<std::uint32_t>::max())
    return 0;
  auto &textures = state_->native_textures;
  std::size_t index = 1;
  while (index < textures.size() && textures[index].generation != 0)
    ++index;
  if (index == 65)
    return 0;
  State::NativeTextureSlot slot{width,
                                height,
                                {pixels.begin(), pixels.end()},
                                static_cast<std::uint32_t>(state_->next_texture_generation),
                                0,
                                nearest};
  if (index == textures.size())
    textures.push_back(std::move(slot));
  else
    textures[index] = std::move(slot);
  ++state_->next_texture_generation;
  state_->native_texture_bytes += pixels.size();
  return TextureId(static_cast<std::uint32_t>(index), textures[index].generation);
}

bool EditorImGuiHost::UnregisterTexture(std::uint64_t texture_id) noexcept {
  const auto index = static_cast<std::uint32_t>(texture_id);
  const auto generation = static_cast<std::uint32_t>(texture_id >> 32U);
  auto &native = state_->native_textures;
  if (index != 0 && index < native.size() && generation != 0 &&
      native[index].generation == generation) {
    state_->native_texture_bytes -= native[index].pixels.size();
    native[index] = {};
    return true;
  }
  auto &textures = state_->renderer.textures;
  if (index == 0 || index >= textures.size() || !textures[index].live ||
      textures[index].generation != generation)
    return false;
  textures[index].live = false;
  textures[index].texture = {};
  textures[index].generation = 0;
  return true;
}

std::string EditorImGuiHost::SaveLayout() const {
  Activate(state_->context);
  std::size_t size = 0;
  const char *contents = ImGui::SaveIniSettingsToMemory(&size);
  return {contents, size};
}

bool EditorImGuiHost::LoadLayout(std::string_view layout) {
  if (layout.empty() || layout.find("[Window]") == std::string_view::npos)
    return false;
  Activate(state_->context);
  ImGui::LoadIniSettingsFromMemory(layout.data(), layout.size());
  state_->initial_dock_layout_built = true;
  state_->loaded_layout = true;
  state_->focus_initial_content = false;
  state_->focus_initial_scene = false;
  return true;
}

SceneOverviewCamera EditorImGuiHost::GetSceneOverviewCamera() const noexcept {
  return {state_->scene_center_world.x, state_->scene_center_world.y,
          state_->scene_pixels_per_unit};
}

bool EditorImGuiHost::SetSceneOverviewCamera(SceneOverviewCamera camera) noexcept {
  if (!std::isfinite(camera.x) || !std::isfinite(camera.z) ||
      !std::isfinite(camera.pixels_per_unit) ||
      std::abs(camera.x) > std::numeric_limits<float>::max() ||
      std::abs(camera.z) > std::numeric_limits<float>::max() || camera.pixels_per_unit < 4.0 ||
      camera.pixels_per_unit > 256.0)
    return false;
  state_->scene_center_world = {static_cast<float>(camera.x), static_cast<float>(camera.z)};
  state_->scene_pixels_per_unit = static_cast<float>(camera.pixels_per_unit);
  return true;
}

void EditorImGuiHost::SetGameTwoDAvailable(bool available) noexcept {
  state_->game_two_d_available = available;
  if (!available) {
    if (state_->game_two_d_selected)
      state_->game_input_focused = false;
    state_->game_two_d_selected = false;
    state_->game_two_d_status.clear();
  }
}
void EditorImGuiHost::SetGameTwoDStatus(std::string message) {
  state_->game_two_d_status = std::move(message);
}
std::optional<Nexora::Presentation::SceneViewport>
EditorImGuiHost::GameTwoDViewport() const noexcept {
  return state_->game_two_d_viewport;
}
bool EditorImGuiHost::DrawGameTwoDSprites(const Nexora::Presentation::UiDrawData &packet) {
  return DrawGameSprites(packet, false, {});
}
bool EditorImGuiHost::DrawGameScene(Nexora::Presentation::SceneTextureReference scene,
                                    const Nexora::Presentation::UiDrawData &packet) {
  return DrawGameSprites(packet, true, scene);
}
bool EditorImGuiHost::DrawGameSprites(const Nexora::Presentation::UiDrawData &packet, bool native,
                                      Nexora::Presentation::SceneTextureReference scene) {
  Activate(state_->context);
  const auto target = native ? state_->native_game_viewport : state_->game_two_d_viewport;
  auto *list = native ? state_->game_native_draw_list : state_->game_two_d_draw_list;
  if (!state_->game_two_d_frame_open || !target || !list ||
      (native ? state_->game_native_composed
              : (state_->game_two_d_drawn || !state_->game_two_d_available ||
                 !state_->game_two_d_selected)) ||
      (scene != Nexora::Presentation::SceneTextureReference{} && (!scene.surface || !scene.frame)))
    return false;
  if (!Nexora::Presentation::ValidateSpriteInstances(packet) || !packet.indices32Bit ||
      !packet.textureUploads.empty() || !packet.spriteInstances.empty() ||
      packet.vertices.size() > 4096 * 4 ||
      packet.indices.size() > 4096 * 6 * sizeof(std::uint32_t) ||
      packet.indices.size() % sizeof(std::uint32_t) || packet.commands.size() > 4096)
    return false;
  const auto viewport = *target;
  const auto scale = ImGui::GetIO().DisplayFramebufferScale;
  if (!std::isfinite(scale.x) || !std::isfinite(scale.y) || scale.x <= 0 || scale.y <= 0)
    return false;
  const auto index_count = packet.indices.size() / sizeof(std::uint32_t);
  const auto index = [&](std::size_t at) {
    std::uint32_t value{};
    std::memcpy(&value, packet.indices.data() + at * sizeof(value), sizeof(value));
    return value;
  };
  for (const auto &v : packet.vertices)
    if (!std::isfinite(v.position[0]) || !std::isfinite(v.position[1]) || !std::isfinite(v.uv[0]) ||
        !std::isfinite(v.uv[1]) ||
        std::abs((double(viewport.x) + v.position[0]) / scale.x) >
            std::numeric_limits<float>::max() ||
        std::abs((double(viewport.y) + v.position[1]) / scale.y) >
            std::numeric_limits<float>::max())
      return false;
  std::size_t quads{};
  for (const auto &command : packet.commands) {
    if (command.sceneTexture != Nexora::Presentation::SceneTextureReference{} ||
        !command.elementCount || command.elementCount % 6 || command.instanceCount ||
        command.firstInstance || command.indexOffset > index_count ||
        command.elementCount > index_count - command.indexOffset || command.clipX < 0 ||
        command.clipY < 0 || !command.clipWidth || !command.clipHeight ||
        std::uint64_t(command.clipX) + static_cast<float>(command.clipWidth) > viewport.width ||
        std::uint64_t(command.clipY) + static_cast<float>(command.clipHeight) > viewport.height ||
        command.elementCount / 6 > 4096 - quads)
      return false;
    quads += command.elementCount / 6;
    const auto slot = static_cast<std::uint32_t>(command.textureId);
    const auto generation = static_cast<std::uint32_t>(command.textureId >> 32U);
    if (!slot || slot >= state_->native_textures.size() || !generation ||
        state_->native_textures[slot].generation != generation)
      return false;
    if (command.spriteMask)
      for (unsigned i = 0; i < command.spriteMask->count; ++i) {
        const auto texture = command.spriteMask->textures[i];
        const auto maskSlot = static_cast<std::uint32_t>(texture);
        const auto maskGeneration = static_cast<std::uint32_t>(texture >> 32U);
        if (!maskSlot || maskSlot >= state_->native_textures.size() || !maskGeneration ||
            state_->native_textures[maskSlot].generation != maskGeneration)
          return false;
      }
    const auto end = std::size_t(command.indexOffset) + command.elementCount;
    for (std::size_t i = command.indexOffset; i < end; i += 6) {
      for (unsigned corner = 0; corner < 6; ++corner) {
        const auto at = std::int64_t(index(i + corner)) + command.vertexOffset;
        if (at < 0 || std::uint64_t(at) >= packet.vertices.size())
          return false;
      }
      if (index(i) != index(i + 3) || index(i + 2) != index(i + 4))
        return false;
      const auto color =
          packet.vertices[std::size_t(std::int64_t(index(i)) + command.vertexOffset)].color;
      for (unsigned corner : {1U, 2U, 5U})
        if (packet.vertices[std::size_t(std::int64_t(index(i + corner)) + command.vertexOffset)]
                .color != color)
          return false;
    }
  }
  const ImVec2 low{float(viewport.x) / scale.x, float(viewport.y) / scale.y};
  const ImVec2 high{float(viewport.x + viewport.width) / scale.x,
                    float(viewport.y + viewport.height) / scale.y};
  list->PushClipRect(native ? state_->game_native_clip_min : state_->game_two_d_clip_min,
                     native ? state_->game_native_clip_max : state_->game_two_d_clip_max, false);
  list->PushClipRect(low, high, true);
  if (native) {
    if (scene != Nexora::Presentation::SceneTextureReference{}) {
      const auto first = static_cast<unsigned>(list->IdxBuffer.Size);
      // The owning index range, not an integer texture convention, carries the Scene binding.
      list->AddImage(ImTextureID(0), low, high);
      state_->game_scene_image = State::SceneImage{list, first, 6, scene};
    } else
      list->AddRectFilled(low, high, IM_COL32(10, 20, 41, 255));
  }
  for (const auto &command : packet.commands) {
    list->PushClipRect({(float(viewport.x) + static_cast<float>(command.clipX)) / scale.x,
                        (float(viewport.y) + static_cast<float>(command.clipY)) / scale.y},
                       {(float(viewport.x) + static_cast<float>(command.clipX) +
                         static_cast<float>(command.clipWidth)) /
                            scale.x,
                        (float(viewport.y) + static_cast<float>(command.clipY) +
                         static_cast<float>(command.clipHeight)) /
                            scale.y},
                       true);
    const bool sliced = command.sampleBounds != std::array<float, 4>{0, 0, 1, 1};
    if (sliced) {
      auto bounds = command.sampleBounds;
      list->AddCallback(detail::SpriteSampleBoundsCallback, bounds.data(), sizeof(bounds));
    }
    if (command.spriteMask) {
      auto mask = *command.spriteMask;
      for (unsigned i = 0; i < mask.count; ++i) {
        auto &layer = mask.layers[i];
        layer.u[2] -= layer.u[0] * viewport.x + layer.u[1] * viewport.y;
        layer.v[2] -= layer.v[0] * viewport.x + layer.v[1] * viewport.y;
        layer.u[0] *= scale.x;
        layer.u[1] *= scale.y;
        layer.v[0] *= scale.x;
        layer.v[1] *= scale.y;
      }
      list->AddCallback(detail::SpriteMaskCallback, &mask, sizeof(mask));
    }
    const auto end = std::size_t(command.indexOffset) + command.elementCount;
    for (std::size_t i = command.indexOffset; i < end; i += 6) {
      const auto &a = packet.vertices[std::size_t(std::int64_t(index(i)) + command.vertexOffset)];
      const auto &b =
          packet.vertices[std::size_t(std::int64_t(index(i + 1)) + command.vertexOffset)];
      const auto &c =
          packet.vertices[std::size_t(std::int64_t(index(i + 2)) + command.vertexOffset)];
      const auto &d =
          packet.vertices[std::size_t(std::int64_t(index(i + 5)) + command.vertexOffset)];
      const auto point = [&](const auto &v) {
        return ImVec2(static_cast<float>((double(viewport.x) + v.position[0]) / scale.x),
                      static_cast<float>((double(viewport.y) + v.position[1]) / scale.y));
      };
      list->AddImageQuad(ImTextureID(command.textureId), point(a), point(b), point(c), point(d),
                         {a.uv[0], a.uv[1]}, {b.uv[0], b.uv[1]}, {c.uv[0], c.uv[1]},
                         {d.uv[0], d.uv[1]}, a.color);
    }
    if (command.spriteMask) {
      Nexora::Presentation::SpriteMaskStack none;
      list->AddCallback(detail::SpriteMaskCallback, &none, sizeof(none));
    }
    if (sliced) {
      std::array<float, 4> bounds{0, 0, 1, 1};
      list->AddCallback(detail::SpriteSampleBoundsCallback, bounds.data(), sizeof(bounds));
    }
    list->PopClipRect();
  }
  list->PopClipRect();
  list->PopClipRect();
  if (native)
    state_->game_native_composed = true;
  else
    state_->game_two_d_drawn = true;
  return true;
}

std::optional<Nexora::Presentation::SceneViewport>
EditorImGuiHost::NativeGameViewport() const noexcept {
  return state_->native_game_viewport;
}
runtime::Id EditorImGuiHost::GameCameraSelection() const noexcept {
  return state_->game_camera_selection;
}
void EditorImGuiHost::SetNativeGameStatus(std::string message, bool available) {
  state_->native_game_status = std::move(message);
  state_->native_game_available = available;
}
bool EditorImGuiHost::DrawSceneImage(Nexora::Presentation::SceneTextureReference image) {
  Activate(state_->context);
  const auto viewport = NativeScenePreviewViewport();
  if (!state_->game_two_d_frame_open || !viewport || state_->authoring_scene_image ||
      !image.surface || !image.frame)
    return false;
  const auto scale = ImGui::GetIO().DisplayFramebufferScale;
  if (!std::isfinite(scale.x) || !std::isfinite(scale.y) || scale.x <= 0 || scale.y <= 0)
    return false;
  auto *list = state_->authoring_scene_draw_list;
  list->PushClipRect(state_->authoring_scene_clip_min, state_->authoring_scene_clip_max, false);
  const auto first = static_cast<unsigned>(list->IdxBuffer.Size);
  list->AddImage(ImTextureID(0), {float(viewport->x) / scale.x, float(viewport->y) / scale.y},
                 {float(viewport->x + viewport->width) / scale.x,
                  float(viewport->y + viewport->height) / scale.y});
  list->PopClipRect();
  state_->authoring_scene_image = State::SceneImage{list, first, 6, image};
  return true;
}

void EditorImGuiHost::SetConcurrentNativeViews(bool available) noexcept {
  state_->concurrent_native_views = available;
}

std::optional<Nexora::Presentation::SceneViewport>
EditorImGuiHost::SceneCanvasViewport() const noexcept {
  return state_->scene_canvas_viewport;
}

void EditorImGuiHost::SetNativeScenePreview(bool enabled) noexcept {
  if (state_->native_scene_preview != enabled)
    CancelSceneGestures(*state_);
  state_->native_scene_preview = enabled;
}

void EditorImGuiHost::SetNativeScenePreviewAvailable(bool available) noexcept {
  state_->native_scene_preview_available = available;
}

void EditorImGuiHost::SetSceneSpriteStatus(std::string message) {
  state_->scene_sprite_status = std::move(message);
}

void EditorImGuiHost::CancelNativeSceneTransform() noexcept {
  state_->native_scene_drag_origin.reset();
  state_->native_scene_drag.reset();
  state_->native_scene_drag_preview.reset();
}

NativeSceneOrbit EditorImGuiHost::GetNativeSceneOrbit() const noexcept {
  return state_->native_scene_orbit;
}

NativeSceneTool EditorImGuiHost::GetNativeSceneTool() const noexcept {
  return state_->native_scene_tool;
}

bool EditorImGuiHost::NativeSceneLocalAxes() const noexcept {
  return state_->native_scene_local_axes;
}

bool EditorImGuiHost::NativeSceneCenterPivot() const noexcept {
  return state_ && state_->native_scene_center_pivot;
}

bool EditorImGuiHost::SetNativeSceneOrbit(NativeSceneOrbit orbit) noexcept {
  if (!std::isfinite(orbit.yaw) || !std::isfinite(orbit.pitch) || !std::isfinite(orbit.distance) ||
      !std::isfinite(orbit.target_y) || std::abs(orbit.target_y) > 100000.0 ||
      orbit.pitch < -1.55 || orbit.pitch > 1.55 || orbit.distance < 2.0 || orbit.distance > 100.0)
    return false;
  orbit.yaw = std::remainder(orbit.yaw, 6.283185307179586);
  state_->native_scene_orbit = orbit;
  return true;
}

std::optional<Nexora::Presentation::SceneViewport>
EditorImGuiHost::NativeScenePreviewViewport() const noexcept {
  return state_->native_scene_preview && state_->authoring_scene_draw_list &&
                 !state_->overlapping_native_views
             ? state_->scene_canvas_viewport
             : std::nullopt;
}

std::optional<NativeScenePickRequest> EditorImGuiHost::NativeScenePick() const noexcept {
  return state_->native_scene_pick;
}

std::optional<SceneFileToken> EditorImGuiHost::TakeNativeSceneFrameAllRequest() noexcept {
  return std::exchange(state_->native_scene_frame_all_request, std::nullopt);
}

std::optional<SceneFileToken> EditorImGuiHost::TakeNativeSceneSelectAllRequest() noexcept {
  const auto request = std::exchange(state_->native_scene_select_all_request, std::nullopt);
  if (!request || state_->scene_frame_token != request || !state_->app_focused ||
      !NativeScenePreviewViewport() || !state_->native_scene_preview_available ||
      state_->native_scene_drag_origin || state_->native_scene_drag ||
      state_->close_prompt_requested || state_->play_apply_open ||
      state_->hierarchy_rename_target || state_->content_rename_target ||
      state_->scene_file_dialog != State::FileDialog::None || state_->scene_file_output ||
      (state_->scene_file_context && state_->scene_file_token != request))
    return std::nullopt;
  return request;
}

bool EditorImGuiHost::ApplyNativeSceneFrameAll(SceneFileToken token,
                                               std::span<const PickCandidate> candidates) noexcept {
  const auto intent = std::exchange(state_->native_scene_frame_all_apply, std::nullopt);
  state_->native_scene_frame_all_request.reset();
  const auto viewport = NativeScenePreviewViewport();
  if (!intent || *intent != token || state_->scene_frame_token != token || !state_->app_focused ||
      !viewport || viewport->width == 0 || viewport->height == 0 ||
      state_->native_scene_drag_origin || state_->native_scene_drag ||
      state_->close_prompt_requested || state_->play_apply_open ||
      state_->hierarchy_rename_target || state_->content_rename_target ||
      state_->scene_file_dialog != State::FileDialog::None || state_->scene_file_output ||
      (state_->scene_file_context && state_->scene_file_token != token) ||
      candidates.size() > kMaximumNativeSceneFrameCandidates)
    return false;
  const auto infinity = std::numeric_limits<double>::infinity();
  std::array<double, 3> minimum{infinity, infinity, infinity},
      maximum{-infinity, -infinity, -infinity};
  for (const auto &candidate : candidates) {
    if (!candidate.visible)
      continue;
    const std::array low{candidate.min.x, candidate.min.y, candidate.min.z};
    const std::array high{candidate.max.x, candidate.max.y, candidate.max.z};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (candidate.entity == 0 || !std::isfinite(low[axis]) || !std::isfinite(high[axis]) ||
          low[axis] > high[axis])
        return false;
      minimum[axis] = std::min(minimum[axis], low[axis]);
      maximum[axis] = std::max(maximum[axis], high[axis]);
    }
  }
  return FrameNativeSceneBounds(*state_, minimum, maximum,
                                static_cast<double>(viewport->width) / viewport->height);
}

std::optional<NativeSceneDragRequest> EditorImGuiHost::NativeSceneDrag() const noexcept {
  return state_->native_scene_drag;
}

std::optional<NativeSceneDragRequest> EditorImGuiHost::NativeSceneDragPreview() const noexcept {
  return state_->native_scene_drag_preview;
}

Nexora::Presentation::SurfaceStatus
EditorImGuiHost::Render(Nexora::Presentation::RenderSurface &surface, std::uint32_t width,
                        std::uint32_t height, const Nexora::Presentation::UiDrawData &overlay) {
  Activate(state_->context);
  const auto *draw = ImGui::GetDrawData();
  const auto domain = surface.UiResourceDomain();
  if (draw == nullptr || width == 0 || height == 0 || domain == 0 ||
      HasUnsupportedDrawCallbacks(*draw, true))
    return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
  if (state_->surface_font_domain != domain) {
    state_->surface_font_domain = domain;
    state_->surface_font_generation = 0;
    for (auto &texture : state_->native_textures)
      texture.uploaded_generation = 0;
  }
  std::vector<Nexora::Presentation::UiVertex> vertices;
  std::vector<std::byte> indices;
  std::vector<Nexora::Presentation::UiDrawCommand> commands;
  vertices.reserve(static_cast<std::size_t>(draw->TotalVtxCount));
  indices.reserve(static_cast<std::size_t>(draw->TotalIdxCount) * sizeof(ImDrawIdx));
  const std::array images{&state_->authoring_scene_image, &state_->game_scene_image};
  std::array<bool, 2> scene_consumed{};
  std::uint32_t vertex_base = 0;
  std::uint32_t index_base = 0;
  for (int list_index = 0; list_index < draw->CmdListsCount; ++list_index) {
    const auto &list = *draw->CmdLists[list_index];
    for (const auto &vertex : list.VtxBuffer)
      vertices.push_back({{(vertex.pos.x - draw->DisplayPos.x) * draw->FramebufferScale.x,
                           (vertex.pos.y - draw->DisplayPos.y) * draw->FramebufferScale.y},
                          {vertex.uv.x, vertex.uv.y},
                          vertex.col});
    const auto index_bytes = std::as_bytes(
        std::span{list.IdxBuffer.Data, static_cast<std::size_t>(list.IdxBuffer.Size)});
    indices.insert(indices.end(), index_bytes.begin(), index_bytes.end());
    std::array<float, 4> sampleBounds{0, 0, 1, 1};
    std::shared_ptr<const Nexora::Presentation::SpriteMaskStack> spriteMask;
    for (const auto &command : list.CmdBuffer) {
      if (command.UserCallback == detail::SpriteSampleBoundsCallback) {
        sampleBounds = *detail::ReadSpriteSampleBounds(command);
        continue;
      }
      if (command.UserCallback == detail::SpriteMaskCallback) {
        auto mask = *detail::ReadSpriteMask(command);
        if (mask.interaction == 0) {
          spriteMask.reset();
          continue;
        }
        for (unsigned i = 0; i < mask.count; ++i) {
          const auto id = mask.textures[i];
          const auto slot = static_cast<std::uint32_t>(id);
          const auto generation = static_cast<std::uint32_t>(id >> 32U);
          if (!slot || slot >= state_->native_textures.size() || !generation ||
              state_->native_textures[slot].generation != generation)
            return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
          mask.textures[i] = TextureId(slot, 1);
          auto &layer = mask.layers[i];
          layer.u[2] += layer.u[0] * draw->DisplayPos.x + layer.u[1] * draw->DisplayPos.y;
          layer.v[2] += layer.v[0] * draw->DisplayPos.x + layer.v[1] * draw->DisplayPos.y;
          layer.u[0] /= draw->FramebufferScale.x;
          layer.u[1] /= draw->FramebufferScale.y;
          layer.v[0] /= draw->FramebufferScale.x;
          layer.v[1] /= draw->FramebufferScale.y;
        }
        spriteMask = std::make_shared<const Nexora::Presentation::SpriteMaskStack>(std::move(mask));
        continue;
      }
      if (command.UserCallback == ImDrawCallback_ResetRenderState) {
        sampleBounds = {0, 0, 1, 1};
        spriteMask.reset();
      }
      // Reset is a no-op in the flattened packet: no external callback executes, and
      // RenderUi owns/restores all encoder state before recording these commands.
      if (command.UserCallback == ImDrawCallback_ResetRenderState || command.ElemCount == 0)
        continue;
      const auto left =
          std::max(0.0F, (command.ClipRect.x - draw->DisplayPos.x) * draw->FramebufferScale.x);
      const auto top =
          std::max(0.0F, (command.ClipRect.y - draw->DisplayPos.y) * draw->FramebufferScale.y);
      const auto right =
          std::min(static_cast<float>(width),
                   (command.ClipRect.z - draw->DisplayPos.x) * draw->FramebufferScale.x);
      const auto bottom =
          std::min(static_cast<float>(height),
                   (command.ClipRect.w - draw->DisplayPos.y) * draw->FramebufferScale.y);
      if (right <= left || bottom <= top)
        continue;
      struct ImageRange final {
        std::size_t slot{};
        const State::SceneImage *image{};
      };
      std::array<ImageRange, 2> ranges{};
      std::size_t range_count{};
      unsigned image_elements{};
      const auto first = command.IdxOffset, end = first + command.ElemCount;
      for (std::size_t slot = 0; slot < images.size(); ++slot) {
        const auto &image = *images[slot];
        if (!image || image->list != &list || image->first >= end ||
            image->first + image->count <= first)
          continue;
        if (scene_consumed[slot] || image->first < first || image->first + image->count > end)
          return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
        ranges[range_count++] = {slot, &*image};
        image_elements += image->count;
      }
      if (range_count == 2 && ranges[0].image->first > ranges[1].image->first)
        std::swap(ranges[0], ranges[1]);
      const auto texture_id = static_cast<std::uint64_t>(command.GetTexID());
      const auto texture_index = static_cast<std::uint32_t>(texture_id);
      const auto texture_generation = static_cast<std::uint32_t>(texture_id >> 32U);
      auto native_id = TextureId(0, 1);
      if (texture_index != 0 && texture_index < state_->native_textures.size() &&
          texture_generation != 0 &&
          state_->native_textures[texture_index].generation == texture_generation) {
        // Backend cache keys are bounded slots; public generations are checked before binding.
        native_id = TextureId(texture_index, 1);
      } else if (texture_id != native_id && image_elements != command.ElemCount) {
        ++state_->renderer_metrics.rejected_textures;
      }
      const auto append = [&](unsigned offset, unsigned count, const State::SceneImage *sampled) {
        if (!count)
          return;
        Nexora::Presentation::UiDrawCommand output{
            static_cast<std::int32_t>(left),
            static_cast<std::int32_t>(top),
            static_cast<std::uint32_t>(right - left),
            static_cast<std::uint32_t>(bottom - top),
            sampled ? 0 : native_id,
            count,
            index_base + offset,
            static_cast<std::int32_t>(vertex_base + command.VtxOffset)};
        output.sampleBounds = sampleBounds;
        output.spriteMask = spriteMask;
        if (sampled)
          output.sceneTexture = sampled->reference;
        commands.push_back(output);
      };
      auto cursor = first;
      for (std::size_t index = 0; index < range_count; ++index) {
        const auto &range = ranges[index];
        if (range.image->first < cursor)
          return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
        append(cursor, range.image->first - cursor, nullptr);
        append(range.image->first, range.image->count, range.image);
        cursor = range.image->first + range.image->count;
        scene_consumed[range.slot] = true;
      }
      append(cursor, end - cursor, nullptr);
    }
    vertex_base += static_cast<std::uint32_t>(list.VtxBuffer.Size);
    index_base += static_cast<std::uint32_t>(list.IdxBuffer.Size);
  }
  for (std::size_t index = 0; index < images.size(); ++index)
    if (*images[index] && !scene_consumed[index])
      return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
  // ImGui legitimately produces no geometry while windows are still sizing themselves (the first
  // frame), and the surface contract rejects empty draw data. Nothing to draw is not a failure.
  if ((vertices.empty() || indices.empty() || commands.empty()) && overlay.commands.empty())
    return Nexora::Presentation::SurfaceStatus::Ready;
  std::vector<Nexora::Presentation::UiTextureUpload> uploads;
  if (state_->surface_font_generation != state_->font_generation) {
    unsigned char *atlas = nullptr;
    int atlas_width = 0, atlas_height = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&atlas, &atlas_width, &atlas_height);
    uploads.push_back({TextureId(0, 1), static_cast<std::uint32_t>(atlas_width),
                       static_cast<std::uint32_t>(atlas_height),
                       static_cast<std::uint32_t>(atlas_width) * 4U,
                       std::span{reinterpret_cast<const std::byte *>(atlas),
                                 static_cast<std::size_t>(atlas_width) * atlas_height * 4U}});
  }
  for (std::uint32_t index = 1; index < state_->native_textures.size(); ++index) {
    const auto &texture = state_->native_textures[index];
    if (texture.generation != 0 && texture.uploaded_generation != texture.generation)
      uploads.push_back({TextureId(index, 1), texture.width, texture.height, texture.width * 4U,
                         texture.pixels, texture.nearest});
  }
  const Nexora::Presentation::UiDrawData data{vertices, indices, commands, uploads,
                                              sizeof(ImDrawIdx) == sizeof(std::uint32_t)};
  const auto status =
      overlay.commands.empty() ? surface.RenderUi(data) : surface.DrawSprites(data, overlay, false);
  if (status == Nexora::Presentation::SurfaceStatus::Ready) {
    state_->surface_font_generation = state_->font_generation;
    for (auto &texture : state_->native_textures)
      texture.uploaded_generation = texture.generation;
  }
  return status;
}

void EditorImGuiHost::UpdateImeCandidate(Nexora::Presentation::RenderSurface &surface) {
  Activate(state_->context);
  state_->surface = &surface;
}

#include "BuildProcessPanel.inl"
#include "GitStatusPanel.inl"
#include "PrefabIsolationPanel.inl"

FrameMetrics EditorImGuiHost::EndFrame() {
  Activate(state_->context);
  const auto &tool_io = ImGui::GetIO();
  if (state_->scene_tool_shortcuts_allowed && state_->app_focused && !tool_io.WantTextInput &&
      !state_->game_input_focused && !state_->native_scene_drag_origin &&
      !state_->native_scene_drag && !ImGui::IsAnyItemActive() &&
      !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
      !tool_io.KeyCtrl && !tool_io.KeyAlt && !tool_io.KeyShift && !tool_io.KeySuper &&
      !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
      !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
    ApplySceneToolKeys(*state_);
  state_->scene_tool_shortcuts_allowed = false;
  state_->game_two_d_frame_open = false;
  ImGui::Render();
  state_->surface = nullptr;
  const auto *draw = ImGui::GetDrawData();
  if (draw == nullptr)
    return {};
  return {static_cast<std::uint32_t>(draw->TotalVtxCount),
          static_cast<std::uint32_t>(draw->TotalIdxCount),
          static_cast<std::uint32_t>(draw->CmdListsCount)};
}

RecoveryChoice EditorImGuiHost::TakeRecoveryChoice() noexcept {
  const auto choice = state_->recovery_choice;
  state_->recovery_choice = RecoveryChoice::None;
  return choice;
}

bool EditorImGuiHost::ApplyRecoveryChoice(ProjectWorkspace &workspace, RecoveryChoice choice) {
  if (choice == RecoveryChoice::None)
    return false;
  Activate(state_->context);
  SynchronizeRecoveryScope(*state_, workspace.Root(), workspace.Project().id);
  if (state_->recovery_choice != RecoveryChoice::None)
    return false;
  std::string error;
  const bool succeeded = choice == RecoveryChoice::Recover ? workspace.RecoverWorkspace(&error)
                                                           : workspace.DiscardRecovery(&error);
  if (!succeeded) {
    state_->recovery_error = error.empty() ? "recovery operation failed" : std::move(error);
    return false;
  }
  state_->recovery_error.clear();
  state_->recovery_choice = choice;
  return true;
}

std::string_view EditorImGuiHost::RecoveryError() const noexcept { return state_->recovery_error; }

#if defined(NEXORA_EDITOR_IMGUI_TEST_ACCESS)
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::AppearancePosition(const EditorImGuiHost &host, std::size_t index) {
  return index < host.state_->appearance_positions.size() ? host.state_->appearance_positions[index]
                                                          : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::DiagnosticPosition(const EditorImGuiHost &host, std::size_t control) {
  return control < host.state_->diagnostic_positions.size()
             ? host.state_->diagnostic_positions[control]
             : std::nullopt;
}
std::array<std::size_t, 2> EditorImGuiTestAccess::DiagnosticRows(const EditorImGuiHost &host) {
  return {host.state_->diagnostic_visible_events, host.state_->diagnostic_excluded_events};
}

std::array<bool, 12> EditorImGuiTestAccess::ScenePreviewKeys(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const std::array keys{ImGuiKey(ImGuiMod_Ctrl),
                        ImGuiKey_S,
                        ImGuiKey_Z,
                        ImGuiKey_Y,
                        ImGuiKey_1,
                        ImGuiKey_3,
                        ImGuiKey_W,
                        ImGuiKey_Home,
                        ImGuiKey_F5,
                        ImGuiKey_F6,
                        ImGuiKey_F10,
                        ImGuiKey_A};
  std::array<bool, 12> result{};
  for (std::size_t index = 0; index < keys.size(); ++index)
    result[index] = ImGui::GetKeyData(keys[index])->Down;
  return result;
}

SceneShortcutObservation
EditorImGuiTestAccess::SceneShortcutInput(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto &io = ImGui::GetIO();
  SceneShortcutObservation result;
  // Read processed IO directly: key ownership must not hide a delivered phase from the observer.
  result.keys = {ImGui::GetKeyData(ImGuiMod_Ctrl)->Down,  ImGui::GetKeyData(ImGuiMod_Alt)->Down,
                 ImGui::GetKeyData(ImGuiMod_Shift)->Down, ImGui::GetKeyData(ImGuiKey_N)->Down,
                 ImGui::GetKeyData(ImGuiKey_S)->Down,     ImGui::GetKeyData(ImGuiKey_D)->Down,
                 ImGui::GetKeyData(ImGuiKey_A)->Down,     ImGui::GetKeyData(ImGuiKey_Enter)->Down,
                 ImGui::GetKeyData(ImGuiKey_Z)->Down};
  result.pointer = {io.MousePos.x, io.MousePos.y};
  result.play_keys = {ImGui::GetKeyData(ImGuiKey_F5)->Down, ImGui::GetKeyData(ImGuiKey_F6)->Down,
                      ImGui::GetKeyData(ImGuiKey_F10)->Down};
  result.play_allowed = host.state_->play_shortcut_allowed;
  result.play_shortcut_requests = host.state_->play_shortcut_requests;
  result.play_command = host.state_->last_play_shortcut_command;
  result.game_hovered = host.state_->game_canvas_hovered;
  result.game_clicked = host.state_->game_canvas_clicked;
  result.game_capture_allowed = host.state_->game_capture_allowed;
  result.game_focused = host.state_->game_input_focused;
  result.game_capture_requests = host.state_->game_capture_requests;
  result.file_keys = {ImGui::GetKeyData(ImGuiKey_O)->Down};
  result.file_open_allowed = host.state_->scene_file_open_shortcut_allowed;
  result.file_open_requests = host.state_->scene_file_open_shortcut_requests;
  result.file_dialog = static_cast<unsigned>(host.state_->scene_file_dialog);
  result.file_path_ready = host.state_->scene_file_path_ready;
  result.file_path_active = host.state_->scene_file_path_active;
  result.file_path_text = host.state_->scene_file_text;
  result.down = io.MouseDown[0];
  result.buttons = {io.MouseDown[0], io.MouseDown[1], io.MouseDown[2]};
  result.focused = host.state_->app_focused;
  result.want_text = io.WantTextInput;
  result.comparison_allowed = host.state_->scene_comparison_shortcut_allowed;
  result.history_allowed = host.state_->scene_history_shortcut_allowed;
  result.undo_attempts = host.state_->scene_undo_attempts;
  result.undo_applied = host.state_->scene_undo_applied;
  result.frame = static_cast<std::uint64_t>(ImGui::GetFrameCount());
  return result;
}

void EditorImGuiTestAccess::FontSources(EditorImGuiHost &host, std::span<const std::string> paths,
                                        bool require_traditional_face, bool map_installed_file) {
  Activate(host.state_->context);
  auto &state = *host.state_;
  ImGui::GetIO().Fonts->Clear(); // Retire atlas input copies and borrowed ranges first.
  state.font_plan.reset();
  state.font_sources.emplace();
  for (const auto &path : paths)
    state.font_sources->push_back({path, require_traditional_face, map_installed_file});
  state.dpi_bucket = 0;
}
EditorFontTestState EditorImGuiTestAccess::FontState(const EditorImGuiHost &host) {
  Activate(host.state_->context);
  const auto &state = *host.state_;
  EditorFontTestState result;
  result.profile = state.font_profile;
  result.missing = state.missing_font_scalars;
  result.generation = state.font_generation;
  const auto *texture = ImGui::GetIO().Fonts->TexData;
  result.width = texture ? texture->Width : 0;
  result.height = texture ? texture->Height : 0;
  result.fallback = state.font_atlas_fallback;
  result.build_microseconds = state.font_build_microseconds;
  if (state.font_plan) {
    const auto &plan = *state.font_plan;
    result.candidates = plan.candidates;
    result.rejected = plan.rejected;
    result.bitmap_only = plan.bitmap_only;
    result.owned_bytes = plan.bytes;
    result.conservative_area = plan.conservative_area;
    result.probe_microseconds = plan.probe_microseconds;
    result.admission_rejected = plan.atlas_admission_rejected;
    result.profile_rejected = plan.profile_rejected;
    for (const auto &face : plan.faces) {
      result.paths.push_back(face.path);
      result.families.push_back(face.family);
      result.faces.push_back(face.index);
    }
  }
  return result;
}
EditorFontGlyphTestState EditorImGuiTestAccess::FontGlyph(const EditorImGuiHost &host,
                                                          std::uint32_t scalar) {
  Activate(host.state_->context);
  EditorFontGlyphTestState result;
  auto &atlas = *ImGui::GetIO().Fonts;
  if (!atlas.IsBuilt() || atlas.Fonts.empty())
    return result;
  // Fetch the renderer's RGBA format before borrowing glyphs: a format change
  // rebuilds the atlas and invalidates baked glyph pointers and UV coordinates.
  unsigned char *pixels = nullptr;
  int width{}, height{};
  atlas.GetTexDataAsRGBA32(&pixels, &width, &height);
  const auto *glyph =
      atlas.Fonts[0]->GetFontBaked(atlas.Fonts[0]->LegacySize)->FindGlyphNoFallback(scalar);
  if (!glyph)
    return result;
  result.present = true;
  result.uv = {glyph->U0, glyph->V0, glyph->U1, glyph->V1};
  const auto x0 = static_cast<int>(std::lround(glyph->U0 * width));
  const auto y0 = static_cast<int>(std::lround(glyph->V0 * height));
  const auto x1 = static_cast<int>(std::lround(glyph->U1 * width));
  const auto y1 = static_cast<int>(std::lround(glyph->V1 * height));
  result.raster_hash = 1469598103934665603ULL;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      if (x < 0 || x >= width || y < 0 || y >= height)
        continue;
      const auto value = pixels[(static_cast<std::size_t>(y) * width + x) * 4 + 3];
      result.ink_pixels += value != 0;
      result.raster_hash = (result.raster_hash ^ value) * 1099511628211ULL;
    }
  return result;
}
std::vector<std::uint16_t> EditorImGuiTestAccess::TraditionalFontScalars() {
  const auto scalars = Nexora::EditorImGuiDetail::TraditionalCommonScalars();
  return {scalars.begin(), scalars.end()};
}
EditorImGuiTestState EditorImGuiTestAccess::Inspect(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto &io = ImGui::GetIO();
  return {(io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0,
          (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0,
          io.ConfigInputTrickleEventQueue,
          io.DisplaySize.x,
          io.DisplaySize.y,
          io.DisplayFramebufferScale.x,
          ImGui::GetStyle().FontScaleMain,
          host.state_->hierarchy_visible_rows,
          host.state_->hierarchy_rendered_rows,
          host.state_->hierarchy_selection,
          host.state_->hierarchy_selection_anchor.value_or(SceneDocument::NodeKey{}),
          host.state_->inspector_selection,
          host.state_->inspector_transform_visible,
          host.state_->content_visible_items,
          host.state_->content_visible_folders,
          host.state_->content_rendered_folders,
          host.state_->content_selection,
          host.state_->content_forward_dependencies,
          host.state_->content_reverse_dependencies,
          host.state_->content_dependency_cycle,
          host.state_->content_import_active,
          host.state_->content_import_state,
          host.state_->content_import_diagnostics,
          host.state_->content_conflicts,
          host.state_->content_conflict_visible,
          host.state_->content_conflict_compare_visible,
          host.state_->content_conflict_choice,
          host.state_->project_writable,
          host.state_->project_upgrade_required,
          host.state_->recent_projects,
          host.state_->selector_visible,
          host.state_->selector_recent_projects,
          host.state_->app_focused,
          host.state_->selector_focus_root,
          host.state_->selector_root_active};
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProjectUpgradePosition(const EditorImGuiHost &host,
                                              std::size_t control) noexcept {
  return control < host.state_->selector_upgrade_positions.size()
             ? host.state_->selector_upgrade_positions[control]
             : std::nullopt;
}

std::string_view EditorImGuiTestAccess::ProjectSelectorRoot(const EditorImGuiHost &host) noexcept {
  return host.state_->selector_root.data();
}

bool EditorImGuiTestAccess::ProjectSelectorErrorVisible(const EditorImGuiHost &host) noexcept {
  return host.state_->selector_error_visible;
}

std::optional<std::array<float, 4>>
EditorImGuiTestAccess::TwoDAssetEditingRect(const EditorImGuiHost &host,
                                            std::size_t index) noexcept {
#if defined(NEXORA_HAS_2D)
  if (index < host.state_->asset_editor_controls.size())
    return host.state_->asset_editor_controls[index];
#else
  (void)host;
  (void)index;
#endif
  return std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::TwoDAssetEditingMenu(const EditorImGuiHost &host, bool atlas) noexcept {
#if defined(NEXORA_HAS_2D)
  return atlas ? host.state_->atlas_editor_menu : host.state_->clip_editor_menu;
#else
  (void)host;
  (void)atlas;
  return std::nullopt;
#endif
}

std::string_view
EditorImGuiTestAccess::InspectorSpriteSourceLabel(const EditorImGuiHost &host) noexcept {
#if defined(NEXORA_HAS_2D)
  return host.state_->inspector_sprite_label;
#else
  static_cast<void>(host);
  return {};
#endif
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::InspectorSpriteSourcePosition(const EditorImGuiHost &host,
                                                     std::size_t control) noexcept {
#if defined(NEXORA_HAS_2D)
  return control < host.state_->inspector_sprite_positions.size()
             ? host.state_->inspector_sprite_positions[control]
             : std::nullopt;
#else
  static_cast<void>(host);
  static_cast<void>(control);
  return std::nullopt;
#endif
}
std::string_view
EditorImGuiTestAccess::InspectorSpriteSourceDetails(const EditorImGuiHost &host) noexcept {
#if defined(NEXORA_HAS_2D)
  return host.state_->inspector_sprite_details;
#else
  static_cast<void>(host);
  return {};
#endif
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::InspectorSpriteSourceChoicePosition(const EditorImGuiHost &host,
                                                           runtime::AssetUuid asset) noexcept {
#if defined(NEXORA_HAS_2D)
  for (const auto &[id, position] : host.state_->inspector_sprite_choices)
    if (id == asset)
      return position;
#else
  static_cast<void>(host);
  static_cast<void>(asset);
#endif
  return std::nullopt;
}

std::optional<std::array<float, 4>>
EditorImGuiTestAccess::SpriteSourceCreationRect(const EditorImGuiHost &host,
                                                std::size_t index) noexcept {
#if defined(NEXORA_HAS_2D)
  if (index < host.state_->sprite_creator_controls.size())
    return host.state_->sprite_creator_controls[index];
#else
  static_cast<void>(host);
  static_cast<void>(index);
#endif
  return std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SpriteSourceCreationMenu(const EditorImGuiHost &host) noexcept {
#if defined(NEXORA_HAS_2D)
  return host.state_->sprite_creator_menu;
#else
  static_cast<void>(host);
  return std::nullopt;
#endif
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SpriteSourceEditingMenu(const EditorImGuiHost &host) noexcept {
#if defined(NEXORA_HAS_2D)
  return host.state_->sprite_editor_menu;
#else
  static_cast<void>(host);
  return std::nullopt;
#endif
}
std::string_view
EditorImGuiTestAccess::SpriteSourceCreationStatus(const EditorImGuiHost &host) noexcept {
#if defined(NEXORA_HAS_2D)
  return host.state_->sprite_creator_status;
#else
  static_cast<void>(host);
  return {};
#endif
}

void EditorImGuiTestAccess::ConfigureSyntheticInput(EditorImGuiHost &host,
                                                    bool macos_behaviors) noexcept {
  Activate(host.state_->context);
  auto &io = ImGui::GetIO();
  io.ConfigInputTrickleEventQueue = false;
  io.ConfigMacOSXBehaviors = macos_behaviors;
}

bool EditorImGuiTestAccess::SuperModifierDown(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  return ImGui::GetIO().KeySuper;
}

void EditorImGuiTestAccess::InvokeImeCallback(EditorImGuiHost &host, float x, float y,
                                              bool visible) noexcept {
  Activate(host.state_->context);
  ImGuiPlatformImeData data{};
  data.InputPos = {x, y};
  data.WantVisible = visible;
  const auto callback = ImGui::GetPlatformIO().Platform_SetImeDataFn;
  IM_ASSERT(callback != nullptr);
  callback(host.state_->context, ImGui::GetMainViewport(), &data);
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyRenamePosition(const EditorImGuiHost &host) noexcept {
  return host.state_->hierarchy_rename_position;
}
bool EditorImGuiTestAccess::HierarchyRenameOpen(const EditorImGuiHost &host) noexcept {
  return host.state_->hierarchy_rename_target.has_value();
}
std::string_view EditorImGuiTestAccess::HierarchyRenameText(const EditorImGuiHost &host) noexcept {
  return host.state_->hierarchy_rename.data();
}

void EditorImGuiTestAccess::SetHierarchyFilter(EditorImGuiHost &host,
                                               std::string_view filter) noexcept {
  const auto count = std::min(filter.size(), host.state_->hierarchy_filter.size() - 1);
  std::memcpy(host.state_->hierarchy_filter.data(), filter.data(), count);
  host.state_->hierarchy_filter[count] = '\0';
}

std::vector<OpaqueComponentInfo>
EditorImGuiTestAccess::InspectorOpaqueInfo(const EditorImGuiHost &host) {
  return host.state_->inspector_opaque_info;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ReflectedPropertyPosition(const EditorImGuiHost &host,
                                                 std::string_view path) {
  for (const auto &[name, point] : host.state_->reflected_positions)
    if (name == path)
      return point;
  return {};
}
std::optional<std::array<float, 4>>
EditorImGuiTestAccess::ReflectedPropertyBounds(const EditorImGuiHost &host, std::string_view path) {
  for (const auto &[name, bounds] : host.state_->reflected_bounds)
    if (name == path)
      return bounds;
  return {};
}
std::optional<std::array<float, 2>> EditorImGuiTestAccess::ReflectedArrayControlPosition(
    const EditorImGuiHost &host, runtime::TypeId type, std::string_view path,
    std::string_view action, std::optional<std::size_t> element) noexcept {
  for (const auto &control : host.state_->reflected_array_controls)
    if (control.type == type && control.path == path && control.action == action &&
        control.element == element)
      return control.position;
  return {};
}
std::optional<bool> EditorImGuiTestAccess::ReflectedPropertyMixed(const EditorImGuiHost &host,
                                                                  std::string_view path) {
  for (const auto &[name, mixed] : host.state_->reflected_mixed)
    if (name == path)
      return mixed;
  return {};
}

std::array<float, 2> EditorImGuiTestAccess::PointerPosition(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto position = ImGui::GetIO().MousePos;
  return {position.x, position.y};
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ReflectedChoicePosition(const EditorImGuiHost &host, std::string_view path,
                                               std::string_view label) {
  const std::string key = std::string(path) + "/" + std::string(label);
  for (const auto &[name, point] : host.state_->reflected_choice_positions)
    if (name == key)
      return point;
  return {};
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::RecoveryDiscardPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->recovery_discard_position;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::CloseControlPosition(const EditorImGuiHost &host,
                                            std::size_t control) noexcept {
  return control < host.state_->close_positions.size() ? host.state_->close_positions[control]
                                                       : std::nullopt;
}

std::size_t EditorImGuiTestAccess::PrefabReviewRowCount(const EditorImGuiHost &host) noexcept {
  return host.state_->prefab_review ? host.state_->prefab_review->rows.size() : 0;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PlayApplyPosition(const EditorImGuiHost &host, bool confirm) noexcept {
  return confirm ? host.state_->play_apply_confirm_position : host.state_->play_apply_position;
}
bool EditorImGuiTestAccess::PlayApplyOpen(const EditorImGuiHost &host) noexcept {
  return host.state_->play_apply_open;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentWorkflowPosition(const EditorImGuiHost &host,
                                               bool reimport) noexcept {
  return reimport ? host.state_->content_reimport_position : host.state_->content_undo_position;
}

void EditorImGuiTestAccess::FocusContent(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.content");
  ImGui::SetWindowFocus(name.c_str());
}

void EditorImGuiTestAccess::FocusProject(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  ImGui::SetWindowFocus(PanelWindowName("nexora.project").c_str());
}

std::optional<std::array<float, 4>>
EditorImGuiTestAccess::ProjectToolbarRect(const EditorImGuiHost &host, std::size_t index) noexcept {
  return index < host.state_->project_toolbar_rects.size()
             ? host.state_->project_toolbar_rects[index]
             : std::nullopt;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProjectToolbarPosition(const EditorImGuiHost &host,
                                              std::size_t index) noexcept {
  const auto rect = ProjectToolbarRect(host, index);
  if (!rect)
    return std::nullopt;
  return std::array{((*rect)[0] + (*rect)[2]) * .5F, ((*rect)[1] + (*rect)[3]) * .5F};
}

std::optional<std::uint32_t>
EditorImGuiTestAccess::ProjectFileWidgetId(const EditorImGuiHost &host,
                                           const std::filesystem::path &path) {
  const auto found = std::ranges::find_if(host.state_->project_file_ids,
                                          [&](const auto &item) { return item.first == path; });
  return found == host.state_->project_file_ids.end() ? std::nullopt : std::optional(found->second);
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProjectFilePosition(const EditorImGuiHost &host,
                                           const std::filesystem::path &path) {
  const auto found = std::ranges::find_if(host.state_->project_file_positions,
                                          [&](const auto &item) { return item.first == path; });
  return found == host.state_->project_file_positions.end() ? std::nullopt
                                                            : std::optional(found->second);
}
std::optional<std::filesystem::path>
EditorImGuiTestAccess::ContentFocusedFolder(const EditorImGuiHost &host) {
  return host.state_->content_focused_folder;
}
std::optional<runtime::AssetUuid>
EditorImGuiTestAccess::ContentFocusedAsset(const EditorImGuiHost &host) {
  return host.state_->content_focused_asset;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentPathPosition(const EditorImGuiHost &host,
                                           const std::filesystem::path &path, bool breadcrumb) {
  for (const auto &[candidate, position] : host.state_->content_path_positions[breadcrumb ? 1 : 0])
    if (candidate == path)
      return position;
  return {};
}
void EditorImGuiTestAccess::FocusGame(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.game");
  ImGui::SetWindowFocus(name.c_str());
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PlayMemoryButton(const EditorImGuiHost &host) noexcept {
  return host.state_->play_memory_button;
}
std::string_view EditorImGuiTestAccess::PlayMemoryText(const EditorImGuiHost &host) noexcept {
  return host.state_->play_memory_text;
}
bool EditorImGuiTestAccess::PlayMemoryOpen(const EditorImGuiHost &host) noexcept {
  return host.state_->play_memory_open;
}
std::optional<PlayHostMemoryObservation>
EditorImGuiTestAccess::PlayMemory(const EditorImGuiHost &host) {
  return host.state_->play_memory;
}
std::optional<std::array<float, 4>>
EditorImGuiTestAccess::PlayMemoryRect(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto *window = ImGui::FindWindowByName("Play host memory###nexora.play.memory");
  if (!host.state_->play_memory_open || !window || !window->Active)
    return {};
  return std::array{window->Pos.x, window->Pos.y, window->Size.x, window->Size.y};
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameInputUserPosition(const EditorImGuiHost &host,
                                             std::optional<std::uint32_t> user) noexcept {
  if (user && *user >= PlayInputBindings::kMaximumUsers)
    return {};
  return host.state_->game_input_user_positions[user ? *user + 1 : 0];
}
bool EditorImGuiTestAccess::GameInputBindingsOpen(const EditorImGuiHost &host) noexcept {
  return host.state_->game_input_binding_open;
}
std::string_view
EditorImGuiTestAccess::GameInputBindingsError(const EditorImGuiHost &host) noexcept {
  return host.state_->game_input_binding_error;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameInputBindingPosition(const EditorImGuiHost &host,
                                                std::size_t control) noexcept {
  return control < host.state_->game_input_binding_positions.size()
             ? host.state_->game_input_binding_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameInputChoicePosition(const EditorImGuiHost &host,
                                               PlayInputControl control) noexcept {
  const auto found =
      std::ranges::find(host.state_->game_input_choice_positions, control,
                        &decltype(host.state_->game_input_choice_positions)::value_type::first);
  return found == host.state_->game_input_choice_positions.end() ? std::nullopt
                                                                 : std::optional{found->second};
}
std::optional<std::array<float, 4>>
EditorImGuiTestAccess::ContentToolbarRect(const EditorImGuiHost &host, std::size_t index) noexcept {
  return index < host.state_->content_toolbar_rects.size()
             ? host.state_->content_toolbar_rects[index]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentToolbarPosition(const EditorImGuiHost &host,
                                              std::size_t index) noexcept {
  const auto rect = ContentToolbarRect(host, index);
  if (!rect)
    return std::nullopt;
  return std::array{((*rect)[0] + (*rect)[2]) * .5F, ((*rect)[1] + (*rect)[3]) * .5F};
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentSearchPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->content_search_position;
}
std::string_view EditorImGuiTestAccess::ContentSearchText(const EditorImGuiHost &host) noexcept {
  return host.state_->content_query.data();
}
std::string_view
EditorImGuiTestAccess::ContentAssetDiagnostic(const EditorImGuiHost &host) noexcept {
  return host.state_->content_asset_diagnostic;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentAddMeshPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->content_add_mesh_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentOpenScenePosition(const EditorImGuiHost &host) noexcept {
  return host.state_->content_open_scene_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentRenamePosition(const EditorImGuiHost &host,
                                             std::size_t control) noexcept {
  return control < host.state_->content_rename_positions.size()
             ? host.state_->content_rename_positions[control]
             : std::nullopt;
}
std::string_view EditorImGuiTestAccess::ContentRenameText(const EditorImGuiHost &host) noexcept {
  return host.state_->content_rename.data();
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentContextPosition(const EditorImGuiHost &host,
                                              std::size_t control) noexcept {
  return control < host.state_->content_context_positions.size()
             ? host.state_->content_context_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentAssetPosition(const EditorImGuiHost &host,
                                            runtime::AssetUuid asset) noexcept {
  const auto found =
      std::ranges::find(host.state_->content_asset_positions, asset,
                        &decltype(host.state_->content_asset_positions)::value_type::first);
  return found == host.state_->content_asset_positions.end() ? std::nullopt
                                                             : std::optional{found->second};
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentDependencyHeaderPosition(const EditorImGuiHost &host,
                                                       bool reverse) noexcept {
  return host.state_->content_dependency_headers[reverse ? 1 : 0];
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ContentDependencyPosition(const EditorImGuiHost &host,
                                                 runtime::AssetUuid asset, bool reverse) noexcept {
  const auto &controls = host.state_->content_dependency_controls[reverse ? 1 : 0];
  const auto found =
      std::ranges::find(controls, asset, &EditorImGuiHost::State::ContentDependencyControl::asset);
  return found == controls.end() ? std::nullopt : std::optional{found->position};
}
void EditorImGuiTestAccess::FocusContentDependency(EditorImGuiHost &host, runtime::AssetUuid asset,
                                                   bool reverse) noexcept {
  Activate(host.state_->context);
  const auto &controls = host.state_->content_dependency_controls[reverse ? 1 : 0];
  const auto found =
      std::ranges::find(controls, asset, &EditorImGuiHost::State::ContentDependencyControl::asset);
  auto *window = found != controls.end() ? ImGui::FindWindowByID(found->window) : nullptr;
  if (window && found != controls.end()) {
    ImGui::FocusWindow(window);
    ImGui::SetFocusID(found->widget, window);
    ImGui::SetNavCursorVisibleAfterMove();
  }
}
bool EditorImGuiTestAccess::ContentDragActive(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto *payload = ImGui::GetDragDropPayload();
  return payload && payload->IsDataType(AssetDragPayload::kType.data());
}
void EditorImGuiTestAccess::FocusProfiler(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.profiler");
  ImGui::SetWindowFocus(name.c_str());
}
void EditorImGuiTestAccess::FocusConsole(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.console");
  ImGui::SetWindowFocus(name.c_str());
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ConsoleControlPosition(const EditorImGuiHost &host,
                                              std::size_t control) noexcept {
  return control < host.state_->console_control_positions.size()
             ? host.state_->console_control_positions[control]
             : std::nullopt;
}
std::size_t EditorImGuiTestAccess::ConsoleVisibleCount(const EditorImGuiHost &host) noexcept {
  return host.state_->console_visible_count;
}
std::optional<std::uint64_t>
EditorImGuiTestAccess::ConsoleFirstVisibleSequence(const EditorImGuiHost &host) noexcept {
  return host.state_->console_first_visible_sequence;
}
void EditorImGuiTestAccess::SetConsoleFilter(EditorImGuiHost &host, std::string_view text,
                                             int severity) {
  auto &buffer = host.state_->console_filter.InputBuf;
  const auto size = std::min(text.size(), sizeof(buffer) - 1);
  if (size)
    std::memcpy(buffer, text.data(), size);
  buffer[size] = '\0';
  host.state_->console_filter.Build();
  host.state_->console_min_severity = std::clamp(severity, 0, 3);
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileExportPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_export_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileCapturePosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_capture_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileClearPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_clear_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::MemoryControlPosition(const EditorImGuiHost &host,
                                             std::size_t control) noexcept {
  return control < host.state_->memory_control_positions.size()
             ? host.state_->memory_control_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ChromeTraceControlPosition(const EditorImGuiHost &host,
                                                  std::size_t index) noexcept {
  return index < host.state_->chrome_positions.size() ? host.state_->chrome_positions[index]
                                                      : std::nullopt;
}
const ChromeTraceCapture *
EditorImGuiTestAccess::ImportedChromeTrace(const EditorImGuiHost &host) noexcept {
  return host.state_->imported_chrome_trace ? &*host.state_->imported_chrome_trace : nullptr;
}
void EditorImGuiTestAccess::BeginTextCapture(EditorImGuiHost &host) {
  Activate(host.state_->context);
  ImGui::LogToBuffer();
}
std::string EditorImGuiTestAccess::EndTextCapture(EditorImGuiHost &host) {
  Activate(host.state_->context);
  const auto &buffer = ImGui::GetCurrentContext()->LogBuffer;
  std::string text{buffer.begin(), buffer.end()};
  ImGui::LogFinish();
  return text;
}
const ProcessMemoryCapture *
EditorImGuiTestAccess::ImportedMemoryCapture(const EditorImGuiHost &host) noexcept {
  return host.state_->imported_memory ? &*host.state_->imported_memory : nullptr;
}
ProcessMemoryObservation
EditorImGuiTestAccess::ProfileMemory(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_memory;
}
MeshMemoryObservation
EditorImGuiTestAccess::ProfileMeshMemory(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_mesh_memory;
}
GpuProfileObservation EditorImGuiTestAccess::ProfileGpu(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_gpu;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GpuControlPosition(const EditorImGuiHost &host,
                                          std::size_t control) noexcept {
  return control < host.state_->gpu_control_positions.size()
             ? host.state_->gpu_control_positions[control]
             : std::nullopt;
}
const GpuTimingCapture *
EditorImGuiTestAccess::ImportedGpuCapture(const EditorImGuiHost &host) noexcept {
  return host.state_->imported_gpu ? &*host.state_->imported_gpu : nullptr;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::MeshMemoryControlPosition(const EditorImGuiHost &host,
                                                 std::size_t control) noexcept {
  return control < host.state_->mesh_memory_control_positions.size()
             ? host.state_->mesh_memory_control_positions[control]
             : std::nullopt;
}
void EditorImGuiTestAccess::ScrollProfilerToMeshControls(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.profiler");
  auto *window = ImGui::FindWindowByName(name.c_str());
  const auto point = host.state_->mesh_memory_control_positions[0];
  if (window && point) {
    const float target = std::clamp(window->Scroll.y + (*point)[1] - window->InnerRect.Min.y - 40.F,
                                    0.F, window->ScrollMax.y);
    ImGui::SetScrollY(window, target);
  }
}
const MeshMemoryCapture *
EditorImGuiTestAccess::ImportedMeshMemoryCapture(const EditorImGuiHost &host) noexcept {
  return host.state_->imported_mesh_memory ? &*host.state_->imported_mesh_memory : nullptr;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileJsonExportPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_json_export_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileCsvImportPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_csv_import_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileJsonImportPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_json_import_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::ProfileImportClearPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->profile_import_clear_position;
}
const FrameProcessingCapture *
EditorImGuiTestAccess::ImportedProfileCapture(const EditorImGuiHost &host) noexcept {
  return host.state_->imported_profile ? &*host.state_->imported_profile : nullptr;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyCutPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->hierarchy_cut_position;
}
bool EditorImGuiTestAccess::HierarchyDragActive(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto *payload = ImGui::GetDragDropPayload();
  return payload && payload->IsDataType(kHierarchyDragType.data());
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyRowPosition(const EditorImGuiHost &host,
                                            SceneDocument::NodeKey key) noexcept {
  const auto row =
      std::ranges::find(host.state_->hierarchy_row_observations, key,
                        &decltype(host.state_->hierarchy_row_observations)::value_type::key);
  return row == host.state_->hierarchy_row_observations.end() ? std::nullopt
                                                              : std::optional{row->position};
}
void EditorImGuiTestAccess::FocusHierarchy(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.hierarchy");
  ImGui::SetWindowFocus(name.c_str());
}

std::optional<bool> EditorImGuiTestAccess::HierarchyRowExpanded(const EditorImGuiHost &host,
                                                                SceneDocument::NodeKey key) {
  Activate(host.state_->context);
  const auto row =
      std::ranges::find(host.state_->hierarchy_row_observations, key,
                        &decltype(host.state_->hierarchy_row_observations)::value_type::key);
  return row == host.state_->hierarchy_row_observations.end() ? std::nullopt : row->expanded;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyRootArrowPosition(const EditorImGuiHost &host,
                                                  SceneDocument::NodeKey key) {
  Activate(host.state_->context);
  const auto position = HierarchyRowPosition(host, key);
  if (!position)
    return std::nullopt;
  const auto name = PanelWindowName("nexora.hierarchy");
  auto *window = ImGui::FindWindowByName(name.c_str());
  if (!window)
    return std::nullopt;
  return std::array{window->WorkRect.Min.x + ImGui::GetTreeNodeToLabelSpacing() * 0.5F,
                    (*position)[1]};
}

void EditorImGuiTestAccess::FocusScene(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.scene");
  ImGui::SetWindowFocus(name.c_str());
}

std::optional<EditorHierarchyStorageTestState>
EditorImGuiTestAccess::HierarchyStorage(const EditorImGuiHost &host) {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.hierarchy");
  auto *window = ImGui::FindWindowByName(name.c_str());
  if (!window)
    return std::nullopt;
  const auto marker = window->StateStorage.GetInt(window->GetID("##test-storage-marker"), -1);
  return EditorHierarchyStorageTestState{
      static_cast<std::size_t>(window->StateStorage.Data.Size),
      static_cast<std::size_t>(window->StateStorage.Data.Capacity),
      window->DC.StateStorage == &window->StateStorage,
      marker == -1 ? std::nullopt : std::optional{marker}};
}

bool EditorImGuiTestAccess::SeedHierarchyStorageMarker(EditorImGuiHost &host, int value) {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.hierarchy");
  auto *window = ImGui::FindWindowByName(name.c_str());
  if (!window)
    return false;
  window->StateStorage.SetInt(window->GetID("##test-storage-marker"), value);
  return true;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PrefabSourceInspectionPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->prefab_source_position;
}
const PrefabPlacementSourceReport *
EditorImGuiTestAccess::PrefabSourceInspectionReport(const EditorImGuiHost &host) noexcept {
  return host.state_->prefab_source_report ? &*host.state_->prefab_source_report : nullptr;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PrefabOverridePosition(const EditorImGuiHost &host,
                                              std::size_t control) noexcept {
  return control < host.state_->prefab_override_positions.size()
             ? host.state_->prefab_override_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PrefabOverrideRowPosition(const EditorImGuiHost &host,
                                                 std::size_t row) noexcept {
  const auto found = host.state_->prefab_override_row_positions.find(row);
  return found == host.state_->prefab_override_row_positions.end() ? std::nullopt
                                                                   : std::optional{found->second};
}
const PrefabPlacementOverrideReport *
EditorImGuiTestAccess::PrefabOverrideReport(const EditorImGuiHost &host) noexcept {
  return host.state_->prefab_override_report ? &*host.state_->prefab_override_report : nullptr;
}
std::array<bool, 2> EditorImGuiTestAccess::PrefabRebaseKeys(const EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  return {ImGui::GetKeyData(ImGuiKey_Escape)->Down, ImGui::GetKeyData(ImGuiKey_Y)->Down};
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::PrefabRebasePosition(const EditorImGuiHost &host,
                                            std::size_t control) noexcept {
  return control < host.state_->prefab_rebase_positions.size()
             ? host.state_->prefab_rebase_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>> EditorImGuiTestAccess::PrefabPlacementRebaseChoicePosition(
    const EditorImGuiHost &host, std::size_t row, bool take_source) noexcept {
  const auto found = host.state_->prefab_rebase_choice_positions.find({row, take_source});
  return found == host.state_->prefab_rebase_choice_positions.end() ? std::nullopt
                                                                    : std::optional{found->second};
}
const PrefabPlacementRebaseReport *
EditorImGuiTestAccess::PrefabRebaseReport(const EditorImGuiHost &host) noexcept {
  return host.state_->prefab_rebase_report ? &*host.state_->prefab_rebase_report : nullptr;
}
std::optional<std::array<float, 4>>
EditorImGuiTestAccess::GameDiagnosticsRect(const EditorImGuiHost &host) noexcept {
  return host.state_->game_diagnostics_rect;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameToolbarPosition(const EditorImGuiHost &host,
                                           std::size_t control) noexcept {
  return control < host.state_->game_toolbar_positions.size()
             ? host.state_->game_toolbar_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneToolbarPosition(const EditorImGuiHost &host,
                                            std::size_t control) noexcept {
  return control < host.state_->scene_toolbar_positions.size()
             ? host.state_->scene_toolbar_positions[control]
             : std::nullopt;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneFramePosition(const EditorImGuiHost &host) noexcept {
  return host.state_->scene_frame_position;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneFrameAllPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->scene_frame_all_position;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneSelectAllPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->scene_select_all_position;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::NativeSceneToolPosition(const EditorImGuiHost &host,
                                               NativeSceneTool tool) noexcept {
  const auto index = static_cast<std::size_t>(tool);
  return index < host.state_->native_scene_tool_positions.size()
             ? host.state_->native_scene_tool_positions[index]
             : std::nullopt;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneMarkerPosition(const EditorImGuiHost &host,
                                           SceneDocument::NodeKey entity) noexcept {
  Activate(host.state_->context);
  const auto *window = ImGui::FindWindowByName("Scene###nexora.scene");
  // Hidden sizing passes still submit overview markers, but cannot receive clicks.
  if (!window || !window->Active || window->Hidden || window->SkipItems ||
      window->LastFrameActive != ImGui::GetFrameCount())
    return std::nullopt;
  const auto found = std::ranges::find(host.state_->scene_markers, entity,
                                       &EditorImGuiHost::State::SceneMarker::entity);
  if (found == host.state_->scene_markers.end())
    return std::nullopt;
  return std::array{found->position.x, found->position.y};
}

std::array<float, 2>
EditorImGuiTestAccess::SceneOverviewCenter(const EditorImGuiHost &host) noexcept {
  return {host.state_->scene_center_world.x, host.state_->scene_center_world.y};
}

void EditorImGuiTestAccess::SetSceneSnap(EditorImGuiHost &host, bool enabled,
                                         int step_index) noexcept {
  host.state_->scene_snap_to_grid = enabled;
  host.state_->scene_snap_step_index = std::clamp(step_index, 0, 4);
}

void EditorImGuiTestAccess::QueueHierarchySelection(EditorImGuiHost &host,
                                                    SceneDocument::NodeKey entity, bool additive,
                                                    bool range) noexcept {
  host.state_->hierarchy_selection_request = {entity, additive, range};
}

void EditorImGuiTestAccess::QueueHierarchyMove(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                               std::optional<SceneDocument::NodeKey> parent,
                                               std::size_t index) noexcept {
  host.state_->hierarchy_move_request = {entity, parent, index};
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneTabPosition(const EditorImGuiHost &host, std::uint64_t id) {
  const auto at = host.state_->scene_tab_positions.find(id);
  return at == host.state_->scene_tab_positions.end() ? std::nullopt : std::optional(at->second);
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneTabControl(const EditorImGuiHost &host, std::size_t control) {
  return control < host.state_->scene_tab_controls.size() ? host.state_->scene_tab_controls[control]
                                                          : std::nullopt;
}
void EditorImGuiTestAccess::SetSceneTabPath(EditorImGuiHost &host, std::string_view text) {
  Activate(host.state_->context);
  ImGui::ClearActiveID();
  host.state_->scene_tab_path = {};
  std::copy_n(text.begin(), std::min(text.size(), host.state_->scene_tab_path.size() - 1),
              host.state_->scene_tab_path.begin());
}
std::vector<SceneTabItem> EditorImGuiTestAccess::SceneTabs(const EditorImGuiHost &host) {
  return host.state_->scene_tabs;
}

std::string_view EditorImGuiTestAccess::SceneFileText(const EditorImGuiHost &host) noexcept {
  return host.state_->scene_file_text.data();
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::SceneFilePosition(const EditorImGuiHost &host,
                                         std::size_t control) noexcept {
  return control < host.state_->scene_file_positions.size()
             ? host.state_->scene_file_positions[control]
             : std::nullopt;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyContextPosition(const EditorImGuiHost &host,
                                                std::size_t control) noexcept {
  return control < host.state_->hierarchy_context_positions.size()
             ? host.state_->hierarchy_context_positions[control]
             : std::nullopt;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::HierarchyCreatePosition(const EditorImGuiHost &host,
                                               std::size_t control) noexcept {
  return control < host.state_->hierarchy_create_positions.size()
             ? host.state_->hierarchy_create_positions[control]
             : std::nullopt;
}

void EditorImGuiTestAccess::QueueHierarchyCreate(EditorImGuiHost &host, std::string name,
                                                 std::optional<SceneDocument::NodeKey> parent) {
  host.state_->hierarchy_create_request.emplace(
      EditorImGuiHost::State::HierarchyCreateRequest{std::move(name), parent});
}

void EditorImGuiTestAccess::QueueHierarchyReorder(EditorImGuiHost &host, int direction) noexcept {
  host.state_->hierarchy_reorder_request = direction;
}

void EditorImGuiTestAccess::QueueHierarchyExpansion(EditorImGuiHost &host,
                                                    SceneDocument::NodeKey entity,
                                                    bool expanded) noexcept {
  host.state_->hierarchy_expansion_request = std::pair{entity, expanded};
}

void EditorImGuiTestAccess::SetHierarchyExpanded(EditorImGuiHost &host,
                                                 std::span<const SceneDocument::NodeKey> keys) {
  host.state_->hierarchy_expanded.assign(keys.begin(), keys.end());
}

std::vector<EditorHierarchyTestRow>
EditorImGuiTestAccess::HierarchyRows(const EditorImGuiHost &host, const SceneDocument &document) {
  const auto nodes = document.Nodes();
  const auto rows = BuildHierarchyRows(*host.state_, nodes,
                                       std::string_view(host.state_->hierarchy_filter.data()));
  std::vector<EditorHierarchyTestRow> result;
  result.reserve(rows.size());
  for (const auto &row : rows)
    result.push_back({row.node->Key(), row.depth, row.has_children});
  return result;
}

void EditorImGuiTestAccess::QueueHierarchyRename(EditorImGuiHost &host,
                                                 SceneDocument::NodeKey entity, std::string name) {
  host.state_->hierarchy_rename_request = std::pair{entity, std::move(name)};
}

void EditorImGuiTestAccess::QueueInspectorTransform(EditorImGuiHost &host,
                                                    SceneDocument::NodeKey entity,
                                                    runtime::Transform transform) noexcept {
  host.state_->inspector_transform_request.emplace(
      EditorImGuiHost::State::InspectorTransformRequest{{entity}, {transform}});
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameViewPosition(const EditorImGuiHost &host,
                                        std::optional<bool> two_d) noexcept {
  return two_d ? host.state_->game_view_options[*two_d ? 1 : 0] : host.state_->game_view_combo;
}

std::size_t EditorImGuiTestAccess::GameTwoDVertices(const EditorImGuiHost &host) noexcept {
  return host.state_->game_two_d_draw_list
             ? static_cast<std::size_t>(host.state_->game_two_d_draw_list->VtxBuffer.Size)
             : 0;
}

void EditorImGuiTestAccess::SelectPlayEntity(EditorImGuiHost &host, runtime::Id entity) noexcept {
  host.state_->play_inspection_entity = entity;
  host.state_->inspect_play_selection = true;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::GameCameraPosition(const EditorImGuiHost &host,
                                          std::optional<runtime::Id> camera) noexcept {
  if (!camera)
    return host.state_->game_camera_combo_position;
  const auto found =
      std::ranges::find(host.state_->game_camera_positions, *camera,
                        &decltype(host.state_->game_camera_positions)::value_type::first);
  return found == host.state_->game_camera_positions.end() ? std::nullopt
                                                           : std::optional{found->second};
}
runtime::Id EditorImGuiTestAccess::PlayInspectorEntity(const EditorImGuiHost &host) noexcept {
  return host.state_->play_inspector_rendered;
}

void EditorImGuiTestAccess::QueueInspectorCamera(
    EditorImGuiHost &host, SceneDocument::NodeKey entity,
    std::optional<runtime::CameraComponent> camera) noexcept {
  host.state_->inspector_camera_request =
      EditorImGuiHost::State::InspectorCameraRequest{{entity}, {camera}};
}

void EditorImGuiTestAccess::QueueInspectorCameras(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
    std::span<const std::optional<runtime::CameraComponent>> cameras) {
  host.state_->inspector_camera_request = EditorImGuiHost::State::InspectorCameraRequest{
      {entities.begin(), entities.end()}, {cameras.begin(), cameras.end()}};
}
void EditorImGuiTestAccess::QueueInspectorLights(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
    std::span<const std::optional<runtime::LightComponent>> lights) {
  host.state_->inspector_light_request = EditorImGuiHost::State::InspectorLightRequest{
      {entities.begin(), entities.end()}, {lights.begin(), lights.end()}};
}
std::array<bool, 6>
EditorImGuiTestAccess::InspectorComponentMixed(const EditorImGuiHost &host) noexcept {
  return {host.state_->inspector_camera_presence_mixed, host.state_->inspector_camera_mixed[0],
          host.state_->inspector_camera_mixed[1],       host.state_->inspector_camera_mixed[2],
          host.state_->inspector_light_presence_mixed,  host.state_->inspector_light_mixed};
}
void EditorImGuiTestAccess::FocusInspectorCameraField(EditorImGuiHost &host,
                                                      std::size_t axis) noexcept {
  host.state_->inspector_camera_focus_request = axis;
}

void EditorImGuiTestAccess::FocusInspectorLightField(EditorImGuiHost &host) noexcept {
  host.state_->inspector_light_focus_request = true;
}

void EditorImGuiTestAccess::QueueInspectorMesh(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                               std::optional<runtime::AssetUuid> asset,
                                               std::uint64_t generation) noexcept {
  host.state_->inspector_mesh_request =
      EditorImGuiHost::State::InspectorMeshRequest{{entity}, asset, generation};
}

void EditorImGuiTestAccess::QueueInspectorMeshes(EditorImGuiHost &host,
                                                 std::span<const SceneDocument::NodeKey> entities,
                                                 std::optional<runtime::AssetUuid> asset,
                                                 std::uint64_t generation) {
  host.state_->inspector_mesh_request = EditorImGuiHost::State::InspectorMeshRequest{
      {entities.begin(), entities.end()}, asset, generation};
}
std::string_view EditorImGuiTestAccess::InspectorMeshLabel(const EditorImGuiHost &host) noexcept {
  return host.state_->inspector_mesh_label;
}

void EditorImGuiTestAccess::QueueInspectorMaterial(EditorImGuiHost &host,
                                                   SceneDocument::NodeKey entity,
                                                   runtime::AssetUuid asset,
                                                   std::uint64_t generation) noexcept {
  host.state_->inspector_material_request =
      EditorImGuiHost::State::InspectorMaterialRequest{{entity}, asset, generation};
}
void EditorImGuiTestAccess::QueueInspectorMaterials(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
    runtime::AssetUuid asset, std::uint64_t generation) {
  host.state_->inspector_material_request = EditorImGuiHost::State::InspectorMaterialRequest{
      {entities.begin(), entities.end()}, asset, generation};
}
void EditorImGuiTestAccess::QueueInspectorMaterialClear(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
    std::uint64_t generation) {
  host.state_->inspector_material_request = EditorImGuiHost::State::InspectorMaterialRequest{
      {entities.begin(), entities.end()}, std::nullopt, generation};
}
std::string_view
EditorImGuiTestAccess::InspectorMaterialLabel(const EditorImGuiHost &host) noexcept {
  return host.state_->inspector_material_label;
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::InspectorMaterialPosition(const EditorImGuiHost &host,
                                                 std::size_t control) noexcept {
  return control < host.state_->inspector_material_positions.size()
             ? host.state_->inspector_material_positions[control]
             : std::nullopt;
}

void EditorImGuiTestAccess::FocusInspector(EditorImGuiHost &host) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.inspector");
  ImGui::SetWindowFocus(name.c_str());
}
std::optional<std::array<float, 4>>
EditorImGuiTestAccess::InspectorTransformFieldRect(const EditorImGuiHost &host, std::size_t row,
                                                   std::size_t axis) noexcept {
  return row < 3 && axis < 3 ? host.state_->inspector_transform_field_rects[row * 3 + axis]
                             : std::nullopt;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::InspectorResetPosition(const EditorImGuiHost &host,
                                              std::size_t component) noexcept {
  return component < host.state_->inspector_reset_positions.size()
             ? host.state_->inspector_reset_positions[component]
             : std::nullopt;
}

std::optional<std::array<float, 2>> EditorImGuiTestAccess::InspectorClipboardPosition(
    const EditorImGuiHost &host, std::size_t component, std::size_t control) noexcept {
  return component < host.state_->inspector_clipboard_positions.size() && control < 3
             ? host.state_->inspector_clipboard_positions[component][control]
             : std::nullopt;
}

void EditorImGuiTestAccess::CollapseInspector(EditorImGuiHost &host, bool collapsed) noexcept {
  Activate(host.state_->context);
  const auto name = PanelWindowName("nexora.inspector");
  // Docked tabs cannot collapse; this hook exercises the supported floating-window lifecycle.
  if (collapsed)
    if (auto *window = ImGui::FindWindowByName(name.c_str()))
      ImGui::SetWindowDock(window, 0, ImGuiCond_Always);
  ImGui::SetWindowCollapsed(name.c_str(), collapsed);
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::InspectorMeshPosition(const EditorImGuiHost &host,
                                             std::size_t control) noexcept {
  return control < host.state_->inspector_mesh_positions.size()
             ? host.state_->inspector_mesh_positions[control]
             : std::nullopt;
}

void EditorImGuiTestAccess::QueueInspectorLight(
    EditorImGuiHost &host, SceneDocument::NodeKey entity,
    std::optional<runtime::LightComponent> light) noexcept {
  host.state_->inspector_light_request =
      EditorImGuiHost::State::InspectorLightRequest{{entity}, {light}};
}

void EditorImGuiTestAccess::FocusInspectorTransformField(EditorImGuiHost &host,
                                                         std::size_t axis) noexcept {
  host.state_->inspector_transform_focus_request = axis;
}
std::string_view EditorImGuiTestAccess::InspectorComponentText(const EditorImGuiHost &host,
                                                               std::size_t field) noexcept {
  if (field < host.state_->inspector_camera_text.size())
    return host.state_->inspector_camera_text[field].data();
  return field == 3 ? host.state_->inspector_light_text.data() : "";
}
std::optional<std::array<float, 2>>
EditorImGuiTestAccess::CameraAlignPosition(const EditorImGuiHost &host) noexcept {
  return host.state_->camera_align_position;
}
std::array<bool, 6>
EditorImGuiTestAccess::InspectorTransformMixed(const EditorImGuiHost &host) noexcept {
  return host.state_->inspector_transform_mixed;
}
std::string_view EditorImGuiTestAccess::InspectorTransformText(const EditorImGuiHost &host,
                                                               std::size_t axis) noexcept {
  return axis < host.state_->inspector_transform_text.size()
             ? host.state_->inspector_transform_text[axis].data()
             : "";
}

void EditorImGuiTestAccess::QueueInspectorTransforms(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
    std::span<const runtime::Transform> transforms) {
  host.state_->inspector_transform_request.emplace(
      EditorImGuiHost::State::InspectorTransformRequest{{entities.begin(), entities.end()},
                                                        {transforms.begin(), transforms.end()}});
}

void EditorImGuiTestAccess::QueueInspectorEulerField(
    EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities, std::size_t axis,
    double degrees) {
  host.state_->inspector_euler_request.emplace(EditorImGuiHost::State::InspectorEulerRequest{
      {entities.begin(), entities.end()}, axis, degrees});
}

void EditorImGuiTestAccess::FocusInspectorEulerField(EditorImGuiHost &host,
                                                     std::size_t axis) noexcept {
  host.state_->inspector_euler_focus_request = axis;
}

std::optional<std::array<double, 3>>
EditorImGuiTestAccess::InspectorEulerAngles(const EditorImGuiHost &host,
                                            SceneDocument::NodeKey entity) noexcept {
  const auto hint = host.state_->inspector_euler_hints.find(entity.id);
  if (hint == host.state_->inspector_euler_hints.end() || hint->second.entity != entity)
    return std::nullopt;
  return hint->second.degrees;
}

void EditorImGuiTestAccess::QueueProjectSelection(EditorImGuiHost &host,
                                                  ProjectSelectorRequest request) {
  host.state_->selector_request = std::move(request);
}

void EditorImGuiTestAccess::QueueProjectImportCancellation(EditorImGuiHost &host) noexcept {
  host.state_->selector_cancel_requested = true;
}

void EditorImGuiTestAccess::QueueContentConflictChoice(EditorImGuiHost &host,
                                                       runtime::AssetUuid asset,
                                                       DirtyConflictChoice choice) noexcept {
  host.state_->content_conflict_choice_request = std::pair{asset, choice};
}

std::vector<std::byte> EditorImGuiTestAccess::NativeTexturePixels(const EditorImGuiHost &host,
                                                                  std::uint64_t texture_id) {
  const auto index = static_cast<std::uint32_t>(texture_id);
  const auto generation = static_cast<std::uint32_t>(texture_id >> 32U);
  const auto &textures = host.state_->native_textures;
  if (index == 0 || index >= textures.size() || generation == 0 ||
      textures[index].generation != generation)
    return {};
  return textures[index].pixels;
}

std::optional<std::array<float, 2>>
EditorImGuiTestAccess::StaticExportPosition(const EditorImGuiHost &host, std::size_t index) {
  return index < host.state_->static_export_positions.size()
             ? host.state_->static_export_positions[index]
             : std::nullopt;
}
StaticExportSnapshot EditorImGuiTestAccess::StaticExportStatus(const EditorImGuiHost &host) {
  return host.state_->static_export;
}

bool EditorImGuiTestAccess::DrawGameSpriteProbe(EditorImGuiHost &host,
                                                const Nexora::Presentation::UiDrawData &packet,
                                                Nexora::Presentation::SceneViewport viewport) {
  Activate(host.state_->context);
  host.state_->game_two_d_frame_open = true;
  host.state_->game_two_d_viewport = viewport;
  const auto scale = ImGui::GetIO().DisplayFramebufferScale;
  host.state_->game_two_d_clip_min = {float(viewport.x) / scale.x, float(viewport.y) / scale.y};
  host.state_->game_two_d_clip_max = {float(viewport.x + viewport.width) / scale.x,
                                      float(viewport.y + viewport.height) / scale.y};
  host.state_->game_two_d_draw_list = ImGui::GetForegroundDrawList();
  host.state_->game_two_d_available = true;
  host.state_->game_two_d_selected = true;
  host.state_->game_two_d_drawn = false;
  return host.DrawGameTwoDSprites(packet);
}

std::uint32_t EditorImGuiTestAccess::OverrideDrawTexture(EditorImGuiHost &host,
                                                         std::uint64_t texture_id) noexcept {
  Activate(host.state_->context);
  auto *draw = ImGui::GetDrawData();
  if (draw == nullptr)
    return 0;
  std::uint32_t overridden = 0;
  for (int list = 0; list < draw->CmdListsCount; ++list) {
    for (auto &command : draw->CmdLists[list]->CmdBuffer) {
      if (command.UserCallback != nullptr || command.ElemCount == 0)
        continue;
      command.TexRef = ImTextureRef(static_cast<ImTextureID>(texture_id));
      ++overridden;
    }
  }
  return overridden;
}
#endif
} // namespace nexora::editor::imgui
