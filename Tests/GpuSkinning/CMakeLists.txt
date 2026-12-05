include(NexoraTarget)
add_test(NAME build.gpu_skinning_profiles
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyGpuSkinningProfiles.py"
    --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
set_tests_properties(build.gpu_skinning_profiles PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_GPU_SKINNING)
  add_executable(NexoraGpuSkinningTests SkinningTests.cpp)
  target_link_libraries(NexoraGpuSkinningTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraGpuSkinningTests)
  add_test(NAME gpu_skinning.packet COMMAND NexoraGpuSkinningTests)
  set_tests_properties(gpu_skinning.packet PROPERTIES TIMEOUT 45)
  add_executable(NexoraPoseSamplingTests PoseSamplingTests.cpp)
  target_link_libraries(NexoraPoseSamplingTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraPoseSamplingTests)
  add_test(NAME gpu_skinning.pose_packet COMMAND NexoraPoseSamplingTests)
  set_tests_properties(gpu_skinning.pose_packet PROPERTIES TIMEOUT 45)
  add_executable(NexoraAnimatedSkinningTests AnimatedSkinningTests.cpp)
  target_link_libraries(NexoraAnimatedSkinningTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraAnimatedSkinningTests)
  add_test(NAME gpu_skinning.animated_packet COMMAND NexoraAnimatedSkinningTests)
  set_tests_properties(gpu_skinning.animated_packet PROPERTIES TIMEOUT 45)
  add_executable(NexoraPoseBlendingTests PoseBlendingTests.cpp)
  target_link_libraries(NexoraPoseBlendingTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraPoseBlendingTests)
  add_test(NAME gpu_skinning.blend_packet COMMAND NexoraPoseBlendingTests)
  set_tests_properties(gpu_skinning.blend_packet PROPERTIES TIMEOUT 45)
  add_executable(NexoraSynchronizedSkinningTests SynchronizedSkinningTests.cpp)
  target_link_libraries(NexoraSynchronizedSkinningTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraSynchronizedSkinningTests)
  add_test(NAME gpu_skinning.sync_packet COMMAND NexoraSynchronizedSkinningTests)
  set_tests_properties(gpu_skinning.sync_packet PROPERTIES TIMEOUT 60)
  add_executable(NexoraAdditivePoseGpuTests AdditivePoseTests.cpp)
  target_link_libraries(NexoraAdditivePoseGpuTests PRIVATE Nexora::GpuSkinning)
  nexora_apply_defaults(NexoraAdditivePoseGpuTests)
  add_test(NAME gpu_skinning.additive_packet COMMAND NexoraAdditivePoseGpuTests)
  set_tests_properties(gpu_skinning.additive_packet PROPERTIES TIMEOUT 60)
  if(NEXORA_ENABLE_SLANG AND NEXORA_ENABLE_NATIVE_BACKENDS AND
     (WIN32 OR APPLE OR NEXORA_ENABLE_VULKAN_BACKEND))
    add_dependencies(NexoraAdditivePoseGpuTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_test(NAME gpu_skinning.additive_native COMMAND NexoraAdditivePoseGpuTests --native)
    add_test(NAME gpu_skinning.additive_owned_native COMMAND NexoraAdditivePoseGpuTests --native-owned)
    set_tests_properties(gpu_skinning.additive_native gpu_skinning.additive_owned_native PROPERTIES TIMEOUT 180)
    add_dependencies(NexoraGpuSkinningTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_dependencies(NexoraPoseSamplingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_dependencies(NexoraAnimatedSkinningTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_dependencies(NexoraPoseBlendingTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_dependencies(NexoraSynchronizedSkinningTests ${NEXORA_SLANG_ARTIFACT_TARGET})
    add_test(NAME gpu_skinning.sync_native COMMAND NexoraSynchronizedSkinningTests --native)
    set_tests_properties(gpu_skinning.sync_native PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.blend_native COMMAND NexoraPoseBlendingTests --native)
    set_tests_properties(gpu_skinning.blend_native PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.animated_native COMMAND NexoraAnimatedSkinningTests --native)
    set_tests_properties(gpu_skinning.animated_native PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.pose_native COMMAND NexoraPoseSamplingTests --native)
    set_tests_properties(gpu_skinning.pose_native PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.native_compute COMMAND NexoraGpuSkinningTests --native)
    set_tests_properties(gpu_skinning.native_compute PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.owned_native COMMAND NexoraGpuSkinningTests --native-owned)
    add_test(NAME gpu_skinning.pose_owned_native COMMAND NexoraPoseSamplingTests --native-owned)
    add_test(NAME gpu_skinning.sync_owned_native COMMAND NexoraSynchronizedSkinningTests --native-owned)
    set_tests_properties(gpu_skinning.owned_native gpu_skinning.pose_owned_native gpu_skinning.sync_owned_native
      PROPERTIES TIMEOUT 180)
    add_test(NAME gpu_skinning.skinning_queues_native COMMAND NexoraGpuSkinningTests --native-queues)
    add_test(NAME gpu_skinning.pose_queues_native COMMAND NexoraPoseSamplingTests --native-queues)
    add_test(NAME gpu_skinning.sync_queues_native COMMAND NexoraSynchronizedSkinningTests --native-queues)
    add_test(NAME gpu_skinning.additive_queues_native COMMAND NexoraAdditivePoseGpuTests --native-queues)
    set_tests_properties(gpu_skinning.skinning_queues_native gpu_skinning.pose_queues_native
      gpu_skinning.sync_queues_native gpu_skinning.additive_queues_native PROPERTIES TIMEOUT 180)
    if(WIN32)
      set(skinning_native_env
        "NEXORA_SLANG_DXIL_VERTEX_PATH=${NEXORA_SLANG_DXIL_VERTEX_OUTPUT}"
        "NEXORA_SLANG_DXIL_FRAGMENT_PATH=${NEXORA_SLANG_DXIL_FRAGMENT_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_DXIL_PATH=${NEXORA_SLANG_COMPUTE_DXIL_OUTPUT}"
        "NEXORA_SLANG_SKINNING_DXIL_PATH=${NEXORA_SLANG_SKINNING_DXIL_OUTPUT}"
        "NEXORA_SLANG_POSE_SAMPLING_DXIL_PATH=${NEXORA_SLANG_POSE_SAMPLING_DXIL_OUTPUT}"
        "NEXORA_SLANG_POSE_PALETTE_DXIL_PATH=${NEXORA_SLANG_POSE_PALETTE_DXIL_OUTPUT}"
        "NEXORA_SLANG_POSE_BLEND_DXIL_PATH=${NEXORA_SLANG_POSE_BLEND_DXIL_OUTPUT}"
        "NEXORA_SLANG_POSE_ADDITIVE_DXIL_PATH=${NEXORA_SLANG_POSE_ADDITIVE_DXIL_OUTPUT}")
    elseif(APPLE)
      set(skinning_native_env
        "NEXORA_SLANG_METAL_PATH=${NEXORA_SLANG_METAL_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_METAL_PATH=${NEXORA_SLANG_COMPUTE_METAL_OUTPUT}"
        "NEXORA_SLANG_SKINNING_METAL_PATH=${NEXORA_SLANG_SKINNING_METAL_OUTPUT}"
        "NEXORA_SLANG_POSE_SAMPLING_METAL_PATH=${NEXORA_SLANG_POSE_SAMPLING_METAL_OUTPUT}"
        "NEXORA_SLANG_POSE_PALETTE_METAL_PATH=${NEXORA_SLANG_POSE_PALETTE_METAL_OUTPUT}"
        "NEXORA_SLANG_POSE_BLEND_METAL_PATH=${NEXORA_SLANG_POSE_BLEND_METAL_OUTPUT}"
        "NEXORA_SLANG_POSE_ADDITIVE_METAL_PATH=${NEXORA_SLANG_POSE_ADDITIVE_METAL_OUTPUT}")
    else()
      set(skinning_native_env
        "NEXORA_SLANG_SPIRV_PATH=${NEXORA_SLANG_SPIRV_OUTPUT}"
        "NEXORA_SLANG_COMPUTE_SPIRV_PATH=${NEXORA_SLANG_COMPUTE_SPIRV_OUTPUT}"
        "NEXORA_SLANG_SKINNING_SPIRV_PATH=${NEXORA_SLANG_SKINNING_SPIRV_OUTPUT}"
        "NEXORA_SLANG_POSE_SAMPLING_SPIRV_PATH=${NEXORA_SLANG_POSE_SAMPLING_SPIRV_OUTPUT}"
        "NEXORA_SLANG_POSE_PALETTE_SPIRV_PATH=${NEXORA_SLANG_POSE_PALETTE_SPIRV_OUTPUT}"
        "NEXORA_SLANG_POSE_BLEND_SPIRV_PATH=${NEXORA_SLANG_POSE_BLEND_SPIRV_OUTPUT}"
        "NEXORA_SLANG_POSE_ADDITIVE_SPIRV_PATH=${NEXORA_SLANG_POSE_ADDITIVE_SPIRV_OUTPUT}")
    endif()
    set_tests_properties(gpu_skinning.skinning_queues_native gpu_skinning.pose_queues_native gpu_skinning.sync_queues_native gpu_skinning.additive_queues_native gpu_skinning.additive_native gpu_skinning.additive_owned_native gpu_skinning.native_compute gpu_skinning.pose_native gpu_skinning.animated_native gpu_skinning.blend_native gpu_skinning.sync_native gpu_skinning.owned_native gpu_skinning.pose_owned_native gpu_skinning.sync_owned_native PROPERTIES ENVIRONMENT "${skinning_native_env}")
  endif()
endif()
