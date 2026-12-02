#pragma once

#include "Nexora/EditorImGui/EditorImGui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nexora::editor::imgui {

struct ProjectBuildSettingsTestState final {
  bool open{}, ready{};
  GameBuildSettings draft, fields;
  std::string status;
};

struct EditorFontTestState final {
  std::vector<std::uint32_t> profile, missing;
  std::vector<std::string> paths, families;
  std::vector<int> faces;
  std::size_t candidates{}, rejected{}, bitmap_only{}, owned_bytes{};
  std::uint64_t conservative_area{}, probe_microseconds{}, build_microseconds{};
  std::uint32_t generation{};
  int width{}, height{};
  bool fallback{}, admission_rejected{}, profile_rejected{};
};
struct EditorFontGlyphTestState final {
  bool present{};
  std::array<float, 4> uv{};
  std::uint64_t ink_pixels{}, raster_hash{};
};
// Processed GUI values only. comparison_allowed is the exact file/comparison shortcut gate;
// it does not assert that routing selected the shortcut or that the owner started a job.
struct SceneShortcutObservation final {
  // Ctrl, Alt, Shift, N, S, D, A, Enter, Z.
  std::array<bool, 9> keys{};
  // Reserved Play shortcuts: F5, F6, F10. Requests prove UI admission, not Runtime execution.
  std::array<bool, 3> play_keys{};
  // Independent file-key wire: O. The existing nine-key order is unchanged.
  std::array<bool, 1> file_keys{};
  std::array<float, 2> pointer{};
  // Dear ImGui mouse-button order: left, right, middle.
  std::array<bool, 3> buttons{};
  bool down{}, focused{}, want_text{}, comparison_allowed{}, history_allowed{};
  bool play_allowed{};
  PlayCommand play_command = PlayCommand::None;
  std::uint64_t play_shortcut_requests{};
  bool game_hovered{}, game_clicked{}, game_capture_allowed{}, game_focused{};
  // Counts actual admitted canvas clicks, not Runtime input-provider acknowledgement.
  std::uint64_t game_capture_requests{};
  bool file_open_allowed{}, file_path_ready{}, file_path_active{};
  // None=0, OpenPath=1, SavePath=2, Unsaved=3, Overwrite=4; this observes actual dialog state.
  unsigned file_dialog{};
  std::uint64_t file_open_requests{};
  std::array<char, 1024> file_path_text{};
  std::uint64_t frame{}, undo_attempts{}, undo_applied{};
};

struct PrefabInputObservation final {
  std::array<bool, 29> enabled{};
  std::array<float, 2> pointer{};
  bool down{};
  bool focused{};
  // Control, Alt, P, A, Enter, Escape: actual processed GUI state, not X server state.
  std::array<bool, 6> keys{};
  std::uint32_t active{}, hovered{};
  std::uint64_t frame{};
  std::uint64_t undo_attempts{}, undo_applied{}, redo_attempts{}, redo_applied{};
};

// Test-only inspection surface for validating the optional module across a shared-library
// boundary. It intentionally exposes no Dear ImGui types so tests cannot bind a second copy of
// Dear ImGui's process-global context state.
struct EditorImGuiTestState final {
  bool keyboard_navigation_enabled = false;
  bool platform_viewports_enabled = false;
  bool input_trickle_enabled = false;
  float display_width = 0.0F;
  float display_height = 0.0F;
  float framebuffer_scale = 0.0F;
  float font_global_scale = 0.0F;
  std::uint32_t hierarchy_visible_rows = 0;
  std::uint32_t hierarchy_rendered_rows = 0;
  std::uint32_t hierarchy_selection = 0;
  SceneDocument::NodeKey hierarchy_selection_anchor;
  std::uint32_t inspector_selection = 0;
  bool inspector_transform_visible = false;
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
  std::uint32_t content_conflicts = 0;
  bool content_conflict_visible = false;
  bool content_conflict_compare_visible = false;
  DirtyConflictChoice content_conflict_choice = DirtyConflictChoice::Pending;
  bool project_writable = false;
  bool project_upgrade_required = false;
  std::uint32_t recent_projects = 0;
  bool project_selector_visible = false;
  std::uint32_t selector_recent_projects = 0;
  bool app_focused = false;
  bool selector_root_focus_pending = false;
  bool selector_root_active = false;
};

