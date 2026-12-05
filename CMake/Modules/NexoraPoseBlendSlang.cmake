set(pose_blend_source "${PROJECT_SOURCE_DIR}/Shaders/ComputePoseBlend.slang")
set(pose_blend_spirv "${shader_output_dir}/ComputePoseBlend.spv")
set(pose_blend_metal "${shader_output_dir}/ComputePoseBlend.metal")
add_custom_command(OUTPUT "${pose_blend_spirv}" "${pose_blend_metal}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target spirv -profile glsl_450 -entry computeMain -stage compute
    -fvk-use-entrypoint-name -o "${pose_blend_spirv}" "${pose_blend_source}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target metal -profile sm_6_0 -entry computeMain -stage compute
    -o "${pose_blend_metal}" "${pose_blend_source}"
  DEPENDS "${pose_blend_source}"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseBlendABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseAdditiveABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
  COMMENT "Compile fixed ABI masked weighted pose blend SPIR-V/MSL" VERBATIM)
set(pose_blend_outputs "${pose_blend_spirv}" "${pose_blend_metal}")
set(NEXORA_SLANG_POSE_BLEND_SPIRV_OUTPUT "${pose_blend_spirv}" PARENT_SCOPE)
set(NEXORA_SLANG_POSE_BLEND_METAL_OUTPUT "${pose_blend_metal}" PARENT_SCOPE)
if(WIN32)
  set(pose_blend_dxil "${shader_output_dir}/ComputePoseBlend.dxil")
  add_custom_command(OUTPUT "${pose_blend_dxil}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
    COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
      -fp-mode precise -target dxil -profile sm_6_0 -entry computeMain -stage compute
      -o "${pose_blend_dxil}" "${pose_blend_source}"
    DEPENDS "${pose_blend_source}"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseBlendABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseAdditiveABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
    COMMENT "Compile baseline SM6.0 masked weighted pose blend DXIL" VERBATIM)
  list(APPEND pose_blend_outputs "${pose_blend_dxil}")
  set(NEXORA_SLANG_POSE_BLEND_DXIL_OUTPUT "${pose_blend_dxil}" PARENT_SCOPE)
endif()
add_custom_target(NexoraPoseBlendSlangArtifacts ALL DEPENDS ${pose_blend_outputs})
add_dependencies(NexoraSlangArtifacts NexoraPoseBlendSlangArtifacts)

include("${CMAKE_CURRENT_LIST_DIR}/NexoraPoseAdditiveSlang.cmake")
