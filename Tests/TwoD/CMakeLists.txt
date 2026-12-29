add_executable(NexoraTwoDTests TwoDTests.cpp)
target_link_libraries(NexoraTwoDTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraTwoDTests)
add_test(NAME twod.runtime_contracts COMMAND NexoraTwoDTests)
add_executable(NexoraSortingGroupTests SortingGroupTests.cpp)
target_link_libraries(NexoraSortingGroupTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSortingGroupTests)
add_test(NAME twod.sorting_groups COMMAND NexoraSortingGroupTests)
add_executable(NexoraSpritePatchTests SpritePatchTests.cpp)
target_link_libraries(NexoraSpritePatchTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSpritePatchTests)
add_test(NAME twod.sprite_patches COMMAND NexoraSpritePatchTests)
add_executable(NexoraRenderApiTests RenderApiTests.cpp)
target_link_libraries(NexoraRenderApiTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraRenderApiTests)
add_test(NAME twod.render_api COMMAND NexoraRenderApiTests)
add_executable(NexoraRenderStateTests RenderStateTests.cpp)
target_link_libraries(NexoraRenderStateTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraRenderStateTests)
add_test(NAME twod.render_state COMMAND NexoraRenderStateTests)
add_executable(NexoraSpriteAssetTests SpriteAssetTests.cpp)
target_link_libraries(NexoraSpriteAssetTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSpriteAssetTests)
add_test(NAME twod.sprite_source COMMAND NexoraSpriteAssetTests)
add_test(NAME twod.windows_vm_transport COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/WindowsVmAcceptanceTests.py")
set_tests_properties(twod.windows_vm_transport PROPERTIES TIMEOUT 30 LABELS "twod;tools;vm")
if(WIN32)
  add_test(NAME twod.windows_vm_guest COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/WindowsVmAcceptanceTests.py" --guest-tests)
  set_tests_properties(twod.windows_vm_guest PROPERTIES TIMEOUT 60 LABELS "twod;tools;vm")
endif()
add_executable(NexoraTwoDGameplayTests GameplayBridgeTests.cpp)
target_link_libraries(NexoraTwoDGameplayTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraTwoDGameplayTests)
add_test(NAME twod.gameplay_bridge COMMAND NexoraTwoDGameplayTests)
add_executable(NexoraSpriteSourceGameplayTests SpriteSourceGameplayTests.cpp)
target_link_libraries(NexoraSpriteSourceGameplayTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSpriteSourceGameplayTests)
add_test(NAME twod.sprite_source_gameplay COMMAND NexoraSpriteSourceGameplayTests)
add_executable(NexoraSourceAnimationTests SourceAnimationTests.cpp)
target_link_libraries(NexoraSourceAnimationTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSourceAnimationTests)
add_test(NAME twod.source_animation COMMAND NexoraSourceAnimationTests)
add_executable(NexoraGameSpriteSessionTests GameSpriteSessionTests.cpp)
target_link_libraries(NexoraGameSpriteSessionTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameSpriteSessionTests)
add_test(NAME twod.game_sprite_session COMMAND NexoraGameSpriteSessionTests)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE
   AND TARGET NexoraProjectPlayer AND NEXORA_ENABLE_NATIVE_BACKENDS
   AND NEXORA_ENABLE_VULKAN_BACKEND AND NEXORA_PLAYER_XVFB)
  add_library(NexoraSpriteSessionGameplayFixture MODULE SessionGameplayFixture.cpp)
  target_link_libraries(NexoraSpriteSessionGameplayFixture PRIVATE Nexora::Foundation)
  nexora_apply_defaults(NexoraSpriteSessionGameplayFixture)
  add_test(NAME twod.player_session_reload
    COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Tools/CLI/TestSpriteSession.py"
      "$<TARGET_FILE:NexoraGameSpriteSessionTests>" "$<TARGET_FILE:NexoraSpriteSessionGameplayFixture>"
      "$<TARGET_FILE:NexoraProjectPlayer>" "${NEXORA_PLAYER_XVFB}")
  set_tests_properties(twod.player_session_reload PROPERTIES TIMEOUT 180
    LABELS "twod;cli;vulkan;virtual-display")
endif()
add_executable(NexoraGameplayGenerationTests GameplayGenerationTests.cpp)
target_link_libraries(NexoraGameplayGenerationTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayGenerationTests)
add_test(NAME twod.gameplay_generation COMMAND NexoraGameplayGenerationTests)
if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_sprite_source_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/nexora.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-source-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-source-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep nx
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/SpriteSourceLayout.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig" -lc)
endif()
if(NEXORA_ENABLE_EDITOR)
  add_executable(NexoraProjectTwoDPlayAssetTests ProjectPlayAssetTests.cpp)
  target_link_libraries(NexoraProjectTwoDPlayAssetTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraProjectTwoDPlayAssetTests)
  add_test(NAME twod.project_play_assets COMMAND NexoraProjectTwoDPlayAssetTests)
  add_executable(NexoraEditorSpriteSourceTests EditorSpriteSourceTests.cpp)
  target_link_libraries(NexoraEditorSpriteSourceTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraEditorSpriteSourceTests)
  add_test(NAME twod.editor_sprite_sources COMMAND NexoraEditorSpriteSourceTests)
  add_executable(NexoraTwoDContentImportTests ContentImportTests.cpp)
  target_link_libraries(NexoraTwoDContentImportTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraTwoDContentImportTests)
  add_test(NAME twod.content_import COMMAND NexoraTwoDContentImportTests)
  add_executable(NexoraTwoDPlayAssetTests PlayAssetTests.cpp)
  target_link_libraries(NexoraTwoDPlayAssetTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraTwoDPlayAssetTests)
  add_test(NAME twod.play_assets COMMAND NexoraTwoDPlayAssetTests)
  add_executable(NexoraTwoDAuthoringTests AuthoringTests.cpp)
  target_link_libraries(NexoraTwoDAuthoringTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraTwoDAuthoringTests)
  add_test(NAME twod.authoring_contracts COMMAND NexoraTwoDAuthoringTests)
  add_executable(NexoraAuthoredSourceTests AuthoredSourceTests.cpp)
  target_link_libraries(NexoraAuthoredSourceTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraAuthoredSourceTests)
  add_test(NAME twod.authored_sources COMMAND NexoraAuthoredSourceTests)
  if(TARGET NexoraTwoDPlayer)
    add_library(NexoraAuthoredSourceFixture SHARED AuthoredSourceModule.cpp)
    target_include_directories(NexoraAuthoredSourceFixture PRIVATE "${PROJECT_SOURCE_DIR}/Engine/API/include")
    nexora_apply_defaults(NexoraAuthoredSourceFixture)
    set(authored_source_args --app "$<TARGET_FILE:NexoraTwoDPlayer>"
      --fixture "$<TARGET_FILE:NexoraAuthoredSourceTests>"
      --module "$<TARGET_FILE:NexoraAuthoredSourceFixture>"
      --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>")
    if(TARGET NexoraTwoDStudio)
      list(APPEND authored_source_args --studio "$<TARGET_FILE:NexoraTwoDStudio>")
    endif()
    add_test(NAME twod.authored_source_export COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/AuthoredSourceAcceptance.py" ${authored_source_args}
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/authored-source-export")
    set_tests_properties(twod.authored_source_export PROPERTIES TIMEOUT 180 LABELS "twod;source;scene;export")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_SLANG AND
       NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
      add_test(NAME twod.authored_source_native COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/AuthoredSourceAcceptance.py" ${authored_source_args} --native
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/authored-source-native")
      set_tests_properties(twod.authored_source_native PROPERTIES TIMEOUT 180 LABELS "twod;source;scene;export;vulkan;virtual-display")
    endif()
  endif()
  add_executable(NexoraTwoDPlayContextTests PlayContextTests.cpp)
  target_link_libraries(NexoraTwoDPlayContextTests PRIVATE Nexora::Editor)
  nexora_apply_defaults(NexoraTwoDPlayContextTests)
  add_test(NAME twod.play_context COMMAND NexoraTwoDPlayContextTests)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
  find_package(X11 REQUIRED)
  if(NEXORA_ENABLE_EDITOR)
    add_executable(NexoraTwoDPlayContextNativeTests PlayContextTests.cpp)
    target_link_libraries(NexoraTwoDPlayContextNativeTests PRIVATE Nexora::Editor X11::X11)
    target_compile_definitions(NexoraTwoDPlayContextNativeTests PRIVATE NEXORA_PLAY_CONTEXT_NATIVE=1)
    nexora_apply_defaults(NexoraTwoDPlayContextNativeTests)
    add_test(NAME twod.play_context_native COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
      --native-test "$<TARGET_FILE:NexoraTwoDPlayContextNativeTests>"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-play-context")
    set_tests_properties(twod.play_context_native PROPERTIES LABELS "twod;editor;vulkan;virtual-display"
      SKIP_RETURN_CODE 77 TIMEOUT 45)
  endif()
  add_executable(NexoraTwoDNativeTests NativeTests.cpp)
  target_link_libraries(NexoraTwoDNativeTests PRIVATE Nexora::TwoD X11::X11)
  nexora_apply_defaults(NexoraTwoDNativeTests)
  add_test(NAME twod.native_pixels COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
    --native-test "$<TARGET_FILE:NexoraTwoDNativeTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-native")
  set_tests_properties(twod.native_pixels PROPERTIES LABELS "twod;vulkan;virtual-display" SKIP_RETURN_CODE 77 TIMEOUT 45)
  add_executable(NexoraLiveClipNativeTests LiveClipNativeTests.cpp)
  target_link_libraries(NexoraLiveClipNativeTests PRIVATE Nexora::TwoD X11::X11)
  nexora_apply_defaults(NexoraLiveClipNativeTests)
  add_test(NAME twod.live_clip_native COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_SOURCE_DIR}/Tests/Showcase/LinuxVulkanSceneAcceptance.py"
    --native-test "$<TARGET_FILE:NexoraLiveClipNativeTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/live-clip-native")
  set_tests_properties(twod.live_clip_native PROPERTIES LABELS "twod;vulkan;virtual-display" SKIP_RETURN_CODE 77 TIMEOUT 45)
  if(TARGET NexoraZigTwoD)
    add_test(NAME gameplay.zig_twod_native COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/ZigNativeAcceptance.py" --app "$<TARGET_FILE:NexoraZigTwoD>"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/zig-twod")
    set_tests_properties(gameplay.zig_twod_native PROPERTIES LABELS "twod;zig;vulkan;virtual-display"
      SKIP_RETURN_CODE 77 TIMEOUT 45)
  endif()
endif()
add_test(NAME twod.asset_tool COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/AssetToolTests.py" "$<TARGET_FILE:NexoraTwoDAssetCompiler>")
add_test(NAME twod.cpu_stress COMMAND NexoraTwoDBenchmark --frames 8 --report "${CMAKE_BINARY_DIR}/twod-cpu-stress.csv")
add_test(NAME twod.benchmark_trace COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/BenchmarkTraceAcceptance.py"
  --benchmark "$<TARGET_FILE:NexoraTwoDBenchmark>")
set_tests_properties(twod.benchmark_trace PROPERTIES TIMEOUT 60 LABELS "twod;tools")
add_test(NAME twod.integrated_stress COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/IntegratedStressAcceptance.py"
  --benchmark "$<TARGET_FILE:NexoraTwoDBenchmark>")
set_tests_properties(twod.integrated_stress PROPERTIES TIMEOUT 60 LABELS "twod;tools")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
  set(twod_studio_args)
  if(TARGET NexoraTwoDStudio)
    list(APPEND twod_studio_args --studio "$<TARGET_FILE:NexoraTwoDStudio>")
  endif()
  add_test(NAME twod.cloud_native COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CloudAcceptance.py"
    --benchmark "$<TARGET_FILE:NexoraTwoDBenchmark>" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>" ${twod_studio_args}
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-cloud")
  set_tests_properties(twod.cloud_native PROPERTIES LABELS "twod;vulkan;virtual-display" SKIP_RETURN_CODE 77 TIMEOUT 120)
endif()
if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
  add_executable(NexoraTwoDPanelTests PanelTests.cpp)
  target_include_directories(NexoraTwoDPanelTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/EditorImGui/src")
  target_link_libraries(NexoraTwoDPanelTests PRIVATE Nexora::EditorImGui NexoraDearImGui)
  nexora_apply_defaults(NexoraTwoDPanelTests)
  add_test(NAME twod.graphical_controls COMMAND NexoraTwoDPanelTests)
endif()
add_executable(NexoraGameplayUiTests GameplayUiTests.cpp)
target_link_libraries(NexoraGameplayUiTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayUiTests)
add_test(NAME twod.gameplay_ui COMMAND NexoraGameplayUiTests)
if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_ui_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_ui.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-ui-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-ui-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep ui
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayUiLayout.zig"
    "-Mui=${PROJECT_SOURCE_DIR}/Bindings/Zig/ui.zig" -lc)
endif()
add_executable(NexoraGameplayContentTests GameplayContentTests.cpp)
target_link_libraries(NexoraGameplayContentTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayContentTests)
add_test(NAME twod.gameplay_content COMMAND NexoraGameplayContentTests)
if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_content_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_content.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-content-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-content-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep content
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayContentLayout.zig"
    "-Mcontent=${PROJECT_SOURCE_DIR}/Bindings/Zig/content.zig" -lc)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME twod.audio_device_lifecycle
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/AudioDeviceAcceptance.py"
      --probe "$<TARGET_FILE:NexoraTwoDAudioProbe>"
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-audio")
  set_tests_properties(twod.audio_device_lifecycle PROPERTIES TIMEOUT 30 LABELS "twod;audio")
endif()

if(TARGET NexoraZigTwoD AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  add_test(NAME twod.cooked_product_services COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/ProductAcceptance.py" --app "$<TARGET_FILE:NexoraZigTwoD>"
    --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-product")
  set_tests_properties(twod.cooked_product_services PROPERTIES TIMEOUT 90 LABELS "twod;zig")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
    add_test(NAME twod.cooked_product_native COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/ProductAcceptance.py" --app "$<TARGET_FILE:NexoraZigTwoD>"
      --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>" --native
      --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/twod-product-native")
    set_tests_properties(twod.cooked_product_native PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 LABELS "twod;zig;vulkan;virtual-display")
  endif()
endif()

if(TARGET NexoraTwoDPlayer AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  add_library(NexoraTwoDProjectFixture SHARED ProjectModule.cpp)
  add_library(NexoraTwoDHostFixture SHARED HostModule.cpp)
  target_include_directories(NexoraTwoDHostFixture PRIVATE "${PROJECT_SOURCE_DIR}/Engine/API/include")
  nexora_apply_defaults(NexoraTwoDHostFixture)
  if(MSVC)
    target_compile_options(NexoraTwoDHostFixture PRIVATE /utf-8)
  endif()
  add_test(NAME twod.host_fixture COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/HostAcceptance.py" --app "$<TARGET_FILE:NexoraTwoDPlayer>"
    --module "$<TARGET_FILE:NexoraTwoDHostFixture>")
  set_tests_properties(twod.host_fixture PROPERTIES TIMEOUT 90 LABELS "twod;host;storage;ui")
  # This independent gameplay module consumes only the public C ABI. Linking Foundation
  # retains an unnecessary engine DSO under sanitizers and breaks its relocated source copy.
  target_include_directories(NexoraTwoDProjectFixture PRIVATE "${PROJECT_SOURCE_DIR}/Engine/API/include")
  nexora_apply_defaults(NexoraTwoDProjectFixture)
  add_test(NAME twod.project_export COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/ProjectAcceptance.py" --app "$<TARGET_FILE:NexoraTwoDPlayer>"
    --module "$<TARGET_FILE:NexoraTwoDProjectFixture>")
  set_tests_properties(twod.project_export PROPERTIES TIMEOUT 90 LABELS "twod;project;export")
  add_library(NexoraSpriteCatalogFixture SHARED SpriteCatalogModule.cpp)
  target_include_directories(NexoraSpriteCatalogFixture PRIVATE "${PROJECT_SOURCE_DIR}/Engine/API/include")
  nexora_apply_defaults(NexoraSpriteCatalogFixture)
  add_test(NAME twod.sprite_catalog_export COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SpriteCatalogAcceptance.py" --app "$<TARGET_FILE:NexoraTwoDPlayer>"
    --module "$<TARGET_FILE:NexoraSpriteCatalogFixture>"
    --fixture "$<TARGET_FILE:NexoraGameplayAssetsTests>"
    --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>")
  set_tests_properties(twod.sprite_catalog_export PROPERTIES TIMEOUT 180 LABELS "twod;assets;project;export")
endif()
if(WIN32)
  add_test(NAME twod.windows_font_bake COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/FontBakeAcceptance.py")
  set_tests_properties(twod.windows_font_bake PROPERTIES TIMEOUT 60 LABELS "twod;font;windows")
endif()
if(TARGET NexoraTwoDPlayer AND TARGET NexoraTwoDBenchmark)
  add_test(NAME twod.backend_options COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/BackendAcceptance.py" --app "$<TARGET_FILE:NexoraTwoDPlayer>"
    --benchmark "$<TARGET_FILE:NexoraTwoDBenchmark>")
  set_tests_properties(twod.backend_options PROPERTIES TIMEOUT 60 LABELS "twod;presentation;cli")
endif()
if(TARGET NexoraTwoDPlayerHost)
  add_executable(NexoraTwoDGameEntryTests GameEntryTests.cpp)
  target_link_libraries(NexoraTwoDGameEntryTests PRIVATE NexoraTwoDPlayerHost)
  nexora_apply_defaults(NexoraTwoDGameEntryTests)
  add_test(NAME twod.game_entry COMMAND NexoraTwoDGameEntryTests)
  # Build the real optional entry on every test-enabled platform, even without a game target.
  nexora_add_2d_game(NexoraTwoDGameEntryFixture "game.nx2game")
  if(TARGET NexoraTwoDProjectFixture)
    add_test(NAME twod.game_entry_acceptance COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/GameEntryAcceptance.py"
      --app "$<TARGET_FILE:NexoraTwoDGameEntryFixture>"
      --module "$<TARGET_FILE:NexoraTwoDProjectFixture>")
    set_tests_properties(twod.game_entry_acceptance PROPERTIES TIMEOUT 90 LABELS "twod;project;export")
  endif()
  add_executable(NexoraTwoDProjectManifestTests ProjectManifestTests.cpp)
  target_link_libraries(NexoraTwoDProjectManifestTests PRIVATE NexoraTwoDPlayerHost)
  nexora_apply_defaults(NexoraTwoDProjectManifestTests)
  add_test(NAME twod.project_manifest COMMAND NexoraTwoDProjectManifestTests)
endif()

if(TARGET NexoraTwoDProjectFixture AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
   NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
  add_test(NAME twod.project_export_native COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/ProjectAcceptance.py" --app "$<TARGET_FILE:NexoraTwoDPlayer>"
    --module "$<TARGET_FILE:NexoraTwoDProjectFixture>" --native)
  set_tests_properties(twod.project_export_native PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77
    LABELS "twod;project;export;vulkan;virtual-display")
endif()

add_executable(NexoraGameplayDisplayTests GameplayDisplayTests.cpp)
target_link_libraries(NexoraGameplayDisplayTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayDisplayTests)
add_test(NAME twod.gameplay_display COMMAND NexoraGameplayDisplayTests)
if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_display_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_services.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-display-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-display-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep nx
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayDisplayLayout.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig" -lc)
endif()

add_executable(NexoraGameplayUiDrawTests GameplayUiDrawTests.cpp)
target_link_libraries(NexoraGameplayUiDrawTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayUiDrawTests)
add_test(NAME twod.gameplay_ui_draw COMMAND NexoraGameplayUiDrawTests)
if(NEXORA_ENABLE_ZIG_GAMEPLAY)
  nexora_add_zig_test(gameplay.zig_ui_draw_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_services.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-ui-draw-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-ui-draw-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep nx
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayUiDrawLayout.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig" -lc)
endif()
add_test(NAME twod.portable_font_bake COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/PortableFontBakeTests.py")
set_tests_properties(twod.portable_font_bake PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77 LABELS "twod;font;tools")

add_executable(NexoraGameplayAssetsTests GameplayAssetsTests.cpp)
target_link_libraries(NexoraGameplayAssetsTests PRIVATE Nexora::TwoD Nexora::Core)
nexora_apply_defaults(NexoraGameplayAssetsTests)
if(MINGW)
  target_link_options(NexoraGameplayAssetsTests PRIVATE -municode)
endif()
add_test(NAME twod.gameplay_assets COMMAND NexoraGameplayAssetsTests)
add_test(NAME twod.asset_residency_stress COMMAND NexoraGameplayAssetsTests --stress)
set_tests_properties(twod.asset_residency_stress PROPERTIES TIMEOUT 240 LABELS "twod;assets;stress")
if(NEXORA_ENABLE_ZIG_GAMEPLAY)
  nexora_add_zig_test(gameplay.zig_assets_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_services.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-assets-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-assets-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep nx
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayAssetsLayout.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig" -lc)
endif()

add_test(NAME twod.voice_inventory COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/VoiceInventoryTests.py")

if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_game_script_adapter
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-script-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-script-global-cache"
    --dep nx "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameScriptAdapter.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig")
endif()
if(NEXORA_ZIG_EXECUTABLE)
  add_test(NAME gameplay.zig_script_project COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/GameScriptProjectTests.py"
    --cmake "${CMAKE_COMMAND}" --zig "${NEXORA_ZIG_EXECUTABLE}")
  set_tests_properties(gameplay.zig_script_project PROPERTIES TIMEOUT 300)
endif()
add_test(NAME twod.sdk_portable_pe COMMAND "${Python3_EXECUTABLE}"
  -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/SDK/tests" -v)

add_executable(NexoraMeshFxTests MeshFxTests.cpp)
target_link_libraries(NexoraMeshFxTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraMeshFxTests)
add_test(NAME twod.mesh_fx COMMAND NexoraMeshFxTests)

add_executable(NexoraGameplayEffectsTests GameplayEffectsTests.cpp)
target_link_libraries(NexoraGameplayEffectsTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraGameplayEffectsTests)
add_test(NAME twod.gameplay_effects COMMAND NexoraGameplayEffectsTests)
if(NEXORA_ZIG_EXECUTABLE)
  nexora_add_zig_test(gameplay.zig_effects_wire_layout
    C_HEADER "${PROJECT_SOURCE_DIR}/Engine/API/include/nexora/gameplay_services.h"
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-effects-cache"
    --global-cache-dir "${CMAKE_CURRENT_BINARY_DIR}/zig-effects-global-cache"
    "-I${PROJECT_SOURCE_DIR}/Engine/API/include" --dep nx
    "-Mroot=${CMAKE_CURRENT_SOURCE_DIR}/GameplayEffectsLayout.zig"
    "-Mnx=${PROJECT_SOURCE_DIR}/Bindings/Zig/nexora.zig" -lc)
endif()

add_executable(NexoraLightingRenderingTests LightingRenderingTests.cpp)
target_link_libraries(NexoraLightingRenderingTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraLightingRenderingTests)
add_test(NAME twod.lighting_rendering COMMAND NexoraLightingRenderingTests)

set(_nexora_emission_export_args)
add_test(NAME twod.macos_development_export COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/MacDevelopmentExportTests.py")
set_tests_properties(twod.macos_development_export PROPERTIES TIMEOUT 30 LABELS "twod;project;export;effects")
if(TARGET NexoraTwoDPlayer AND TARGET NexoraTwoDProjectFixture)
  set(_nexora_emission_export_args "$<TARGET_FILE:NexoraTwoDPlayer>" "$<TARGET_FILE:NexoraTwoDProjectFixture>")
endif()
add_test(NAME twod.emission_asset_tool COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/EmissionToolTests.py" "$<TARGET_FILE:NexoraTwoDAssetCompiler>" ${_nexora_emission_export_args})
set_tests_properties(twod.emission_asset_tool PROPERTIES TIMEOUT 45 LABELS "twod;tools;assets")

add_executable(NexoraTwoDSceneSessionTests SceneSessionTests.cpp)
target_link_libraries(NexoraTwoDSceneSessionTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraTwoDSceneSessionTests)
add_test(NAME twod.scene_session COMMAND NexoraTwoDSceneSessionTests)

find_program(NEXORA_SCENE_TEST_ZIG NAMES zig)
if(NEXORA_SCENE_TEST_ZIG)
  set(source_player_native_args)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_NATIVE_BACKENDS AND
     NEXORA_ENABLE_VULKAN_BACKEND AND NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
    list(APPEND source_player_native_args --native)
  endif()
  add_test(NAME twod.sprite_source_player COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SpriteSourcePlayerAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --zig "${NEXORA_SCENE_TEST_ZIG}"
    --cmake "${CMAKE_COMMAND}"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/source-player" ${source_player_native_args})
  set_tests_properties(twod.sprite_source_player PROPERTIES TIMEOUT 300 LABELS "twod;source;zig;export")
  add_test(NAME twod.sprite_source_catalog_player COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SpriteSourcePlayerAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --zig "${NEXORA_SCENE_TEST_ZIG}"
    --cmake "${CMAKE_COMMAND}" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>" --catalog
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/source-catalog-player" ${source_player_native_args})
  set_tests_properties(twod.sprite_source_catalog_player PROPERTIES TIMEOUT 300 LABELS "twod;source;zig;assets;export")
  add_test(NAME twod.sprite_source_repack_player COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SpriteSourcePlayerAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --zig "${NEXORA_SCENE_TEST_ZIG}"
    --cmake "${CMAKE_COMMAND}" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>" --catalog --repack
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/source-repack-player" ${source_player_native_args})
  set_tests_properties(twod.sprite_source_repack_player PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE LABELS "twod;source;zig;assets;export")
  add_test(NAME twod.source_animation_player COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SpriteSourcePlayerAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --zig "${NEXORA_SCENE_TEST_ZIG}"
    --cmake "${CMAKE_COMMAND}" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>" --catalog --animation
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/source-animation-player" ${source_player_native_args})
  set_tests_properties(twod.source_animation_player PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE LABELS "twod;source;animation;zig;assets;export")
  add_test(NAME twod.scene_project_zig COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SceneProjectAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>"
    --zig "${NEXORA_SCENE_TEST_ZIG}" --cmake "${CMAKE_COMMAND}")
  set_tests_properties(twod.scene_project_zig PROPERTIES TIMEOUT 300 LABELS "twod;scene;zig;export")
endif()

if(NEXORA_SCENE_TEST_ZIG AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
   NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
  add_test(NAME twod.scene_project_native COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/SceneProjectAcceptance.py"
    --app "$<TARGET_FILE:NexoraTwoDPlayer>" --compiler "$<TARGET_FILE:NexoraTwoDAssetCompiler>"
    --zig "${NEXORA_SCENE_TEST_ZIG}" --cmake "${CMAKE_COMMAND}" --native)
  set_tests_properties(twod.scene_project_native PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77
    LABELS "twod;scene;zig;export;vulkan;virtual-display")
endif()

if(NEXORA_ENABLE_ZIG_GAMEPLAY)
  include("${PROJECT_SOURCE_DIR}/CMake/Modules/NexoraGameProject.cmake")
  if(WIN32)
    set(source_reload_library_directory bin)
  else()
    set(source_reload_library_directory lib)
  endif()
  set(source_reload_targets)
  set(source_reload_modules)
  foreach(variant IN ITEMS normal prepare_fail restore_fail reloaded_fail schema_change)
    set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/SourceReloadScript/project-${variant}.json")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/source-reload-${variant}")
    nexora_add_game_module(NexoraSourceReloadScript_${variant}
      PROJECT "${manifest}" OUTPUT "${output}" ZIG "${NEXORA_ZIG_EXECUTABLE}")
    file(READ "${manifest}" project)
    string(JSON module_name GET "${project}" module_name)
    list(APPEND source_reload_targets NexoraSourceReloadScript_${variant})
    list(APPEND source_reload_modules
      "${output}/${source_reload_library_directory}/${CMAKE_SHARED_LIBRARY_PREFIX}${module_name}${CMAKE_SHARED_LIBRARY_SUFFIX}")
  endforeach()
  add_executable(NexoraSourceReloadTests SourceReloadTests.cpp)
  target_link_libraries(NexoraSourceReloadTests PRIVATE Nexora::TwoD ${CMAKE_DL_LIBS})
  add_dependencies(NexoraSourceReloadTests ${source_reload_targets})
  nexora_apply_defaults(NexoraSourceReloadTests)
  add_test(NAME twod.source_reload_transaction COMMAND NexoraSourceReloadTests ${source_reload_modules})
  set_tests_properties(twod.source_reload_transaction PROPERTIES TIMEOUT 120 LABELS "twod;source;reload;zig")
  if(TARGET NexoraTwoDPlayerHost)
    add_executable(NexoraTwoDPlayerGenerationTests PlayerGenerationTests.cpp)
    target_link_libraries(NexoraTwoDPlayerGenerationTests PRIVATE NexoraTwoDPlayerHost)
    add_dependencies(NexoraTwoDPlayerGenerationTests ${source_reload_targets})
    nexora_apply_defaults(NexoraTwoDPlayerGenerationTests)
    add_test(NAME twod.player_reload_generations COMMAND NexoraTwoDPlayerGenerationTests
      ${source_reload_modules} "${CMAKE_BINARY_DIR}/artifacts/player-reload-generations")
    set_tests_properties(twod.player_reload_generations PROPERTIES TIMEOUT 120
      LABELS "twod;source;reload;zig;player")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_SLANG AND
       NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
      target_compile_definitions(NexoraTwoDPlayerGenerationTests PRIVATE NEXORA_PLAYER_RELOAD_NATIVE=1)
      target_link_libraries(NexoraTwoDPlayerGenerationTests PRIVATE X11::X11)
      add_test(NAME twod.player_reload_native COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/PlayerGenerationAcceptance.py"
        --app "$<TARGET_FILE:NexoraTwoDPlayerGenerationTests>" --modules ${source_reload_modules}
        --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/player-reload-native")
      set_tests_properties(twod.player_reload_native PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
        LABELS "twod;source;reload;zig;player;vulkan;virtual-display")
    endif()
  endif()
endif()

if(NEXORA_ENABLE_PHYSICS_2D)
  add_executable(NexoraPhysicsGameplayTests PhysicsGameplayTests.cpp)
  target_link_libraries(NexoraPhysicsGameplayTests PRIVATE Nexora::TwoD)
  nexora_apply_defaults(NexoraPhysicsGameplayTests)
  add_test(NAME twod.physics_gameplay COMMAND NexoraPhysicsGameplayTests)
  add_executable(NexoraPhysicsSessionTests PhysicsSessionTests.cpp)
  target_link_libraries(NexoraPhysicsSessionTests PRIVATE Nexora::TwoD)
  nexora_apply_defaults(NexoraPhysicsSessionTests)
  add_test(NAME twod.physics_session COMMAND NexoraPhysicsSessionTests)
endif()

add_executable(NexoraAnimationStateMachineTests AnimationStateMachineTests.cpp)
target_link_libraries(NexoraAnimationStateMachineTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraAnimationStateMachineTests)
add_test(NAME twod.animation_state_machine COMMAND NexoraAnimationStateMachineTests)

add_executable(NexoraAnimatorGameplayTests AnimatorGameplayTests.cpp)
target_link_libraries(NexoraAnimatorGameplayTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraAnimatorGameplayTests)
add_test(NAME twod.animator_gameplay COMMAND NexoraAnimatorGameplayTests)

add_executable(NexoraSpriteMaskTests SpriteMaskTests.cpp)
target_link_libraries(NexoraSpriteMaskTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraSpriteMaskTests)
add_test(NAME twod.sprite_masks COMMAND NexoraSpriteMaskTests)

add_executable(NexoraMaskGameplayTests MaskGameplayTests.cpp)
target_link_libraries(NexoraMaskGameplayTests PRIVATE Nexora::TwoD)
nexora_apply_defaults(NexoraMaskGameplayTests)
add_test(NAME twod.mask_gameplay COMMAND NexoraMaskGameplayTests)