struct EditorHierarchyTestRow final {
  SceneDocument::NodeKey key;
  std::uint32_t depth{};
  bool has_children{};
};

struct EditorHierarchyStorageTestState final {
  std::size_t entries{}, capacity{};
  bool window_storage_active{};
  std::optional<int> marker;
};

class NEXORA_EDITOR_IMGUI_API EditorImGuiTestAccess final {
public:
  // Settings, Appearance, Dark, Light; submitted logical menu-item centers only.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  AppearancePosition(const EditorImGuiHost &, std::size_t);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProjectBuildSettingsPosition(const EditorImGuiHost &, std::size_t);
  // Open/close and visible asset control centers; copied observations only.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  BuildAnimationPosition(const EditorImGuiHost &, std::size_t);
  [[nodiscard]] static std::vector<std::pair<runtime::AssetUuid, std::array<float, 2>>>
  BuildAnimationAssetPositions(const EditorImGuiHost &, bool remove);
  [[nodiscard]] static std::vector<runtime::AssetUuid> BuildAnimationRoots(const EditorImGuiHost &);
  // Owning diagnostic copies; no input, request or filesystem authority.
  [[nodiscard]] static ProjectBuildSettingsTestState
  ProjectBuildSettingsSnapshot(const EditorImGuiHost &);
  [[nodiscard]] static bool ProjectGameBuildBusy(const EditorImGuiHost &);
  [[nodiscard]] static bool ProjectGameRunBusy(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<GameBuildStage> ProjectGameBuildStage(const EditorImGuiHost &);
  [[nodiscard]] static std::size_t ProjectGameBuildDiagnosticCount(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SavedGameDecisionPosition(const EditorImGuiHost &, std::size_t);
  // Host-local owning override for deterministic font tests, applied before a new SetDisplay.
  static void FontSources(EditorImGuiHost &, std::span<const std::string> paths,
                          bool require_traditional_face = false, bool map_installed_file = false);
  [[nodiscard]] static EditorFontTestState FontState(const EditorImGuiHost &);
  [[nodiscard]] static EditorFontGlyphTestState FontGlyph(const EditorImGuiHost &, std::uint32_t);
  [[nodiscard]] static std::vector<std::uint16_t> TraditionalFontScalars();
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ExtensionManagerPosition(const EditorImGuiHost &, std::string_view);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  DiagnosticPosition(const EditorImGuiHost &, std::size_t);
  [[nodiscard]] static std::array<std::size_t, 2> DiagnosticRows(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>> SceneTabPosition(const EditorImGuiHost &,
                                                                            std::uint64_t);
  [[nodiscard]] static std::optional<std::array<float, 2>> SceneTabControl(const EditorImGuiHost &,
                                                                           std::size_t);
  static void SetSceneTabPath(EditorImGuiHost &, std::string_view);
  [[nodiscard]] static std::vector<SceneTabItem> SceneTabs(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneComparisonPosition(const EditorImGuiHost &, std::size_t);
  [[nodiscard]] static SceneComparisonSnapshot SceneComparisonStatus(const EditorImGuiHost &);
  [[nodiscard]] static SceneShortcutObservation
  SceneShortcutInput(const EditorImGuiHost &) noexcept;
  // Raw processed keys for native preview acceptance: Ctrl,S,Z,Y,1,3,W,Home,F5,F6,F10,A.
  [[nodiscard]] static std::array<bool, 12> ScenePreviewKeys(const EditorImGuiHost &) noexcept;

  [[nodiscard]] static std::uint32_t SceneComparisonRenderedRows(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneMergePosition(const EditorImGuiHost &, std::size_t control);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneMergeChoicePosition(const EditorImGuiHost &, std::size_t row, std::size_t option);
  [[nodiscard]] static SceneMergeCandidateSnapshot SceneMergeStatus(const EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneMergePublicationPosition(const EditorImGuiHost &, std::size_t);
  static void FailNextSceneMergeChoiceAllocation(EditorImGuiHost &);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  StaticExportPosition(const EditorImGuiHost &, std::size_t);
  [[nodiscard]] static StaticExportSnapshot StaticExportStatus(const EditorImGuiHost &);
  [[nodiscard]] static EditorImGuiTestState Inspect(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProjectUpgradePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::string_view ProjectSelectorRoot(const EditorImGuiHost &host) noexcept;
  // Deterministic event batches default to portable Ctrl semantics; production OS policy is
  // untouched.
  static void ConfigureSyntheticInput(EditorImGuiHost &host, bool macos_behaviors = false) noexcept;
  [[nodiscard]] static bool SuperModifierDown(const EditorImGuiHost &host) noexcept;
  static void InvokeImeCallback(EditorImGuiHost &host, float x, float y, bool visible) noexcept;
  [[nodiscard]] static std::vector<std::byte> NativeTexturePixels(const EditorImGuiHost &host,
                                                                  std::uint64_t texture_id);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyRenamePosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static bool HierarchyRenameOpen(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::string_view HierarchyRenameText(const EditorImGuiHost &host) noexcept;
  static void SetHierarchyFilter(EditorImGuiHost &host, std::string_view filter) noexcept;
  [[nodiscard]] static std::vector<OpaqueComponentInfo>
  InspectorOpaqueInfo(const EditorImGuiHost &host);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ReflectedPropertyPosition(const EditorImGuiHost &host, std::string_view path);
  [[nodiscard]] static std::optional<std::array<float, 4>>
  ReflectedPropertyBounds(const EditorImGuiHost &host, std::string_view path);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ReflectedArrayControlPosition(const EditorImGuiHost &, runtime::TypeId, std::string_view path,
                                std::string_view action,
                                std::optional<std::size_t> element = {}) noexcept;
  [[nodiscard]] static std::optional<bool> ReflectedPropertyMixed(const EditorImGuiHost &host,
                                                                  std::string_view path);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ReflectedChoicePosition(const EditorImGuiHost &host, std::string_view path,
                          std::string_view label);
  [[nodiscard]] static std::array<float, 2> PointerPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PlayApplyPosition(const EditorImGuiHost &host, bool confirm) noexcept;
  [[nodiscard]] static bool PlayApplyOpen(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  RecoveryDiscardPosition(const EditorImGuiHost &host) noexcept;
  // Visible enabled close-modal actions: Save and Exit / Discard and Exit / Cancel.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  CloseControlPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::size_t PrefabReviewRowCount(const EditorImGuiHost &host) noexcept;
  static std::optional<std::array<float, 2>> ContentWorkflowPosition(const EditorImGuiHost &host,
                                                                     bool reimport) noexcept;
  static void FocusContent(EditorImGuiHost &host) noexcept;
  static void FocusProject(EditorImGuiHost &host) noexcept;
  // Refresh, view options, help, and the actual Show internal files checkbox.
  static std::optional<std::array<float, 4>> ProjectToolbarRect(const EditorImGuiHost &host,
                                                                std::size_t index) noexcept;
  static std::optional<std::array<float, 2>> ProjectToolbarPosition(const EditorImGuiHost &host,
                                                                    std::size_t index) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProjectFilePosition(const EditorImGuiHost &host, const std::filesystem::path &path);
  [[nodiscard]] static std::optional<std::uint32_t>
  ProjectFileWidgetId(const EditorImGuiHost &host, const std::filesystem::path &path);
  [[nodiscard]] static std::optional<std::filesystem::path>
  ContentFocusedFolder(const EditorImGuiHost &host);
  static std::optional<runtime::AssetUuid> ContentFocusedAsset(const EditorImGuiHost &host);
  static std::optional<std::array<float, 2>> ContentPathPosition(const EditorImGuiHost &host,
                                                                 const std::filesystem::path &path,
                                                                 bool breadcrumb = false);
  static void FocusGame(EditorImGuiHost &host) noexcept;
  static std::optional<std::array<float, 4>> GameDiagnosticsRect(const EditorImGuiHost &) noexcept;
  // Diagnostics, library, Play/Stop, Pause/Resume, Step, first diagnostic entity, library field.
  static std::optional<std::array<float, 2>> GameToolbarPosition(const EditorImGuiHost &,
                                                                 std::size_t control) noexcept;
  static std::optional<std::array<float, 2>> PlayMemoryButton(const EditorImGuiHost &) noexcept;
  static std::string_view PlayMemoryText(const EditorImGuiHost &) noexcept;
  static bool PlayMemoryOpen(const EditorImGuiHost &) noexcept;
  static std::optional<PlayHostMemoryObservation> PlayMemory(const EditorImGuiHost &);
  static std::optional<std::array<float, 4>> PlayMemoryRect(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GameInputUserPosition(const EditorImGuiHost &host,
                        std::optional<std::uint32_t> user = {}) noexcept;
  [[nodiscard]] static bool GameInputBindingsOpen(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::string_view
  GameInputBindingsError(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GameInputBindingPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GameInputChoicePosition(const EditorImGuiHost &host, PlayInputControl control) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentSearchPosition(const EditorImGuiHost &host) noexcept;
  // Borrowed only for synchronous, serialized observation; never edits the search field.
  [[nodiscard]] static std::string_view ContentSearchText(const EditorImGuiHost &host) noexcept;
  // Search, type filter, Undo, asset information, help, type field, import details.
  static std::optional<std::array<float, 4>> ContentToolbarRect(const EditorImGuiHost &,
                                                                std::size_t) noexcept;
  static std::optional<std::array<float, 2>> ContentToolbarPosition(const EditorImGuiHost &,
                                                                    std::size_t) noexcept;

  [[nodiscard]] static std::string_view
  ContentAssetDiagnostic(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentAddMeshPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentOpenScenePosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentRenamePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  // Visible enabled context actions only: Rename, Delete.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentContextPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::string_view ContentRenameText(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentAssetPosition(const EditorImGuiHost &host, runtime::AssetUuid asset) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentDependencyHeaderPosition(const EditorImGuiHost &host, bool reverse = false) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ContentDependencyPosition(const EditorImGuiHost &host, runtime::AssetUuid asset,
                            bool reverse = false) noexcept;
  static void FocusContentDependency(EditorImGuiHost &host, runtime::AssetUuid asset,
                                     bool reverse = false) noexcept;
  [[nodiscard]] static bool ContentDragActive(const EditorImGuiHost &host) noexcept;
  static void FocusProfiler(EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileCapturePosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileClearPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static ProcessMemoryObservation ProfileMemory(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static MeshMemoryObservation
  ProfileMeshMemory(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  MemoryControlPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static const ProcessMemoryCapture *
  ImportedMemoryCapture(const EditorImGuiHost &host) noexcept;

  [[nodiscard]] static GpuProfileObservation ProfileGpu(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GpuControlPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static const GpuTimingCapture *
  ImportedGpuCapture(const EditorImGuiHost &host) noexcept;
  static std::optional<std::array<float, 2>>
  MeshMemoryControlPosition(const EditorImGuiHost &, std::size_t control) noexcept;
  static void ScrollProfilerToMeshControls(EditorImGuiHost &) noexcept;
  static const MeshMemoryCapture *ImportedMeshMemoryCapture(const EditorImGuiHost &) noexcept;

  [[nodiscard]] static std::optional<std::array<float, 2>>
  ChromeTraceControlPosition(const EditorImGuiHost &, std::size_t) noexcept;
  [[nodiscard]] static const ChromeTraceCapture *
  ImportedChromeTrace(const EditorImGuiHost &) noexcept;
  // Capture actual ImGui text within one BeginFrame/EndFrame without clipboard or file IO.
  static void BeginTextCapture(EditorImGuiHost &);
  [[nodiscard]] static std::string EndTextCapture(EditorImGuiHost &);
  static void FocusConsole(EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ConsoleControlPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::size_t ConsoleVisibleCount(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::uint64_t>
  ConsoleFirstVisibleSequence(const EditorImGuiHost &host) noexcept;
  static void SetConsoleFilter(EditorImGuiHost &host, std::string_view text, int severity);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileExportPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileJsonExportPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileCsvImportPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileJsonImportPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  ProfileImportClearPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static const FrameProcessingCapture *
  ImportedProfileCapture(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyCutPosition(const EditorImGuiHost &host) noexcept;
  static void FocusHierarchy(EditorImGuiHost &host) noexcept;
  [[nodiscard]] static bool HierarchyDragActive(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyRowPosition(const EditorImGuiHost &host, SceneDocument::NodeKey key) noexcept;
  // Observe the actual TreeNode result captured for a rendered branch, not its projection.
  [[nodiscard]] static std::optional<bool> HierarchyRowExpanded(const EditorImGuiHost &host,
                                                                SceneDocument::NodeKey key);
  // Logical pointer position for a rendered root branch's arrow.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyRootArrowPosition(const EditorImGuiHost &host, SceneDocument::NodeKey key);
  [[nodiscard]] static std::optional<EditorHierarchyStorageTestState>
  HierarchyStorage(const EditorImGuiHost &host);
  static bool SeedHierarchyStorageMarker(EditorImGuiHost &host, int value);
  static void FocusScene(EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabSourceInspectionPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static const PrefabPlacementSourceReport *
  PrefabSourceInspectionReport(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabOverridePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabOverrideRowPosition(const EditorImGuiHost &host, std::size_t row) noexcept;
  [[nodiscard]] static const PrefabPlacementOverrideReport *
  PrefabOverrideReport(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabRebasePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  // Actual Escape/Y phases for the native confirmation and Ctrl+Y workflow.
  [[nodiscard]] static std::array<bool, 2> PrefabRebaseKeys(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabPlacementRebaseChoicePosition(const EditorImGuiHost &host, std::size_t row,
                                      bool take_source) noexcept;
  [[nodiscard]] static const PrefabPlacementRebaseReport *
  PrefabRebaseReport(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  NativeSceneToolPosition(const EditorImGuiHost &host, NativeSceneTool tool) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneToolbarPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneFramePosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneFrameAllPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneSelectAllPosition(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneMarkerPosition(const EditorImGuiHost &host, SceneDocument::NodeKey entity) noexcept;
  [[nodiscard]] static std::array<float, 2>
  SceneOverviewCenter(const EditorImGuiHost &host) noexcept;
  static void SetSceneSnap(EditorImGuiHost &host, bool enabled, int step_index) noexcept;
  static void QueueHierarchySelection(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                      bool additive, bool range) noexcept;
  static void QueueHierarchyMove(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                 std::optional<SceneDocument::NodeKey> parent,
                                 std::size_t index) noexcept;
  [[nodiscard]] static std::string_view SceneFileText(const EditorImGuiHost &host) noexcept;
  // File menu/New/Open/Save As/path/submit/Cancel/Save/Discard/Replace/menu Save (0..10).
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SceneFilePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  // Controls: kind combo, Empty/Camera/Light, root, child, name (0..6); create menu (7);
  // delete/copy/cut/paste/duplicate (8..12); rename/up/down/clear (13..16).
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyCreatePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  // Object context menu: Copy, Cut, Paste, Duplicate, Rename, Delete (0..5).
  [[nodiscard]] static std::optional<std::array<float, 2>>
  HierarchyContextPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  static void QueueHierarchyCreate(EditorImGuiHost &host, std::string name,
                                   std::optional<SceneDocument::NodeKey> parent = std::nullopt);
  static void QueueHierarchyReorder(EditorImGuiHost &host, int direction) noexcept;
  static void QueueHierarchyExpansion(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                      bool expanded) noexcept;
  static void SetHierarchyExpanded(EditorImGuiHost &host,
                                   std::span<const SceneDocument::NodeKey> keys);
  [[nodiscard]] static std::vector<EditorHierarchyTestRow>
  HierarchyRows(const EditorImGuiHost &host, const SceneDocument &document);
  static void QueueHierarchyRename(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                   std::string name);
  static void QueueInspectorTransform(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                      runtime::Transform transform) noexcept;
  static void QueueInspectorMesh(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                 std::optional<runtime::AssetUuid> asset,
                                 std::uint64_t generation) noexcept;
  static void QueueInspectorMeshes(EditorImGuiHost &host,
                                   std::span<const SceneDocument::NodeKey> entities,
                                   std::optional<runtime::AssetUuid> asset,
                                   std::uint64_t generation);
  [[nodiscard]] static std::string_view InspectorMeshLabel(const EditorImGuiHost &host) noexcept;
  static void QueueInspectorMaterial(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                     runtime::AssetUuid asset, std::uint64_t generation) noexcept;
  static void QueueInspectorMaterials(EditorImGuiHost &host,
                                      std::span<const SceneDocument::NodeKey> entities,
                                      runtime::AssetUuid asset, std::uint64_t generation);
  static void QueueInspectorMaterialClear(EditorImGuiHost &host,
                                          std::span<const SceneDocument::NodeKey> entities,
                                          std::uint64_t generation);
  [[nodiscard]] static std::string_view
  InspectorMaterialLabel(const EditorImGuiHost &host) noexcept;
  // Control 0: combo; 1: first available typed material; 2: Unassigned in its popup.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  InspectorMaterialPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::string_view
  InspectorSpriteSourceLabel(const EditorImGuiHost &host) noexcept;
  // Current expanded text, empty for collapsed/unavailable details. Frame-only observation.
  [[nodiscard]] static std::string_view
  InspectorSpriteSourceDetails(const EditorImGuiHost &host) noexcept;
  // Visible centers, including disabled controls: combo, first choice, clear, details (0..3).
  [[nodiscard]] static std::optional<std::array<float, 2>>
  InspectorSpriteSourcePosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  InspectorSpriteSourceChoicePosition(const EditorImGuiHost &host, runtime::AssetUuid) noexcept;
  // Creation controls: name, region, size X/Y, trim X/Y, Pivot X/Y, PPU, Create, Cancel.
  [[nodiscard]] static std::optional<std::array<float, 4>>
  SpriteSourceCreationRect(const EditorImGuiHost &, std::size_t) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SpriteSourceCreationMenu(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  SpriteSourceEditingMenu(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::string_view
  SpriteSourceCreationStatus(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 4>>
  TwoDAssetEditingRect(const EditorImGuiHost &, std::size_t) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  TwoDAssetEditingMenu(const EditorImGuiHost &, bool atlas) noexcept;
  static void FocusInspector(EditorImGuiHost &host) noexcept;
  // Visible, enabled local TRS input bounds; rows Position/Rotation/Scale, axes X/Y/Z.
  [[nodiscard]] static std::optional<std::array<float, 4>>
  InspectorTransformFieldRect(const EditorImGuiHost &host, std::size_t row,
                              std::size_t axis) noexcept;
  // Transform, Camera, Light (0, 1, 2); Reset appears only in an open component menu.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  InspectorResetPosition(const EditorImGuiHost &host, std::size_t component) noexcept;
  // Component 0/1/2: Transform/Camera/Light; control 0/1: popup Copy/Paste; 2: header menu.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  InspectorClipboardPosition(const EditorImGuiHost &host, std::size_t component,
                             std::size_t control) noexcept;
  static void CollapseInspector(EditorImGuiHost &host, bool collapsed) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  // Control 0: combo; 1: first available asset in its popup; 2: removal button.
  InspectorMeshPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  // nullopt: combo; zero: Automatic; nonzero: visible candidate in the open popup.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GameCameraPosition(const EditorImGuiHost &host, std::optional<runtime::Id> camera) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GameViewPosition(const EditorImGuiHost &host, std::optional<bool> two_d) noexcept;
  [[nodiscard]] static std::size_t GameTwoDVertices(const EditorImGuiHost &host) noexcept;
  static void SelectPlayEntity(EditorImGuiHost &host, runtime::Id entity) noexcept;
  [[nodiscard]] static runtime::Id PlayInspectorEntity(const EditorImGuiHost &host) noexcept;
  static void
  QueueInspectorCameras(EditorImGuiHost &host, std::span<const SceneDocument::NodeKey> entities,
                        std::span<const std::optional<runtime::CameraComponent>> cameras);
  static void QueueInspectorLights(EditorImGuiHost &host,
                                   std::span<const SceneDocument::NodeKey> entities,
                                   std::span<const std::optional<runtime::LightComponent>> lights);
  [[nodiscard]] static std::array<bool, 6>
  InspectorComponentMixed(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  CameraAlignPosition(const EditorImGuiHost &host) noexcept;
  static void FocusInspectorLightField(EditorImGuiHost &host) noexcept;
  static void FocusInspectorCameraField(EditorImGuiHost &host, std::size_t axis) noexcept;
  [[nodiscard]] static std::string_view InspectorComponentText(const EditorImGuiHost &host,
                                                               std::size_t field) noexcept;
  static void QueueInspectorCamera(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                   std::optional<runtime::CameraComponent> camera) noexcept;
  static void QueueInspectorLight(EditorImGuiHost &host, SceneDocument::NodeKey entity,
                                  std::optional<runtime::LightComponent> light) noexcept;
  static void FocusInspectorTransformField(EditorImGuiHost &host, std::size_t axis) noexcept;
  [[nodiscard]] static std::array<bool, 6>
  InspectorTransformMixed(const EditorImGuiHost &host) noexcept;
  [[nodiscard]] static std::string_view InspectorTransformText(const EditorImGuiHost &host,
                                                               std::size_t axis) noexcept;
  static void QueueInspectorTransforms(EditorImGuiHost &host,
                                       std::span<const SceneDocument::NodeKey> entities,
                                       std::span<const runtime::Transform> transforms);
  static void QueueInspectorEulerField(EditorImGuiHost &host,
                                       std::span<const SceneDocument::NodeKey> entities,
                                       std::size_t axis, double degrees);
  static void FocusInspectorEulerField(EditorImGuiHost &host, std::size_t axis) noexcept;
  [[nodiscard]] static std::optional<std::array<double, 3>>
  InspectorEulerAngles(const EditorImGuiHost &host, SceneDocument::NodeKey entity) noexcept;
  // Actual build panel controls: executable, cwd, add/remove argument, run, cancel, first argv.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  BuildControlPosition(const EditorImGuiHost &host, std::size_t control) noexcept;
  [[nodiscard]] static std::string_view BuildCommandText(const EditorImGuiHost &host,
                                                         std::size_t field) noexcept;
  [[nodiscard]] static std::size_t BuildArgumentCount(const EditorImGuiHost &host) noexcept;
  static void SetBuildCommand(EditorImGuiHost &host, std::string_view executable,
                              std::string_view cwd, std::span<const std::string> arguments);
  [[nodiscard]] static BuildProcessSnapshot BuildStatus(const EditorImGuiHost &host);
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabControlPosition(const EditorImGuiHost &, std::size_t control) noexcept;
  [[nodiscard]] static PrefabInputObservation PrefabInput(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabPropertyPosition(const EditorImGuiHost &, std::size_t row) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  PrefabRebaseChoicePosition(const EditorImGuiHost &, std::size_t row, std::size_t option) noexcept;
  [[nodiscard]] static std::string BuildOutput(const EditorImGuiHost &host);
  // Deterministic byte formatting also covers names a host filesystem cannot represent.
  [[nodiscard]] static std::string GitPathDisplay(std::string_view bytes);
  // Source control controls: trusted Git input, explicit Refresh, Cancel.
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GitControlPosition(const EditorImGuiHost &, std::size_t control) noexcept;
  [[nodiscard]] static std::size_t GitRenderedRows(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>>
  GitDiffControlPosition(const EditorImGuiHost &, std::size_t) noexcept;
  [[nodiscard]] static std::optional<std::array<float, 2>> GitRowPosition(const EditorImGuiHost &,
                                                                          std::size_t) noexcept;
  [[nodiscard]] static std::size_t GitDiffRenderedLines(const EditorImGuiHost &) noexcept;
  [[nodiscard]] static std::size_t GitDiffLineCount(const EditorImGuiHost &) noexcept;
  static void FailNextGitDiffDisplay(EditorImGuiHost &) noexcept;
  [[nodiscard]] static bool ProjectSelectorErrorVisible(const EditorImGuiHost &host) noexcept;
  static void QueueProjectSelection(EditorImGuiHost &host, ProjectSelectorRequest request);
  static void QueueProjectImportCancellation(EditorImGuiHost &host) noexcept;
  static void QueueContentConflictChoice(EditorImGuiHost &host, runtime::AssetUuid asset,
                                         DirtyConflictChoice choice) noexcept;
  [[nodiscard]] static bool DrawGameSpriteProbe(EditorImGuiHost &,
                                                const Nexora::Presentation::UiDrawData &,
                                                Nexora::Presentation::SceneViewport);
  [[nodiscard]] static std::uint32_t OverrideDrawTexture(EditorImGuiHost &host,
                                                         std::uint64_t texture_id) noexcept;
};

} // namespace nexora::editor::imgui
