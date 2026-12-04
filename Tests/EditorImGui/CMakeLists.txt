add_executable(NexoraPluginManagerUiTests PluginManagerTests.cpp)
target_include_directories(NexoraPluginManagerUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPluginManagerUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPluginManagerUiTests)
add_test(NAME editor.plugin_manager_ui COMMAND NexoraPluginManagerUiTests)

add_executable(NexoraGitStatusUiTests GitStatusUiTests.cpp)
target_include_directories(NexoraGitStatusUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraGitStatusUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGitStatusUiTests)
if(MINGW)
  target_link_options(NexoraGitStatusUiTests PRIVATE -municode)
endif()
find_package(Git QUIET)
foreach(nexora_git_ui_scale RANGE 1 2)
  if(GIT_FOUND)
    add_test(NAME editor.git_status_ui_${nexora_git_ui_scale}x
      COMMAND NexoraGitStatusUiTests "${GIT_EXECUTABLE}" "$<TARGET_FILE:NexoraGitStatusProcessFixture>"
        "${nexora_git_ui_scale}")
  else()
    add_test(NAME editor.git_status_ui_${nexora_git_ui_scale}x
      COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: actual Git unavailable; status UI acceptance not run")
    set_tests_properties(editor.git_status_ui_${nexora_git_ui_scale}x PROPERTIES
      SKIP_REGULAR_EXPRESSION "SKIP: actual Git unavailable")
  endif()
  set_tests_properties(editor.git_status_ui_${nexora_git_ui_scale}x PROPERTIES TIMEOUT 180)
  if(GIT_FOUND)
    add_test(NAME editor.git_diff_ui_${nexora_git_ui_scale}x
      COMMAND NexoraGitStatusUiTests "${GIT_EXECUTABLE}" "$<TARGET_FILE:NexoraGitStatusProcessFixture>"
        "${nexora_git_ui_scale}" --diff)
  else()
    add_test(NAME editor.git_diff_ui_${nexora_git_ui_scale}x
      COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: actual Git unavailable; diff UI acceptance not run")
    set_tests_properties(editor.git_diff_ui_${nexora_git_ui_scale}x PROPERTIES
      SKIP_REGULAR_EXPRESSION "SKIP: actual Git unavailable")
  endif()
  set_tests_properties(editor.git_diff_ui_${nexora_git_ui_scale}x PROPERTIES TIMEOUT 180)
endforeach()

add_executable(NexoraDiagnosticPrivacyTests DiagnosticPrivacyTests.cpp)
target_include_directories(NexoraDiagnosticPrivacyTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraDiagnosticPrivacyTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraDiagnosticPrivacyTests)
add_test(NAME editor.diagnostic_privacy COMMAND NexoraDiagnosticPrivacyTests)
add_executable(NexoraProjectPickerUiTests ProjectPickerTests.cpp)
target_include_directories(NexoraProjectPickerUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraProjectPickerUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraProjectPickerUiTests)
add_test(NAME editor.project_picker_ui COMMAND NexoraProjectPickerUiTests)

add_executable(NexoraProjectUpgradeUiTests ProjectUpgradeTests.cpp)
target_include_directories(NexoraProjectUpgradeUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraProjectUpgradeUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraProjectUpgradeUiTests)
add_test(NAME editor.project_upgrade_ui COMMAND NexoraProjectUpgradeUiTests)
add_executable(NexoraBuildProcessConsoleTests BuildProcessConsoleTests.cpp)
target_include_directories(NexoraBuildProcessConsoleTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraBuildProcessConsoleTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraBuildProcessConsoleTests)
add_dependencies(NexoraBuildProcessConsoleTests NexoraBuildProcessFixture)
add_test(NAME editor.build_process_console COMMAND NexoraBuildProcessConsoleTests "$<TARGET_FILE:NexoraBuildProcessFixture>")
set_tests_properties(editor.build_process_console PROPERTIES TIMEOUT 60)

add_executable(NexoraEditorImGuiTests EditorImGuiTests.cpp)
target_include_directories(NexoraEditorImGuiTests
  PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraEditorImGuiTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraEditorImGuiTests)
add_test(NAME editor.imgui_contract COMMAND NexoraEditorImGuiTests)
add_executable(NexoraRecoveryScopeTests RecoveryScopeTests.cpp)
target_include_directories(NexoraRecoveryScopeTests
  PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraRecoveryScopeTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraRecoveryScopeTests)
add_test(NAME editor.recovery_scope COMMAND NexoraRecoveryScopeTests)
set_tests_properties(editor.recovery_scope PROPERTIES TIMEOUT 60)
add_executable(NexoraSceneComparisonUiTests SceneComparisonTests.cpp)
target_include_directories(NexoraSceneComparisonUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraSceneComparisonUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneComparisonUiTests)
add_test(NAME editor.semantic_scene_comparison_ui COMMAND NexoraSceneComparisonUiTests)

add_executable(NexoraDeepHierarchyTests DeepHierarchyTests.cpp)
target_include_directories(NexoraDeepHierarchyTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraDeepHierarchyTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraDeepHierarchyTests)
# Scale only aggregate correctness-run deadlines on slower local hosts, not frame budgets.
set(NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE 1 CACHE STRING "Large Editor test deadline multiplier")
if(NOT NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE must be a positive integer")
endif()
math(EXPR nexora_editor_deep_timeout "180 * ${NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE}")
math(EXPR nexora_editor_scale_timeout "300 * ${NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE}")
add_test(NAME editor.deep_hierarchy COMMAND NexoraDeepHierarchyTests)
set_tests_properties(editor.deep_hierarchy PROPERTIES TIMEOUT ${nexora_editor_deep_timeout})
add_test(NAME editor.hierarchy_scale_lifecycle COMMAND NexoraDeepHierarchyTests --benchmark)
set_tests_properties(editor.hierarchy_scale_lifecycle PROPERTIES TIMEOUT ${nexora_editor_scale_timeout} RUN_SERIAL TRUE LABELS "editor;scale")
if(WIN32)
  # Hosted MSVC Development measured ~2 s per unchanged 100k-node shell frame. Eight complete
  # fixture lifecycles exceed the Linux-derived aggregate deadline; this is not a frame budget.
  math(EXPR nexora_editor_scale_timeout "600 * ${NEXORA_EDITOR_HIERARCHY_TIMEOUT_SCALE}")
  set_tests_properties(editor.hierarchy_scale_lifecycle PROPERTIES TIMEOUT ${nexora_editor_scale_timeout})
endif()

add_executable(NexoraOverviewPoseTests OverviewPoseTests.cpp)
target_include_directories(NexoraOverviewPoseTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraOverviewPoseTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraOverviewPoseTests)
add_test(NAME editor.overview_pose_snapshot COMMAND NexoraOverviewPoseTests)
set_tests_properties(editor.overview_pose_snapshot PROPERTIES TIMEOUT ${nexora_editor_deep_timeout})

add_executable(NexoraSceneTabTests SceneTabTests.cpp)
target_include_directories(NexoraSceneTabTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraSceneTabTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneTabTests)
add_test(NAME editor.scene_tabs COMMAND NexoraSceneTabTests)

add_executable(NexoraContentDiagnosticDisplayTests ContentDiagnosticTests.cpp)
target_include_directories(NexoraContentDiagnosticDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraContentDiagnosticDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraContentDiagnosticDisplayTests)
add_test(NAME editor.content_diagnostic_display COMMAND NexoraContentDiagnosticDisplayTests)

add_executable(NexoraConsoleDisplayTests ConsoleDisplayTests.cpp)
target_include_directories(NexoraConsoleDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src" "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraConsoleDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraConsoleDisplayTests)
add_test(NAME editor.console_display COMMAND NexoraConsoleDisplayTests)

add_executable(NexoraProcessMemoryDisplayTests ProcessMemoryDisplayTests.cpp)
target_include_directories(NexoraProcessMemoryDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraProcessMemoryDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraProcessMemoryDisplayTests)
add_test(NAME editor.process_memory_display COMMAND NexoraProcessMemoryDisplayTests)

add_executable(NexoraMeshMemoryDisplayTests MeshMemoryDisplayTests.cpp)
target_include_directories(NexoraMeshMemoryDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraMeshMemoryDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraMeshMemoryDisplayTests)
add_test(NAME editor.mesh_memory_display COMMAND NexoraMeshMemoryDisplayTests)

add_executable(NexoraEditorContextLifetimeTests ContextLifetimeTests.cpp)
target_link_libraries(NexoraEditorContextLifetimeTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraEditorContextLifetimeTests)
add_test(NAME editor.imgui_context_lifetime COMMAND NexoraEditorContextLifetimeTests)

add_executable(NexoraEditorLayoutRestartTests LayoutRestartTests.cpp)
target_include_directories(NexoraEditorLayoutRestartTests
  PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraEditorLayoutRestartTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraEditorLayoutRestartTests)
add_test(NAME editor.layout_restart COMMAND NexoraEditorLayoutRestartTests)

add_executable(NexoraEditorSceneFrameTests SceneFrameTests.cpp)
target_include_directories(NexoraEditorSceneFrameTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src" "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraEditorSceneFrameTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraEditorSceneFrameTests)
add_test(NAME editor.scene_mesh_frame_selection COMMAND NexoraEditorSceneFrameTests)

add_executable(NexoraNativeSceneToolTests NativeSceneToolTests.cpp)
target_include_directories(NexoraNativeSceneToolTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraNativeSceneToolTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraNativeSceneToolTests)
add_test(NAME editor.native_scene_tools COMMAND NexoraNativeSceneToolTests)

add_executable(NexoraSceneSelectAllTests SceneSelectAllTests.cpp)
target_include_directories(NexoraSceneSelectAllTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src" "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraSceneSelectAllTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneSelectAllTests)
add_test(NAME editor.scene_select_all COMMAND NexoraSceneSelectAllTests)

add_executable(NexoraSceneMovePlaneTests SceneMovePlaneTests.cpp)
target_include_directories(NexoraSceneMovePlaneTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraSceneMovePlaneTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneMovePlaneTests)
add_test(NAME editor.scene_move_planes COMMAND NexoraSceneMovePlaneTests)

add_executable(NexoraInspectorComponentResetTests ComponentResetTests.cpp)
target_include_directories(NexoraInspectorComponentResetTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraInspectorComponentResetTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraInspectorComponentResetTests)
add_test(NAME editor.inspector_component_reset COMMAND NexoraInspectorComponentResetTests)

add_executable(NexoraInspectorComponentValueTests ComponentValueTests.cpp)
target_include_directories(NexoraInspectorComponentValueTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraInspectorComponentValueTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraInspectorComponentValueTests)
add_test(NAME editor.inspector_component_values COMMAND NexoraInspectorComponentValueTests)

add_executable(NexoraBuiltinCreationInputTests BuiltinCreationTests.cpp)
target_include_directories(NexoraBuiltinCreationInputTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraBuiltinCreationInputTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraBuiltinCreationInputTests)
add_test(NAME editor.builtin_creation_input COMMAND NexoraBuiltinCreationInputTests)

add_executable(NexoraMeshInspectorTests MeshInspectorTests.cpp)
target_include_directories(NexoraMeshInspectorTests
  PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraMeshInspectorTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraMeshInspectorTests)
add_test(NAME editor.mesh_inspector COMMAND NexoraMeshInspectorTests)

add_executable(NexoraSceneMeshPreviewTests SceneMeshPreviewTests.cpp)
target_include_directories(NexoraSceneMeshPreviewTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraSceneMeshPreviewTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneMeshPreviewTests)
add_test(NAME editor.scene_mesh_preview_geometry COMMAND NexoraSceneMeshPreviewTests)

add_executable(NexoraSceneMeshAllocationTests SceneMeshAllocationTests.cpp)
target_include_directories(NexoraSceneMeshAllocationTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraSceneMeshAllocationTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneMeshAllocationTests)
add_test(NAME editor.scene_mesh_allocation_failure COMMAND NexoraSceneMeshAllocationTests)

add_executable(NexoraGameViewPreviewTests GameViewPreviewTests.cpp)
target_include_directories(NexoraGameViewPreviewTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraGameViewPreviewTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraGameViewPreviewTests)
add_test(NAME editor.game_view_preview COMMAND NexoraGameViewPreviewTests)

add_executable(NexoraGameMaterialPreviewTests GameMaterialPreviewTests.cpp)
target_include_directories(NexoraGameMaterialPreviewTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraGameMaterialPreviewTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGameMaterialPreviewTests)
add_test(NAME editor.game_material_preview COMMAND NexoraGameMaterialPreviewTests)

add_executable(NexoraPlayGameplayModuleTests PlayGameplayModuleTests.cpp)
target_include_directories(NexoraPlayGameplayModuleTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayGameplayModuleTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayGameplayModuleTests)
add_test(NAME editor.play_gameplay_module COMMAND NexoraPlayGameplayModuleTests)
if(NEXORA_ENABLE_ASSET_PIPELINE)
  add_executable(NexoraReloadablePlayTests ReloadablePlayTests.cpp)
  target_include_directories(NexoraReloadablePlayTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Tests/Runtime")
  target_link_libraries(NexoraReloadablePlayTests PRIVATE Nexora::EditorImGui)
  if(NEXORA_ENABLE_2D)
    target_link_libraries(NexoraReloadablePlayTests PRIVATE Nexora::TwoD)
  endif()
  nexora_apply_defaults(NexoraReloadablePlayTests)
  add_test(NAME editor.reloadable_play COMMAND NexoraReloadablePlayTests)
  set_tests_properties(editor.reloadable_play PROPERTIES TIMEOUT 120)
endif()
if(NEXORA_ENABLE_ASSET_PIPELINE AND TARGET NexoraGameSceneScriptFixture)
  add_executable(NexoraPackagedPlayServicesTests PackagedPlayServicesTests.cpp)
  target_include_directories(NexoraPackagedPlayServicesTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraPackagedPlayServicesTests PRIVATE Nexora::EditorImGui)
  nexora_apply_defaults(NexoraPackagedPlayServicesTests)
  add_dependencies(NexoraPackagedPlayServicesTests NexoraGameSceneScriptFixture)
  if(WIN32)
    set(packaged_play_module_directory bin)
  else()
    set(packaged_play_module_directory lib)
  endif()
  add_test(NAME editor.packaged_play_services COMMAND NexoraPackagedPlayServicesTests
    "${PROJECT_BINARY_DIR}/Tests/Runtime/game-scene-script/${packaged_play_module_directory}/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneFixture${CMAKE_SHARED_LIBRARY_SUFFIX}")
  set_tests_properties(editor.packaged_play_services PROPERTIES TIMEOUT 60)
endif()

add_executable(NexoraPlayDiagnosticsTests PlayDiagnosticsTests.cpp)
target_include_directories(NexoraPlayDiagnosticsTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayDiagnosticsTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayDiagnosticsTests)
add_test(NAME editor.play_diagnostics COMMAND NexoraPlayDiagnosticsTests)

add_executable(NexoraPlayAllocationTests PlayAllocationTests.cpp)
target_include_directories(NexoraPlayAllocationTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayAllocationTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayAllocationTests)
add_test(NAME editor.play_host_allocations COMMAND NexoraPlayAllocationTests)

add_executable(NexoraPlayMemoryDisplayTests PlayMemoryDisplayTests.cpp)
target_include_directories(NexoraPlayMemoryDisplayTests PRIVATE
  "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPlayMemoryDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayMemoryDisplayTests)
add_test(NAME editor.play_host_memory_ui COMMAND NexoraPlayMemoryDisplayTests)

add_library(NexoraPlayMemoryFixture MODULE PlayMemoryFixture.cpp)
target_link_libraries(NexoraPlayMemoryFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayMemoryFixture)

add_executable(NexoraPlayDebugLineTests PlayDebugLineTests.cpp)
target_include_directories(NexoraPlayDebugLineTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayDebugLineTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayDebugLineTests)
add_test(NAME editor.play_debug_lines COMMAND NexoraPlayDebugLineTests)

add_executable(NexoraConcurrentGameViewTests ConcurrentGameViewTests.cpp)
target_link_libraries(NexoraConcurrentGameViewTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraConcurrentGameViewTests)
add_test(NAME editor.concurrent_game_view COMMAND NexoraConcurrentGameViewTests)

add_library(NexoraPlayDebugLineFixture MODULE PlayDebugLineFixture.cpp)
target_link_libraries(NexoraPlayDebugLineFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayDebugLineFixture)

add_executable(NexoraBuildConsoleIngressTests BuildConsoleIngressTests.cpp)
target_include_directories(NexoraBuildConsoleIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraBuildConsoleIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraBuildConsoleIngressTests)
add_test(NAME editor.build_console_ingress COMMAND NexoraBuildConsoleIngressTests)
set_tests_properties(editor.build_console_ingress PROPERTIES TIMEOUT 30)

add_executable(NexoraBuildDiagnosticIngressTests BuildDiagnosticIngressTests.cpp)
target_include_directories(NexoraBuildDiagnosticIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraBuildDiagnosticIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraBuildDiagnosticIngressTests)
add_test(NAME editor.build_diagnostic_ingress COMMAND NexoraBuildDiagnosticIngressTests)
set_tests_properties(editor.build_diagnostic_ingress PROPERTIES TIMEOUT 30)

add_executable(NexoraScriptBuildConsoleIngressTests ScriptBuildConsoleIngressTests.cpp)
target_include_directories(NexoraScriptBuildConsoleIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraScriptBuildConsoleIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraScriptBuildConsoleIngressTests)
add_test(NAME editor.script_build_console_ingress COMMAND NexoraScriptBuildConsoleIngressTests)
set_tests_properties(editor.script_build_console_ingress PROPERTIES TIMEOUT 30)

add_executable(NexoraGameBuildConsoleIngressTests GameBuildConsoleIngressTests.cpp)
target_include_directories(NexoraGameBuildConsoleIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraGameBuildConsoleIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGameBuildConsoleIngressTests)
add_test(NAME editor.game_build_console_ingress COMMAND NexoraGameBuildConsoleIngressTests)
set_tests_properties(editor.game_build_console_ingress PROPERTIES TIMEOUT 30)

add_executable(NexoraGameRunConsoleIngressTests GameRunConsoleIngressTests.cpp)
target_include_directories(NexoraGameRunConsoleIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraGameRunConsoleIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGameRunConsoleIngressTests)
add_test(NAME editor.game_run_console_ingress COMMAND NexoraGameRunConsoleIngressTests)
set_tests_properties(editor.game_run_console_ingress PROPERTIES TIMEOUT 30)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND Python3_EXECUTABLE)
  add_test(NAME editor.native_process_scope
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScopeTests.py")
  set_tests_properties(editor.native_process_scope PROPERTIES TIMEOUT 30)
  add_test(NAME editor.native_compiler_ownership
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeCompilerOwnershipTests.py")
  set_tests_properties(editor.native_compiler_ownership PROPERTIES TIMEOUT 30)
endif()

add_executable(NexoraCoreConsoleIngressTests CoreConsoleIngressTests.cpp)
target_include_directories(NexoraCoreConsoleIngressTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraCoreConsoleIngressTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraCoreConsoleIngressTests)
add_test(NAME editor.core_console_ingress COMMAND NexoraCoreConsoleIngressTests)

add_executable(NexoraPlaySceneServicesTests PlaySceneServicesTests.cpp)
target_include_directories(NexoraPlaySceneServicesTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlaySceneServicesTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlaySceneServicesTests)
add_test(NAME editor.play_scene_services COMMAND NexoraPlaySceneServicesTests)

add_executable(NexoraPlayPhysicsServicesTests PlayPhysicsServicesTests.cpp)
target_include_directories(NexoraPlayPhysicsServicesTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayPhysicsServicesTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayPhysicsServicesTests)
add_test(NAME editor.play_physics_services COMMAND NexoraPlayPhysicsServicesTests)

add_executable(NexoraPlayMeshAssetTests PlayMeshAssetTests.cpp)
target_include_directories(NexoraPlayMeshAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayMeshAssetTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayMeshAssetTests)
add_test(NAME editor.play_mesh_assets COMMAND NexoraPlayMeshAssetTests)

add_library(NexoraPlayMeshAssetFixture MODULE PlayMeshAssetFixture.cpp)
target_link_libraries(NexoraPlayMeshAssetFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayMeshAssetFixture)

add_library(NexoraPlayGameplayFixture MODULE PlayGameplayFixture.cpp)
target_link_libraries(NexoraPlayGameplayFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayGameplayFixture)

add_library(NexoraPlaySceneFixture MODULE PlayGameplayFixture.cpp)
target_compile_definitions(NexoraPlaySceneFixture PRIVATE NEXORA_FIXTURE_SCENES=1)
target_link_libraries(NexoraPlaySceneFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlaySceneFixture)

if(NEXORA_ENABLE_GAMEPLAY_SIMULATION)
  add_library(NexoraPlayPhysicsFixture MODULE PlayGameplayFixture.cpp)
  target_compile_definitions(NexoraPlayPhysicsFixture PRIVATE NEXORA_FIXTURE_SCENES=1 NEXORA_FIXTURE_PHYSICS=1)
  target_link_libraries(NexoraPlayPhysicsFixture PRIVATE Nexora::Foundation)
  nexora_apply_defaults(NexoraPlayPhysicsFixture)
endif()

add_executable(NexoraPlayInputStateTests PlayInputStateTests.cpp)
target_include_directories(NexoraPlayInputStateTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor"
  "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPlayInputStateTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayInputStateTests)
add_test(NAME editor.play_input_state COMMAND NexoraPlayInputStateTests)

add_executable(NexoraPlayPointerInputTests PlayPointerInputTests.cpp)
target_include_directories(NexoraPlayPointerInputTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayPointerInputTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayPointerInputTests)
add_test(NAME editor.play_pointer_input COMMAND NexoraPlayPointerInputTests)

add_library(NexoraPlayInputFixture MODULE PlayGameplayFixture.cpp)
target_compile_definitions(NexoraPlayInputFixture PRIVATE NEXORA_FIXTURE_INPUT_ONLY=1)
target_link_libraries(NexoraPlayInputFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayInputFixture)

add_library(NexoraPlayPointerFixture MODULE PlayGameplayFixture.cpp)
target_compile_definitions(NexoraPlayPointerFixture PRIVATE
  NEXORA_FIXTURE_INPUT_ONLY=1 NEXORA_FIXTURE_POINTER_ONLY=1)
target_link_libraries(NexoraPlayPointerFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayPointerFixture)

add_library(NexoraPlayPointerMotionFixture MODULE PlayGameplayFixture.cpp)
target_compile_definitions(NexoraPlayPointerMotionFixture PRIVATE NEXORA_FIXTURE_POINTER_MOTION=1)
target_link_libraries(NexoraPlayPointerMotionFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlayPointerMotionFixture)

add_library(NexoraPlaySoakFixture MODULE PlaySoakFixture.cpp)
target_link_libraries(NexoraPlaySoakFixture PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraPlaySoakFixture)

if(WIN32)
  add_executable(NexoraEditorWindowsDpiImeTests WindowsDpiImeTests.cpp)
  target_include_directories(NexoraEditorWindowsDpiImeTests
    PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraEditorWindowsDpiImeTests
    PRIVATE Nexora::EditorImGui imm32 user32)
  nexora_apply_defaults(NexoraEditorWindowsDpiImeTests)
  add_test(NAME editor.windows_dpi_ime_contract COMMAND NexoraEditorWindowsDpiImeTests)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME editor.linux_validation_output
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxDisplayAcceptanceTests.py")
endif()

find_program(NEXORA_XVFB_EXECUTABLE Xvfb)
find_program(NEXORA_XDOTOOL_EXECUTABLE xdotool)
if(NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
  add_test(NAME editor.linux_project_cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxProjectCliAcceptance.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}")
  set_tests_properties(editor.linux_project_cli PROPERTIES TIMEOUT 90
    LABELS "editor;vulkan;virtual-display")
  add_test(NAME editor.linux_project_asset_workflow
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxProjectAssetWorkflow.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_project_asset_workflow PROPERTIES TIMEOUT 180
    LABELS "editor;assets;vulkan;virtual-display")
  add_test(NAME editor.linux_native_play_soak
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativePlaySoak.py"
      --module "$<TARGET_FILE:NexoraPlaySoakFixture>" --editor "$<TARGET_FILE:NexoraEditor>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_soak PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE
    LABELS "editor;soak;vulkan;virtual-display")
  add_test(NAME editor.linux_prefab_isolation
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabIsolation.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraReflectedInspectorTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_prefab_isolation PROPERTIES TIMEOUT 180 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_reflected_inspector
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxReflectedInspector.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraReflectedInspectorTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_reflected_inspector PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_reflected_arrays
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxReflectedArrays.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraReflectedInspectorTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-reflected-arrays")
  set_tests_properties(editor.linux_reflected_arrays PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
  if(NEXORA_CRYPTOGRAPHY_OPENSSL_AVAILABLE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME editor.linux_plugin_manager
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPluginManager.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPluginManagerTests>"
        --module "$<TARGET_FILE:NexoraSignedExtensionFixture1>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_plugin_manager PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
  endif()
  add_test(NAME editor.linux_diagnostic_privacy
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxDiagnosticPrivacy.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_diagnostic_privacy PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_project_upgrade
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxProjectUpgrade.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_project_upgrade PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_xvfb_lifetime
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxXvfbLifetime.py"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --editor-helper "${CMAKE_CURRENT_SOURCE_DIR}/LinuxDisplayAcceptance.py"
      --showcase-helper "${PROJECT_SOURCE_DIR}/Tests/Showcase/LinuxVirtualDisplaySmoke.py")
  set_tests_properties(editor.linux_xvfb_lifetime PROPERTIES TIMEOUT 40
    LABELS "virtual-display")
  add_test(
    NAME editor.linux_scene_files
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSceneFiles.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  # This workflow includes several native launches; individual waits still fail after 10 seconds.
  set_tests_properties(editor.linux_scene_files PROPERTIES TIMEOUT 120)
  add_test(NAME editor.linux_scene_comparison
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSceneComparison.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_scene_comparison PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_scene_merge_candidate
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSceneComparison.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}" --candidate)
  set_tests_properties(editor.linux_scene_merge_candidate PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_scene_merge_publication
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSceneComparison.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}" --publication)
  set_tests_properties(editor.linux_scene_merge_publication PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
  if(NEXORA_BUILD_PROJECT_PLAYER)
    add_test(NAME editor.linux_static_project_export
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxStaticProjectExport.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_static_project_export PROPERTIES TIMEOUT 60
      LABELS "vulkan;virtual-display")
  endif()
  add_test(
    NAME editor.linux_display_acceptance
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxDisplayAcceptance.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
            --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-display-acceptance")
  # Recovery relaunches the real Editor twice; a busy CI host can exceed 60 seconds
  # even when every bounded startup and recovery assertion succeeds.
  set_tests_properties(editor.linux_display_acceptance PROPERTIES TIMEOUT 90)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME editor.linux_display_failure_artifacts
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
        --name display-failure-artifacts
        --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-display-acceptance/process-scope"
        -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxDisplayFailureArtifacts.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
        --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-display-acceptance/controlled-negative")
    # The original fixture keeps its 90s bound; this includes verification and scope cleanup.
    set_tests_properties(editor.linux_display_failure_artifacts PROPERTIES TIMEOUT 120
      LABELS "editor;vulkan;virtual-display")
  endif()
  add_test(NAME editor.linux_process_memory
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxProcessMemory.py"
            --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}")
  set_tests_properties(editor.linux_process_memory PROPERTIES TIMEOUT 45)
  add_test(NAME editor.linux_build_process_console
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxBuildProcessConsole.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraBuildProcessFixture>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_build_process_console PROPERTIES TIMEOUT 90)
  if(NEXORA_ZIG_EXECUTABLE)
    add_test(NAME editor.linux_build_diagnostics
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxBuildDiagnostics.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --zig "${NEXORA_ZIG_EXECUTABLE}"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_build_diagnostics PROPERTIES TIMEOUT 90)
  endif()
  if(NEXORA_ENABLE_2D AND NEXORA_ENABLE_ASSET_PIPELINE AND NEXORA_ZIG_EXECUTABLE)
    add_test(NAME editor.linux_script_console_diagnostics
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxScriptConsoleDiagnostics.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-script-console-diagnostics")
    set_tests_properties(editor.linux_script_console_diagnostics PROPERTIES TIMEOUT 120)
    if(TARGET NexoraProjectPlayer AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE)
      add_test(NAME editor.linux_game_build_console_diagnostics
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxGameBuildConsoleDiagnostics.py"
          --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --player "$<TARGET_FILE:NexoraProjectPlayer>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-game-build-console-diagnostics")
      set_tests_properties(editor.linux_game_build_console_diagnostics PROPERTIES TIMEOUT 180)
      if(NEXORA_EDITOR_GAME_NINJA_EXECUTABLE)
        add_test(NAME editor.linux_game_run_console
          COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
            --name game-run-console --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-game-run-console-process-scope"
            -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxGameRunConsole.py"
              --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
              --player "$<TARGET_FILE:NexoraProjectPlayer>"
              --script-source "${PROJECT_SOURCE_DIR}/Tests/Editor/GameSpriteBuild.zig"
              --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
              --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-game-run-console")
        set_tests_properties(editor.linux_game_run_console PROPERTIES
          TIMEOUT 360 RUN_SERIAL TRUE LABELS "editor;console;vulkan;virtual-display")
      endif()
    endif()
  endif()

  add_test(NAME editor.linux_single_scene
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSingleScene.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_single_scene PROPERTIES TIMEOUT 90)
  add_test(
    NAME editor.linux_native_scene_preview
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeScenePreview.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_scene_preview PROPERTIES TIMEOUT 45)
  add_test(
    NAME editor.linux_native_scene_center
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeSceneCenter.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_scene_center PROPERTIES TIMEOUT 45)
  add_test(
    NAME editor.linux_native_scene_meshes
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeSceneCenter.py"
            --authored-meshes
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_scene_meshes PROPERTIES TIMEOUT 45)
  add_test(
    NAME editor.linux_native_game_view
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_game_view PROPERTIES TIMEOUT 45)
  add_test(
    NAME editor.linux_native_game_materials
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --materials
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_game_materials PROPERTIES TIMEOUT 60)
  add_test(
    NAME editor.linux_native_gameplay_module
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --module "$<TARGET_FILE:NexoraPlayGameplayFixture>"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_gameplay_module PROPERTIES TIMEOUT 45)
  add_test(NAME editor.linux_play_host_memory
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPlayHostMemory.py"
      --module "$<TARGET_FILE:NexoraPlayMemoryFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_play_host_memory PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE
    LABELS "editor;vulkan;virtual-display")
  add_test(NAME editor.linux_native_concurrent_game_views
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
      --concurrent-views --module "$<TARGET_FILE:NexoraPlayGameplayFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_concurrent_game_views PROPERTIES TIMEOUT 45)
  add_test(NAME editor.linux_native_play_mesh_assets
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
      --mesh-assets --module "$<TARGET_FILE:NexoraPlayMeshAssetFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_mesh_assets PROPERTIES TIMEOUT 45)

  add_test(NAME editor.linux_native_play_debug_lines
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
      --debug-lines --module "$<TARGET_FILE:NexoraPlayDebugLineFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_debug_lines PROPERTIES TIMEOUT 45)

  add_test(
    NAME editor.linux_native_play_scene_services
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --scene-services
            --module "$<TARGET_FILE:NexoraPlaySceneFixture>"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_scene_services PROPERTIES TIMEOUT 45)
  if(NEXORA_ENABLE_GAMEPLAY_SIMULATION)
    add_test(
      NAME editor.linux_native_play_physics_services
      COMMAND "${Python3_EXECUTABLE}"
              "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
              --scene-services --physics-services
              --module "$<TARGET_FILE:NexoraPlayPhysicsFixture>"
              --editor "$<TARGET_FILE:NexoraEditor>"
              --xvfb "${NEXORA_XVFB_EXECUTABLE}"
              --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_native_play_physics_services PROPERTIES TIMEOUT 45)
  endif()
  add_test(
    NAME editor.linux_native_game_input
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --input-routing
            --module "$<TARGET_FILE:NexoraPlayInputFixture>"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_game_input PROPERTIES TIMEOUT 45)
  add_test(NAME editor.linux_native_play_pointer_buttons
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
      --input-routing --pointer-buttons --module "$<TARGET_FILE:NexoraPlayPointerFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_pointer_buttons PROPERTIES TIMEOUT 45)
  add_test(NAME editor.linux_native_play_pointer_motion
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
      --input-routing --pointer-motion --module "$<TARGET_FILE:NexoraPlayPointerMotionFixture>"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_play_pointer_motion PROPERTIES TIMEOUT 45)
  add_test(
    NAME editor.linux_native_project_input
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameView.py"
            --input-routing --project-bindings
            --module "$<TARGET_FILE:NexoraPlayInputFixture>"
            --editor "$<TARGET_FILE:NexoraEditor>"
            --xvfb "${NEXORA_XVFB_EXECUTABLE}"
            --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_native_project_input PROPERTIES TIMEOUT 45)
endif()

add_executable(NexoraProfilerExportTests ProfilerExportTests.cpp)
target_include_directories(NexoraProfilerExportTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraProfilerExportTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraProfilerExportTests)
add_test(NAME editor.profiler_export COMMAND NexoraProfilerExportTests)
add_test(NAME editor.profiler_json_schema
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/TestProfilerJson.py" "$<TARGET_FILE:NexoraProfilerExportTests>")
add_test(NAME editor.profiler_json_schema_optimized
  COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/TestProfilerJson.py" "$<TARGET_FILE:NexoraProfilerExportTests>")

add_executable(NexoraPlayApplyTests PlayApplyTests.cpp)
target_include_directories(NexoraPlayApplyTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPlayApplyTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPlayApplyTests)
add_test(NAME editor.play_apply_changes COMMAND NexoraPlayApplyTests)

add_executable(NexoraPointerDpiTests PointerDpiTests.cpp)
target_include_directories(NexoraPointerDpiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPointerDpiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPointerDpiTests)
add_test(NAME editor.pointer_dpi COMMAND NexoraPointerDpiTests)

add_executable(NexoraUnknownInspectorTests UnknownInspectorTests.cpp)
target_include_directories(NexoraUnknownInspectorTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraUnknownInspectorTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraUnknownInspectorTests)
add_test(NAME editor.unknown_component_inspector COMMAND NexoraUnknownInspectorTests)

add_executable(NexoraComponentMultiEditTests ComponentMultiEditTests.cpp)
target_include_directories(NexoraComponentMultiEditTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraComponentMultiEditTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraComponentMultiEditTests)
add_test(NAME editor.component_multi_edit COMMAND NexoraComponentMultiEditTests)

add_executable(NexoraTransformInputTests TransformInputTests.cpp)
target_include_directories(NexoraTransformInputTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraTransformInputTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraTransformInputTests)
add_test(NAME editor.transform_input COMMAND NexoraTransformInputTests)

add_executable(NexoraComponentDraftTests ComponentDraftTests.cpp)
target_include_directories(NexoraComponentDraftTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraComponentDraftTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraComponentDraftTests)
add_test(NAME editor.component_draft_lifecycle COMMAND NexoraComponentDraftTests)

add_executable(NexoraSceneAccessTests SceneAccessTests.cpp)
target_include_directories(NexoraSceneAccessTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraSceneAccessTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSceneAccessTests)
add_test(NAME editor.scene_authoring_access COMMAND NexoraSceneAccessTests)

add_executable(NexoraGameCameraTests GameCameraTests.cpp)
target_include_directories(NexoraGameCameraTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraGameCameraTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGameCameraTests)
add_test(NAME editor.game_camera_selection COMMAND NexoraGameCameraTests)

add_executable(NexoraCameraAlignmentTests CameraAlignmentTests.cpp)
target_include_directories(NexoraCameraAlignmentTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraCameraAlignmentTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraCameraAlignmentTests)
add_test(NAME editor.camera_scene_view_alignment COMMAND NexoraCameraAlignmentTests)

add_executable(NexoraMeshCreationTests MeshCreationTests.cpp)
target_include_directories(NexoraMeshCreationTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraMeshCreationTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraMeshCreationTests)
add_test(NAME editor.mesh_scene_instantiation COMMAND NexoraMeshCreationTests)

add_executable(NexoraMeshDropTests MeshDropTests.cpp)
target_include_directories(NexoraMeshDropTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraMeshDropTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraMeshDropTests)
add_test(NAME editor.mesh_scene_drop COMMAND NexoraMeshDropTests)

add_executable(NexoraSelectionDeleteTests SelectionDeleteTests.cpp)
target_include_directories(NexoraSelectionDeleteTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraSelectionDeleteTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraSelectionDeleteTests)
add_test(NAME editor.selection_delete_transaction COMMAND NexoraSelectionDeleteTests)

add_executable(NexoraClipboardForestTests ClipboardForestTests.cpp)
target_include_directories(NexoraClipboardForestTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraClipboardForestTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraClipboardForestTests)
add_test(NAME editor.clipboard_initialized_forest COMMAND NexoraClipboardForestTests)

add_executable(NexoraCutClipboardTests CutClipboardTests.cpp)
target_include_directories(NexoraCutClipboardTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraCutClipboardTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraCutClipboardTests)
add_test(NAME editor.cut_clipboard_lifecycle COMMAND NexoraCutClipboardTests)

add_executable(NexoraInspectorMeshDropTests InspectorMeshDropTests.cpp)
target_include_directories(NexoraInspectorMeshDropTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraInspectorMeshDropTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraInspectorMeshDropTests)
add_test(NAME editor.inspector_mesh_drop COMMAND NexoraInspectorMeshDropTests)

add_executable(NexoraHierarchySelectAllTests HierarchySelectAllTests.cpp)
target_include_directories(NexoraHierarchySelectAllTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraHierarchySelectAllTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraHierarchySelectAllTests)
add_test(NAME editor.hierarchy_select_all COMMAND NexoraHierarchySelectAllTests)

add_executable(NexoraKeyboardRenameTests KeyboardRenameTests.cpp)
target_include_directories(NexoraKeyboardRenameTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraKeyboardRenameTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraKeyboardRenameTests)
add_test(NAME editor.keyboard_rename_lifecycle COMMAND NexoraKeyboardRenameTests)

add_executable(NexoraSceneFileInputTests SceneFileTests.cpp)
target_include_directories(NexoraSceneFileInputTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src" "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraSceneFileInputTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraSceneFileInputTests)
add_test(NAME editor.scene_file_input COMMAND NexoraSceneFileInputTests)

add_executable(NexoraModifierChordTests ModifierChordTests.cpp)
target_include_directories(NexoraModifierChordTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraModifierChordTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraModifierChordTests)
add_test(NAME editor.modifier_chord_frames COMMAND NexoraModifierChordTests)

if(NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_VULKAN_BACKEND)))
  add_executable(NexoraEditorNativeSurfaceTests NativeSurfaceTests.cpp)
  target_include_directories(NexoraEditorNativeSurfaceTests
    PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraEditorNativeSurfaceTests PRIVATE Nexora::EditorImGui)
  nexora_apply_defaults(NexoraEditorNativeSurfaceTests)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_XVFB_EXECUTABLE)
    add_test(NAME editor.native_surface_lifetime COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeSurfaceAcceptance.py"
      --native-test "$<TARGET_FILE:NexoraEditorNativeSurfaceTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}")
    set_tests_properties(editor.native_surface_lifetime PROPERTIES TIMEOUT 45)
  elseif(WIN32 OR APPLE)
    add_test(NAME editor.native_surface_lifetime COMMAND NexoraEditorNativeSurfaceTests)
    set_tests_properties(editor.native_surface_lifetime PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)
  endif()
endif()

add_executable(NexoraContentShortcutTests ContentShortcutTests.cpp)
target_include_directories(NexoraContentShortcutTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraContentShortcutTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraContentShortcutTests)
add_test(NAME editor.content_keyboard_shortcuts COMMAND NexoraContentShortcutTests)

add_executable(NexoraGameInputBindingsTests GameInputBindingsTests.cpp)
target_include_directories(NexoraGameInputBindingsTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraGameInputBindingsTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGameInputBindingsTests)
add_test(NAME editor.game_input_bindings COMMAND NexoraGameInputBindingsTests)

add_executable(NexoraHierarchyNavigationTests HierarchyNavigationTests.cpp)
target_include_directories(NexoraHierarchyNavigationTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraHierarchyNavigationTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraHierarchyNavigationTests)
add_test(NAME editor.hierarchy_keyboard_navigation COMMAND NexoraHierarchyNavigationTests)
add_test(NAME editor.hierarchy_hidden_requests COMMAND NexoraHierarchyNavigationTests --hidden)

add_executable(NexoraMaterialInspectorTests MaterialInspectorTests.cpp)
target_include_directories(NexoraMaterialInspectorTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraMaterialInspectorTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraMaterialInspectorTests)
add_test(NAME editor.material_inspector COMMAND NexoraMaterialInspectorTests)

add_executable(NexoraGpuProfileDisplayTests GpuProfileDisplayTests.cpp)
target_include_directories(NexoraGpuProfileDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraGpuProfileDisplayTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraGpuProfileDisplayTests)
add_test(NAME editor.gpu_profile_display COMMAND NexoraGpuProfileDisplayTests)
add_executable(NexoraGpuCaptureDisplayTests GpuCaptureDisplayTests.cpp)
target_link_libraries(NexoraGpuCaptureDisplayTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraGpuCaptureDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraGpuCaptureDisplayTests)
add_test(NAME editor.gpu_capture_display COMMAND NexoraGpuCaptureDisplayTests)
add_executable(NexoraStaticProjectExportUiTests StaticProjectExportTests.cpp)
target_link_libraries(NexoraStaticProjectExportUiTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraStaticProjectExportUiTests PRIVATE ../../Engine/EditorImGui/src)
nexora_apply_defaults(NexoraStaticProjectExportUiTests)
add_test(NAME editor.static_project_export_ui COMMAND NexoraStaticProjectExportUiTests)
set_tests_properties(editor.static_project_export_ui PROPERTIES TIMEOUT 60)
add_executable(NexoraPrefabPlacementSourceUiTests PrefabPlacementSourceTests.cpp)
target_link_libraries(NexoraPrefabPlacementSourceUiTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraPrefabPlacementSourceUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraPrefabPlacementSourceUiTests)
add_test(NAME editor.prefab_placement_source_ui COMMAND NexoraPrefabPlacementSourceUiTests)

add_executable(NexoraPrefabPlacementRebaseUiTests PrefabPlacementRebaseTests.cpp)
target_link_libraries(NexoraPrefabPlacementRebaseUiTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraPrefabPlacementRebaseUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraPrefabPlacementRebaseUiTests)
add_test(NAME editor.prefab_placement_rebase_ui COMMAND NexoraPrefabPlacementRebaseUiTests)
set_tests_properties(editor.prefab_placement_rebase_ui PROPERTIES TIMEOUT 60)
add_executable(NexoraPrefabPlacementOverrideUiTests PrefabPlacementOverrideTests.cpp)
target_link_libraries(NexoraPrefabPlacementOverrideUiTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraPrefabPlacementOverrideUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraPrefabPlacementOverrideUiTests)
add_test(NAME editor.prefab_placement_override_ui COMMAND NexoraPrefabPlacementOverrideUiTests)
foreach(nexora_source_ui_scale RANGE 1 2)
  add_test(NAME editor.prefab_instance_source_apply_ui_${nexora_source_ui_scale}x
    COMMAND NexoraPrefabPlacementOverrideUiTests --apply-source "${nexora_source_ui_scale}")
  set_tests_properties(editor.prefab_instance_source_apply_ui_${nexora_source_ui_scale}x PROPERTIES TIMEOUT 120)
endforeach()
set_tests_properties(editor.prefab_placement_source_ui PROPERTIES TIMEOUT 60)
if(NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
  add_test(NAME editor.linux_prefab_placement_source_rebase
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabPlacementRebase.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPrefabPlacementRebaseUiTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_prefab_placement_source_rebase PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_prefab_placement_source
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabPlacementSource.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPrefabPlacementSourceUiTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_prefab_placement_source PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_prefab_placement_overrides
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabPlacementOverrides.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPrefabPlacementOverrideUiTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_prefab_placement_overrides PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_prefab_placement_selected_revert
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabPlacementOverrides.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPrefabPlacementOverrideUiTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}" --selected)
  set_tests_properties(editor.linux_prefab_placement_selected_revert PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
  add_test(NAME editor.linux_prefab_instance_source_apply
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPrefabInstanceSourceApply.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraPrefabPlacementOverrideUiTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_prefab_instance_source_apply PROPERTIES TIMEOUT 120 LABELS "vulkan;virtual-display")
endif()
add_executable(NexoraReflectedArrayUiTests ReflectedArrayUiTests.cpp)
target_include_directories(NexoraReflectedArrayUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraReflectedArrayUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraReflectedArrayUiTests)
add_test(NAME editor.reflected_array_ui COMMAND NexoraReflectedArrayUiTests)
set_tests_properties(editor.reflected_array_ui PROPERTIES TIMEOUT 120)

add_executable(NexoraReflectedInspectorUiTests ReflectedInspectorTests.cpp)
target_include_directories(NexoraReflectedInspectorUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraReflectedInspectorUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraReflectedInspectorUiTests)
add_test(NAME editor.reflected_inspector_ui COMMAND NexoraReflectedInspectorUiTests)
if(NEXORA_ENABLE_2D)
  if(NEXORA_ENABLE_ASSET_PIPELINE)
    add_executable(NexoraPackagedSpritePlayTests PackagedSpritePlayTests.cpp)
    target_include_directories(NexoraPackagedSpritePlayTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
    target_link_libraries(NexoraPackagedSpritePlayTests PRIVATE Nexora::EditorImGui)
    nexora_apply_defaults(NexoraPackagedSpritePlayTests)
    add_test(NAME editor.packaged_sprite_play COMMAND NexoraPackagedSpritePlayTests)
    if(NEXORA_ZIG_EXECUTABLE)
      include("${PROJECT_SOURCE_DIR}/CMake/Modules/NexoraGameProject.cmake")
      nexora_add_game_module(NexoraPackagedSpriteScriptFixture
        PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/PackagedSpriteScript/project.json"
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/packaged-sprite-script"
        ZIG "${NEXORA_ZIG_EXECUTABLE}")
      add_dependencies(NexoraPackagedSpritePlayTests NexoraPackagedSpriteScriptFixture)
    endif()
  endif()
  add_executable(NexoraSpriteSourceInspectorTests SpriteSourceInspectorTests.cpp)
  add_executable(NexoraTwoDAssetEditingUiTests TwoDAssetEditingUiTests.cpp)
  target_include_directories(NexoraTwoDAssetEditingUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraTwoDAssetEditingUiTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
  nexora_apply_defaults(NexoraTwoDAssetEditingUiTests)
  add_test(NAME editor.twod_asset_editing_ui COMMAND NexoraTwoDAssetEditingUiTests)
  add_executable(NexoraSpriteSourceCreationUiTests SpriteSourceCreationUiTests.cpp)
  target_include_directories(NexoraSpriteSourceCreationUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraSpriteSourceCreationUiTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
  nexora_apply_defaults(NexoraSpriteSourceCreationUiTests)
  add_test(NAME editor.sprite_source_creation_ui COMMAND NexoraSpriteSourceCreationUiTests)
  set_tests_properties(editor.sprite_source_creation_ui PROPERTIES TIMEOUT 90)
  add_executable(NexoraBuildAnimationPickerTests BuildAnimationPickerTests.cpp)
  target_include_directories(NexoraBuildAnimationPickerTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraBuildAnimationPickerTests PRIVATE Nexora::EditorImGui)
  nexora_apply_defaults(NexoraBuildAnimationPickerTests)
  add_test(NAME editor.build_animation_picker COMMAND NexoraBuildAnimationPickerTests)
  set_tests_properties(editor.build_animation_picker PROPERTIES TIMEOUT 90)
  target_include_directories(NexoraSpriteSourceInspectorTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraSpriteSourceInspectorTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
  nexora_apply_defaults(NexoraSpriteSourceInspectorTests)
  add_test(NAME editor.sprite_source_inspector COMMAND NexoraSpriteSourceInspectorTests)
  set_tests_properties(editor.sprite_source_inspector PROPERTIES TIMEOUT 90)
  add_test(NAME editor.sprite_source_feedback_ui COMMAND NexoraSpriteSourceInspectorTests --feedback-layout)
  set_tests_properties(editor.sprite_source_feedback_ui PROPERTIES TIMEOUT 90)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE
      AND NEXORA_ENABLE_VULKAN_BACKEND AND NEXORA_ENABLE_SLANG)
    add_test(NAME editor.linux_twod_asset_controls
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
        --name twod-asset-controls
        --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-atlas-clip/controls-process-scope"
        -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxTwoDAssetControls.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraTwoDAssetEditingUiTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-atlas-clip/controls")
    set_tests_properties(editor.linux_twod_asset_controls PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
      LABELS "editor;twod;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    if(TARGET NexoraProjectPlayer AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE)
      add_test(NAME editor.linux_twod_asset_editing
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxTwoDAssetEditing.py"
          --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraTwoDAssetEditingUiTests>"
          --player "$<TARGET_FILE:NexoraProjectPlayer>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
      set_tests_properties(editor.linux_twod_asset_editing PROPERTIES TIMEOUT 240
        LABELS "editor;twod;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
      add_test(NAME editor.linux_sprite_source_workflow
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxTwoDAssetEditing.py" --workflow
          --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraTwoDAssetEditingUiTests>"
          --player "$<TARGET_FILE:NexoraProjectPlayer>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
      set_tests_properties(editor.linux_sprite_source_workflow PROPERTIES TIMEOUT 480 RUN_SERIAL TRUE
        LABELS "editor;twod;source;workflow;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    endif()
    add_test(NAME editor.linux_sprite_source_inspector
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSpriteSourceInspector.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraSpriteSourceInspectorTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_sprite_source_inspector PROPERTIES TIMEOUT 120
      LABELS "editor;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME editor.linux_sprite_source_creation
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSpriteSourceCreation.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraSpriteSourceCreationUiTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_sprite_source_creation PROPERTIES TIMEOUT 150
      LABELS "editor;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    add_test(NAME editor.linux_sprite_source_editing
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSpriteSourceEditing.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraSpriteSourceCreationUiTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
    set_tests_properties(editor.linux_sprite_source_editing PROPERTIES TIMEOUT 150
      LABELS "editor;vulkan;virtual-display" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
  endif()
endif()
add_executable(NexoraPrefabIsolationUiTests PrefabIsolationTests.cpp)
target_include_directories(NexoraPrefabIsolationUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraPrefabIsolationUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraPrefabIsolationUiTests)
add_test(NAME editor.prefab_isolation_ui COMMAND NexoraPrefabIsolationUiTests)
set_tests_properties(editor.prefab_isolation_ui PROPERTIES TIMEOUT 60)

add_executable(NexoraChromeTraceDisplayTests ChromeTraceDisplayTests.cpp)
target_link_libraries(NexoraChromeTraceDisplayTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraChromeTraceDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraChromeTraceDisplayTests)
add_test(NAME editor.chrome_trace_display COMMAND NexoraChromeTraceDisplayTests)

add_executable(NexoraMeshMemoryCaptureDisplayTests MeshMemoryCaptureDisplayTests.cpp)
target_link_libraries(NexoraMeshMemoryCaptureDisplayTests PRIVATE Nexora::EditorImGui)
target_include_directories(NexoraMeshMemoryCaptureDisplayTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
nexora_apply_defaults(NexoraMeshMemoryCaptureDisplayTests)
add_test(NAME editor.mesh_memory_capture_display COMMAND NexoraMeshMemoryCaptureDisplayTests)

if(NEXORA_ENABLE_2D)
  add_executable(NexoraPlayTwoDServicesTests PlayTwoDServicesTests.cpp)
  target_include_directories(NexoraPlayTwoDServicesTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraPlayTwoDServicesTests PRIVATE Nexora::EditorImGui Nexora::TwoD)
  nexora_apply_defaults(NexoraPlayTwoDServicesTests)
  add_test(NAME editor.play_twod_services COMMAND NexoraPlayTwoDServicesTests)
  add_executable(NexoraEditorSpriteSourcePlayTests EditorSpriteSourcePlayTests.cpp)
  target_include_directories(NexoraEditorSpriteSourcePlayTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraEditorSpriteSourcePlayTests PRIVATE Nexora::EditorImGui Nexora::TwoD)
  nexora_apply_defaults(NexoraEditorSpriteSourcePlayTests)
  add_test(NAME editor.sprite_source_play COMMAND NexoraEditorSpriteSourcePlayTests)
endif()

if(TARGET NexoraPlayTwoDServicesTests AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
   NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
  find_package(X11 REQUIRED)
  add_executable(NexoraPlayTwoDServicesNativeTests PlayTwoDServicesTests.cpp)
  target_compile_definitions(NexoraPlayTwoDServicesNativeTests PRIVATE NEXORA_PLAY_2D_NATIVE=1)
  target_include_directories(NexoraPlayTwoDServicesNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraPlayTwoDServicesNativeTests PRIVATE Nexora::EditorImGui Nexora::TwoD X11::X11)
  nexora_apply_defaults(NexoraPlayTwoDServicesNativeTests)
  add_test(NAME editor.play_twod_native COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
    --native-test "$<TARGET_FILE:NexoraPlayTwoDServicesNativeTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-play-2d")
  set_tests_properties(editor.play_twod_native PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77
    LABELS "twod;editor;vulkan;virtual-display")
  add_executable(NexoraEditorSpriteSourceNativeTests EditorSpriteSourcePlayTests.cpp)
  target_compile_definitions(NexoraEditorSpriteSourceNativeTests PRIVATE NEXORA_EDITOR_SOURCE_NATIVE=1)
  target_include_directories(NexoraEditorSpriteSourceNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraEditorSpriteSourceNativeTests PRIVATE Nexora::EditorImGui Nexora::TwoD X11::X11)
  nexora_apply_defaults(NexoraEditorSpriteSourceNativeTests)
  add_test(NAME editor.sprite_source_native COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
    --native-test "$<TARGET_FILE:NexoraEditorSpriteSourceNativeTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-sprite-sources")
  set_tests_properties(editor.sprite_source_native PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77
    LABELS "twod;editor;source;vulkan;virtual-display")
  add_executable(NexoraEditorSpriteMaskNativeTests SpriteMaskNativeTests.cpp)
  target_include_directories(NexoraEditorSpriteMaskNativeTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraEditorSpriteMaskNativeTests PRIVATE
    Nexora::EditorImGui NexoraDearImGui X11::X11)
  nexora_apply_defaults(NexoraEditorSpriteMaskNativeTests)
  add_test(NAME editor.sprite_mask_native COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
    --native-test "$<TARGET_FILE:NexoraEditorSpriteMaskNativeTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-sprite-masks")
  set_tests_properties(editor.sprite_mask_native PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77
    LABELS "twod;editor;vulkan;virtual-display")
endif()

if(NEXORA_ENABLE_2D)
  add_library(NexoraPlayTwoDPreviewFixture MODULE PlayTwoDPreviewFixture.cpp)
  target_link_libraries(NexoraPlayTwoDPreviewFixture PRIVATE Nexora::Foundation)
  nexora_apply_defaults(NexoraPlayTwoDPreviewFixture)
  add_executable(NexoraGameTwoDPreviewTests GameTwoDPreviewTests.cpp)
  target_include_directories(NexoraGameTwoDPreviewTests PRIVATE
    "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraGameTwoDPreviewTests PRIVATE Nexora::EditorImGui Nexora::TwoD)
  add_dependencies(NexoraGameTwoDPreviewTests NexoraPlayTwoDPreviewFixture)
  nexora_apply_defaults(NexoraGameTwoDPreviewTests)
  add_test(NAME editor.game_twod_preview COMMAND NexoraGameTwoDPreviewTests "$<TARGET_FILE:NexoraPlayTwoDPreviewFixture>")
endif()

if(NEXORA_ENABLE_2D AND NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
  add_test(NAME editor.linux_native_game_twod
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxNativeGameTwoD.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameTwoDPreviewTests>"
      --module "$<TARGET_FILE:NexoraPlayTwoDPreviewFixture>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-game-twod")
  set_tests_properties(editor.linux_native_game_twod PROPERTIES
    TIMEOUT 180 RUN_SERIAL TRUE LABELS "editor;twod;vulkan;virtual-display")
  add_test(NAME editor.linux_authored_preview
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxAuthoredPreview.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameTwoDPreviewTests>"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-authored-preview")
  set_tests_properties(editor.linux_authored_preview PROPERTIES
    TIMEOUT 180 RUN_SERIAL TRUE LABELS "editor;twod;source;vulkan;virtual-display")
  if(TARGET NexoraPackagedSpriteScriptFixture AND TARGET NexoraGameSpriteBuildTests)
    add_test(NAME editor.linux_packaged_sprites
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedSprites.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
        --module "${CMAKE_CURRENT_BINARY_DIR}/packaged-sprite-script/lib/${CMAKE_SHARED_LIBRARY_PREFIX}PackagedSpriteFixture${CMAKE_SHARED_LIBRARY_SUFFIX}"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-sprites")
    set_tests_properties(editor.linux_packaged_sprites PROPERTIES
      TIMEOUT 180 RUN_SERIAL TRUE LABELS "editor;twod;source;vulkan;virtual-display")
    if(TARGET NexoraProjectPlayer AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE
       AND NEXORA_EDITOR_GAME_NINJA_EXECUTABLE)
      add_test(NAME editor.linux_packaged_source_services
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
          --name source-services --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-source-process-scope"
          -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedSourceServices.py"
          --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-source-services")
      set_tests_properties(editor.linux_packaged_source_services PROPERTIES
        TIMEOUT 240 RUN_SERIAL TRUE LABELS "editor;twod;source;vulkan;virtual-display")
      add_test(NAME editor.linux_packaged_source_reload
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
          --name source-reload --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-source-process-scope"
          -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedSourceServices.py"
          --reload --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-source-reload")
      set_tests_properties(editor.linux_packaged_source_reload PROPERTIES
        TIMEOUT 2400 RUN_SERIAL TRUE LABELS "editor;twod;source;reload;vulkan;virtual-display")
      add_test(NAME editor.linux_packaged_source_reimport
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
          --name source-reimport --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-source-process-scope"
          -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedSourceServices.py"
          --reimport --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-source-reimport")
      set_tests_properties(editor.linux_packaged_source_reimport PROPERTIES
        TIMEOUT 600 RUN_SERIAL TRUE LABELS "editor;twod;source;reimport;vulkan;virtual-display")
      add_test(NAME editor.linux_packaged_source_interleaved
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
          --name source-interleaved --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-source-process-scope"
          -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedSourceServices.py"
          --interleaved --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-source-interleaved")
      set_tests_properties(editor.linux_packaged_source_interleaved PROPERTIES
        TIMEOUT 900 RUN_SERIAL TRUE LABELS "editor;twod;source;reload;reimport;vulkan;virtual-display")
      add_test(NAME editor.linux_script_compiler_close
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessScope.py"
          --name compiler-close --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-compiler-close-process-scope"
          -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxScriptCompilerClose.py"
          --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
          --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
          --zig "${NEXORA_ZIG_EXECUTABLE}"
          --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-native-compiler-close")
      set_tests_properties(editor.linux_script_compiler_close PROPERTIES
        TIMEOUT 240 RUN_SERIAL TRUE LABELS "editor;twod;source;shutdown;vulkan;virtual-display")
    endif()
  endif()
endif()

add_executable(NexoraContentDependencyTests ContentDependencyTests.cpp)
target_include_directories(NexoraContentDependencyTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraContentDependencyTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraContentDependencyTests)
add_test(NAME editor.content_dependency_reveal COMMAND NexoraContentDependencyTests)

add_executable(NexoraAuthoringReopenTests AuthoringReopenTests.cpp)
target_include_directories(NexoraAuthoringReopenTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraAuthoringReopenTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraAuthoringReopenTests)
if(MINGW)
  target_link_options(NexoraAuthoringReopenTests PRIVATE -municode)
endif()
foreach(nexora_authoring_scale RANGE 1 2)
  add_test(NAME editor.authoring_reopen_ui_${nexora_authoring_scale}x
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/AuthoringReopen.py"
      "$<TARGET_FILE:NexoraAuthoringReopenTests>" "${nexora_authoring_scale}")
  set_tests_properties(editor.authoring_reopen_ui_${nexora_authoring_scale}x PROPERTIES TIMEOUT 150)
  add_test(NAME editor.authoring_mixed_replay_1000_${nexora_authoring_scale}x
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/AuthoringReplay.py"
      "$<TARGET_FILE:NexoraAuthoringReopenTests>" "${nexora_authoring_scale}")
  set_tests_properties(editor.authoring_mixed_replay_1000_${nexora_authoring_scale}x PROPERTIES
    TIMEOUT 300 RUN_SERIAL TRUE)
endforeach()

add_executable(NexoraProjectBuildSettingsUiTests ProjectBuildSettingsTests.cpp)
target_include_directories(NexoraProjectBuildSettingsUiTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraProjectBuildSettingsUiTests PRIVATE Nexora::EditorImGui)
nexora_apply_defaults(NexoraProjectBuildSettingsUiTests)
add_test(NAME editor.project_build_settings_ui COMMAND NexoraProjectBuildSettingsUiTests)
set_tests_properties(editor.project_build_settings_ui PROPERTIES TIMEOUT 120)

add_executable(NexoraFontGlyphTests FontGlyphTests.cpp)
target_include_directories(NexoraFontGlyphTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraFontGlyphTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraFontGlyphTests)
add_test(NAME editor.font_glyphs COMMAND NexoraFontGlyphTests "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures")
set_tests_properties(editor.font_glyphs PROPERTIES TIMEOUT 60)

if(NEXORA_ENABLE_ASSET_PIPELINE AND TARGET NexoraGameScenevisualFixture AND
   NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
  add_dependencies(NexoraEditor NexoraGameScenevisualFixture)
  add_test(NAME editor.linux_packaged_play
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxPackagedPlay.py"
      --editor "$<TARGET_FILE:NexoraEditor>"
      --module "${PROJECT_BINARY_DIR}/Tests/Runtime/game-scene-visual/lib/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneVisualFixture${CMAKE_SHARED_LIBRARY_SUFFIX}"
      --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
      --script-source "${PROJECT_SOURCE_DIR}/Tests/Runtime/GameSceneScript/game.zig"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-packaged-play")
  set_tests_properties(editor.linux_packaged_play PROPERTIES
    TIMEOUT 300 RUN_SERIAL TRUE LABELS "editor;vulkan;virtual-display")
endif()

add_executable(NexoraIconButtonTests IconButtonTests.cpp)
target_include_directories(NexoraIconButtonTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraIconButtonTests PRIVATE NexoraDearImGui)
nexora_apply_defaults(NexoraIconButtonTests)
add_executable(NexoraTransformLayoutTests TransformLayoutTests.cpp)
target_include_directories(NexoraTransformLayoutTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraTransformLayoutTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraTransformLayoutTests)
foreach(nexora_icon_scale RANGE 1 2)
  add_test(NAME editor.icon_buttons_${nexora_icon_scale}x
    COMMAND NexoraIconButtonTests ${nexora_icon_scale})
  add_test(NAME editor.transform_layout_${nexora_icon_scale}x
    COMMAND NexoraTransformLayoutTests ${nexora_icon_scale})
endforeach()

add_executable(NexoraEditorThemeTests ThemeTests.cpp)
target_include_directories(NexoraEditorThemeTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraEditorThemeTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraEditorThemeTests)
foreach(nexora_theme_scale RANGE 1 2)
  add_test(NAME editor.appearance_${nexora_theme_scale}x COMMAND NexoraEditorThemeTests ${nexora_theme_scale})
endforeach()
if(NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
  add_test(NAME editor.linux_appearance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxAppearance.py"
      --editor "$<TARGET_FILE:NexoraEditor>" --xvfb "${NEXORA_XVFB_EXECUTABLE}"
      --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}")
  set_tests_properties(editor.linux_appearance PROPERTIES TIMEOUT 90 LABELS "vulkan;virtual-display")
endif()

if(NEXORA_ENABLE_2D AND NEXORA_ENABLE_ASSET_PIPELINE)
  add_executable(NexoraSceneSpritePreviewTests SceneSpritePreviewTests.cpp)
  target_include_directories(NexoraSceneSpritePreviewTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraSceneSpritePreviewTests PRIVATE Nexora::EditorImGui Nexora::TwoD)
  nexora_apply_defaults(NexoraSceneSpritePreviewTests)
  add_test(NAME editor.scene_sprite_preview COMMAND NexoraSceneSpritePreviewTests)
  if(NEXORA_XVFB_EXECUTABLE AND NEXORA_XDOTOOL_EXECUTABLE)
    add_test(NAME editor.linux_scene_sprites
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxSceneSprites.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --fixture "$<TARGET_FILE:NexoraSceneSpritePreviewTests>"
        --xvfb "${NEXORA_XVFB_EXECUTABLE}" --xdotool "${NEXORA_XDOTOOL_EXECUTABLE}"
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-scene-sprites")
    set_tests_properties(editor.linux_scene_sprites PROPERTIES
      TIMEOUT 180 RUN_SERIAL TRUE LABELS "editor;twod;source;vulkan;virtual-display")
  endif()
endif()

add_executable(NexoraHierarchyContextTests HierarchyContextTests.cpp)
target_include_directories(NexoraHierarchyContextTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
target_link_libraries(NexoraHierarchyContextTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
nexora_apply_defaults(NexoraHierarchyContextTests)
add_test(NAME editor.hierarchy_context_actions COMMAND NexoraHierarchyContextTests)
