set(pose_additive_source "${PROJECT_SOURCE_DIR}/Shaders/ComputePoseBlend.slang")
set(pose_additive_spirv "${shader_output_dir}/ComputePoseAdditive.spv")
set(pose_additive_metal "${shader_output_dir}/ComputePoseAdditive.metal")
add_custom_command(OUTPUT "${pose_additive_spirv}" "${pose_additive_metal}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -DNEXORA_POSE_ADDITIVE=1 -fp-mode precise -target spirv -profile glsl_450 -entry computeMain -stage compute
    -fvk-use-entrypoint-name -o "${pose_additive_spirv}" "${pose_additive_source}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -DNEXORA_POSE_ADDITIVE=1 -fp-mode precise -target metal -profile sm_6_0 -entry computeMain -stage compute
    -o "${pose_additive_metal}" "${pose_additive_source}"
  DEPENDS "${pose_additive_source}"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseBlendABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseAdditiveABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
  COMMENT "Compile fixed ABI masked additive pose SPIR-V/MSL" VERBATIM)
set(pose_additive_outputs "${pose_additive_spirv}" "${pose_additive_metal}")
set(NEXORA_SLANG_POSE_ADDITIVE_SPIRV_OUTPUT "${pose_additive_spirv}" PARENT_SCOPE)
set(NEXORA_SLANG_POSE_ADDITIVE_METAL_OUTPUT "${pose_additive_metal}" PARENT_SCOPE)
if(WIN32)
  set(pose_additive_dxil "${shader_output_dir}/ComputePoseAdditive.dxil")
  add_custom_command(OUTPUT "${pose_additive_dxil}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
    COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
      -DNEXORA_POSE_ADDITIVE=1 -fp-mode precise -target dxil -profile sm_6_0 -entry computeMain -stage compute
      -o "${pose_additive_dxil}" "${pose_additive_source}"
    DEPENDS "${pose_additive_source}"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseBlendABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseAdditiveABI.inc"
    "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
    COMMENT "Compile baseline SM6.0 masked additive pose DXIL" VERBATIM)
  list(APPEND pose_additive_outputs "${pose_additive_dxil}")
  set(NEXORA_SLANG_POSE_ADDITIVE_DXIL_OUTPUT "${pose_additive_dxil}" PARENT_SCOPE)
endif()
add_custom_target(NexoraPoseAdditiveSlangArtifacts ALL DEPENDS ${pose_additive_outputs})
add_dependencies(NexoraSlangArtifacts NexoraPoseAdditiveSlangArtifacts)
