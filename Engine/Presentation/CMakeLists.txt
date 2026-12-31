include(NexoraTarget)
add_library(NexoraPresentation ${NEXORA_MODULE_LIBRARY_TYPE}
  src/Presentation.cpp
  src/RenderSurface.cpp src/SpriteDraws.cpp src/SceneUiComposition.cpp)
add_library(Nexora::Presentation ALIAS NexoraPresentation)
target_include_directories(NexoraPresentation PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(NexoraPresentation PUBLIC Nexora::RHI Nexora::Window)
target_compile_definitions(NexoraPresentation PRIVATE NEXORA_PRESENTATION_EXPORTS)
if(NEXORA_LINK_MODE STREQUAL "Monolithic")
  target_compile_definitions(NexoraPresentation PUBLIC NEXORA_PRESENTATION_STATIC=1)
endif()
if(APPLE)
  enable_language(OBJCXX)
  target_sources(NexoraPresentation PRIVATE src/MetalSurface.mm)
  target_link_libraries(NexoraPresentation PRIVATE "-framework Cocoa" "-framework Metal"
                                                    "-framework QuartzCore")
  target_compile_options(NexoraPresentation PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_METAL_PRESENTATION=1)
endif()
if(APPLE OR WIN32)
  set(NEXORA_SUBMISSION_COUNTER_PROVIDER "" CACHE FILEPATH
      "Vendor implementation of NativeSubmissionCounters.h (.cpp or .mm)")
  if(NEXORA_SUBMISSION_COUNTER_PROVIDER)
    target_sources(NexoraPresentation PRIVATE "${NEXORA_SUBMISSION_COUNTER_PROVIDER}")
    target_include_directories(NexoraPresentation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_SUBMISSION_COUNTER_PROVIDER=1)
  endif()
endif()
nexora_apply_defaults(NexoraPresentation)
if(WIN32)
  target_sources(NexoraPresentation PRIVATE src/Dx12Surface.cpp)
  option(NEXORA_ENABLE_INTEL_IGCL "Sample Intel device memory counters on D3D12" OFF)
  option(NEXORA_ENABLE_NVPERF "Measure D3D12 queue ranges with NVIDIA Nsight Perf SDK" OFF)
  if(NEXORA_ENABLE_NVPERF)
    find_path(NEXORA_NVPERF_REDIST include/windows-desktop-x64/nvperf_host_impl.h REQUIRED)
    target_sources(NexoraPresentation PRIVATE src/NvPerfLoader.cpp)
    target_include_directories(NexoraPresentation SYSTEM PRIVATE
      "${NEXORA_NVPERF_REDIST}/include"
      "${NEXORA_NVPERF_REDIST}/include/windows-desktop-x64"
      "${NEXORA_NVPERF_REDIST}/NvPerfUtility/include")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_NVPERF=1)
  endif()
  option(NEXORA_ENABLE_NVIDIA_GPM "Sample NVIDIA NVML GPM counters on D3D12" OFF)
  if(NEXORA_ENABLE_INTEL_IGCL)
    find_path(NEXORA_IGCL_INCLUDE_DIR igcl_api.h REQUIRED)
    target_include_directories(NexoraPresentation SYSTEM PRIVATE "${NEXORA_IGCL_INCLUDE_DIR}")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_INTEL_IGCL=1)
  endif()
  if(NEXORA_ENABLE_NVIDIA_GPM)
    find_path(NEXORA_NVML_INCLUDE_DIR nvml.h REQUIRED)
    target_include_directories(NexoraPresentation SYSTEM PRIVATE "${NEXORA_NVML_INCLUDE_DIR}")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_NVIDIA_GPM=1)
  endif()
  option(NEXORA_ENABLE_AMD_GPA "Enable optional AMD GPUPerfAPI counters on D3D12 x64" OFF)
  if(NEXORA_ENABLE_AMD_GPA)
    find_path(NEXORA_GPA_INCLUDE_DIR gpu_performance_api/gpu_perf_api.h REQUIRED)
    target_include_directories(NexoraPresentation SYSTEM PRIVATE "${NEXORA_GPA_INCLUDE_DIR}")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_AMD_GPA=1)
  endif()
  target_link_libraries(NexoraPresentation PRIVATE d3d12 d3dcompiler dxgi)
endif()
if(NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND AND
   (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  find_library(NEXORA_VULKAN_LIBRARY NAMES vulkan vulkan.so.1 vulkan-1
               HINTS ENV VULKAN_SDK
               PATH_SUFFIXES Lib lib REQUIRED)
  target_sources(NexoraPresentation PRIVATE src/VulkanSurface.cpp)
  find_program(NEXORA_SCENE_GLSLANG NAMES glslangValidator HINTS ENV VULKAN_SDK PATH_SUFFIXES Bin bin)
  if(NEXORA_SCENE_GLSLANG)
    set(tile_header "${CMAKE_CURRENT_BINARY_DIR}/SparseTileSpirv.h")
    set(tile_shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sparse_tile.frag")
    add_custom_command(OUTPUT "${tile_header}"
      COMMAND "${NEXORA_SCENE_GLSLANG}" -V --target-env vulkan1.0 --vn nexoraSparseTileSpirv
              -o "${tile_header}" "${tile_shader}"
      DEPENDS "${tile_shader}" VERBATIM)
    target_sources(NexoraPresentation PRIVATE "${tile_header}")
    set(map_header "${CMAKE_CURRENT_BINARY_DIR}/SparseMapSpirv.h")
    add_custom_command(OUTPUT "${map_header}"
      COMMAND "${NEXORA_SCENE_GLSLANG}" -V -DNEXORA_TILE_MAP=1 --target-env vulkan1.0 --vn nexoraSparseMapSpirv
              -o "${map_header}" "${tile_shader}"
      DEPENDS "${tile_shader}" VERBATIM)
    target_sources(NexoraPresentation PRIVATE "${map_header}")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_SPARSE_TILE_SPIRV=1)
    set(skin_header "${CMAKE_CURRENT_BINARY_DIR}/SceneSkinSpirv.h")
    set(skin_shader "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scene_skin.comp")
    add_custom_command(OUTPUT "${skin_header}"
      COMMAND "${NEXORA_SCENE_GLSLANG}" -V --target-env vulkan1.0 --vn nexoraSceneSkinSpirv
              -o "${skin_header}" "${skin_shader}"
      DEPENDS "${skin_shader}" VERBATIM)
    target_sources(NexoraPresentation PRIVATE "${skin_header}")
    target_include_directories(NexoraPresentation PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(NexoraPresentation PRIVATE NEXORA_SCENE_SKIN_SPIRV=1)
  endif()
  target_include_directories(NexoraPresentation PRIVATE "${NEXORA_VULKAN_INCLUDE_DIR}")
  target_link_libraries(NexoraPresentation PRIVATE "${NEXORA_VULKAN_LIBRARY}")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # X11::X11 is an IMPORTED (non-GLOBAL) target that CMake's own
    # FindX11.cmake creates without the GLOBAL keyword, so it is only
    # visible in the directory scope that called find_package(X11) --
    # Engine/Window's CMakeLists.txt, a sibling directory, not an ancestor
    # of this one. Relying on that call alone leaves X11::X11 undefined
    # here; call find_package(X11) again so the target exists in this
    # scope too (CMake no-ops a repeat find_package after the first
    # success, so this is safe to call unconditionally).
    find_package(X11 REQUIRED)
    target_link_libraries(NexoraPresentation PRIVATE X11::X11)
  endif()
  target_compile_definitions(NexoraPresentation PRIVATE NEXORA_HAS_VULKAN_PRESENTATION=1)
endif()
