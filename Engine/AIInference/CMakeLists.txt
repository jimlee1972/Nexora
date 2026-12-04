include(NexoraTarget)
set(NEXORA_ONNXRUNTIME_ROOT "$ENV{NEXORA_ONNXRUNTIME_ROOT}" CACHE PATH "Explicit CPU ONNX Runtime SDK root")
if(NOT NEXORA_ONNXRUNTIME_ROOT OR NOT IS_DIRECTORY "${NEXORA_ONNXRUNTIME_ROOT}")
  message(FATAL_ERROR "NEXORA_ENABLE_AI_ONNX requires an explicit ONNX Runtime SDK root")
endif()
find_path(NEXORA_ONNXRUNTIME_INCLUDE onnxruntime_cxx_api.h
  PATHS "${NEXORA_ONNXRUNTIME_ROOT}/include" NO_DEFAULT_PATH NO_CACHE REQUIRED)
find_library(NEXORA_ONNXRUNTIME_LIBRARY NAMES onnxruntime
  PATHS "${NEXORA_ONNXRUNTIME_ROOT}/lib" NO_DEFAULT_PATH NO_CACHE REQUIRED)
add_library(ONNXRuntime::CPU UNKNOWN IMPORTED GLOBAL)
set_target_properties(ONNXRuntime::CPU PROPERTIES
  IMPORTED_LOCATION "${NEXORA_ONNXRUNTIME_LIBRARY}"
  INTERFACE_INCLUDE_DIRECTORIES "${NEXORA_ONNXRUNTIME_INCLUDE}")
add_library(NexoraAIInference ${NEXORA_MODULE_LIBRARY_TYPE} src/OnnxPolicyRuntime.cpp)
add_library(Nexora::AIInference ALIAS NexoraAIInference)
target_include_directories(NexoraAIInference PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(NexoraAIInference PUBLIC Nexora::AI PRIVATE ONNXRuntime::CPU)
target_compile_definitions(NexoraAIInference PRIVATE NEXORA_AI_INFERENCE_EXPORTS)
if(NEXORA_LINK_MODE STREQUAL "Monolithic")
  target_compile_definitions(NexoraAIInference PUBLIC NEXORA_AI_INFERENCE_STATIC=1)
endif()
nexora_apply_defaults(NexoraAIInference)
