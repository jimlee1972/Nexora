include(NexoraTarget)
add_test(NAME build.animation_profiles
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyAnimationProfiles.py"
    --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
if(NEXORA_ENABLE_ANIMATION_V2)
  add_executable(NexoraRotationWarpTests RotationWarpTests.cpp)
  target_link_libraries(NexoraRotationWarpTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraRotationWarpTests)
  add_test(NAME animation.v2_m8_rotation_warp COMMAND NexoraRotationWarpTests model)
  add_test(NAME animation.v2_m8_rotation_warp_limits COMMAND NexoraRotationWarpTests limits)
  add_test(NAME animation.v2_m8_rotation_warp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RotationWarpProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRotationWarpTests>")
  set_tests_properties(animation.v2_m8_rotation_warp animation.v2_m8_rotation_warp_limits
    animation.v2_m8_rotation_warp_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraRootRotationTests RootRotationTests.cpp)
  target_link_libraries(NexoraRootRotationTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraRootRotationTests)
  add_test(NAME animation.v2_m8_root_rotation COMMAND NexoraRootRotationTests model)
  add_test(NAME animation.v2_m8_root_rotation_limits COMMAND NexoraRootRotationTests limits)
  add_test(NAME animation.v2_m8_root_rotation_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RootRotationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRootRotationTests>")
  set_tests_properties(animation.v2_m8_root_rotation animation.v2_m8_root_rotation_limits
    animation.v2_m8_root_rotation_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraCompressedRootTranslationTests CompressedRootTranslationTests.cpp)
  target_link_libraries(NexoraCompressedRootTranslationTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraCompressedRootTranslationTests)
  add_test(NAME animation.v2_m8_compressed_root_translation COMMAND NexoraCompressedRootTranslationTests)
  set_tests_properties(animation.v2_m8_compressed_root_translation PROPERTIES TIMEOUT 120)
  add_executable(NexoraAdditivePoseTests AdditivePoseTests.cpp)
  target_link_libraries(NexoraAdditivePoseTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraAdditivePoseTests)
  add_test(NAME animation.v2_m8_additive_pose_layers COMMAND NexoraAdditivePoseTests)
  set_tests_properties(animation.v2_m8_additive_pose_layers PROPERTIES TIMEOUT 120)
  add_executable(NexoraClipEventTrackTests ClipEventTrackTests.cpp)
  target_link_libraries(NexoraClipEventTrackTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraClipEventTrackTests)
  add_test(NAME animation.v2_m8_clip_event_track COMMAND NexoraClipEventTrackTests)
  add_executable(NexoraRootTranslationTrackTests RootTranslationTrackTests.cpp)
  target_link_libraries(NexoraRootTranslationTrackTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraRootTranslationTrackTests)
  add_test(NAME animation.v2_m8_root_translation_track COMMAND NexoraRootTranslationTrackTests)

  add_executable(NexoraCharacterPoseRuntimeTests CharacterPoseRuntimeTests.cpp)
  target_link_libraries(NexoraCharacterPoseRuntimeTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraCharacterPoseRuntimeTests)
  add_test(NAME animation.v2_m8_character_pose_runtime COMMAND NexoraCharacterPoseRuntimeTests)

  add_executable(NexoraInertialBlendTests InertialBlendTests.cpp)
  target_link_libraries(NexoraInertialBlendTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraInertialBlendTests)
  add_test(NAME animation.v2_m8_inertial_pose_blend COMMAND NexoraInertialBlendTests)

  add_executable(NexoraPoseGraphTests PoseGraphTests.cpp)
  target_link_libraries(NexoraPoseGraphTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraPoseGraphTests)
  add_test(NAME animation.v2_m8_synchronized_trs_graph COMMAND NexoraPoseGraphTests)

  add_executable(NexoraSyncGroupTests SyncGroupTests.cpp)
  target_link_libraries(NexoraSyncGroupTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraSyncGroupTests)
  add_test(NAME animation.v2_m8_marker_sync COMMAND NexoraSyncGroupTests)

  add_executable(NexoraAnimationTests PoseTests.cpp)
  target_link_libraries(NexoraAnimationTests PRIVATE Nexora::Animation)
  nexora_apply_defaults(NexoraAnimationTests)
  add_test(NAME animation.v2_m8_pose_storage_retarget COMMAND NexoraAnimationTests)
endif()
