include(NexoraTarget)
include(FetchContent)
# Pinned upstream archive; no samples, benchmarks or runtime downloads.
set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
set(BOX2D_PROFILE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nexora_box2d
  URL https://codeload.github.com/erincatto/box2d/tar.gz/refs/tags/v3.1.1
  URL_HASH SHA256=fb6ef914b50f4312d7d921a600eabc12318bb3c55a0b8c0b90608fa4488ef2e4
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(BUILD_SHARED_LIBS OFF)
FetchContent_MakeAvailable(nexora_box2d)
# Keep the private C dependency outside consumer IPO. GCC whole-program analysis otherwise
# diagnoses unused, count-excluded proxy tails in upstream Box2D when a strict C++ client links.
# Engine/client O3, IPO and warnings-as-errors remain enabled.
set_target_properties(box2d PROPERTIES POSITION_INDEPENDENT_CODE ON
  INTERPROCEDURAL_OPTIMIZATION FALSE)
add_library(NexoraPhysics2D ${NEXORA_MODULE_LIBRARY_TYPE} src/World.cpp src/Codec.cpp)
add_library(Nexora::Physics2D ALIAS NexoraPhysics2D)
target_include_directories(NexoraPhysics2D PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(NexoraPhysics2D PUBLIC Nexora::Foundation PRIVATE box2d)
target_compile_definitions(NexoraPhysics2D PRIVATE NEXORA_PHYSICS2D_EXPORTS)
if(NEXORA_LINK_MODE STREQUAL "Monolithic")
  target_compile_definitions(NexoraPhysics2D PUBLIC NEXORA_PHYSICS2D_STATIC=1)
endif()
nexora_apply_defaults(NexoraPhysics2D)
