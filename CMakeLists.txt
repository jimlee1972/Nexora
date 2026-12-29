cmake_minimum_required(VERSION 3.25)

project(Nexora VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

option(NEXORA_ENABLE_ZIG_GAMEPLAY "Build the Zig gameplay ABI sample and NexoraShowcase" OFF)
option(NEXORA_BUILD_SHOWCASE "Build the V1 visual showcase (requires Zig gameplay and Window Presentation)" ${NEXORA_ENABLE_ZIG_GAMEPLAY})
option(NEXORA_BUILD_PROJECT_PLAYER "Build the Runtime-only static project package verifier" OFF)
option(NEXORA_ENABLE_PROJECT_PLAYER_NATIVE "Enable native StaticView rendering in ProjectPlayer" OFF)
option(NEXORA_ENABLE_SLANG "Compile and validate the canonical Slang shader" OFF)
option(NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS "Build bounded native DXR1.2 two-state opacity micromap arrays" OFF)
option(NEXORA_ENABLE_D3D12_SER "Build the opt-in pinned SM6.9 HitObject/SER ray recipe" OFF)
option(NEXORA_ENABLE_D3D12_PREVIEW "Build isolated opt-in Agility 721 / Shader Model 6.10 preview support" OFF)
option(NEXORA_ENABLE_D3D12_WORK_GRAPHS "Build optional SDK DXC Work Graph artifacts and native D3D12 execution" OFF)
option(NEXORA_ENABLE_MIMALLOC "Fetch mimalloc and use it as the TrackingAllocator backend" OFF)
option(NEXORA_ENABLE_NATIVE_BACKENDS "Build the platform RHI backends" ON)
option(NEXORA_ENABLE_VULKAN_BACKEND "Build the Vulkan RHI and presentation backend" ON)
option(NEXORA_ENABLE_WINDOW_PRESENTATION
       "Build the backend-neutral window and native-presentation contracts" ON)
option(NEXORA_ENABLE_SCENE_RENDERING "Build the V1-M4 scene presentation path" ON)
option(NEXORA_ENABLE_ASSET_PIPELINE "Build the V1-M5 authoring/cooking and bundle pipeline" ON)
option(NEXORA_ENABLE_EDITOR_SDK
       "Build the V1-M6 reflection, plugin host, scene editor, and prefab foundation" ON)
option(NEXORA_ENABLE_EDITOR "Build the standalone Nexora Editor preview" ON)
option(NEXORA_BUILD_COMMAND_HOST "Build the CLI and MCP project host with Editor Core" ON)
option(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL
       "Build the Dear ImGui graphical Editor shell" OFF)
# Resources are shared by the Editor and its native startup regression.
if(WIN32 AND NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
  enable_language(RC)
endif()
option(NEXORA_ENABLE_GAMEPLAY_SIMULATION
       "Build the V1-M8 physics, character, navigation, and AI foundation" ON)
option(NEXORA_ENABLE_AI_RUNTIME_BRIDGE
       "Build the optional V2-M7 AI CharacterIntent to Runtime adapter" ON)
option(NEXORA_ENABLE_PRESENTATION
       "Build the V1-M9 animation, audio, VFX, and media foundation" ON)
option(NEXORA_ENABLE_AUDIO_PLAYBACK "Build optional presentation event to PCM playback composition" OFF)
option(NEXORA_ENABLE_RUNTIME_TEXT "Build optional HarfBuzz/FreeType Runtime text rendering" OFF)
option(NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT "Build optional ICU Runtime paragraph layout" OFF)
option(NEXORA_RUNTIME_TEXT_LAYOUT_PROFILE_TESTS "Opt into configured paragraph SDK profile tests" OFF)
option(NEXORA_ENABLE_MEDIA_STREAMING "Build optional libcurl HLS/DASH VOD transport" OFF)
option(NEXORA_ENABLE_MEDIA_DECODER "Build optional FFmpeg CPU fMP4 video decoding" OFF)
option(NEXORA_ENABLE_MEDIA_ENCODER "Build optional FFmpeg CPU RGBA/PCM capture encoding" OFF)
option(NEXORA_MEDIA_ENCODER_PROFILE_TESTS "Opt into configured capture encoder SDK profile tests" OFF)
option(NEXORA_MEDIA_DECODER_PROFILE_TESTS "Opt into configured codec SDK profile tests" OFF)
option(NEXORA_ENABLE_ANIMATION_V2 "Build optional V2 compressed poses and retargeting" ON)
option(NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE
       "Build the optional authored warp and character motor owner" ON)
option(NEXORA_ENABLE_POSE_SEARCH
       "Build the optional V2-M8 deterministic pose database and search" ON)
option(NEXORA_ENABLE_GPU_SKINNING "Build optional native compute linear blend skinning" OFF)
option(NEXORA_ENABLE_MOTION_MATCHING "Build optional CPU motion matching playback" OFF)
option(NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE
       "Build optional motion matching character motor ownership" OFF)
option(NEXORA_ENABLE_MEDIA_DRM "Build the optional V2-M9 DRM provider boundary" OFF)
option(NEXORA_ENABLE_CAPTURE_ENCODER "Build the optional V2-M9 capture/encoder boundary" OFF)
option(NEXORA_ENABLE_LARGE_WORLD
       "Build the V1-M10 large-world streaming, terrain, vegetation, and HLOD foundation" ON)
option(NEXORA_ENABLE_PLATFORM
       "Build the V1-M11 mobile platform and native WebView foundation" ON)
option(NEXORA_ENABLE_SHIPPING
       "Build the V1-M12 shipping, update, crash-report, and hardening foundation" ON)
option(NEXORA_ENABLE_AI_ONNX "Build optional real CPU ONNX policy inference" OFF)
option(NEXORA_ENABLE_NAVMESH_COOK "Build optional Recast to NXNM navigation cooker" OFF)
option(NEXORA_NAVMESH_COOK_PROFILE_TESTS "Opt into configured Recast SDK profile tests" OFF)
option(NEXORA_ENABLE_NETWORK
       "Build the V2 networking and transport foundation" ON)
option(NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE
       "Build optional character physics prediction and reconciliation" ON)
option(NEXORA_ENABLE_DEDICATED_SERVER
       "Build the renderer-free dedicated server executable" ON)
option(NEXORA_HEADLESS "Build only the renderer-free Linux server dependency closure" OFF)
set(NEXORA_SHIPPING_PROFILE "Full" CACHE STRING "Shipping content profile: Minimal, Full, Dedicated")
set_property(CACHE NEXORA_SHIPPING_PROFILE PROPERTY STRINGS Minimal Full Dedicated)
if(NOT NEXORA_SHIPPING_PROFILE MATCHES "^(Minimal|Full|Dedicated)$")
  message(FATAL_ERROR "NEXORA_SHIPPING_PROFILE must be Minimal, Full, or Dedicated")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Shipping")
  set(NEXORA_ENABLE_EDITOR OFF CACHE BOOL "Build the standalone Nexora Editor preview" FORCE)
  if(NEXORA_SHIPPING_PROFILE STREQUAL "Minimal")
    set(NEXORA_ENABLE_ANIMATION_V2 OFF CACHE BOOL "Build optional V2 animation" FORCE)
    set(NEXORA_ENABLE_POSE_SEARCH OFF CACHE BOOL
        "Build the optional V2-M8 deterministic pose database and search" FORCE)
    set(NEXORA_ENABLE_EDITOR_SDK OFF CACHE BOOL
        "Build the V1-M6 reflection, plugin host, scene editor, and prefab foundation" FORCE)
    set(NEXORA_FEATURE_EXAMPLE_PLUGIN OFF CACHE BOOL
        "Build the example optional plugin" FORCE)
  elseif(NEXORA_SHIPPING_PROFILE STREQUAL "Dedicated")
    set(NEXORA_ENABLE_ANIMATION_V2 OFF CACHE BOOL "Build optional V2 animation" FORCE)
    set(NEXORA_ENABLE_POSE_SEARCH OFF CACHE BOOL
        "Build the optional V2-M8 deterministic pose database and search" FORCE)
    set(NEXORA_ENABLE_EDITOR_SDK OFF CACHE BOOL
        "Build the V1-M6 reflection, plugin host, scene editor, and prefab foundation" FORCE)
    set(NEXORA_FEATURE_EXAMPLE_PLUGIN OFF CACHE BOOL
        "Build the example optional plugin" FORCE)
    set(NEXORA_ENABLE_PRESENTATION OFF CACHE BOOL
        "Build the V1-M9 animation, audio, VFX, and media foundation" FORCE)
    set(NEXORA_ENABLE_SCENE_RENDERING OFF CACHE BOOL
        "Build the V1-M4 scene presentation path" FORCE)
  endif()
endif()
if(NEXORA_HEADLESS)
  set(NEXORA_ENABLE_ANIMATION_V2 OFF CACHE BOOL "Build optional V2 animation" FORCE)
  set(NEXORA_ENABLE_POSE_SEARCH OFF CACHE BOOL
      "Build the optional V2-M8 deterministic pose database and search" FORCE)
  set(NEXORA_BUILD_SHOWCASE OFF CACHE BOOL "Build the V1 visual showcase" FORCE)
  set(NEXORA_ENABLE_NATIVE_BACKENDS OFF CACHE BOOL "Build the platform RHI backends" FORCE)
  set(NEXORA_ENABLE_WINDOW_PRESENTATION OFF CACHE BOOL
      "Build the backend-neutral window and native-presentation contracts" FORCE)
  set(NEXORA_ENABLE_EDITOR OFF CACHE BOOL "Build the standalone Nexora Editor preview" FORCE)
  set(NEXORA_ENABLE_ZIG_GAMEPLAY OFF CACHE BOOL
      "Build the Zig gameplay ABI sample and NexoraShowcase" FORCE)
  set(NEXORA_FEATURE_EXAMPLE_PLUGIN OFF CACHE BOOL "Build the example optional plugin" FORCE)
  set(NEXORA_FEATURE_API_SAMPLES OFF CACHE BOOL
      "Build the API-M1~M4 Engine API Foundation sample (Samples/Api)" FORCE)
  if(NOT NEXORA_ENABLE_NETWORK OR NOT NEXORA_ENABLE_DEDICATED_SERVER)
    message(FATAL_ERROR "NEXORA_HEADLESS requires Network and Dedicated Server")
  endif()
endif()
option(NEXORA_ENABLE_CRYPTOGRAPHY "Build bounded signature verification for extension trust" ${NEXORA_ENABLE_EDITOR})
option(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL
       "Build the optional public-API scalar PBR material tool plugin" ${NEXORA_ENABLE_EDITOR})
if(NOT NEXORA_ENABLE_EDITOR)
  set(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL OFF CACHE BOOL
      "Build the optional public-API scalar PBR material tool plugin" FORCE)
endif()
if(NEXORA_BUILD_SHOWCASE AND (NOT NEXORA_ENABLE_ZIG_GAMEPLAY OR NOT NEXORA_ENABLE_WINDOW_PRESENTATION))
  message(FATAL_ERROR "NEXORA_BUILD_SHOWCASE requires Zig gameplay and Window Presentation")
endif()
if(NEXORA_ENABLE_EDITOR AND (NOT NEXORA_ENABLE_EDITOR_SDK OR NOT NEXORA_ENABLE_ASSET_PIPELINE))
  message(FATAL_ERROR "NEXORA_ENABLE_EDITOR requires the Editor SDK and asset pipeline")
endif()
if(NEXORA_ENABLE_EDITOR AND NOT NEXORA_ENABLE_CRYPTOGRAPHY)
  message(FATAL_ERROR "NEXORA_ENABLE_EDITOR requires Cryptography")
endif()
if(NEXORA_BUILD_PROJECT_PLAYER AND (NOT NEXORA_ENABLE_ASSET_PIPELINE OR NEXORA_HEADLESS))
  message(FATAL_ERROR "NEXORA_BUILD_PROJECT_PLAYER requires the Runtime asset pipeline and a non-headless build")
endif()
if(NEXORA_ENABLE_PROJECT_PLAYER_NATIVE AND
   (NOT NEXORA_BUILD_PROJECT_PLAYER OR NOT NEXORA_ENABLE_WINDOW_PRESENTATION OR
    NOT NEXORA_ENABLE_SCENE_RENDERING OR NEXORA_HEADLESS))
  message(FATAL_ERROR "Native ProjectPlayer requires ProjectPlayer, Window Presentation and scene rendering")
endif()
if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL AND
   (NOT NEXORA_ENABLE_EDITOR OR NOT NEXORA_ENABLE_WINDOW_PRESENTATION))
  message(FATAL_ERROR
          "NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL requires Editor and Window Presentation")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full")
  set(NEXORA_ENABLE_NAVMESH_COOK OFF CACHE BOOL "Build optional Recast to NXNM navigation cooker" FORCE)
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full")
  set(NEXORA_ENABLE_MEDIA_ENCODER OFF CACHE BOOL "Build optional FFmpeg CPU RGBA/PCM capture encoding" FORCE)
endif()
if(NOT NEXORA_ENABLE_PRESENTATION OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full"))
  set(NEXORA_ENABLE_AUDIO_PLAYBACK OFF CACHE BOOL "Build optional presentation event to PCM playback composition" FORCE)
endif()
if(NOT NEXORA_ENABLE_RUNTIME_TEXT OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full"))
  set(NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT OFF CACHE BOOL "Build optional ICU Runtime paragraph layout" FORCE)
endif()
if(NOT NEXORA_ENABLE_MEDIA_STREAMING OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full"))
  set(NEXORA_ENABLE_MEDIA_DECODER OFF CACHE BOOL "Build optional FFmpeg CPU fMP4 video decoding" FORCE)
endif()
if(NOT NEXORA_ENABLE_ANIMATION_V2 OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full"))
  set(NEXORA_ENABLE_GPU_SKINNING OFF CACHE BOOL "Build optional native compute linear blend skinning" FORCE)
endif()
if(NOT NEXORA_ENABLE_ANIMATION_V2 OR NOT NEXORA_ENABLE_POSE_SEARCH OR NEXORA_HEADLESS)
  set(NEXORA_ENABLE_MOTION_MATCHING OFF CACHE BOOL "Build optional CPU motion matching playback" FORCE)
endif()
if(NOT NEXORA_ENABLE_MOTION_MATCHING OR NOT NEXORA_ENABLE_GAMEPLAY_SIMULATION OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Full"))
  set(NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE OFF CACHE BOOL
      "Build optional motion matching character motor ownership" FORCE)
endif()
if(NOT NEXORA_ENABLE_ANIMATION_V2 OR NOT NEXORA_ENABLE_GAMEPLAY_SIMULATION OR NEXORA_HEADLESS)
  set(NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE OFF CACHE BOOL
      "Build the optional authored warp and character motor owner" FORCE)
endif()
if(NOT NEXORA_ENABLE_NETWORK OR NOT NEXORA_ENABLE_GAMEPLAY_SIMULATION OR NEXORA_HEADLESS
   OR (CMAKE_BUILD_TYPE STREQUAL "Shipping" AND NEXORA_SHIPPING_PROFILE STREQUAL "Dedicated"))
  set(NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE OFF CACHE BOOL
      "Build optional character physics prediction and reconciliation" FORCE)
endif()
if(NEXORA_ENABLE_AI_RUNTIME_BRIDGE AND NOT NEXORA_ENABLE_GAMEPLAY_SIMULATION)
  message(FATAL_ERROR "NEXORA_ENABLE_AI_RUNTIME_BRIDGE requires NEXORA_ENABLE_GAMEPLAY_SIMULATION")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(nexora_2d_default OFF)
if(NEXORA_ENABLE_ASSET_PIPELINE AND NEXORA_ENABLE_WINDOW_PRESENTATION AND NOT NEXORA_HEADLESS
   AND NOT NEXORA_SHIPPING_PROFILE STREQUAL "Dedicated")
  set(nexora_2d_default ON)
endif()
option(NEXORA_ENABLE_2D "Build sprite, Atlas, 2D query and authoring runtime" ${nexora_2d_default})
if(NEXORA_HEADLESS OR NEXORA_SHIPPING_PROFILE STREQUAL "Dedicated")
  set(NEXORA_ENABLE_2D OFF CACHE BOOL "Build 2D engine capabilities" FORCE)
endif()
if(NEXORA_ENABLE_2D AND (NOT NEXORA_ENABLE_ASSET_PIPELINE OR NOT NEXORA_ENABLE_WINDOW_PRESENTATION))
  message(FATAL_ERROR "NEXORA_ENABLE_2D requires Asset Pipeline and Window Presentation")
endif()
option(NEXORA_ENABLE_PHYSICS_2D "Build optional Box2D rigid-body simulation" ${NEXORA_ENABLE_2D})
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake/Modules")

include(NexoraBuildConfig)
include(NexoraFeatures)
include(NexoraModuleGraph)
include(NexoraSlang)
include(NexoraMimalloc)
include(NexoraZigTests)

# Fetch mimalloc before nexora_configure_build() applies our warnings-as-errors
# flags directory-wide; mimalloc's own C sources aren't -Wpedantic clean.
nexora_configure_mimalloc()

nexora_configure_build()
nexora_declare_features()
nexora_validate_module_graph("${CMAKE_CURRENT_SOURCE_DIR}/Config/Modules/modules.json")
nexora_configure_slang()
include(NexoraWorkGraphsDxc)
nexora_configure_work_graphs()

if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
  include(FetchContent)
  FetchContent_Declare(
    nexora_imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.1-docking
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(nexora_imgui)
endif()

if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND AND
   (WIN32 OR (UNIX AND NOT APPLE)))
  include(FetchContent)
  set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    nexora_vulkan_headers
    GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
    GIT_TAG v1.3.296
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(nexora_vulkan_headers)
  set(NEXORA_VULKAN_INCLUDE_DIR
      "${nexora_vulkan_headers_SOURCE_DIR}/include"
      CACHE INTERNAL "Vulkan header include directory")
endif()

if(NEXORA_ENABLE_RUNTIME_TEXT AND (NEXORA_HEADLESS OR NOT NEXORA_ENABLE_WINDOW_PRESENTATION))
  message(FATAL_ERROR "NEXORA_ENABLE_RUNTIME_TEXT requires client Runtime and Window Presentation")
endif()
if(NEXORA_ENABLE_MEDIA_STREAMING AND (NEXORA_HEADLESS OR NOT NEXORA_ENABLE_PRESENTATION))
  message(FATAL_ERROR "NEXORA_ENABLE_MEDIA_STREAMING requires client Runtime Presentation")
endif()

# Resolve CTest's default BUILD_TESTING before modules compile test-only interfaces.
include(CTest)

add_subdirectory(Engine/Foundation)
if(NEXORA_ENABLE_CRYPTOGRAPHY)
  add_subdirectory(Engine/Cryptography)
endif()
add_subdirectory(Engine/Core)
if(NEXORA_ENABLE_PHYSICS_2D)
  add_subdirectory(Engine/Physics2D)
endif()
add_subdirectory(Engine/AI)
if(NEXORA_ENABLE_NAVMESH_COOK)
  add_subdirectory(Engine/NavMeshCook)
endif()
if(NEXORA_ENABLE_AI_ONNX)
  add_subdirectory(Engine/AIInference)
endif()
if(NEXORA_ENABLE_ANIMATION_V2)
  add_subdirectory(Engine/Animation)
endif()
if(NEXORA_ENABLE_POSE_SEARCH)
  add_subdirectory(Engine/PoseSearch)
endif()
if(NEXORA_ENABLE_MOTION_MATCHING)
  add_subdirectory(Engine/MotionMatching)
endif()
if(NEXORA_ENABLE_NETWORK)
  add_subdirectory(Engine/Network)
endif()
if(NEXORA_ENABLE_WINDOW_PRESENTATION)
  add_subdirectory(Engine/Window)
endif()
if(NOT NEXORA_HEADLESS)
  add_subdirectory(Engine/RHI)
  if(NEXORA_ENABLE_GPU_SKINNING)
    add_subdirectory(Engine/GpuSkinning)
  endif()
  if(NEXORA_ENABLE_WINDOW_PRESENTATION)
    add_subdirectory(Engine/Presentation)
  endif()
  add_subdirectory(Engine/Renderer)
  add_subdirectory(Engine/Runtime)
  if(NEXORA_ENABLE_AUDIO_PLAYBACK)
    add_subdirectory(Engine/AudioPlayback)
  endif()
  if(NEXORA_ENABLE_RUNTIME_TEXT)
    add_subdirectory(Engine/RuntimeText)
  endif()
  if(NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT)
    add_subdirectory(Engine/RuntimeTextLayout)
  endif()
  if(NEXORA_ENABLE_MEDIA_STREAMING)
    add_subdirectory(Engine/MediaStreaming)
  endif()
  if(NEXORA_ENABLE_MEDIA_DECODER)
    add_subdirectory(Engine/MediaDecoder)
  endif()
  if(NEXORA_ENABLE_2D)
    add_subdirectory(Engine/TwoD)
    add_subdirectory(Tools/TwoD)
  endif()
  if(NEXORA_ENABLE_AI_RUNTIME_BRIDGE)
    add_subdirectory(Engine/AIIntegration)
  endif()
  if(NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE)
    add_subdirectory(Engine/AnimationIntegration)
  endif()
  if(NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE)
    add_subdirectory(Engine/MotionMatchingIntegration)
  endif()
  if(NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE)
    add_subdirectory(Engine/NetworkIntegration)
  endif()
  if(NEXORA_ENABLE_EDITOR)
    add_subdirectory(Engine/Editor)
    if(NEXORA_BUILD_COMMAND_HOST)
      add_subdirectory(Tools/CLI)
    endif()
    if(NEXORA_FEATURE_SCALAR_MATERIAL_TOOL)
      add_subdirectory(Plugins/ScalarMaterial)
    endif()
    if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
      add_subdirectory(Engine/EditorImGui)
    endif()
    add_subdirectory(Apps/Editor)
  endif()
  add_subdirectory(Apps/Host)
  if(NEXORA_ENABLE_2D)
    add_subdirectory(Apps/TwoDPlayer)
  endif()
  if(NEXORA_BUILD_PROJECT_PLAYER)
    add_subdirectory(Apps/ProjectPlayer)
  endif()
endif()
if(NEXORA_ENABLE_MEDIA_ENCODER)
  add_subdirectory(Engine/MediaEncoder)
endif()
if(NEXORA_ENABLE_DEDICATED_SERVER)
  if(NOT NEXORA_ENABLE_NETWORK)
    message(FATAL_ERROR "NEXORA_ENABLE_DEDICATED_SERVER requires NEXORA_ENABLE_NETWORK")
  endif()
  add_subdirectory(Apps/DedicatedServer)
endif()

if(NEXORA_ENABLE_ZIG_GAMEPLAY)
  add_subdirectory(Gameplay/Zig)
  if(NEXORA_BUILD_SHOWCASE)
    add_subdirectory(Apps/Showcase)
  endif()
endif()

if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_subdirectory(Tests/Foundation)
  if(NEXORA_ENABLE_PHYSICS_2D)
    add_subdirectory(Tests/Physics2D)
  endif()
  if(NEXORA_ENABLE_CRYPTOGRAPHY)
    add_subdirectory(Tests/Cryptography)
  endif()
  add_subdirectory(Tests/Core)
  add_subdirectory(Tests/AI)
  add_subdirectory(Tests/NavMeshCook)
  add_subdirectory(Tests/PoseSearch)
  add_subdirectory(Tests/Animation)
  add_subdirectory(Tests/MotionMatching)
  add_subdirectory(Tests/MediaDecoder)
  add_subdirectory(Tests/MediaEncoder)
  add_subdirectory(Tests/RuntimeTextLayout)
  add_subdirectory(Tests/AudioPlayback)
  add_subdirectory(Tests/GpuSkinning)
  if(NEXORA_ENABLE_NETWORK)
    add_subdirectory(Tests/Network)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      add_subdirectory(Tests/Hardening)
    endif()
  endif()
  if(NEXORA_ENABLE_WINDOW_PRESENTATION)
    add_subdirectory(Tests/WindowPresentation)
  endif()
  if(NOT NEXORA_HEADLESS)
    add_subdirectory(Tests/API)
    add_subdirectory(Tests/Renderer)
    add_subdirectory(Tests/Runtime)
    if(NEXORA_ENABLE_RUNTIME_TEXT)
      add_subdirectory(Tests/RuntimeText)
    endif()
    if(NEXORA_ENABLE_MEDIA_STREAMING)
      add_subdirectory(Tests/MediaStreaming)
    endif()
    if(NEXORA_ENABLE_2D)
      add_subdirectory(Tests/TwoD)
    endif()
    if(NEXORA_ENABLE_EDITOR)
      add_subdirectory(Tests/Editor)
      if(TARGET NexoraCommandHost)
        set(nexora_cli_test_flags)
        if(TARGET Nexora::TwoD AND TARGET Nexora::Physics2D)
          list(APPEND nexora_cli_test_flags --physics)
        endif()
        add_test(NAME cli.commands_and_mcp
          COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/Tools/CLI/TestCommands.py"
                  "$<TARGET_FILE:NexoraCommandHost>" ${nexora_cli_test_flags})
        set_tests_properties(cli.commands_and_mcp PROPERTIES TIMEOUT 180)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_PROJECT_PLAYER_NATIVE
           AND TARGET NexoraProjectPlayer AND NEXORA_ENABLE_NATIVE_BACKENDS
           AND NEXORA_ENABLE_VULKAN_BACKEND AND NEXORA_PLAYER_XVFB)
          set(nexora_cli_font "")
          if(TARGET Nexora::RuntimeText)
            if(NEXORA_RUNTIME_TEXT_TEST_FONT)
              set(nexora_cli_font "${NEXORA_RUNTIME_TEXT_TEST_FONT}")
            elseif(NEXORA_RUNTIME_TEXT_DISCOVERED_TEST_FONT)
              set(nexora_cli_font "${NEXORA_RUNTIME_TEXT_DISCOVERED_TEST_FONT}")
            endif()
          endif()
          add_test(NAME cli.controlled_player
            COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/Tools/CLI/TestControlledPlayer.py"
                    "$<TARGET_FILE:NexoraCommandHost>" "$<TARGET_FILE:NexoraProjectPlayer>"
                    "${NEXORA_PLAYER_XVFB}" "${nexora_cli_font}")
          set_tests_properties(cli.controlled_player PROPERTIES TIMEOUT 180 LABELS "vulkan;virtual-display")
        endif()
      endif()
      if(NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL)
        add_subdirectory(Tests/EditorImGui)
      endif()
    endif()
  endif()
  add_test(
    NAME build.module_graph
    COMMAND "${CMAKE_COMMAND}" -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Build/ValidateModuleGraph.cmake")
  add_test(
    NAME build.editor_target_evidence
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Editor/TestEditorTargetEvidence.py")
  add_test(
    NAME build.shader_contract
    COMMAND "${CMAKE_COMMAND}" -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Build/ValidateShaderContract.cmake")
  add_test(
    NAME build.plugin_manifests
    COMMAND "${CMAKE_COMMAND}" -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Build/ValidatePluginManifests.cmake")
  add_test(
    NAME build.showcase_package
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Package/TestPackageShowcase.py")
  add_test(
    NAME build.showcase_package_launch_safety
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Package/TestLaunchShowcasePackage.py")
  add_test(
    NAME build.v2_migration_scanner
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Migration/TestScanV1Project.py")
  add_test(
    NAME build.v2_production_toolchain
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestNexoraTool.py")
  add_test(
    NAME build.shared_ddc_service
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestSharedDdc.py")
  set_tests_properties(build.shared_ddc_service PROPERTIES TIMEOUT 60)
  add_test(
    NAME build.distributed_cook_workers
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestDistributedBuild.py")
  set_tests_properties(build.distributed_cook_workers PROPERTIES TIMEOUT 60)
  add_test(NAME build.distributed_cook_failure_evidence COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestDistributedBuildEvidence.py")
  set_tests_properties(build.distributed_cook_failure_evidence PROPERTIES TIMEOUT 30)
  add_test(NAME build.distributed_cook_failure_retention COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestDistributedBuildFailureRetention.py")
  set_tests_properties(build.distributed_cook_failure_retention PROPERTIES TIMEOUT 60)
  add_test(NAME build.hlod_mesh_workers COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestProductionExecutors.py" hlod)
  add_test(NAME build.shader_compile_workers COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestProductionExecutors.py" shader)
  set_tests_properties(build.hlod_mesh_workers build.shader_compile_workers PROPERTIES TIMEOUT 60)
  set_tests_properties(build.shader_compile_workers PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME build.signed_liveops COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Production/TestSignedLiveOps.py")
  set_tests_properties(build.signed_liveops PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
endif()
