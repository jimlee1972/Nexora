add_test(NAME editor.brand_assets
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Brand/VerifyBrand.py")
add_executable(NexoraProjectBuildSettingsTests ProjectBuildSettingsTests.cpp)
add_executable(NexoraGameBuildProgressTests GameBuildProgressTests.cpp)
target_link_libraries(NexoraGameBuildProgressTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGameBuildProgressTests)
add_test(NAME editor.game_build_progress COMMAND NexoraGameBuildProgressTests)
add_executable(NexoraGameScriptCompilerTests GameScriptCompilerTests.cpp)
target_include_directories(NexoraGameScriptCompilerTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraGameScriptCompilerTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGameScriptCompilerTests)
add_test(NAME editor.game_script_compiler COMMAND NexoraGameScriptCompilerTests)
set_tests_properties(editor.game_script_compiler PROPERTIES TIMEOUT 30)
add_executable(NexoraPlayApiProxyTests PlayApiProxyTests.cpp)
target_include_directories(NexoraPlayApiProxyTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraPlayApiProxyTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraPlayApiProxyTests)
add_test(NAME editor.play_api_proxy COMMAND NexoraPlayApiProxyTests)
set_tests_properties(editor.play_api_proxy PROPERTIES TIMEOUT 30)
add_test(NAME editor.windows_package_admission
  COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${PROJECT_SOURCE_DIR}/Tools/Editor/tests" -p test_windows_package.py)
add_test(NAME editor.windows_build_evidence
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowsBuildEvidenceTests.py")
set_tests_properties(editor.windows_build_evidence PROPERTIES TIMEOUT 30)
if(WIN32 AND NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
  add_executable(NexoraWindowsStartupSplashTests WindowsStartupSplashTests.cpp
    "${PROJECT_SOURCE_DIR}/Apps/Editor/StartupSplash.cpp"
    "${PROJECT_BINARY_DIR}/Apps/Editor/BrandResources.rc")
  target_include_directories(NexoraWindowsStartupSplashTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_compile_definitions(NexoraWindowsStartupSplashTests PRIVATE NEXORA_EDITOR_GRAPHICAL_SHELL=1 NOMINMAX)
  target_link_libraries(NexoraWindowsStartupSplashTests PRIVATE gdiplus gdi32 user32 ole32 dwmapi)
  nexora_apply_defaults(NexoraWindowsStartupSplashTests)
  add_test(NAME editor.windows_startup_splash COMMAND NexoraWindowsStartupSplashTests)
  set_tests_properties(editor.windows_startup_splash PROPERTIES TIMEOUT 30)
  add_test(NAME editor.windows_startup_integration
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowsStartupIntegration.py"
      "$<TARGET_FILE:NexoraEditor>" "${CMAKE_CURRENT_BINARY_DIR}/startup-integration")
  set_tests_properties(editor.windows_startup_integration PROPERTIES TIMEOUT 150)

  if(TARGET NexoraProjectPlayer AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE AND NEXORA_ZIG_EXECUTABLE)
    add_test(NAME editor.windows_build_workflow
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowsBuildWorkflow.py"
        --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
        --script-source "${PROJECT_SOURCE_DIR}/Tests/Runtime/GameSceneScript/game.zig"
        --evidence-dir "${CMAKE_CURRENT_BINARY_DIR}/windows-build-workflow")
    set_tests_properties(editor.windows_build_workflow PROPERTIES TIMEOUT 360 RUN_SERIAL TRUE)
  endif()

  add_test(NAME editor.windows_gui_entry
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/WindowsGuiEntry.py"
      "$<TARGET_FILE:NexoraEditor>")
endif()
if(NEXORA_ENABLE_ASSET_PIPELINE)
  # The native-argv adapter is Windows/Linux; macOS retains its host-linker workaround.
  if(NEXORA_EDITOR_GAME_NINJA_EXECUTABLE AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    add_test(NAME editor.game_build_sdk_commands
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GameSDKCommandTests.py"
        --cmake "${CMAKE_COMMAND}" --ninja "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}"
        --module "${PROJECT_SOURCE_DIR}/CMake/Modules/NexoraGameProject.cmake")
    set_tests_properties(editor.game_build_sdk_commands PROPERTIES TIMEOUT 60)
  endif()
  add_executable(NexoraGameBuildSDKTests GameBuildSDKTests.cpp)
  target_include_directories(NexoraGameBuildSDKTests PRIVATE "${PROJECT_BINARY_DIR}/Engine/Editor/generated")
  nexora_apply_defaults(NexoraGameBuildSDKTests)
  add_test(NAME editor.game_build_sdk_bytes
    COMMAND NexoraGameBuildSDKTests "${PROJECT_SOURCE_DIR}")
  add_executable(NexoraGameBuildCaptureTests GameBuildCaptureTests.cpp)
  target_link_libraries(NexoraGameBuildCaptureTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraGameBuildCaptureTests)
  add_test(NAME editor.game_build_capture COMMAND NexoraGameBuildCaptureTests)
  if(NEXORA_ENABLE_2D)
    add_executable(NexoraGameSpriteBuildTests GameSpriteBuildTests.cpp)
    target_link_libraries(NexoraGameSpriteBuildTests PRIVATE Nexora::Editor)
    nexora_apply_defaults(NexoraGameSpriteBuildTests)
    add_test(NAME editor.game_sprite_build COMMAND NexoraGameSpriteBuildTests)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET NexoraProjectPlayer AND TARGET NexoraEditor
       AND NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE
       AND NEXORA_ENABLE_VULKAN_BACKEND AND NEXORA_ENABLE_SLANG
       AND NEXORA_ZIG_EXECUTABLE AND NEXORA_EDITOR_GAME_NINJA_EXECUTABLE)
      find_program(NEXORA_SPRITE_BUILD_XVFB Xvfb)
      find_program(NEXORA_SPRITE_BUILD_XDOTOOL xdotool)
      if(NEXORA_SPRITE_BUILD_XVFB AND NEXORA_SPRITE_BUILD_XDOTOOL)
        add_test(NAME editor.linux_game_sprite_build
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tests/EditorImGui/NativeProcessScope.py"
            --name cli-game-sprite-build --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-cli-game-process-scope"
            -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxGameSpriteBuild.py"
            --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
            --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
            --xvfb "${NEXORA_SPRITE_BUILD_XVFB}" --xdotool "${NEXORA_SPRITE_BUILD_XDOTOOL}"
            --cmake "${CMAKE_COMMAND}" --ninja "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}"
            --zig "${NEXORA_ZIG_EXECUTABLE}")
        set_tests_properties(editor.linux_game_sprite_build PROPERTIES TIMEOUT 150
          WORKING_DIRECTORY "${PROJECT_BINARY_DIR}" RUN_SERIAL TRUE)
        add_test(NAME editor.linux_game_animation_build
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tests/EditorImGui/NativeProcessScope.py"
            --name cli-game-animation-build --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-cli-game-process-scope"
            -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxGameSpriteBuild.py"
            --animation-roots
            --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
            --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
            --xvfb "${NEXORA_SPRITE_BUILD_XVFB}" --xdotool "${NEXORA_SPRITE_BUILD_XDOTOOL}"
            --cmake "${CMAKE_COMMAND}" --ninja "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}"
            --zig "${NEXORA_ZIG_EXECUTABLE}")
        set_tests_properties(editor.linux_game_animation_build PROPERTIES TIMEOUT 150
          WORKING_DIRECTORY "${PROJECT_BINARY_DIR}" RUN_SERIAL TRUE)
        add_test(NAME editor.linux_game_source_services
          COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tests/EditorImGui/NativeProcessScope.py"
            --name cli-game-source-services --receipt-dir "${CMAKE_BINARY_DIR}/artifacts/editor-cli-game-process-scope"
            -- "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxGameSourceServices.py"
            --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
            --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
            --xvfb "${NEXORA_SPRITE_BUILD_XVFB}" --xdotool "${NEXORA_SPRITE_BUILD_XDOTOOL}"
            --cmake "${CMAKE_COMMAND}" --ninja "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}"
            --zig "${NEXORA_ZIG_EXECUTABLE}")
        set_tests_properties(editor.linux_game_source_services PROPERTIES TIMEOUT 240
          WORKING_DIRECTORY "${PROJECT_BINARY_DIR}" RUN_SERIAL TRUE)
        add_test(NAME editor.linux_build_animation_picker
          COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/LinuxBuildAnimationPicker.py"
            --editor "$<TARGET_FILE:NexoraEditor>" --player "$<TARGET_FILE:NexoraProjectPlayer>"
            --fixture "$<TARGET_FILE:NexoraGameSpriteBuildTests>"
            --xvfb "${NEXORA_SPRITE_BUILD_XVFB}" --xdotool "${NEXORA_SPRITE_BUILD_XDOTOOL}"
            --cmake "${CMAKE_COMMAND}" --ninja "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}"
            --zig "${NEXORA_ZIG_EXECUTABLE}")
        set_tests_properties(editor.linux_build_animation_picker PROPERTIES TIMEOUT 240
          WORKING_DIRECTORY "${PROJECT_BINARY_DIR}" RUN_SERIAL TRUE)
      endif()
    endif()
  endif()
  if(TARGET NexoraProjectPlayer AND TARGET NexoraEditor AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE AND NEXORA_ZIG_EXECUTABLE)
    add_executable(NexoraGameBuildTests GameBuildTests.cpp)
    target_link_libraries(NexoraGameBuildTests PRIVATE Nexora::Editor)
    target_include_directories(NexoraGameBuildTests PRIVATE
      "${PROJECT_SOURCE_DIR}/Apps/Editor" "${PROJECT_BINARY_DIR}/Apps/Editor/generated/$<CONFIG>")
    nexora_apply_defaults(NexoraGameBuildTests)
    add_dependencies(NexoraGameBuildTests NexoraProjectPlayer NexoraEditor)
    get_target_property(game_runtime_files NexoraProjectPlayer NEXORA_GAME_RUNTIME_FILES)
    add_test(NAME editor.game_build
      COMMAND NexoraGameBuildTests "$<TARGET_FILE:NexoraProjectPlayer>"
        "${PROJECT_SOURCE_DIR}/Tests/Runtime/GameSceneScript/game.zig"
        "${CMAKE_COMMAND}" "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}" "${NEXORA_ZIG_EXECUTABLE}"
        "$<TARGET_FILE:NexoraEditor>" ${game_runtime_files})
    set_tests_properties(editor.game_build PROPERTIES TIMEOUT 600)
    add_executable(NexoraGameScriptBuildTests GameScriptBuildTests.cpp)
    target_link_libraries(NexoraGameScriptBuildTests PRIVATE Nexora::Editor)
    nexora_apply_defaults(NexoraGameScriptBuildTests)
    add_dependencies(NexoraGameScriptBuildTests NexoraProjectPlayer)
    add_test(NAME editor.game_script_build
      COMMAND NexoraGameScriptBuildTests "$<TARGET_FILE:NexoraProjectPlayer>"
        "${CMAKE_COMMAND}" "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}" "${NEXORA_ZIG_EXECUTABLE}")
    set_tests_properties(editor.game_script_build PROPERTIES TIMEOUT 300)
    add_test(NAME editor.game_script_authored_tests
      COMMAND NexoraGameScriptBuildTests "$<TARGET_FILE:NexoraProjectPlayer>"
        "${CMAKE_COMMAND}" "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}" "${NEXORA_ZIG_EXECUTABLE}"
        --authored-test-rejection)
    set_tests_properties(editor.game_script_authored_tests PROPERTIES TIMEOUT 300)
    add_test(NAME editor.game_script_unicode_temporary
      COMMAND NexoraGameScriptBuildTests "$<TARGET_FILE:NexoraProjectPlayer>"
        "${CMAKE_COMMAND}" "${NEXORA_EDITOR_GAME_NINJA_EXECUTABLE}" "${NEXORA_ZIG_EXECUTABLE}"
        --unicode-temporary-parent)
    set_tests_properties(editor.game_script_unicode_temporary PROPERTIES TIMEOUT 300)
  endif()
  add_executable(NexoraGameProjectExportTests GameProjectExportTests.cpp)
  target_link_libraries(NexoraGameProjectExportTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraGameProjectExportTests)
  add_test(NAME editor.game_project_export COMMAND NexoraGameProjectExportTests)
endif()
target_link_libraries(NexoraProjectBuildSettingsTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraProjectBuildSettingsTests)
add_test(NAME editor.project_build_settings COMMAND NexoraProjectBuildSettingsTests)

add_executable(NexoraContentDiagnosticTests ContentDiagnosticTests.cpp)
target_link_libraries(NexoraContentDiagnosticTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentDiagnosticTests)
add_test(NAME editor.content_diagnostics COMMAND NexoraContentDiagnosticTests)

add_executable(NexoraContentDirectoryTests ContentDirectoryTests.cpp)
target_link_libraries(NexoraContentDirectoryTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentDirectoryTests)
add_test(NAME editor.content_directory_index COMMAND NexoraContentDirectoryTests)
set_tests_properties(editor.content_directory_index PROPERTIES TIMEOUT 240)

add_executable(NexoraSceneGoldenTests SceneGoldenTests.cpp)
target_link_libraries(NexoraSceneGoldenTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneGoldenTests)
add_test(NAME editor.scene_golden_migrations
  COMMAND NexoraSceneGoldenTests "${CMAKE_CURRENT_SOURCE_DIR}/SceneGolden")
set_tests_properties(editor.scene_golden_migrations PROPERTIES TIMEOUT 120)

add_executable(NexoraContentPathSortTests ContentPathSortTests.cpp)
add_executable(NexoraPrefabPlacementSourceTests PrefabPlacementSourceTests.cpp)
target_link_libraries(NexoraPrefabPlacementSourceTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabPlacementSourceTests)
add_test(NAME editor.prefab_instance_source_apply COMMAND NexoraPrefabPlacementSourceTests)
set_tests_properties(editor.prefab_instance_source_apply PROPERTIES TIMEOUT 120)

target_link_libraries(NexoraContentPathSortTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentPathSortTests)
add_test(NAME editor.content_path_sort COMMAND NexoraContentPathSortTests)
set_tests_properties(editor.content_path_sort PROPERTIES TIMEOUT 240)

add_executable(NexoraContentDirectoryBenchmark ContentDirectoryBenchmark.cpp)
target_link_libraries(NexoraContentDirectoryBenchmark PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentDirectoryBenchmark)

add_executable(NexoraExtensionTrustTests ExtensionTrustTests.cpp)
add_executable(NexoraChromeTraceTests ChromeTraceTests.cpp)
target_link_libraries(NexoraChromeTraceTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraChromeTraceTests)
add_test(NAME editor.chrome_cpu_trace COMMAND NexoraChromeTraceTests)
set_tests_properties(editor.chrome_cpu_trace PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraExtensionTrustTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraExtensionTrustTests)
add_test(NAME editor.extension_signature_trust COMMAND NexoraExtensionTrustTests)

add_executable(NexoraSignedExtensionTests SignedExtensionTests.cpp)
target_link_libraries(NexoraSignedExtensionTests PRIVATE Nexora::Editor)
if(NEXORA_CRYPTOGRAPHY_OPENSSL_AVAILABLE)
  find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
  target_compile_definitions(NexoraSignedExtensionTests PRIVATE NEXORA_TEST_OPENSSL=1)
  target_link_libraries(NexoraSignedExtensionTests PRIVATE OpenSSL::Crypto)
endif()
nexora_apply_defaults(NexoraSignedExtensionTests)
set(nexora_signed_fixtures)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(nexora_signed_mode RANGE 1 3)
    set(nexora_signed_fixture "NexoraSignedExtensionFixture${nexora_signed_mode}")
    add_library(${nexora_signed_fixture} MODULE SignedExtensionFixture.cpp)
    target_compile_definitions(${nexora_signed_fixture} PRIVATE NEXORA_SIGNED_FIXTURE_MODE=${nexora_signed_mode})
    target_link_libraries(${nexora_signed_fixture} PRIVATE Nexora::Foundation)
    nexora_apply_defaults(${nexora_signed_fixture})
    add_dependencies(NexoraSignedExtensionTests ${nexora_signed_fixture})
    list(APPEND nexora_signed_fixtures "$<TARGET_FILE:${nexora_signed_fixture}>")
  endforeach()
endif()
add_test(NAME editor.signed_extension_admission COMMAND NexoraSignedExtensionTests ${nexora_signed_fixtures})
set_tests_properties(editor.signed_extension_admission PROPERTIES TIMEOUT 60)

add_executable(NexoraNativeToolC NativeToolC.c)
target_link_libraries(NexoraNativeToolC PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraNativeToolC)
add_test(NAME editor.native_tool_c_abi COMMAND NexoraNativeToolC)
add_executable(NexoraNativeToolTests NativeToolTests.cpp)
target_link_libraries(NexoraNativeToolTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraNativeToolTests)
set(nexora_native_tool_fixtures)
foreach(nexora_tool_mode RANGE 1 14)
  set(nexora_tool_fixture "NexoraNativeToolFixture${nexora_tool_mode}")
  add_library(${nexora_tool_fixture} MODULE NativeToolFixture.cpp)
  target_compile_definitions(${nexora_tool_fixture} PRIVATE NEXORA_NATIVE_TOOL_FIXTURE_MODE=${nexora_tool_mode})
  target_link_libraries(${nexora_tool_fixture} PRIVATE Nexora::Foundation)
  nexora_apply_defaults(${nexora_tool_fixture})
  add_dependencies(NexoraNativeToolTests ${nexora_tool_fixture})
  list(APPEND nexora_native_tool_fixtures "$<TARGET_FILE:${nexora_tool_fixture}>")
endforeach()
add_test(NAME editor.native_tool_callbacks COMMAND NexoraNativeToolTests ${nexora_native_tool_fixtures})
set_tests_properties(editor.native_tool_callbacks PROPERTIES TIMEOUT 30)

add_executable(NexoraBuildArtifactVerificationTests BuildArtifactVerificationTests.cpp)
target_link_libraries(NexoraBuildArtifactVerificationTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraBuildArtifactVerificationTests)
add_test(NAME editor.build_artifact_verification COMMAND NexoraBuildArtifactVerificationTests)
set_tests_properties(editor.build_artifact_verification PROPERTIES TIMEOUT 30)

add_executable(NexoraPluginManagerTests PluginManagerTests.cpp)
target_link_libraries(NexoraPluginManagerTests PRIVATE Nexora::Editor)
if(NEXORA_CRYPTOGRAPHY_OPENSSL_AVAILABLE)
  target_compile_definitions(NexoraPluginManagerTests PRIVATE NEXORA_TEST_OPENSSL=1)
  target_link_libraries(NexoraPluginManagerTests PRIVATE OpenSSL::Crypto)
endif()
nexora_apply_defaults(NexoraPluginManagerTests)
set(nexora_manager_fixtures)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_library(NexoraSignedExtensionFixture4 MODULE SignedExtensionFixture.cpp)
  target_compile_definitions(NexoraSignedExtensionFixture4 PRIVATE NEXORA_SIGNED_FIXTURE_MODE=4)
  target_link_libraries(NexoraSignedExtensionFixture4 PRIVATE Nexora::Foundation)
  nexora_apply_defaults(NexoraSignedExtensionFixture4)
  add_dependencies(NexoraPluginManagerTests NexoraSignedExtensionFixture1 NexoraSignedExtensionFixture4 NexoraSignedExtensionFixture3)
  list(APPEND nexora_manager_fixtures "$<TARGET_FILE:NexoraSignedExtensionFixture1>" "$<TARGET_FILE:NexoraSignedExtensionFixture4>" "$<TARGET_FILE:NexoraSignedExtensionFixture3>")
endif()
add_test(NAME editor.plugin_manager COMMAND NexoraPluginManagerTests ${nexora_manager_fixtures})
set_tests_properties(editor.plugin_manager PROPERTIES TIMEOUT 60)

add_executable(NexoraPrefabPlacementSnapshotTests PrefabPlacementSnapshotTests.cpp)
target_link_libraries(NexoraPrefabPlacementSnapshotTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabPlacementSnapshotTests)
add_test(NAME editor.prefab_placement_revision_snapshot COMMAND NexoraPrefabPlacementSnapshotTests)
set_tests_properties(editor.prefab_placement_revision_snapshot PROPERTIES TIMEOUT 60)

add_executable(NexoraPrefabPlacementRebaseTests PrefabPlacementRebaseTests.cpp)
target_link_libraries(NexoraPrefabPlacementRebaseTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabPlacementRebaseTests)
add_test(NAME editor.prefab_placement_source_rebase COMMAND NexoraPrefabPlacementRebaseTests)
set_tests_properties(editor.prefab_placement_source_rebase PROPERTIES TIMEOUT 60)

if(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL)
  add_executable(NexoraSignedToolInvocationTests SignedToolInvocationTests.cpp)
  target_link_libraries(NexoraSignedToolInvocationTests PRIVATE Nexora::Editor)
  if(NEXORA_CRYPTOGRAPHY_OPENSSL_AVAILABLE)
    target_compile_definitions(NexoraSignedToolInvocationTests PRIVATE NEXORA_TEST_OPENSSL=1)
    target_link_libraries(NexoraSignedToolInvocationTests PRIVATE OpenSSL::Crypto)
  endif()
  nexora_apply_defaults(NexoraSignedToolInvocationTests)
  add_dependencies(NexoraSignedToolInvocationTests NexoraScalarMaterialPlugin NexoraNativeToolFixture13)
  add_test(NAME editor.signed_tool_invocation COMMAND NexoraSignedToolInvocationTests
           "$<TARGET_FILE:NexoraScalarMaterialPlugin>" "$<TARGET_FILE:NexoraNativeToolFixture13>")
  set_tests_properties(editor.signed_tool_invocation PROPERTIES TIMEOUT 30)
  add_executable(NexoraScalarMaterialToolTests ScalarMaterialToolTests.cpp)
  target_link_libraries(NexoraScalarMaterialToolTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraScalarMaterialToolTests)
  add_dependencies(NexoraScalarMaterialToolTests NexoraScalarMaterialPlugin)
  add_test(NAME editor.scalar_material_native_tool COMMAND NexoraScalarMaterialToolTests
           "$<TARGET_FILE:NexoraScalarMaterialPlugin>")
  set_tests_properties(editor.scalar_material_native_tool PROPERTIES TIMEOUT 30)
endif()





add_executable(NexoraEditorShaderTests ShaderAuthoringTests.cpp)
add_executable(NexoraPropertySnapshotTests PropertySnapshotTests.cpp)
add_executable(NexoraPropertySnapshotHintTests PropertySnapshotHintTests.cpp)
target_link_libraries(NexoraPropertySnapshotHintTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPropertySnapshotHintTests)
add_test(NAME editor.property_snapshot_hint_preservation COMMAND NexoraPropertySnapshotHintTests)
set_tests_properties(editor.property_snapshot_hint_preservation PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraPropertySnapshotTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPropertySnapshotTests)
add_test(NAME editor.atomic_property_snapshot COMMAND NexoraPropertySnapshotTests)
set_tests_properties(editor.atomic_property_snapshot PROPERTIES TIMEOUT 60)
add_executable(NexoraPrefabAssetTests PrefabAssetsTests.cpp)
add_executable(NexoraPrefabDocumentSessionTests PrefabDocumentSessionTests.cpp)
target_link_libraries(NexoraPrefabDocumentSessionTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabDocumentSessionTests)
add_test(NAME editor.prefab_document_isolation COMMAND NexoraPrefabDocumentSessionTests)
set_tests_properties(editor.prefab_document_isolation PROPERTIES TIMEOUT 60)
add_executable(NexoraPrefabComparisonTests PrefabComparisonTests.cpp)
target_link_libraries(NexoraPrefabComparisonTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabComparisonTests)
add_test(NAME editor.prefab_stable_comparison COMMAND NexoraPrefabComparisonTests)
set_tests_properties(editor.prefab_stable_comparison PROPERTIES TIMEOUT 60)

add_executable(NexoraPrefabRevisionTests PrefabRevisionTests.cpp)
add_executable(NexoraPrefabInstantiationTests PrefabInstantiationTests.cpp)
target_link_libraries(NexoraPrefabInstantiationTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabInstantiationTests)
add_test(NAME editor.prefab_nested_materialization COMMAND NexoraPrefabInstantiationTests)
set_tests_properties(editor.prefab_nested_materialization PROPERTIES TIMEOUT 60)
add_executable(NexoraProjectPrefabPlacementTests ProjectPrefabPlacementTests.cpp)
target_link_libraries(NexoraProjectPrefabPlacementTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraProjectPrefabPlacementTests)
add_test(NAME editor.project_prefab_placement COMMAND NexoraProjectPrefabPlacementTests)
set_tests_properties(editor.project_prefab_placement PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraPrefabRevisionTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabRevisionTests)
add_test(NAME editor.prefab_revision_history COMMAND NexoraPrefabRevisionTests)
set_tests_properties(editor.prefab_revision_history PROPERTIES TIMEOUT 60)
add_executable(NexoraPrefabPropertyPlanTests PrefabPropertyPlanTests.cpp)
target_link_libraries(NexoraPrefabPropertyPlanTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabPropertyPlanTests)
add_test(NAME editor.prefab_property_revert_plan COMMAND NexoraPrefabPropertyPlanTests)
set_tests_properties(editor.prefab_property_revert_plan PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraPrefabAssetTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPrefabAssetTests)
add_test(NAME editor.prefab_asset_graph COMMAND NexoraPrefabAssetTests)
set_tests_properties(editor.prefab_asset_graph PROPERTIES TIMEOUT 60)

add_executable(NexoraForestImportTests ForestImportTests.cpp)
target_link_libraries(NexoraForestImportTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraForestImportTests)
add_test(NAME editor.atomic_forest_import COMMAND NexoraForestImportTests)
set_tests_properties(editor.atomic_forest_import PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraEditorShaderTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraEditorShaderTests)
add_test(NAME editor.shader_authoring_contracts COMMAND NexoraEditorShaderTests)

add_executable(NexoraProjectUpgradeTests ProjectUpgradeTests.cpp)
target_link_libraries(NexoraProjectUpgradeTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraProjectUpgradeTests)
add_test(NAME editor.project_upgrade_evidence COMMAND NexoraProjectUpgradeTests)

add_executable(NexoraEditorTests EditorTests.cpp)
target_link_libraries(NexoraEditorTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraEditorTests)
add_test(NAME editor.preview_contract COMMAND NexoraEditorTests)
add_test(NAME editor.project_cli
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ProjectCliTests.py"
    --editor "$<TARGET_FILE:NexoraEditor>"
    --graphical-build=$<IF:$<BOOL:${NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL}>,ON,OFF>)
set_tests_properties(editor.project_cli PROPERTIES TIMEOUT 90)
add_executable(NexoraBuildProcessFixture BuildProcessFixture.cpp)
nexora_apply_defaults(NexoraBuildProcessFixture)
add_executable(NexoraBuildProcessTests BuildProcessTests.cpp)
target_link_libraries(NexoraBuildProcessTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraBuildProcessTests)
add_test(NAME editor.bounded_build_process COMMAND NexoraBuildProcessTests "$<TARGET_FILE:NexoraBuildProcessFixture>")
set_tests_properties(editor.bounded_build_process PROPERTIES TIMEOUT 60)

add_executable(NexoraToolCapabilityTests ToolCapabilityTests.cpp)
target_link_libraries(NexoraToolCapabilityTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraToolCapabilityTests)
add_test(NAME editor.tool_capability_metadata COMMAND NexoraToolCapabilityTests)
add_executable(NexoraAdditiveSceneCompositionTests AdditiveSceneCompositionTests.cpp)
target_link_libraries(NexoraAdditiveSceneCompositionTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAdditiveSceneCompositionTests)
add_test(NAME editor.additive_scene_composition COMMAND NexoraAdditiveSceneCompositionTests)

add_executable(NexoraAdditiveSceneSessionTests AdditiveSceneSessionTests.cpp)
target_link_libraries(NexoraAdditiveSceneSessionTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAdditiveSceneSessionTests)
add_test(NAME editor.additive_scene_session COMMAND NexoraAdditiveSceneSessionTests)

add_executable(NexoraPreparedSceneSaveTests PreparedSceneSaveTests.cpp)
target_link_libraries(NexoraPreparedSceneSaveTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPreparedSceneSaveTests)
add_test(NAME editor.prepared_scene_save COMMAND NexoraPreparedSceneSaveTests)

add_executable(NexoraSceneComparisonTests SceneComparisonTests.cpp)
add_executable(NexoraSceneMergeTests SceneMergeTests.cpp)
target_include_directories(NexoraSceneMergeTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Editor/src")
target_compile_definitions(NexoraSceneMergeTests PRIVATE
  NEXORA_SCENE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/SceneGolden")
target_link_libraries(NexoraSceneMergeTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneMergeTests)
add_test(NAME editor.semantic_scene_merge_candidate COMMAND NexoraSceneMergeTests)
set_tests_properties(editor.semantic_scene_merge_candidate PROPERTIES TIMEOUT 120)
add_executable(NexoraSceneMergeCandidateJobTests SceneMergeCandidateJobTests.cpp)
target_include_directories(NexoraSceneMergeCandidateJobTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Editor/src")
target_link_libraries(NexoraSceneMergeCandidateJobTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneMergeCandidateJobTests)
add_test(NAME editor.semantic_scene_merge_candidate_job COMMAND NexoraSceneMergeCandidateJobTests)
set_tests_properties(editor.semantic_scene_merge_candidate_job PROPERTIES TIMEOUT 60)
target_link_libraries(NexoraSceneComparisonTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneComparisonTests)
add_test(NAME editor.semantic_scene_comparison COMMAND NexoraSceneComparisonTests)
add_executable(NexoraSceneComparisonJobTests SceneComparisonJobTests.cpp)
target_link_libraries(NexoraSceneComparisonJobTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneComparisonJobTests)
add_test(NAME editor.semantic_scene_comparison_job COMMAND NexoraSceneComparisonJobTests)

add_executable(NexoraSceneSaveBatchTests SceneSaveBatchTests.cpp)
target_link_libraries(NexoraSceneSaveBatchTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneSaveBatchTests)
add_test(NAME editor.scene_save_batch COMMAND NexoraSceneSaveBatchTests)
set_tests_properties(editor.scene_save_batch PROPERTIES TIMEOUT 180)

add_executable(NexoraAdditiveSceneTests AdditiveSceneTests.cpp)
target_link_libraries(NexoraAdditiveSceneTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAdditiveSceneTests)
add_test(NAME editor.additive_scene_contract COMMAND NexoraAdditiveSceneTests)

add_executable(NexoraProcessMemoryProfileTests ProcessMemoryProfileTests.cpp)
target_link_libraries(NexoraProcessMemoryProfileTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraProcessMemoryProfileTests)
add_test(NAME editor.process_memory_profile COMMAND NexoraProcessMemoryProfileTests)

add_executable(NexoraMeshMemoryProfileTests MeshMemoryProfileTests.cpp)
target_link_libraries(NexoraMeshMemoryProfileTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshMemoryProfileTests)
add_test(NAME editor.mesh_memory_profile COMMAND NexoraMeshMemoryProfileTests)

add_executable(NexoraInspectorBatchTests InspectorBatchTests.cpp)
target_link_libraries(NexoraInspectorBatchTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraInspectorBatchTests)
add_test(NAME editor.inspector_atomic_batch COMMAND NexoraInspectorBatchTests)

add_executable(NexoraAutosaveJournalTests AutosaveJournalTests.cpp)
target_link_libraries(NexoraAutosaveJournalTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAutosaveJournalTests)
add_test(NAME editor.autosave_journal COMMAND NexoraAutosaveJournalTests)

add_executable(NexoraWorkspaceBudgetTests WorkspaceBudgetTests.cpp)
target_link_libraries(NexoraWorkspaceBudgetTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraWorkspaceBudgetTests)
add_test(NAME editor.workspace_budget COMMAND NexoraWorkspaceBudgetTests)

add_executable(NexoraEditorViewportMathTests ViewportMathTests.cpp)
target_link_libraries(NexoraEditorViewportMathTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraEditorViewportMathTests)
add_test(NAME editor.viewport_math COMMAND NexoraEditorViewportMathTests)

add_executable(NexoraMeshImportTests MeshImportTests.cpp)
target_link_libraries(NexoraMeshImportTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshImportTests)
add_test(NAME editor.mesh_import COMMAND NexoraMeshImportTests)

add_executable(NexoraAssetSourceTests AssetSourceTests.cpp)
target_link_libraries(NexoraAssetSourceTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAssetSourceTests)
add_test(NAME editor.asset_source COMMAND NexoraAssetSourceTests)
add_executable(NexoraAssetIdentityTests AssetIdentityTests.cpp)
target_link_libraries(NexoraAssetIdentityTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraAssetIdentityTests)
add_test(NAME editor.asset_identity COMMAND NexoraAssetIdentityTests)

add_executable(NexoraMeshAssetCatalogTests MeshAssetCatalogTests.cpp)
target_link_libraries(NexoraMeshAssetCatalogTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshAssetCatalogTests)
add_test(NAME editor.mesh_asset_catalog COMMAND NexoraMeshAssetCatalogTests)
add_executable(NexoraMeshThumbnailTests MeshThumbnailTests.cpp)
target_link_libraries(NexoraMeshThumbnailTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshThumbnailTests)
add_test(NAME editor.mesh_thumbnails COMMAND NexoraMeshThumbnailTests)
set_tests_properties(editor.mesh_thumbnails PROPERTIES TIMEOUT 30)

add_executable(NexoraMeshReimportTests MeshReimportTests.cpp)
target_link_libraries(NexoraMeshReimportTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshReimportTests)
add_test(NAME editor.mesh_reimport COMMAND NexoraMeshReimportTests)

add_executable(NexoraParserRobustnessTests ParserRobustnessTests.cpp)
target_link_libraries(NexoraParserRobustnessTests PRIVATE Nexora::Editor)
if(NEXORA_ENABLE_NETWORK)
  target_link_libraries(NexoraParserRobustnessTests PRIVATE Nexora::Network)
  target_compile_definitions(NexoraParserRobustnessTests PRIVATE NEXORA_ROBUSTNESS_NETWORK=1)
endif()
if(WIN32)
  target_compile_definitions(NexoraParserRobustnessTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraParserRobustnessTests)
add_test(NAME editor.parser_robustness COMMAND NexoraParserRobustnessTests)
# Keep the CI deadline unchanged while allowing bounded full-strength runs on slower hosts.
set(NEXORA_PARSER_ROBUSTNESS_TIMEOUT 300 CACHE STRING "Parser mutation test timeout in seconds")
if(NOT NEXORA_PARSER_ROBUSTNESS_TIMEOUT MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "NEXORA_PARSER_ROBUSTNESS_TIMEOUT must be a positive integer")
endif()
set_tests_properties(editor.parser_robustness PROPERTIES TIMEOUT ${NEXORA_PARSER_ROBUSTNESS_TIMEOUT})

add_executable(NexoraEditorAffineGizmoTests AffineGizmoTests.cpp)
target_link_libraries(NexoraEditorAffineGizmoTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraEditorAffineGizmoTests)
add_test(NAME editor.affine_gizmo_contract COMMAND NexoraEditorAffineGizmoTests)

add_executable(NexoraEditorComponentResetTests ComponentResetTests.cpp)
target_link_libraries(NexoraEditorComponentResetTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraEditorComponentResetTests)
add_test(NAME editor.component_reset_contract COMMAND NexoraEditorComponentResetTests)

add_executable(NexoraTransformValueTests TransformValueTests.cpp)
target_link_libraries(NexoraTransformValueTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraTransformValueTests)
add_test(NAME editor.transform_value_contract COMMAND NexoraTransformValueTests)

add_executable(NexoraBuiltinCreationTests BuiltinCreationTests.cpp)
target_link_libraries(NexoraBuiltinCreationTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraBuiltinCreationTests)
add_test(NAME editor.builtin_creation_contract COMMAND NexoraBuiltinCreationTests)

add_executable(NexoraSceneFileTests SceneFileTests.cpp)
target_link_libraries(NexoraSceneFileTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneFileTests)
add_test(NAME editor.scene_file_contract COMMAND NexoraSceneFileTests)
add_executable(NexoraExternalSceneSaveTests ExternalSceneSaveTests.cpp)
target_link_libraries(NexoraExternalSceneSaveTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraExternalSceneSaveTests)
add_test(NAME editor.external_scene_save_contract COMMAND NexoraExternalSceneSaveTests)

add_executable(NexoraPlayInputSettingsTests PlayInputSettingsTests.cpp)
target_link_libraries(NexoraPlayInputSettingsTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraPlayInputSettingsTests)
add_test(NAME editor.play_input_settings COMMAND NexoraPlayInputSettingsTests)

add_executable(NexoraSceneRuntimeCaptureTests SceneRuntimeCaptureTests.cpp)
target_link_libraries(NexoraSceneRuntimeCaptureTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraSceneRuntimeCaptureTests)
add_test(NAME editor.scene_runtime_capture COMMAND NexoraSceneRuntimeCaptureTests)

add_executable(NexoraStaticProjectExportTests StaticProjectExportTests.cpp)
target_link_libraries(NexoraStaticProjectExportTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraStaticProjectExportTests)
if(MINGW)
  target_link_options(NexoraStaticProjectExportTests PRIVATE -municode)
endif()
add_test(NAME editor.static_project_export COMMAND NexoraStaticProjectExportTests)
add_executable(NexoraStaticProjectExportJobTests StaticProjectExportJobTests.cpp)
target_link_libraries(NexoraStaticProjectExportJobTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraStaticProjectExportJobTests)
add_test(NAME editor.static_project_export_job COMMAND NexoraStaticProjectExportJobTests)
set_tests_properties(editor.static_project_export_job PROPERTIES TIMEOUT 60)
set_tests_properties(editor.static_project_export PROPERTIES TIMEOUT 120)
add_test(NAME editor.static_project_export_cli_diagnostics
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/StaticProjectExportCliDiagnostics.py")
add_test(NAME editor.static_project_export_cli_diagnostics_optimized
  COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/StaticProjectExportCliDiagnostics.py")
set_tests_properties(editor.static_project_export_cli_diagnostics
  editor.static_project_export_cli_diagnostics_optimized PROPERTIES TIMEOUT 30)
if(NEXORA_BUILD_PROJECT_PLAYER)
  add_test(NAME editor.static_project_export_cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/StaticProjectExportCli.py"
      "$<TARGET_FILE:NexoraStaticProjectExportTests>" "$<TARGET_FILE:NexoraProjectPlayer>")
  add_test(NAME editor.static_project_export_cli_optimized
    COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/StaticProjectExportCli.py"
      "$<TARGET_FILE:NexoraStaticProjectExportTests>" "$<TARGET_FILE:NexoraProjectPlayer>")
  set_tests_properties(editor.static_project_export_cli editor.static_project_export_cli_optimized
    PROPERTIES TIMEOUT 300)
endif()

add_executable(NexoraMaterialImportTests MaterialImportTests.cpp)
target_link_libraries(NexoraMaterialImportTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMaterialImportTests)
add_test(NAME editor.material_import COMMAND NexoraMaterialImportTests)

if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND AND UNIX AND NOT APPLE)
  find_package(X11 REQUIRED)
  add_executable(NexoraMaterialSceneNativeTests MaterialSceneNativeTests.cpp)
  target_include_directories(NexoraMaterialSceneNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraMaterialSceneNativeTests PRIVATE Nexora::Editor Nexora::EditorImGui Nexora::Presentation X11::X11)
  nexora_apply_defaults(NexoraMaterialSceneNativeTests)
  add_test(NAME editor.material_scene_native
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
      --native-test "$<TARGET_FILE:NexoraMaterialSceneNativeTests>"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/editor-material-scene-native")
  set_tests_properties(editor.material_scene_native PROPERTIES LABELS "vulkan;virtual-display" SKIP_RETURN_CODE 77 TIMEOUT 45)
endif()

if(NEXORA_ENABLE_WINDOW_PRESENTATION)
add_executable(NexoraMaterialCatalogTests MaterialCatalogTests.cpp)
target_include_directories(NexoraMaterialCatalogTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
target_link_libraries(NexoraMaterialCatalogTests PRIVATE Nexora::Editor Nexora::Presentation)
nexora_apply_defaults(NexoraMaterialCatalogTests)
add_test(NAME editor.material_catalog COMMAND NexoraMaterialCatalogTests)
endif()

if(NEXORA_ENABLE_2D)
  add_executable(NexoraSpriteSourceCatalogTests SpriteSourceCatalogTests.cpp)
  target_link_libraries(NexoraSpriteSourceCatalogTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraSpriteSourceCatalogTests)
  add_test(NAME editor.sprite_source_catalog COMMAND NexoraSpriteSourceCatalogTests)
  add_executable(NexoraSpriteSourceCreationTests SpriteSourceCreationTests.cpp)
  target_include_directories(NexoraSpriteSourceCreationTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/EditorImGui")
  target_link_libraries(NexoraSpriteSourceCreationTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraSpriteSourceCreationTests)
  add_test(NAME editor.sprite_source_creation COMMAND NexoraSpriteSourceCreationTests)
  add_executable(NexoraTwoDAssetEditingTests TwoDAssetEditingTests.cpp)
  target_include_directories(NexoraTwoDAssetEditingTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/EditorImGui")
  target_link_libraries(NexoraTwoDAssetEditingTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraTwoDAssetEditingTests)
  add_test(NAME editor.twod_asset_editing COMMAND NexoraTwoDAssetEditingTests)
  add_executable(NexoraSpriteSourceEditingTests SpriteSourceEditingTests.cpp)
  target_include_directories(NexoraSpriteSourceEditingTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/EditorImGui")
  target_link_libraries(NexoraSpriteSourceEditingTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraSpriteSourceEditingTests)
  add_test(NAME editor.sprite_source_editing COMMAND NexoraSpriteSourceEditingTests)
  add_executable(NexoraPlayAuthoredSpriteTests PlayAuthoredSpriteTests.cpp)
  target_include_directories(NexoraPlayAuthoredSpriteTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/Editor")
  target_link_libraries(NexoraPlayAuthoredSpriteTests PRIVATE Nexora::Editor Nexora::TwoD)
  nexora_apply_defaults(NexoraPlayAuthoredSpriteTests)
  add_test(NAME editor.play_authored_sprites COMMAND NexoraPlayAuthoredSpriteTests)
endif()

add_executable(NexoraProcessMemoryCaptureTests ProcessMemoryCaptureTests.cpp)
target_link_libraries(NexoraProcessMemoryCaptureTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraProcessMemoryCaptureTests)
add_test(NAME editor.process_memory_capture COMMAND NexoraProcessMemoryCaptureTests)
add_test(NAME editor.process_memory_json_schema
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ProcessMemoryJsonTests.py" "$<TARGET_FILE:NexoraProcessMemoryCaptureTests>")
add_test(NAME editor.process_memory_json_schema_optimized
  COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/ProcessMemoryJsonTests.py" "$<TARGET_FILE:NexoraProcessMemoryCaptureTests>")

add_executable(NexoraMeshMemoryCaptureTests MeshMemoryCaptureTests.cpp)
target_link_libraries(NexoraMeshMemoryCaptureTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMeshMemoryCaptureTests)
add_test(NAME editor.mesh_memory_capture COMMAND NexoraMeshMemoryCaptureTests)
add_test(NAME editor.mesh_memory_json_schema
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/MeshMemoryJsonTests.py" "$<TARGET_FILE:NexoraMeshMemoryCaptureTests>")
add_test(NAME editor.mesh_memory_json_schema_optimized
  COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/MeshMemoryJsonTests.py" "$<TARGET_FILE:NexoraMeshMemoryCaptureTests>")

add_executable(NexoraGpuProfileTests GpuProfileTests.cpp)
target_link_libraries(NexoraGpuProfileTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGpuProfileTests)
add_test(NAME editor.gpu_profile COMMAND NexoraGpuProfileTests)
add_executable(NexoraGpuTimingCaptureTests GpuTimingCaptureTests.cpp)
target_link_libraries(NexoraGpuTimingCaptureTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGpuTimingCaptureTests)
add_test(NAME editor.gpu_timing_capture COMMAND NexoraGpuTimingCaptureTests)
add_test(NAME editor.gpu_timing_json
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GpuTimingJsonTests.py" "$<TARGET_FILE:NexoraGpuTimingCaptureTests>")
add_test(NAME editor.gpu_timing_json_optimized
  COMMAND "${Python3_EXECUTABLE}" -O "${CMAKE_CURRENT_SOURCE_DIR}/GpuTimingJsonTests.py" "$<TARGET_FILE:NexoraGpuTimingCaptureTests>")
add_executable(NexoraReflectedArrayTests ReflectedArrayTests.cpp)
target_link_libraries(NexoraReflectedArrayTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraReflectedArrayTests)
add_test(NAME editor.reflected_dynamic_arrays COMMAND NexoraReflectedArrayTests)
set_tests_properties(editor.reflected_dynamic_arrays PROPERTIES TIMEOUT 120)

add_executable(NexoraReflectedInspectorTests ReflectedInspectorTests.cpp)
target_link_libraries(NexoraReflectedInspectorTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraReflectedInspectorTests)
add_test(NAME editor.reflected_inspector COMMAND NexoraReflectedInspectorTests)

add_executable(NexoraMaterialToolDocumentTests MaterialToolDocumentTests.cpp)
target_link_libraries(NexoraMaterialToolDocumentTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMaterialToolDocumentTests)
set(nexora_material_document_fixture)
if(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL)
  target_compile_definitions(NexoraMaterialToolDocumentTests PRIVATE NEXORA_TEST_SCALAR_MATERIAL=1)
  add_dependencies(NexoraMaterialToolDocumentTests NexoraScalarMaterialPlugin)
  list(APPEND nexora_material_document_fixture "$<TARGET_FILE:NexoraScalarMaterialPlugin>")
endif()
add_test(NAME editor.material_tool_document COMMAND NexoraMaterialToolDocumentTests ${nexora_material_document_fixture})
set_tests_properties(editor.material_tool_document PROPERTIES TIMEOUT 30)

add_executable(NexoraMaterialToolSourceSessionTests MaterialToolSourceSessionTests.cpp)
target_link_libraries(NexoraMaterialToolSourceSessionTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraMaterialToolSourceSessionTests)
add_test(NAME editor.material_tool_source_session COMMAND NexoraMaterialToolSourceSessionTests)
set_tests_properties(editor.material_tool_source_session PROPERTIES TIMEOUT 30)

if(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL)
  add_executable(NexoraManagedToolInvocationTests ManagedToolInvocationTests.cpp)
  target_link_libraries(NexoraManagedToolInvocationTests PRIVATE Nexora::Editor)
  if(NEXORA_CRYPTOGRAPHY_OPENSSL_AVAILABLE)
    target_compile_definitions(NexoraManagedToolInvocationTests PRIVATE NEXORA_TEST_OPENSSL=1)
    target_link_libraries(NexoraManagedToolInvocationTests PRIVATE OpenSSL::Crypto)
  endif()
  nexora_apply_defaults(NexoraManagedToolInvocationTests)
  add_dependencies(NexoraManagedToolInvocationTests NexoraScalarMaterialPlugin NexoraNativeToolFixture13)
  add_test(NAME editor.managed_tool_invocation COMMAND NexoraManagedToolInvocationTests
           "$<TARGET_FILE:NexoraScalarMaterialPlugin>" "$<TARGET_FILE:NexoraNativeToolFixture13>")
  set_tests_properties(editor.managed_tool_invocation PROPERTIES TIMEOUT 30)
endif()

add_executable(NexoraHierarchySnapshotIndexTests HierarchySnapshotIndexTests.cpp)
target_link_libraries(NexoraHierarchySnapshotIndexTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraHierarchySnapshotIndexTests)
add_test(NAME editor.hierarchy_snapshot_index COMMAND NexoraHierarchySnapshotIndexTests)

add_executable(NexoraGitStatusProcessFixture GitStatusProcessFixture.cpp)
nexora_apply_defaults(NexoraGitStatusProcessFixture)
add_executable(NexoraGitStatusProviderTests GitStatusProviderTests.cpp)
target_link_libraries(NexoraGitStatusProviderTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGitStatusProviderTests)
add_test(NAME editor.git_porcelain_parser COMMAND NexoraGitStatusProviderTests --parser)
find_package(Git QUIET)
if(Git_FOUND OR GIT_FOUND)
  add_test(NAME editor.git_status_provider COMMAND NexoraGitStatusProviderTests
    "${GIT_EXECUTABLE}" "$<TARGET_FILE:NexoraGitStatusProcessFixture>")
else()
  add_test(NAME editor.git_status_provider COMMAND NexoraGitStatusProviderTests --unavailable)
endif()
set_tests_properties(editor.git_porcelain_parser PROPERTIES TIMEOUT 30)
set_tests_properties(editor.git_status_provider PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)

add_executable(NexoraGitDiffProviderTests GitDiffProviderTests.cpp)
target_link_libraries(NexoraGitDiffProviderTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraGitDiffProviderTests)
if(Git_FOUND OR GIT_FOUND)
  add_test(NAME editor.git_diff_provider COMMAND NexoraGitDiffProviderTests
    "${GIT_EXECUTABLE}" "$<TARGET_FILE:NexoraGitStatusProcessFixture>")
else()
  add_test(NAME editor.git_diff_provider COMMAND NexoraGitDiffProviderTests --unavailable)
endif()
set_tests_properties(editor.git_diff_provider PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)

add_executable(NexoraSceneMergePublicationTests SceneMergePublicationTests.cpp)
target_link_libraries(NexoraSceneMergePublicationTests PRIVATE Nexora::Editor)
target_include_directories(NexoraSceneMergePublicationTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Editor/src")
nexora_apply_defaults(NexoraSceneMergePublicationTests)
add_test(NAME editor.semantic_scene_merge_publication COMMAND NexoraSceneMergePublicationTests)
set_tests_properties(editor.semantic_scene_merge_publication PROPERTIES TIMEOUT 120)

add_executable(NexoraContentSearchKeysTests ContentSearchKeysTests.cpp)
target_link_libraries(NexoraContentSearchKeysTests PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentSearchKeysTests)
add_test(NAME editor.content_search_keys COMMAND NexoraContentSearchKeysTests)
set_tests_properties(editor.content_search_keys PROPERTIES TIMEOUT 120)

# Metadata-only manual measurement; no shared-runner speed threshold is an acceptance oracle.
add_executable(NexoraContentSearchBenchmark ContentSearchBenchmark.cpp)
target_link_libraries(NexoraContentSearchBenchmark PRIVATE Nexora::Editor)
nexora_apply_defaults(NexoraContentSearchBenchmark)
