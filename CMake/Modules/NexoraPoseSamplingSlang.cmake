set(pose_sampling_source "${PROJECT_SOURCE_DIR}/Shaders/ComputePoseSampling.slang")
set(pose_sampling_spirv "${shader_output_dir}/ComputePoseSampling.spv")
set(pose_sampling_metal "${shader_output_dir}/ComputePoseSampling.metal")
add_custom_command(OUTPUT "${pose_sampling_spirv}" "${pose_sampling_metal}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target spirv -profile glsl_450 -entry computeMain -stage compute
    -fvk-use-entrypoint-name -o "${pose_sampling_spirv}" "${pose_sampling_source}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target metal -profile sm_6_0 -entry computeMain -stage compute
    -o "${pose_sampling_metal}" "${pose_sampling_source}"
  DEPENDS "${pose_sampling_source}" "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
  COMMENT "Compile fixed ABI compressed local pose sampling SPIR-V/MSL" VERBATIM)
set(pose_sampling_outputs "${pose_sampling_spirv}" "${pose_sampling_metal}")
set(NEXORA_SLANG_POSE_SAMPLING_SPIRV_OUTPUT "${pose_sampling_spirv}" PARENT_SCOPE)
set(NEXORA_SLANG_POSE_SAMPLING_METAL_OUTPUT "${pose_sampling_metal}" PARENT_SCOPE)
if(WIN32)
  set(pose_sampling_dxil "${shader_output_dir}/ComputePoseSampling.dxil")
  add_custom_command(OUTPUT "${pose_sampling_dxil}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
    COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
      -fp-mode precise -target dxil -profile sm_6_0 -entry computeMain -stage compute
      -o "${pose_sampling_dxil}" "${pose_sampling_source}"
    DEPENDS "${pose_sampling_source}" "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
    COMMENT "Compile baseline SM6.0 compressed local pose sampling DXIL" VERBATIM)
  list(APPEND pose_sampling_outputs "${pose_sampling_dxil}")
  set(NEXORA_SLANG_POSE_SAMPLING_DXIL_OUTPUT "${pose_sampling_dxil}" PARENT_SCOPE)
endif()
add_custom_target(NexoraPoseSamplingSlangArtifacts ALL DEPENDS ${pose_sampling_outputs})
add_dependencies(NexoraSlangArtifacts NexoraPoseSamplingSlangArtifacts)
