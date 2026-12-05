include(NexoraTarget)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(NexoraD3D12AdapterPolicyTests D3D12AdapterPolicyTests.cpp)
target_link_libraries(NexoraD3D12AdapterPolicyTests PRIVATE Nexora::RHI)
nexora_apply_defaults(NexoraD3D12AdapterPolicyTests)
add_test(NAME renderer.d3d12_adapter_policy COMMAND NexoraD3D12AdapterPolicyTests)
set_tests_properties(renderer.d3d12_adapter_policy PROPERTIES TIMEOUT 120)
if(WIN32 AND NEXORA_ENABLE_NATIVE_BACKENDS)
  target_compile_definitions(NexoraD3D12AdapterPolicyTests PRIVATE NEXORA_TEST_D3D12_ADAPTER_NATIVE=1)
endif()
if(NEXORA_ENABLE_D3D12_PREVIEW)
  add_executable(NexoraD3D12AdapterPreviewTests D3D12AdapterPolicyTests.cpp)
  target_link_libraries(NexoraD3D12AdapterPreviewTests PRIVATE Nexora::RHI)
  target_compile_definitions(NexoraD3D12AdapterPreviewTests PRIVATE
    NEXORA_TEST_D3D12_ADAPTER_NATIVE=1 NEXORA_TEST_D3D12_ADAPTER_PREVIEW=1)
  nexora_apply_defaults(NexoraD3D12AdapterPreviewTests)
  set_target_properties(NexoraD3D12AdapterPreviewTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/adapter-preview-runtime")
  add_custom_command(TARGET NexoraD3D12AdapterPreviewTests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:NexoraD3D12AdapterPreviewTests> "$<TARGET_FILE_DIR:NexoraD3D12AdapterPreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NEXORA_D3D12_PREVIEW_ROOT}/warp/build/native/bin/x64/d3d10warp.dll" "$<TARGET_FILE_DIR:NexoraD3D12AdapterPreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NEXORA_D3D12_PREVIEW_ROOT}/agility/build/native/bin/x64" "$<TARGET_FILE_DIR:NexoraD3D12AdapterPreviewTests>/Agility"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_test(NAME renderer.d3d12_adapter_preview COMMAND NexoraD3D12AdapterPreviewTests)
  set_tests_properties(renderer.d3d12_adapter_preview PROPERTIES TIMEOUT 120
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:NexoraD3D12AdapterPreviewTests>"
    ENVIRONMENT "NEXORA_D3D12_PREVIEW_SDK_PATH=./Agility/")
endif()
add_executable(NexoraSubmissionGpuTimingTests SubmissionGpuTimingTests.cpp)
target_link_libraries(NexoraSubmissionGpuTimingTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraSubmissionGpuTimingTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraSubmissionGpuTimingTests)
add_test(NAME renderer.submission_gpu_timing COMMAND NexoraSubmissionGpuTimingTests)
set_tests_properties(renderer.submission_gpu_timing PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_NATIVE_BACKENDS AND (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  target_compile_definitions(NexoraSubmissionGpuTimingTests PRIVATE NEXORA_TEST_NATIVE_GPU_TIMING=1)
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraSubmissionGpuTimingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    if(WIN32)
      set(timing_environment
        "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
        "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}")
    elseif(APPLE)
      set(timing_environment
        "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}")
    else()
      set(timing_environment
        "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}")
    endif()
    set_property(TEST renderer.submission_gpu_timing APPEND PROPERTY ENVIRONMENT
      ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
endif()

add_test(NAME renderer.metal_source_contract
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/MetalSourceContract.py"
          "${CMAKE_SOURCE_DIR}/Engine/RHI/src/MetalDevice.mm")
add_test(NAME renderer.indirect_range_source_contract
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/IndirectRangeSourceContract.py"
          "${CMAKE_SOURCE_DIR}/Engine/RHI/src/ValidationDevice.cpp"
          "${CMAKE_SOURCE_DIR}/Engine/RHI/src/VulkanDevice.cpp"
          "${CMAKE_SOURCE_DIR}/Engine/RHI/src/D3D12Device.cpp"
          "${CMAKE_SOURCE_DIR}/Engine/RHI/src/MetalDevice.mm")
add_executable(NexoraDxilArtifactTests DxilArtifactTests.cpp)
target_link_libraries(NexoraDxilArtifactTests PRIVATE Nexora::RHI)
if(WIN32)
  target_compile_definitions(NexoraDxilArtifactTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraDxilArtifactTests)
add_test(NAME renderer.dxil_artifact_readiness COMMAND NexoraDxilArtifactTests)
if(WIN32 AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG)
  add_dependencies(NexoraDxilArtifactTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.dxil_artifact_readiness APPEND PROPERTY ENVIRONMENT
    "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
    "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
    "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}"
    "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

add_executable(NexoraRendererTests RendererTests.cpp)
target_link_libraries(NexoraRendererTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraRendererTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraRendererTests)
add_test(NAME renderer.contracts COMMAND NexoraRendererTests)

add_executable(NexoraRenderGraphBufferTests RenderGraphBufferTests.cpp)
target_link_libraries(NexoraRenderGraphBufferTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraRenderGraphBufferTests)
add_test(NAME renderer.graph_buffer_dependencies COMMAND NexoraRenderGraphBufferTests)

add_executable(NexoraParallelRenderGraphTests ParallelRenderGraphTests.cpp)
target_link_libraries(NexoraParallelRenderGraphTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraParallelRenderGraphTests)
add_test(NAME renderer.parallel_graph_recording COMMAND NexoraParallelRenderGraphTests)
set_tests_properties(renderer.parallel_graph_recording PROPERTIES TIMEOUT 60)

add_executable(NexoraGraphicsCapabilityTests GraphicsCapabilityTests.cpp)
target_link_libraries(NexoraGraphicsCapabilityTests PRIVATE Nexora::Renderer)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET Nexora::Window)
  find_package(X11 REQUIRED)
  target_include_directories(NexoraGraphicsCapabilityTests PRIVATE ${X11_INCLUDE_DIR})
  target_compile_definitions(NexoraGraphicsCapabilityTests PRIVATE NEXORA_TEST_X11_HEADERS=1)
endif()
nexora_apply_defaults(NexoraGraphicsCapabilityTests)
add_test(NAME renderer.graphics_capabilities COMMAND NexoraGraphicsCapabilityTests)

add_executable(NexoraSceneFrameTests SceneFrameTests.cpp)
target_link_libraries(NexoraSceneFrameTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraSceneFrameTests)
add_test(NAME renderer.scene_frame_contracts COMMAND NexoraSceneFrameTests)

add_executable(NexoraMaterialTests MaterialTests.cpp)
target_link_libraries(NexoraMaterialTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraMaterialTests)
add_test(NAME renderer.material_contracts COMMAND NexoraMaterialTests)

add_executable(NexoraGoldenImageTests GoldenImageTests.cpp)
target_link_libraries(NexoraGoldenImageTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraGoldenImageTests)
add_test(NAME renderer.golden_image_acceptance COMMAND NexoraGoldenImageTests)

add_executable(NexoraGPUSceneTests GPUSceneTests.cpp)
target_link_libraries(NexoraGPUSceneTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraGPUSceneTests)
add_test(NAME renderer.v2_gpu_scene COMMAND NexoraGPUSceneTests)

add_executable(NexoraGPUDrivenTests GPUDrivenPipelineTests.cpp)
target_link_libraries(NexoraGPUDrivenTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraGPUDrivenTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraGPUDrivenTests)
add_test(NAME renderer.v2_gpu_driven COMMAND NexoraGPUDrivenTests)
if(APPLE AND NEXORA_ENABLE_NATIVE_BACKENDS)
  set_tests_properties(renderer.v2_gpu_driven PROPERTIES LABELS "metal;native-acceptance")
endif()

if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND AND NOT APPLE)
  add_executable(NexoraVulkanTextureRecordingTests VulkanTextureRecordingTests.cpp)
  target_link_libraries(NexoraVulkanTextureRecordingTests PRIVATE Nexora::Renderer)
  if(WIN32)
    target_compile_definitions(NexoraVulkanTextureRecordingTests PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  nexora_apply_defaults(NexoraVulkanTextureRecordingTests)
  add_test(NAME renderer.vulkan_texture_recording COMMAND NexoraVulkanTextureRecordingTests)
  add_test(NAME renderer.vulkan_graphics_resource_reuse COMMAND NexoraVulkanTextureRecordingTests --resource-reuse)
  set_tests_properties(renderer.vulkan_texture_recording renderer.vulkan_graphics_resource_reuse PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "vulkan;native-acceptance")
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraVulkanTextureRecordingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    set_property(TEST renderer.vulkan_texture_recording renderer.vulkan_graphics_resource_reuse APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
  add_executable(NexoraVulkanDescriptorIsolationTests VulkanDescriptorIsolationTests.cpp)
  target_link_libraries(NexoraVulkanDescriptorIsolationTests PRIVATE Nexora::Renderer)
  if(WIN32)
    target_compile_definitions(NexoraVulkanDescriptorIsolationTests PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  nexora_apply_defaults(NexoraVulkanDescriptorIsolationTests)
  add_test(NAME renderer.vulkan_descriptor_isolation COMMAND NexoraVulkanDescriptorIsolationTests)
  add_test(NAME renderer.vulkan_recording_gpu_timing COMMAND NexoraVulkanDescriptorIsolationTests --gpu-timing)
  add_test(NAME renderer.vulkan_recording_resource_reuse COMMAND NexoraVulkanDescriptorIsolationTests --resource-reuse)
  add_test(NAME renderer.vulkan_recording_benchmark COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RecordingBenchmarkReport.py" "$<TARGET_FILE:NexoraVulkanDescriptorIsolationTests>")
  add_test(NAME renderer.vulkan_recording_benchmark_reuse COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RecordingBenchmarkReport.py" "$<TARGET_FILE:NexoraVulkanDescriptorIsolationTests>" --reuse)
  set_tests_properties(renderer.vulkan_descriptor_isolation renderer.vulkan_recording_gpu_timing renderer.vulkan_recording_resource_reuse renderer.vulkan_recording_benchmark renderer.vulkan_recording_benchmark_reuse PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "vulkan;native-acceptance")
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraVulkanDescriptorIsolationTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    set_property(TEST renderer.vulkan_descriptor_isolation renderer.vulkan_recording_gpu_timing renderer.vulkan_recording_resource_reuse renderer.vulkan_recording_benchmark renderer.vulkan_recording_benchmark_reuse APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
endif()

# One pixel/failure/lifetime oracle for all native color-target recording paths.
if(NEXORA_ENABLE_NATIVE_BACKENDS AND (WIN32 OR APPLE))
  if(WIN32)
    set(graphics_backend d3d12)
    set(graphics_definition NEXORA_TEST_D3D12=1 _CRT_SECURE_NO_WARNINGS)
    set(graphics_environment
      "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
      "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}")
  else()
    set(graphics_backend metal)
    set(graphics_definition NEXORA_TEST_METAL=1)
    set(graphics_environment
      "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}")
  endif()
  add_executable(NexoraNativeTextureRecordingTests VulkanTextureRecordingTests.cpp)
  target_link_libraries(NexoraNativeTextureRecordingTests PRIVATE Nexora::Renderer)
  target_compile_definitions(NexoraNativeTextureRecordingTests PRIVATE ${graphics_definition})
  nexora_apply_defaults(NexoraNativeTextureRecordingTests)
  add_test(NAME renderer.${graphics_backend}_texture_recording COMMAND NexoraNativeTextureRecordingTests)
  if(WIN32)
    add_test(NAME renderer.d3d12_graphics_enhanced_barriers COMMAND NexoraNativeTextureRecordingTests --enhanced-barriers)
    set_tests_properties(renderer.d3d12_graphics_enhanced_barriers PROPERTIES
      SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "d3d12;native-acceptance")
    if(NEXORA_ENABLE_SLANG)
      set_property(TEST renderer.d3d12_graphics_enhanced_barriers APPEND PROPERTY ENVIRONMENT
        ${graphics_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
    endif()
  endif()
  set_tests_properties(renderer.${graphics_backend}_texture_recording PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "${graphics_backend};native-acceptance")
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraNativeTextureRecordingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    set_property(TEST renderer.${graphics_backend}_texture_recording APPEND PROPERTY ENVIRONMENT
      ${graphics_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
endif()

# Share the same workload and failure/CPU oracle across native Vulkan and D3D12.
if(NEXORA_ENABLE_NATIVE_BACKENDS AND WIN32)
  add_executable(NexoraD3D12RecordingIsolationTests VulkanDescriptorIsolationTests.cpp)
  target_link_libraries(NexoraD3D12RecordingIsolationTests PRIVATE Nexora::Renderer)
  target_compile_definitions(NexoraD3D12RecordingIsolationTests PRIVATE
    NEXORA_TEST_D3D12=1 _CRT_SECURE_NO_WARNINGS)
  nexora_apply_defaults(NexoraD3D12RecordingIsolationTests)
  add_test(NAME renderer.d3d12_recording_isolation COMMAND NexoraD3D12RecordingIsolationTests)
  add_test(NAME renderer.d3d12_recording_gpu_timing COMMAND NexoraD3D12RecordingIsolationTests --gpu-timing)
  add_test(NAME renderer.d3d12_recording_enhanced_barriers COMMAND NexoraD3D12RecordingIsolationTests --enhanced-barriers)
  add_test(NAME renderer.d3d12_recording_benchmark COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RecordingBenchmarkReport.py" "$<TARGET_FILE:NexoraD3D12RecordingIsolationTests>")
  set_tests_properties(renderer.d3d12_recording_isolation renderer.d3d12_recording_gpu_timing renderer.d3d12_recording_benchmark renderer.d3d12_recording_enhanced_barriers PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "d3d12;native-acceptance")
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraD3D12RecordingIsolationTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    set_property(TEST renderer.d3d12_recording_isolation renderer.d3d12_recording_gpu_timing renderer.d3d12_recording_benchmark renderer.d3d12_recording_enhanced_barriers APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
endif()

if(NEXORA_ENABLE_NATIVE_BACKENDS AND APPLE)
  add_executable(NexoraMetalRecordingIsolationTests VulkanDescriptorIsolationTests.cpp)
  target_link_libraries(NexoraMetalRecordingIsolationTests PRIVATE Nexora::Renderer)
  target_compile_definitions(NexoraMetalRecordingIsolationTests PRIVATE NEXORA_TEST_METAL=1)
  nexora_apply_defaults(NexoraMetalRecordingIsolationTests)
  add_test(NAME renderer.metal_recording_isolation COMMAND NexoraMetalRecordingIsolationTests)
  add_test(NAME renderer.metal_recording_gpu_timing COMMAND NexoraMetalRecordingIsolationTests --gpu-timing)
  add_test(NAME renderer.metal_recording_benchmark COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RecordingBenchmarkReport.py" "$<TARGET_FILE:NexoraMetalRecordingIsolationTests>")
  add_test(NAME renderer.metal_missing_compute_artifact
    COMMAND NexoraMetalRecordingIsolationTests --missing-compute-artifact)
  set_tests_properties(renderer.metal_missing_compute_artifact PROPERTIES
    TIMEOUT 30 LABELS "metal;native-acceptance"
    ENVIRONMENT "NEXORA_SLANG_COMPUTE_METAL_PATH=${CMAKE_CURRENT_BINARY_DIR}/missing-GPUDriven.metal")
  set_tests_properties(renderer.metal_recording_isolation renderer.metal_recording_gpu_timing renderer.metal_recording_benchmark PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 120 LABELS "metal;native-acceptance")
  if(NEXORA_ENABLE_SLANG)
    add_dependencies(NexoraMetalRecordingIsolationTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    set_property(TEST renderer.metal_missing_compute_artifact APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}")
    set_property(TEST renderer.metal_recording_isolation renderer.metal_recording_gpu_timing renderer.metal_recording_benchmark APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  endif()
endif()

if(NEXORA_ENABLE_SLANG)
  add_executable(NexoraShaderReflectionContractTests ShaderReflectionCrossCompileTests.cpp)
  target_link_libraries(NexoraShaderReflectionContractTests PRIVATE Nexora::RHI)
  nexora_apply_defaults(NexoraShaderReflectionContractTests)
  add_dependencies(NexoraShaderReflectionContractTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  # DXIL is only produced on Windows (see CMake/Modules/NexoraSlang.cmake);
  # NEXORA_SLANG_DXIL_OUTPUT is empty elsewhere, so DXIL_ARTIFACT is left
  # undefined rather than passed as an empty path.
  set(shader_crosscompile_args
    "-DROOT=${PROJECT_SOURCE_DIR}"
    "-DCANONICAL_REFLECTION=${NEXORA_SLANG_CANONICAL_REFLECTION}"
    "-DSPIRV_ARTIFACT=${NEXORA_SLANG_SPIRV_OUTPUT}"
    "-DMETAL_ARTIFACT=${NEXORA_SLANG_METAL_OUTPUT}"
    "-DCOMPUTE_METAL_ARTIFACT=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}"
    "-DCOMMON_SPIRV_ARTIFACT=${NEXORA_SLANG_COMMON_SPIRV_OUTPUT}"
    "-DCOMMON_METAL_ARTIFACT=${NEXORA_SLANG_COMMON_METAL_OUTPUT}"
    "-DSHADER_LIBRARY_SPIRV_ARTIFACT=${NEXORA_SLANG_LIBRARY_SPIRV_OUTPUT}"
    "-DSHADER_LIBRARY_METAL_ARTIFACT=${NEXORA_SLANG_LIBRARY_METAL_OUTPUT}"
    "-DPBR_SPIRV_ARTIFACT=${NEXORA_SLANG_PBR_SPIRV_OUTPUT}"
    "-DPBR_METAL_ARTIFACT=${NEXORA_SLANG_PBR_METAL_OUTPUT}"
    "-DUI_SPIRV_ARTIFACT=${NEXORA_SLANG_UI_SPIRV_OUTPUT}"
    "-DUI_METAL_ARTIFACT=${NEXORA_SLANG_UI_METAL_OUTPUT}"
    "-DREFLECTION_VERIFIER=$<TARGET_FILE:NexoraShaderReflectionContractTests>")
  if(NEXORA_SLANG_DXIL_OUTPUT)
    list(APPEND shader_crosscompile_args "-DDXIL_ARTIFACT=${NEXORA_SLANG_DXIL_OUTPUT}")
    list(APPEND shader_crosscompile_args
      "-DCOMMON_DXIL_ARTIFACT=${NEXORA_SLANG_COMMON_DXIL_OUTPUT}")
    list(APPEND shader_crosscompile_args
      "-DSHADER_LIBRARY_DXIL_ARTIFACT=${NEXORA_SLANG_LIBRARY_DXIL_OUTPUT}"
      "-DPBR_DXIL_ARTIFACT=${NEXORA_SLANG_PBR_DXIL_OUTPUT}"
      "-DUI_DXIL_ARTIFACT=${NEXORA_SLANG_UI_DXIL_OUTPUT}")
  endif()
  add_test(
    NAME build.shader_crosscompile
    COMMAND "${CMAKE_COMMAND}" ${shader_crosscompile_args}
            -P "${PROJECT_SOURCE_DIR}/Tools/Build/ValidateShaderCrossCompile.cmake")
  if(NEXORA_ENABLE_NATIVE_BACKENDS)
    set_property(TEST renderer.contracts APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
      "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
    if(WIN32)
      set_property(TEST renderer.contracts APPEND PROPERTY ENVIRONMENT
        "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
        "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}")
    endif()
    if(WIN32)
      set_property(TEST renderer.v2_gpu_driven APPEND PROPERTY ENVIRONMENT
        "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}"
        "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
    endif()
    if(APPLE)
      set_property(TEST renderer.v2_gpu_driven APPEND PROPERTY ENVIRONMENT
        "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}"
        "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
    endif()
    # VulkanDevice's constructor requires NEXORA_SLANG_SPIRV_PATH (it loads the
    # compiled shader module unconditionally), so TestNormalPathOnVulkan in
    # GPUDrivenPipelineTests.cpp needs the same environment renderer.contracts
    # gets, or CreateDevice(Vulkan) throws immediately and IsBackendAvailable
    # silently reports Vulkan as absent -- the test would then skip instead of
    # actually exercising the real GPU-driven dispatch/indirect-draw path.
    if(NEXORA_ENABLE_VULKAN_BACKEND AND NOT APPLE)
      set_property(TEST renderer.v2_gpu_driven APPEND PROPERTY ENVIRONMENT
        "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
        "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
      # Linux software-rasterizer (Mesa lavapipe) golden only; other backends keep target-host baselines.
      add_executable(NexoraVulkanGoldenTests VulkanGoldenTests.cpp)
      target_link_libraries(NexoraVulkanGoldenTests PRIVATE Nexora::Renderer)
      target_compile_definitions(NexoraVulkanGoldenTests PRIVATE
        "NEXORA_GOLDEN_BASELINE=\"${CMAKE_CURRENT_SOURCE_DIR}/Golden/triangle_vulkan_lavapipe_64x64.rgba\"")
      nexora_apply_defaults(NexoraVulkanGoldenTests)
      add_test(NAME renderer.vulkan_golden_triangle COMMAND NexoraVulkanGoldenTests)
      set_property(TEST renderer.vulkan_golden_triangle APPEND PROPERTY ENVIRONMENT
        "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
        "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
    endif()
  endif()
endif()

add_executable(NexoraEnhancedBarrierProjectionTests EnhancedBarrierProjectionTests.cpp)
target_link_libraries(NexoraEnhancedBarrierProjectionTests PRIVATE Nexora::RHI)
target_include_directories(NexoraEnhancedBarrierProjectionTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/RHI/src")
nexora_apply_defaults(NexoraEnhancedBarrierProjectionTests)
add_test(NAME renderer.enhanced_barrier_projection COMMAND NexoraEnhancedBarrierProjectionTests)

# Real bounded native patches and baked fallback, plus always-portable metadata/admission tests.
add_executable(NexoraTessellationTests TessellationTests.cpp)
target_link_libraries(NexoraTessellationTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraTessellationTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraTessellationTests)
add_test(NAME renderer.tessellation COMMAND NexoraTessellationTests)
set_tests_properties(renderer.tessellation PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS)
  add_dependencies(NexoraTessellationTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.tessellation APPEND PROPERTY ENVIRONMENT "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  if(WIN32)
    set_property(TEST renderer.tessellation APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
      "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}"
      "NEXORA_SLANG_TESSELLATION_CONTROL_DXIL_PATH=${NEXORA_SLANG_TESSELLATION_CONTROL_DXIL_OUTPUT}"
      "NEXORA_SLANG_TESSELLATION_EVALUATION_DXIL_PATH=${NEXORA_SLANG_TESSELLATION_EVALUATION_DXIL_OUTPUT}"
      "NEXORA_SLANG_PRETESSELLATED_DXIL_PATH=${NEXORA_SLANG_PRETESSELLATED_DXIL_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_TESSELLATION=1")
  elseif(APPLE)
    set_property(TEST renderer.tessellation APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}"
      "NEXORA_SLANG_PRETESSELLATED_METAL_PATH=${NEXORA_SLANG_PRETESSELLATED_METAL_OUTPUT}")
  elseif(NEXORA_ENABLE_VULKAN_BACKEND)
    set_property(TEST renderer.tessellation APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
      "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
      "NEXORA_SLANG_TESSELLATION_SPIRV_PATH=${NEXORA_SLANG_TESSELLATION_SPIRV_OUTPUT}"
      "NEXORA_SLANG_PRETESSELLATED_SPIRV_PATH=${NEXORA_SLANG_PRETESSELLATED_SPIRV_OUTPUT}"
      "NEXORA_REQUIRE_NATIVE_TESSELLATION=1")
  endif()
endif()

add_executable(NexoraShadingRateTests ShadingRateTests.cpp)
target_link_libraries(NexoraShadingRateTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraShadingRateTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraShadingRateTests)
add_test(NAME renderer.shading_rate COMMAND NexoraShadingRateTests)
set_tests_properties(renderer.shading_rate PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraShadingRateTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.shading_rate APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

add_executable(NexoraMeshShaderTests MeshShaderTests.cpp)
target_link_libraries(NexoraMeshShaderTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraMeshShaderTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraMeshShaderTests)
add_test(NAME renderer.mesh_shader COMMAND NexoraMeshShaderTests)
set_tests_properties(renderer.mesh_shader PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraMeshShaderTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.mesh_shader APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  if(WIN32)
    set_property(TEST renderer.mesh_shader APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_MESH_DXIL_PATH=${NEXORA_SLANG_MESH_DXIL_OUTPUT}")
  endif()
endif()

if(WIN32 AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG)
  add_test(NAME renderer.shading_rate_enhanced_barriers COMMAND NexoraShadingRateTests --enhanced-barriers)
  add_test(NAME renderer.mesh_shader_enhanced_barriers COMMAND NexoraMeshShaderTests --enhanced-barriers)
  set_tests_properties(renderer.shading_rate_enhanced_barriers renderer.mesh_shader_enhanced_barriers
    PROPERTIES TIMEOUT 120 LABELS "d3d12;native-acceptance")
  set_property(TEST renderer.shading_rate_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  set_property(TEST renderer.mesh_shader_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1"
    "NEXORA_SLANG_MESH_DXIL_PATH=${NEXORA_SLANG_MESH_DXIL_OUTPUT}")
endif()

add_executable(NexoraWorkGraphTests WorkGraphTests.cpp)
target_link_libraries(NexoraWorkGraphTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraWorkGraphTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraWorkGraphTests)
add_test(NAME renderer.work_graph COMMAND NexoraWorkGraphTests)
set_tests_properties(renderer.work_graph PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraWorkGraphTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.work_graph APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()
if(NEXORA_ENABLE_D3D12_WORK_GRAPHS)
  add_test(NAME renderer.work_graph_enhanced_barriers COMMAND NexoraWorkGraphTests --enhanced-barriers)
  set_tests_properties(renderer.work_graph_enhanced_barriers PROPERTIES TIMEOUT 120 LABELS "d3d12;native-acceptance")
  set_property(TEST renderer.work_graph_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_dependencies(NexoraWorkGraphTests ${NEXORA_WORK_GRAPH_ARTIFACT_TARGET})
  set_property(TEST renderer.work_graph renderer.work_graph_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    "NEXORA_D3D12_WORK_GRAPH_DXIL_PATH=${NEXORA_WORK_GRAPH_DXIL_OUTPUT}"
    "NEXORA_D3D12_WORK_GRAPH_WRONG_ABI_DXIL_PATH=${NEXORA_WORK_GRAPH_WRONG_ABI_OUTPUT}")
endif()

add_executable(NexoraRayTracingTests RayTracingTests.cpp)
target_link_libraries(NexoraRayTracingTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraRayTracingTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraRayTracingTests)
add_test(NAME renderer.ray_tracing COMMAND NexoraRayTracingTests)
set_tests_properties(renderer.ray_tracing PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraRayTracingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  if(WIN32)
    set(ray_environment
      "NEXORA_SLANG_RAY_REFERENCE_DXIL_PATH=${NEXORA_SLANG_RAY_REFERENCE_DXIL_OUTPUT}"
      "NEXORA_SLANG_RAY_LIBRARY_DXIL_PATH=${NEXORA_SLANG_RAY_LIBRARY_OUTPUT}"
      "NEXORA_SLANG_RAY_QUERY_DXIL_PATH=${NEXORA_SLANG_RAY_QUERY_OUTPUT}"
      "NEXORA_SLANG_RAY_NEGATIVE_DXIL_PATH=${NEXORA_SLANG_RAY_NEGATIVE_OUTPUT}")
    add_test(NAME renderer.ray_tracing_enhanced_barriers COMMAND NexoraRayTracingTests --enhanced-barriers)
    set_tests_properties(renderer.ray_tracing_enhanced_barriers PROPERTIES TIMEOUT 120 LABELS "d3d12;native-acceptance")
    set_property(TEST renderer.ray_tracing_enhanced_barriers APPEND PROPERTY ENVIRONMENT
      ${timing_environment} ${ray_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  elseif(APPLE)
    set(ray_environment "NEXORA_SLANG_RAY_REFERENCE_METAL_PATH=${NEXORA_SLANG_RAY_REFERENCE_METAL_OUTPUT}")
  else()
    set(ray_environment "NEXORA_SLANG_RAY_REFERENCE_SPIRV_PATH=${NEXORA_SLANG_RAY_REFERENCE_SPIRV_OUTPUT}")
  endif()
  set_property(TEST renderer.ray_tracing APPEND PROPERTY ENVIRONMENT
    ${timing_environment} ${ray_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

if(NEXORA_ENABLE_D3D12_WORK_GRAPHS)
  add_dependencies(NexoraRayTracingTests ${NEXORA_WORK_GRAPH_ARTIFACT_TARGET})
  set_property(TEST renderer.ray_tracing renderer.ray_tracing_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    "NEXORA_D3D12_WORK_GRAPH_DXIL_PATH=${NEXORA_WORK_GRAPH_DXIL_OUTPUT}")
endif()

if(WIN32 AND NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS)
  get_property(ray_input_environment TEST renderer.ray_tracing PROPERTY ENVIRONMENT)
  foreach(ray_input_mode IN ITEMS legacy enhanced)
    set(ray_input_arguments --input-readback-self-check)
    set(ray_input_name renderer.ray_input_readback)
    if(ray_input_mode STREQUAL "enhanced")
      list(APPEND ray_input_arguments --enhanced-barriers)
      string(APPEND ray_input_name "_enhanced_barriers")
    endif()
    add_test(NAME ${ray_input_name} COMMAND NexoraRayTracingTests ${ray_input_arguments})
    set_tests_properties(${ray_input_name} PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77
      LABELS "d3d12;native-acceptance;diagnostics" ENVIRONMENT "${ray_input_environment}")
  endforeach()
endif()

add_executable(NexoraSamplerFeedbackTests SamplerFeedbackTests.cpp)
target_link_libraries(NexoraSamplerFeedbackTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraSamplerFeedbackTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraSamplerFeedbackTests)
add_test(NAME renderer.sampler_feedback COMMAND NexoraSamplerFeedbackTests)
set_tests_properties(renderer.sampler_feedback PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraSamplerFeedbackTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  if(WIN32)
    set(feedback_environment
      "NEXORA_SLANG_FEEDBACK_WRITE_DXIL_PATH=${NEXORA_SLANG_FEEDBACK_WRITE_OUTPUT}"
      "NEXORA_SLANG_FEEDBACK_PACK_DXIL_PATH=${NEXORA_SLANG_FEEDBACK_PACK_OUTPUT}"
      "NEXORA_SLANG_FEEDBACK_REFERENCE_DXIL_PATH=${NEXORA_SLANG_FEEDBACK_REFERENCE_DXIL_OUTPUT}"
      "NEXORA_SLANG_FEEDBACK_WRONG_IDENTITY_DXIL_PATH=${NEXORA_SLANG_RAY_QUERY_OUTPUT}")
    add_test(NAME renderer.sampler_feedback_enhanced_barriers COMMAND NexoraSamplerFeedbackTests --enhanced-barriers)
    set_tests_properties(renderer.sampler_feedback_enhanced_barriers PROPERTIES TIMEOUT 120 LABELS "d3d12;native-acceptance")
    set_property(TEST renderer.sampler_feedback_enhanced_barriers APPEND PROPERTY ENVIRONMENT
      ${timing_environment} ${feedback_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  elseif(APPLE)
    set(feedback_environment "NEXORA_SLANG_FEEDBACK_REFERENCE_METAL_PATH=${NEXORA_SLANG_FEEDBACK_REFERENCE_METAL_OUTPUT}")
  else()
    set(feedback_environment "NEXORA_SLANG_FEEDBACK_REFERENCE_SPIRV_PATH=${NEXORA_SLANG_FEEDBACK_REFERENCE_SPIRV_OUTPUT}")
  endif()
  set_property(TEST renderer.sampler_feedback APPEND PROPERTY ENVIRONMENT
    ${timing_environment} ${feedback_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

if(NEXORA_ENABLE_D3D12_WORK_GRAPHS)
  add_dependencies(NexoraSamplerFeedbackTests ${NEXORA_WORK_GRAPH_ARTIFACT_TARGET})
  set_property(TEST renderer.sampler_feedback renderer.sampler_feedback_enhanced_barriers APPEND PROPERTY ENVIRONMENT
    "NEXORA_D3D12_WORK_GRAPH_DXIL_PATH=${NEXORA_WORK_GRAPH_DXIL_OUTPUT}")
endif()

if(NEXORA_ENABLE_D3D12_PREVIEW)
  add_executable(NexoraModernShaderTests ModernShaderTests.cpp)
  target_compile_definitions(NexoraModernShaderTests PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(NexoraModernShaderTests PRIVATE Nexora::Renderer)
  nexora_apply_defaults(NexoraModernShaderTests)
  set_target_properties(NexoraModernShaderTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/preview-runtime")
  add_dependencies(NexoraModernShaderTests NexoraModernShaderArtifacts)
  add_custom_command(TARGET NexoraModernShaderTests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:NexoraModernShaderTests> "$<TARGET_FILE_DIR:NexoraModernShaderTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NEXORA_D3D12_PREVIEW_ROOT}/warp/build/native/bin/x64/d3d10warp.dll" "$<TARGET_FILE_DIR:NexoraModernShaderTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NEXORA_D3D12_PREVIEW_ROOT}/agility/build/native/bin/x64" "$<TARGET_FILE_DIR:NexoraModernShaderTests>/Agility"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_test(NAME renderer.modern_shaders_preview COMMAND NexoraModernShaderTests)
  set_tests_properties(renderer.modern_shaders_preview PROPERTIES TIMEOUT 180
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:NexoraModernShaderTests>"
    ENVIRONMENT "NEXORA_D3D12_PREVIEW_SDK_PATH=./Agility/;NEXORA_MODERN_LONG_VECTOR_DXIL_PATH=${PROJECT_BINARY_DIR}/Shaders/Modern/ModernLongVector.dxil;NEXORA_MODERN_LINEAR_ALGEBRA_DXIL_PATH=${PROJECT_BINARY_DIR}/Shaders/Modern/ModernLinearAlgebra.dxil;NEXORA_MODERN_GROUP_SHARED_DXIL_PATH=${PROJECT_BINARY_DIR}/Shaders/Modern/ModernGroupShared.dxil")
endif()

if(NEXORA_ENABLE_D3D12_PREVIEW AND NEXORA_ENABLE_SLANG)
  add_executable(NexoraSamplerFeedbackPreviewTests SamplerFeedbackTests.cpp)
  target_compile_definitions(NexoraSamplerFeedbackPreviewTests PRIVATE
    _CRT_SECURE_NO_WARNINGS NEXORA_TEST_FEEDBACK_PREVIEW=1)
  target_link_libraries(NexoraSamplerFeedbackPreviewTests PRIVATE Nexora::Renderer)
  nexora_apply_defaults(NexoraSamplerFeedbackPreviewTests)
  set_target_properties(NexoraSamplerFeedbackPreviewTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/feedback-preview-runtime")
  add_dependencies(NexoraSamplerFeedbackPreviewTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  add_custom_command(TARGET NexoraSamplerFeedbackPreviewTests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:NexoraSamplerFeedbackPreviewTests> "$<TARGET_FILE_DIR:NexoraSamplerFeedbackPreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NEXORA_D3D12_PREVIEW_ROOT}/warp/build/native/bin/x64/d3d10warp.dll" "$<TARGET_FILE_DIR:NexoraSamplerFeedbackPreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NEXORA_D3D12_PREVIEW_ROOT}/agility/build/native/bin/x64" "$<TARGET_FILE_DIR:NexoraSamplerFeedbackPreviewTests>/Agility"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_test(NAME renderer.sampler_feedback_preview COMMAND NexoraSamplerFeedbackPreviewTests)
  add_test(NAME renderer.sampler_feedback_preview_enhanced COMMAND NexoraSamplerFeedbackPreviewTests --enhanced-barriers)
  set_tests_properties(renderer.sampler_feedback_preview renderer.sampler_feedback_preview_enhanced PROPERTIES
    TIMEOUT 180 WORKING_DIRECTORY "$<TARGET_FILE_DIR:NexoraSamplerFeedbackPreviewTests>")
  set_property(TEST renderer.sampler_feedback_preview renderer.sampler_feedback_preview_enhanced PROPERTY ENVIRONMENT
    ${timing_environment} ${feedback_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1"
    "NEXORA_D3D12_PREVIEW_SDK_PATH=./Agility/")
  if(NEXORA_ENABLE_D3D12_WORK_GRAPHS)
    add_dependencies(NexoraSamplerFeedbackPreviewTests ${NEXORA_WORK_GRAPH_ARTIFACT_TARGET})
    set_property(TEST renderer.sampler_feedback_preview renderer.sampler_feedback_preview_enhanced
      APPEND PROPERTY ENVIRONMENT "NEXORA_D3D12_WORK_GRAPH_DXIL_PATH=${NEXORA_WORK_GRAPH_DXIL_OUTPUT}")
  endif()
endif()
if(NEXORA_ENABLE_D3D12_SER)
  add_executable(NexoraSerRayTests RayTracingTests.cpp)
  target_link_libraries(NexoraSerRayTests PRIVATE Nexora::Renderer)
  target_compile_definitions(NexoraSerRayTests PRIVATE NEXORA_TEST_SER_NATIVE=1 _CRT_SECURE_NO_WARNINGS)
  if(NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS)
    target_compile_definitions(NexoraSerRayTests PRIVATE NEXORA_TEST_OPACITY_NATIVE=1)
  endif()
  nexora_apply_defaults(NexoraSerRayTests)
  set_target_properties(NexoraSerRayTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/ser-preview-runtime")
  add_dependencies(NexoraSerRayTests NexoraSerShaderArtifacts)
  add_custom_command(TARGET NexoraSerRayTests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:NexoraSerRayTests> "$<TARGET_FILE_DIR:NexoraSerRayTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NEXORA_D3D12_PREVIEW_ROOT}/warp/build/native/bin/x64/d3d10warp.dll" "$<TARGET_FILE_DIR:NexoraSerRayTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NEXORA_D3D12_PREVIEW_ROOT}/agility/build/native/bin/x64" "$<TARGET_FILE_DIR:NexoraSerRayTests>/Agility"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_test(NAME renderer.ser_rays_preview COMMAND NexoraSerRayTests)
  add_test(NAME renderer.ser_rays_preview_enhanced COMMAND NexoraSerRayTests --enhanced-barriers)
  set_tests_properties(renderer.ser_rays_preview renderer.ser_rays_preview_enhanced PROPERTIES TIMEOUT 180
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:NexoraSerRayTests>"
    ENVIRONMENT "NEXORA_D3D12_PREVIEW_SDK_PATH=./Agility/;NEXORA_REQUIRE_NATIVE_BACKENDS=1;NEXORA_SER_RAY_LIBRARY_DXIL_PATH=${PROJECT_BINARY_DIR}/Shaders/SER/ReorderedRays.dxil;NEXORA_SER_RAY_NEGATIVE_DXIL_PATH=${PROJECT_BINARY_DIR}/Shaders/SER/ReorderedRaysWrongIdentity.dxil;NEXORA_SLANG_RAY_LIBRARY_DXIL_PATH=${NEXORA_SLANG_RAY_LIBRARY_OUTPUT};NEXORA_SLANG_RAY_QUERY_DXIL_PATH=${NEXORA_SLANG_RAY_QUERY_OUTPUT};NEXORA_SLANG_RAY_NEGATIVE_DXIL_PATH=${NEXORA_SLANG_RAY_NEGATIVE_OUTPUT};NEXORA_SLANG_RAY_REFERENCE_DXIL_PATH=${NEXORA_SLANG_RAY_REFERENCE_DXIL_OUTPUT}")
  if(NEXORA_ENABLE_D3D12_WORK_GRAPHS)
    add_dependencies(NexoraSerRayTests ${NEXORA_WORK_GRAPH_ARTIFACT_TARGET})
    set_property(TEST renderer.ser_rays_preview renderer.ser_rays_preview_enhanced APPEND PROPERTY ENVIRONMENT
      "NEXORA_D3D12_WORK_GRAPH_DXIL_PATH=${NEXORA_WORK_GRAPH_DXIL_OUTPUT}")
  endif()
endif()

add_executable(NexoraShadingRateImageTests ShadingRateImageTests.cpp)
target_link_libraries(NexoraShadingRateImageTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraShadingRateImageTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraShadingRateImageTests)
add_test(NAME renderer.shading_rate_image COMMAND NexoraShadingRateImageTests)
set_tests_properties(renderer.shading_rate_image PROPERTIES TIMEOUT 180)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraShadingRateImageTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  set_property(TEST renderer.shading_rate_image APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()
if(NEXORA_ENABLE_D3D12_PREVIEW)
  set(witness_output "${PROJECT_BINARY_DIR}/Shaders/VRS")
  add_custom_command(OUTPUT "${witness_output}/Witness.vertex.dxil" "${witness_output}/Witness.fragment.dxil"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${witness_output}"
    COMMAND "${NEXORA_D3D12_PREVIEW_ROOT}/dxc/bin/x64/dxc.exe" -T vs_6_4 -E vertexMain -HV 2021 -WX
      -Fo "${witness_output}/Witness.vertex.dxil" "${PROJECT_SOURCE_DIR}/Shaders/ShadingRateWitness.hlsl"
    COMMAND "${NEXORA_D3D12_PREVIEW_ROOT}/dxc/bin/x64/dxc.exe" -T ps_6_4 -E fragmentMain -HV 2021 -WX
      -Fo "${witness_output}/Witness.fragment.dxil" "${PROJECT_SOURCE_DIR}/Shaders/ShadingRateWitness.hlsl"
    DEPENDS "${PROJECT_SOURCE_DIR}/Shaders/ShadingRateWitness.hlsl" VERBATIM)
  add_custom_target(NexoraShadingRateWitnessArtifacts DEPENDS
    "${witness_output}/Witness.vertex.dxil" "${witness_output}/Witness.fragment.dxil")
  add_executable(NexoraShadingRateImagePreviewTests ShadingRateImageTests.cpp)
  target_link_libraries(NexoraShadingRateImagePreviewTests PRIVATE Nexora::Renderer)
  target_compile_definitions(NexoraShadingRateImagePreviewTests PRIVATE NEXORA_TEST_VRS_IMAGE_PREVIEW=1 _CRT_SECURE_NO_WARNINGS)
  nexora_apply_defaults(NexoraShadingRateImagePreviewTests)
  set_target_properties(NexoraShadingRateImagePreviewTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/vrs-image-preview-runtime")
  add_dependencies(NexoraShadingRateImagePreviewTests NexoraShadingRateWitnessArtifacts)
  add_custom_command(TARGET NexoraShadingRateImagePreviewTests POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:NexoraShadingRateImagePreviewTests> "$<TARGET_FILE_DIR:NexoraShadingRateImagePreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NEXORA_D3D12_PREVIEW_ROOT}/warp/build/native/bin/x64/d3d10warp.dll" "$<TARGET_FILE_DIR:NexoraShadingRateImagePreviewTests>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NEXORA_D3D12_PREVIEW_ROOT}/agility/build/native/bin/x64" "$<TARGET_FILE_DIR:NexoraShadingRateImagePreviewTests>/Agility"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_test(NAME renderer.shading_rate_image_preview COMMAND NexoraShadingRateImagePreviewTests)
  add_test(NAME renderer.shading_rate_image_preview_enhanced COMMAND NexoraShadingRateImagePreviewTests --enhanced-barriers)
  set_tests_properties(renderer.shading_rate_image_preview renderer.shading_rate_image_preview_enhanced PROPERTIES TIMEOUT 180
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:NexoraShadingRateImagePreviewTests>"
    ENVIRONMENT "NEXORA_D3D12_PREVIEW_SDK_PATH=./Agility/;NEXORA_REQUIRE_NATIVE_BACKENDS=1;NEXORA_VRS_WITNESS_VERTEX_PATH=${witness_output}/Witness.vertex.dxil;NEXORA_VRS_WITNESS_FRAGMENT_PATH=${witness_output}/Witness.fragment.dxil")
endif()

add_executable(NexoraModernComputeFallbackTests ModernComputeFallbackTests.cpp)
target_link_libraries(NexoraModernComputeFallbackTests PRIVATE Nexora::Renderer)
if(WIN32)
  target_compile_definitions(NexoraModernComputeFallbackTests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
nexora_apply_defaults(NexoraModernComputeFallbackTests)
add_test(NAME renderer.modern_compute_fallback COMMAND NexoraModernComputeFallbackTests)
set_tests_properties(renderer.modern_compute_fallback PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraModernComputeFallbackTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  if(WIN32)
    set(reference_api DXIL)
  elseif(APPLE)
    set(reference_api METAL)
  else()
    set(reference_api SPIRV)
  endif()
  foreach(recipe IN ITEMS LONG_VECTOR LINEAR_ALGEBRA GROUP_SHARED)
    set_property(TEST renderer.modern_compute_fallback APPEND PROPERTY ENVIRONMENT
      "NEXORA_SLANG_${recipe}_REFERENCE_${reference_api}_PATH=${NEXORA_SLANG_${recipe}_REFERENCE_${reference_api}_OUTPUT}")
  endforeach()
  set_property(TEST renderer.modern_compute_fallback APPEND PROPERTY ENVIRONMENT
    ${timing_environment} "NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

# The retirement model is portable; actual fence admission is selected only in native profiles.
add_executable(NexoraOwnedSubmissionTests OwnedSubmissionTests.cpp)
target_link_libraries(NexoraOwnedSubmissionTests PRIVATE Nexora::RHI)
target_include_directories(NexoraOwnedSubmissionTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/RHI/src")
nexora_apply_defaults(NexoraOwnedSubmissionTests)
add_test(NAME renderer.owned_queue_model COMMAND NexoraOwnedSubmissionTests)
set_tests_properties(renderer.owned_queue_model PROPERTIES TIMEOUT 60)
add_test(NAME renderer.native_timeline_model COMMAND NexoraOwnedSubmissionTests --timeline-model)
add_test(NAME renderer.native_queue_model COMMAND NexoraOwnedSubmissionTests --queue-model)
set_tests_properties(renderer.native_queue_model PROPERTIES TIMEOUT 60)
set_tests_properties(renderer.native_timeline_model PROPERTIES TIMEOUT 60)
if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraOwnedSubmissionTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  add_test(NAME renderer.native_queue_native COMMAND NexoraOwnedSubmissionTests --queues)
  set_tests_properties(renderer.native_queue_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.native_timeline_native COMMAND NexoraOwnedSubmissionTests --timeline)
  set_tests_properties(renderer.native_timeline_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.owned_submission_native COMMAND NexoraOwnedSubmissionTests --native)
  set_tests_properties(renderer.owned_submission_native PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

add_executable(NexoraDeferredRenderGraphTests DeferredRenderGraphTests.cpp)
target_link_libraries(NexoraDeferredRenderGraphTests PRIVATE Nexora::Renderer)
nexora_apply_defaults(NexoraDeferredRenderGraphTests)
add_test(NAME renderer.owned_graph_model COMMAND NexoraDeferredRenderGraphTests)
add_test(NAME renderer.gpu_ordered_graph_model COMMAND NexoraDeferredRenderGraphTests --ordered-model)
add_test(NAME renderer.texture_pool_model COMMAND NexoraDeferredRenderGraphTests --pool-model)
add_test(NAME renderer.transient_lifetime_model COMMAND NexoraDeferredRenderGraphTests --lifetime-model)
set_tests_properties(renderer.transient_lifetime_model PROPERTIES TIMEOUT 120)
set_tests_properties(renderer.texture_pool_model PROPERTIES TIMEOUT 120)
set_tests_properties(renderer.gpu_ordered_graph_model PROPERTIES TIMEOUT 120)
set_tests_properties(renderer.owned_graph_model PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_dependencies(NexoraDeferredRenderGraphTests ${NEXORA_SLANG_ARTIFACT_TARGET})
  add_test(NAME renderer.transient_lifetime_native COMMAND NexoraDeferredRenderGraphTests --lifetime)
  set_tests_properties(renderer.transient_lifetime_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.texture_pool_native COMMAND NexoraDeferredRenderGraphTests --pool)
  set_tests_properties(renderer.texture_pool_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.gpu_ordered_graph_native COMMAND NexoraDeferredRenderGraphTests --ordered)
  set_tests_properties(renderer.gpu_ordered_graph_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.native_timeline_graph COMMAND NexoraDeferredRenderGraphTests --timeline)
  set_tests_properties(renderer.native_timeline_graph PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.owned_graph_native COMMAND NexoraDeferredRenderGraphTests --native)
  set_tests_properties(renderer.owned_graph_native PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()

if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_SLANG AND
   (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
  add_test(NAME renderer.native_timeline_gpu_driven COMMAND NexoraGPUDrivenTests --timeline-graph)
  add_test(NAME renderer.native_queue_graph COMMAND NexoraGPUDrivenTests --queue-graph)
  set_tests_properties(renderer.native_queue_graph PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.gpu_ordered_graph_gpu_driven COMMAND NexoraGPUDrivenTests --ordered-graph)
  set_tests_properties(renderer.gpu_ordered_graph_gpu_driven PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  set_tests_properties(renderer.native_timeline_gpu_driven PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
  add_test(NAME renderer.owned_graph_gpu_driven COMMAND NexoraGPUDrivenTests --owned-graph)
  set_tests_properties(renderer.owned_graph_gpu_driven PROPERTIES TIMEOUT 180
    ENVIRONMENT "${timing_environment};NEXORA_REQUIRE_NATIVE_BACKENDS=1")
endif()
