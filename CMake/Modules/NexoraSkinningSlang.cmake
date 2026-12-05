set(skinning_source "${PROJECT_SOURCE_DIR}/Shaders/ComputeSkinning.slang")
set(skinning_spirv "${shader_output_dir}/ComputeSkinning.spv")
set(skinning_metal "${shader_output_dir}/ComputeSkinning.metal")
add_custom_command(OUTPUT "${skinning_spirv}" "${skinning_metal}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target spirv -profile glsl_450 -entry computeMain -stage compute
    -fvk-use-entrypoint-name -o "${skinning_spirv}" "${skinning_source}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target metal -profile sm_6_0 -entry computeMain -stage compute
    -o "${skinning_metal}" "${skinning_source}"
  DEPENDS "${skinning_source}" "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/SkinningABI.inc"
  COMMENT "Compile fixed ABI linear blend skinning SPIR-V/MSL" VERBATIM)
set(skinning_outputs "${skinning_spirv}" "${skinning_metal}")
set(NEXORA_SLANG_SKINNING_SPIRV_OUTPUT "${skinning_spirv}" PARENT_SCOPE)
set(NEXORA_SLANG_SKINNING_METAL_OUTPUT "${skinning_metal}" PARENT_SCOPE)
if(WIN32)
  set(skinning_dxil "${shader_output_dir}/ComputeSkinning.dxil")
  add_custom_command(OUTPUT "${skinning_dxil}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
    COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
      -fp-mode precise -target dxil -profile sm_6_0 -entry computeMain -stage compute
      -o "${skinning_dxil}" "${skinning_source}"
    DEPENDS "${skinning_source}" "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/SkinningABI.inc"
    COMMENT "Compile baseline SM6.0 linear blend skinning DXIL" VERBATIM)
  list(APPEND skinning_outputs "${skinning_dxil}")
  set(NEXORA_SLANG_SKINNING_DXIL_OUTPUT "${skinning_dxil}" PARENT_SCOPE)
endif()
add_custom_target(NexoraSkinningSlangArtifacts ALL DEPENDS ${skinning_outputs})
add_dependencies(NexoraSlangArtifacts NexoraSkinningSlangArtifacts)
