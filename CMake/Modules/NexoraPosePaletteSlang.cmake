set(pose_palette_source "${PROJECT_SOURCE_DIR}/Shaders/ComputePosePalette.slang")
set(pose_palette_spirv "${shader_output_dir}/ComputePosePalette.spv")
set(pose_palette_metal "${shader_output_dir}/ComputePosePalette.metal")
add_custom_command(OUTPUT "${pose_palette_spirv}" "${pose_palette_metal}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target spirv -profile glsl_450 -entry computeMain -stage compute
    -fvk-use-entrypoint-name -o "${pose_palette_spirv}" "${pose_palette_source}"
  COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
    -fp-mode precise -target metal -profile sm_6_0 -entry computeMain -stage compute
    -o "${pose_palette_metal}" "${pose_palette_source}"
  DEPENDS "${pose_palette_source}"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PosePaletteABI.inc"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/SkinningABI.inc"
  COMMENT "Compile fixed ABI hierarchy inverse-bind palette SPIR-V/MSL" VERBATIM)
set(pose_palette_outputs "${pose_palette_spirv}" "${pose_palette_metal}")
set(NEXORA_SLANG_POSE_PALETTE_SPIRV_OUTPUT "${pose_palette_spirv}" PARENT_SCOPE)
set(NEXORA_SLANG_POSE_PALETTE_METAL_OUTPUT "${pose_palette_metal}" PARENT_SCOPE)
if(WIN32)
  set(pose_palette_dxil "${shader_output_dir}/ComputePosePalette.dxil")
  add_custom_command(OUTPUT "${pose_palette_dxil}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${shader_output_dir}"
    COMMAND "${NEXORA_SLANGC_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/Engine/RHI/include"
      -fp-mode precise -target dxil -profile sm_6_0 -entry computeMain -stage compute
      -o "${pose_palette_dxil}" "${pose_palette_source}"
    DEPENDS "${pose_palette_source}"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PosePaletteABI.inc"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc"
      "${PROJECT_SOURCE_DIR}/Engine/RHI/include/Nexora/RHI/SkinningABI.inc"
    COMMENT "Compile baseline SM6.0 hierarchy inverse-bind palette DXIL" VERBATIM)
  list(APPEND pose_palette_outputs "${pose_palette_dxil}")
  set(NEXORA_SLANG_POSE_PALETTE_DXIL_OUTPUT "${pose_palette_dxil}" PARENT_SCOPE)
endif()
add_custom_target(NexoraPosePaletteSlangArtifacts ALL DEPENDS ${pose_palette_outputs})
add_dependencies(NexoraSlangArtifacts NexoraPosePaletteSlangArtifacts)
