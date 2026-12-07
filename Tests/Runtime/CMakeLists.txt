include(NexoraTarget)
add_executable(NexoraShaderRuntimeTests ShaderRuntimeTests.cpp)
target_link_libraries(NexoraShaderRuntimeTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraShaderRuntimeTests)
add_test(NAME runtime.shader_artifact_contracts COMMAND NexoraShaderRuntimeTests)

add_executable(NexoraRuntimeTests RuntimeTests.cpp)
target_link_libraries(NexoraRuntimeTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraRuntimeTests)
add_test(NAME runtime.v1_m4_m11_contracts COMMAND NexoraRuntimeTests)

add_executable(NexoraGameWorldTests GameWorldTests.cpp)
target_link_libraries(NexoraGameWorldTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameWorldTests)
add_test(NAME api.game_world_facade COMMAND NexoraGameWorldTests)

add_executable(NexoraTransformTests TransformTests.cpp)
target_link_libraries(NexoraTransformTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraTransformTests)
add_test(NAME runtime.transform_rotation_scale COMMAND NexoraTransformTests)

add_executable(NexoraParentingTests ParentingTests.cpp)
target_link_libraries(NexoraParentingTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraParentingTests)
add_test(NAME runtime.entity_parenting COMMAND NexoraParentingTests)

add_executable(NexoraSceneWorldPoseTests SceneWorldPoseTests.cpp)
target_link_libraries(NexoraSceneWorldPoseTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraSceneWorldPoseTests)
add_test(NAME runtime.scene_world_pose_snapshot COMMAND NexoraSceneWorldPoseTests)
set_tests_properties(runtime.scene_world_pose_snapshot PROPERTIES TIMEOUT 90)

add_executable(NexoraRenderSyncTests RenderSyncTests.cpp)
target_link_libraries(NexoraRenderSyncTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraRenderSyncTests)
add_test(NAME runtime.render_sync COMMAND NexoraRenderSyncTests)

add_executable(NexoraGameplayHostBridgeTests GameplayHostBridgeTests.cpp)
target_link_libraries(NexoraGameplayHostBridgeTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayHostBridgeTests)
add_test(NAME api.gameplay_host_bridge COMMAND NexoraGameplayHostBridgeTests)
if(NEXORA_ENABLE_EDITOR_SDK)
  add_executable(NexoraExternalPlaySessionTests ExternalPlaySessionTests.cpp)
  target_link_libraries(NexoraExternalPlaySessionTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraExternalPlaySessionTests)
  add_test(NAME runtime.external_play_session COMMAND NexoraExternalPlaySessionTests)
endif()

if(NEXORA_ENABLE_SHIPPING)
  add_executable(NexoraV1M12Tests V1M12Tests.cpp)
  target_link_libraries(NexoraV1M12Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M12Tests)
  add_test(NAME runtime.v1_m12_shipping COMMAND NexoraV1M12Tests)

  if(NEXORA_ENABLE_NETWORK)
    add_executable(NexoraV2M12Tests V2M12Tests.cpp)
    target_link_libraries(NexoraV2M12Tests PRIVATE Nexora::Runtime Nexora::Network)
    nexora_apply_defaults(NexoraV2M12Tests)
    add_test(NAME runtime.v2_m12_hardening_reference_projects COMMAND NexoraV2M12Tests)
  endif()
else()
  add_test(NAME runtime.v1_m12_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M12 shipping implementation stripped")
endif()

add_executable(NexoraBoundedSceneSaveTests BoundedSceneSaveTests.cpp)
target_link_libraries(NexoraBoundedSceneSaveTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraBoundedSceneSaveTests)
add_test(NAME runtime.bounded_scene_save COMMAND NexoraBoundedSceneSaveTests)

add_executable(NexoraWorldIdentityTests WorldIdentityTests.cpp)
target_link_libraries(NexoraWorldIdentityTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraWorldIdentityTests)
add_test(NAME runtime.world_identity_exhaustion COMMAND NexoraWorldIdentityTests)

add_executable(NexoraV1M7Tests V1M7Tests.cpp)
target_link_libraries(NexoraV1M7Tests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraV1M7Tests)
add_test(NAME runtime.v1_m7_input_ui_localization COMMAND NexoraV1M7Tests)

if(NEXORA_ENABLE_GAMEPLAY_SIMULATION)
  add_executable(NexoraV1M8Tests V1M8Tests.cpp)
  target_link_libraries(NexoraV1M8Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M8Tests)
  add_test(NAME runtime.v1_m8_gameplay_simulation COMMAND NexoraV1M8Tests)
else()
  add_test(NAME runtime.v1_m8_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M8 gameplay simulation stripped")
endif()

if(NEXORA_ENABLE_AI_RUNTIME_BRIDGE)
  add_executable(NexoraAIIntentAdapterTests AIIntentAdapterTests.cpp)
  target_link_libraries(NexoraAIIntentAdapterTests PRIVATE Nexora::AIIntegration)
  nexora_apply_defaults(NexoraAIIntentAdapterTests)
  add_test(NAME runtime.v2_m7_ai_character_intent_bridge COMMAND NexoraAIIntentAdapterTests)
  if(NEXORA_ENABLE_LARGE_WORLD)
    add_executable(NexoraNavMeshPreparedBatchTests NavMeshPreparedBatchTests.cpp)
    target_link_libraries(NexoraNavMeshPreparedBatchTests PRIVATE Nexora::AIIntegration)
    nexora_apply_defaults(NexoraNavMeshPreparedBatchTests)
    add_test(NAME runtime.v2_m7_navmesh_prepared_batch COMMAND NexoraNavMeshPreparedBatchTests)
    add_test(NAME runtime.v2_m7_navmesh_prepared_batch_limits COMMAND NexoraNavMeshPreparedBatchTests limits)
    set_tests_properties(runtime.v2_m7_navmesh_prepared_batch runtime.v2_m7_navmesh_prepared_batch_limits
      PROPERTIES TIMEOUT 120)
    # This allocator-interception proof is scoped to the Linux manual client profiles.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      add_test(NAME runtime.v2_m7_navmesh_prepared_batch_faults COMMAND NexoraNavMeshPreparedBatchTests faults)
      set_tests_properties(runtime.v2_m7_navmesh_prepared_batch_faults PROPERTIES TIMEOUT 120)
    endif()
    add_executable(NexoraGoalWorldTests GoalWorldTests.cpp)
    target_link_libraries(NexoraGoalWorldTests PRIVATE Nexora::AIIntegration)
    nexora_apply_defaults(NexoraGoalWorldTests)
    add_test(NAME runtime.v2_m7_goal_world COMMAND NexoraGoalWorldTests)
    add_test(NAME runtime.v2_m7_goal_world_limits COMMAND NexoraGoalWorldTests limits)
    add_test(NAME runtime.v2_m7_goal_world_process
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GoalWorldProcessTests.py"
        --exe "$<TARGET_FILE:NexoraGoalWorldTests>")
    set_tests_properties(runtime.v2_m7_goal_world runtime.v2_m7_goal_world_limits
      runtime.v2_m7_goal_world_process PROPERTIES TIMEOUT 240)
    add_executable(NexoraNavMeshWorldTests NavMeshWorldTests.cpp)
    target_link_libraries(NexoraNavMeshWorldTests PRIVATE Nexora::AIIntegration)
    nexora_apply_defaults(NexoraNavMeshWorldTests)
    add_test(NAME runtime.v2_m7_navmesh_world COMMAND NexoraNavMeshWorldTests)
    add_test(NAME runtime.v2_m7_navmesh_world_limits COMMAND NexoraNavMeshWorldTests limits)
    add_test(NAME runtime.v2_m7_navmesh_world_process
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NavMeshWorldProcessTests.py"
        --exe "$<TARGET_FILE:NexoraNavMeshWorldTests>")
    set_tests_properties(runtime.v2_m7_navmesh_world runtime.v2_m7_navmesh_world_limits
      runtime.v2_m7_navmesh_world_process PROPERTIES TIMEOUT 240)
    add_executable(NexoraNavMeshRevisionTests NavMeshRevisionTests.cpp)
    target_link_libraries(NexoraNavMeshRevisionTests PRIVATE Nexora::AIIntegration)
    nexora_apply_defaults(NexoraNavMeshRevisionTests)
    add_test(NAME runtime.v2_m7_navmesh_revisions COMMAND NexoraNavMeshRevisionTests)
    add_test(NAME runtime.v2_m7_navmesh_revision_limits COMMAND NexoraNavMeshRevisionTests limits)
    set_tests_properties(runtime.v2_m7_navmesh_revisions runtime.v2_m7_navmesh_revision_limits PROPERTIES TIMEOUT 120)
    add_executable(NexoraNavMeshCellStreamerTests NavMeshCellStreamerTests.cpp)
    target_link_libraries(NexoraNavMeshCellStreamerTests PRIVATE Nexora::AIIntegration)
    if(NEXORA_ENABLE_NAVMESH_COOK)
      target_link_libraries(NexoraNavMeshCellStreamerTests PRIVATE Nexora::NavMeshCook)
      target_compile_definitions(NexoraNavMeshCellStreamerTests PRIVATE NEXORA_TEST_NAVMESH_ATLAS=1)
    endif()
    nexora_apply_defaults(NexoraNavMeshCellStreamerTests)
    add_test(NAME runtime.v2_m7_navmesh_cell_streaming COMMAND NexoraNavMeshCellStreamerTests)
    set_tests_properties(runtime.v2_m7_navmesh_cell_streaming PROPERTIES TIMEOUT 60)
    add_executable(NexoraNavMeshCharacterFollowerTests NavMeshCharacterFollowerTests.cpp)
    target_link_libraries(NexoraNavMeshCharacterFollowerTests PRIVATE Nexora::AIIntegration)
    nexora_apply_defaults(NexoraNavMeshCharacterFollowerTests)
    add_test(NAME runtime.v2_m7_navmesh_character_follower COMMAND NexoraNavMeshCharacterFollowerTests)
    set_tests_properties(runtime.v2_m7_navmesh_character_follower PROPERTIES TIMEOUT 60)
    add_test(NAME runtime.v2_m7_navmesh_navigation_goals COMMAND NexoraNavMeshCharacterFollowerTests agents)
    set_tests_properties(runtime.v2_m7_navmesh_navigation_goals PROPERTIES TIMEOUT 60)
  endif()
else()
  add_test(NAME runtime.v2_m7_ai_character_intent_bridge_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V2-M7 AI Runtime bridge stripped")
endif()

if(NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE)
  add_executable(NexoraReplicatedWorldTests ReplicatedWorldTests.cpp)
  target_include_directories(NexoraReplicatedWorldTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedWorldTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedWorldTests)
  add_test(NAME runtime.v2_m6_replicated_world COMMAND NexoraReplicatedWorldTests model)
  add_test(NAME runtime.v2_m6_replicated_world_limits COMMAND NexoraReplicatedWorldTests limits)
  add_test(NAME runtime.v2_m6_replicated_world_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedWorldWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedWorldTests>")
  add_executable(NexoraReplicatedWorldNativeTests ReplicatedWorldNativeTests.cpp)
  target_include_directories(NexoraReplicatedWorldNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedWorldNativeTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedWorldNativeTests)
  add_test(NAME runtime.v2_m6_replicated_world_udp COMMAND NexoraReplicatedWorldNativeTests udp)
  add_test(NAME runtime.v2_m6_replicated_world_dtls COMMAND NexoraReplicatedWorldNativeTests dtls)
  add_test(NAME runtime.v2_m6_replicated_world_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedWorldProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedWorldNativeTests>")
  add_test(NAME runtime.v2_m6_replicated_world_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedWorldProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedWorldNativeTests>" --secure)
  set_tests_properties(runtime.v2_m6_replicated_world runtime.v2_m6_replicated_world_limits
    runtime.v2_m6_replicated_world_wire_process runtime.v2_m6_replicated_world_udp
    runtime.v2_m6_replicated_world_dtls runtime.v2_m6_replicated_world_udp_process
    runtime.v2_m6_replicated_world_dtls_process PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraReplicatedInterpolationTests ReplicatedInterpolationTests.cpp)
  target_include_directories(NexoraReplicatedInterpolationTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedInterpolationTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedInterpolationTests)
  add_test(NAME runtime.v2_m6_replicated_interpolation COMMAND NexoraReplicatedInterpolationTests model)
  add_test(NAME runtime.v2_m6_replicated_interpolation_limits COMMAND NexoraReplicatedInterpolationTests limits)
  add_test(NAME runtime.v2_m6_replicated_interpolation_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedInterpolationWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedInterpolationTests>")
  add_executable(NexoraReplicatedInterpolationNativeTests ReplicatedInterpolationNativeTests.cpp)
  target_include_directories(NexoraReplicatedInterpolationNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedInterpolationNativeTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedInterpolationNativeTests)
  add_test(NAME runtime.v2_m6_replicated_interpolation_udp COMMAND NexoraReplicatedInterpolationNativeTests udp)
  add_test(NAME runtime.v2_m6_replicated_interpolation_dtls COMMAND NexoraReplicatedInterpolationNativeTests dtls)
  add_test(NAME runtime.v2_m6_replicated_interpolation_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedInterpolationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedInterpolationNativeTests>")
  add_test(NAME runtime.v2_m6_replicated_interpolation_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedInterpolationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedInterpolationNativeTests>" --secure)
  set_tests_properties(runtime.v2_m6_replicated_interpolation runtime.v2_m6_replicated_interpolation_limits
    runtime.v2_m6_replicated_interpolation_wire_process runtime.v2_m6_replicated_interpolation_udp
    runtime.v2_m6_replicated_interpolation_dtls runtime.v2_m6_replicated_interpolation_udp_process
    runtime.v2_m6_replicated_interpolation_dtls_process PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraReplicatedCaptureTests ReplicatedCaptureTests.cpp)
  target_include_directories(NexoraReplicatedCaptureTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedCaptureTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedCaptureTests)
  add_test(NAME runtime.v2_m6_replicated_capture COMMAND NexoraReplicatedCaptureTests model)
  add_test(NAME runtime.v2_m6_replicated_capture_limits COMMAND NexoraReplicatedCaptureTests limits)
  add_test(NAME runtime.v2_m6_replicated_capture_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedCaptureWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedCaptureTests>")
  add_executable(NexoraReplicatedCaptureNativeTests ReplicatedCaptureNativeTests.cpp)
  target_include_directories(NexoraReplicatedCaptureNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
  target_link_libraries(NexoraReplicatedCaptureNativeTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraReplicatedCaptureNativeTests)
  add_test(NAME runtime.v2_m6_replicated_capture_udp COMMAND NexoraReplicatedCaptureNativeTests udp)
  add_test(NAME runtime.v2_m6_replicated_capture_dtls COMMAND NexoraReplicatedCaptureNativeTests dtls)
  add_test(NAME runtime.v2_m6_replicated_capture_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedCaptureProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedCaptureNativeTests>")
  add_test(NAME runtime.v2_m6_replicated_capture_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReplicatedCaptureProcessTests.py"
      --exe "$<TARGET_FILE:NexoraReplicatedCaptureNativeTests>" --secure)
  set_tests_properties(runtime.v2_m6_replicated_capture runtime.v2_m6_replicated_capture_limits
    runtime.v2_m6_replicated_capture_wire_process runtime.v2_m6_replicated_capture_udp
    runtime.v2_m6_replicated_capture_dtls runtime.v2_m6_replicated_capture_udp_process
    runtime.v2_m6_replicated_capture_dtls_process PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraCharacterPredictionTests CharacterPredictionTests.cpp)
  target_link_libraries(NexoraCharacterPredictionTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraCharacterPredictionTests)
  add_test(NAME runtime.v2_m6_character_prediction COMMAND NexoraCharacterPredictionTests)
  add_test(NAME runtime.v2_m6_character_prediction_udp COMMAND NexoraCharacterPredictionTests udp)
  set_tests_properties(runtime.v2_m6_character_prediction_udp PROPERTIES TIMEOUT 30)
  if(NEXORA_NETWORK_DTLS_BACKEND STREQUAL "OPENSSL")
    add_test(NAME runtime.v2_m6_character_prediction_dtls COMMAND NexoraCharacterPredictionTests dtls)
    set_tests_properties(runtime.v2_m6_character_prediction_dtls PROPERTIES TIMEOUT 30)
  endif()
  add_executable(NexoraCharacterAuthorityTests CharacterAuthorityTests.cpp)
  target_link_libraries(NexoraCharacterAuthorityTests PRIVATE Nexora::NetworkIntegration)
  nexora_apply_defaults(NexoraCharacterAuthorityTests)
  add_test(NAME runtime.v2_m6_character_authority COMMAND NexoraCharacterAuthorityTests)
  add_test(NAME runtime.v2_m6_character_authority_limits COMMAND NexoraCharacterAuthorityTests limits)
  set_tests_properties(runtime.v2_m6_character_authority runtime.v2_m6_character_authority_limits
    PROPERTIES TIMEOUT 90)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    add_executable(NexoraCharacterSessionTests CharacterSessionTests.cpp)
    target_link_libraries(NexoraCharacterSessionTests PRIVATE Nexora::NetworkIntegration)
    target_include_directories(NexoraCharacterSessionTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
    nexora_apply_defaults(NexoraCharacterSessionTests)
    add_executable(NexoraCharacterSessionNativeTests CharacterSessionNativeTests.cpp)
    target_link_libraries(NexoraCharacterSessionNativeTests PRIVATE Nexora::NetworkIntegration)
    target_include_directories(NexoraCharacterSessionNativeTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Network")
    nexora_apply_defaults(NexoraCharacterSessionNativeTests)
    add_test(NAME runtime.v2_m6_character_session COMMAND NexoraCharacterSessionTests)
    add_test(NAME runtime.v2_m6_character_session_limits COMMAND NexoraCharacterSessionTests limits)
    add_test(NAME runtime.v2_m6_character_session_wire_process
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CharacterSessionWireProcessTests.py"
        --exe "$<TARGET_FILE:NexoraCharacterSessionTests>")
    add_test(NAME runtime.v2_m6_character_session_udp COMMAND NexoraCharacterSessionNativeTests udp)
    add_test(NAME runtime.v2_m6_character_session_dtls COMMAND NexoraCharacterSessionNativeTests dtls)
    add_test(NAME runtime.v2_m6_character_session_udp_process
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CharacterSessionProcessTests.py"
        --exe "$<TARGET_FILE:NexoraCharacterSessionNativeTests>")
    add_test(NAME runtime.v2_m6_character_session_dtls_process
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CharacterSessionProcessTests.py"
        --exe "$<TARGET_FILE:NexoraCharacterSessionNativeTests>" --secure)
    set_tests_properties(runtime.v2_m6_character_session runtime.v2_m6_character_session_limits
      runtime.v2_m6_character_session_wire_process runtime.v2_m6_character_session_udp
      runtime.v2_m6_character_session_dtls runtime.v2_m6_character_session_udp_process
      runtime.v2_m6_character_session_dtls_process PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  endif()

endif()

if(NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE)
  add_executable(NexoraAuthoredCharacterSyncTests AuthoredCharacterSyncTests.cpp)
  target_link_libraries(NexoraAuthoredCharacterSyncTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAuthoredCharacterSyncTests)
  add_test(NAME runtime.v2_m8_authored_sync_clocks COMMAND NexoraAuthoredCharacterSyncTests clocks)
  add_test(NAME runtime.v2_m8_authored_sync_limits COMMAND NexoraAuthoredCharacterSyncTests limits)
  add_test(NAME runtime.v2_m8_authored_sync_state COMMAND NexoraAuthoredCharacterSyncTests state)
  set_tests_properties(runtime.v2_m8_authored_sync_clocks runtime.v2_m8_authored_sync_limits
    runtime.v2_m8_authored_sync_state PROPERTIES TIMEOUT 120)
  add_executable(NexoraCompressedRootCharacterTests CompressedRootCharacterTests.cpp)
  target_link_libraries(NexoraCompressedRootCharacterTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraCompressedRootCharacterTests)
  add_test(NAME runtime.v2_m8_compressed_root_character COMMAND NexoraCompressedRootCharacterTests)
  set_tests_properties(runtime.v2_m8_compressed_root_character PROPERTIES TIMEOUT 120)
  add_executable(NexoraAuthoredCharacterLayerTests AuthoredCharacterLayerTests.cpp)
  target_link_libraries(NexoraAuthoredCharacterLayerTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAuthoredCharacterLayerTests)
  add_test(NAME runtime.v2_m8_authored_character_layers COMMAND NexoraAuthoredCharacterLayerTests)
  add_test(NAME runtime.v2_m8_authored_layer_limits COMMAND NexoraAuthoredCharacterLayerTests limits)
  set_tests_properties(runtime.v2_m8_authored_character_layers runtime.v2_m8_authored_layer_limits PROPERTIES TIMEOUT 120)
  add_executable(NexoraAuthoredCharacterStateMachineTests AuthoredCharacterStateMachineTests.cpp)
  target_link_libraries(NexoraAuthoredCharacterStateMachineTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAuthoredCharacterStateMachineTests)
  add_test(NAME runtime.v2_m8_animation_state_machine COMMAND NexoraAuthoredCharacterStateMachineTests)
  add_test(NAME runtime.v2_m8_animation_state_limits COMMAND NexoraAuthoredCharacterStateMachineTests limits)
  add_test(NAME runtime.v2_m8_animation_transition_policy COMMAND NexoraAuthoredCharacterStateMachineTests policy)
  set_tests_properties(runtime.v2_m8_animation_transition_policy PROPERTIES TIMEOUT 120)
  set_tests_properties(runtime.v2_m8_animation_state_machine runtime.v2_m8_animation_state_limits PROPERTIES TIMEOUT 120)
  add_executable(NexoraAuthoredCharacterPlayerTests AuthoredCharacterPlayerTests.cpp)
  target_link_libraries(NexoraAuthoredCharacterPlayerTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAuthoredCharacterPlayerTests)
  add_test(NAME runtime.v2_m8_authored_character_player COMMAND NexoraAuthoredCharacterPlayerTests)
  add_test(NAME runtime.v2_m8_authored_character_limits COMMAND NexoraAuthoredCharacterPlayerTests limits)
  set_tests_properties(runtime.v2_m8_authored_character_player runtime.v2_m8_authored_character_limits PROPERTIES TIMEOUT 120)
  add_executable(NexoraAdditiveCharacterRuntimeTests AdditiveCharacterRuntimeTests.cpp)
  target_link_libraries(NexoraAdditiveCharacterRuntimeTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAdditiveCharacterRuntimeTests)
  add_test(NAME runtime.v2_m8_additive_pose_layers COMMAND NexoraAdditiveCharacterRuntimeTests)
  set_tests_properties(runtime.v2_m8_additive_pose_layers PROPERTIES TIMEOUT 60)
  add_executable(NexoraStateWorldTests StateWorldTests.cpp)
  target_link_libraries(NexoraStateWorldTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraStateWorldTests)
  add_test(NAME runtime.v2_m8_state_world COMMAND NexoraStateWorldTests model)
  add_test(NAME runtime.v2_m8_state_world_limits COMMAND NexoraStateWorldTests limits)
  add_test(NAME runtime.v2_m8_state_world_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/StateWorldProcessTests.py"
      --exe "$<TARGET_FILE:NexoraStateWorldTests>")
  set_tests_properties(runtime.v2_m8_state_world runtime.v2_m8_state_world_limits
    runtime.v2_m8_state_world_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraStateRotationTests StateRotationTests.cpp)
  target_link_libraries(NexoraStateRotationTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraStateRotationTests)
  add_test(NAME runtime.v2_m8_state_rotation COMMAND NexoraStateRotationTests model)
  add_test(NAME runtime.v2_m8_state_rotation_limits COMMAND NexoraStateRotationTests limits)
  add_test(NAME runtime.v2_m8_state_rotation_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/StateRotationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraStateRotationTests>")
  set_tests_properties(runtime.v2_m8_state_rotation runtime.v2_m8_state_rotation_limits
    runtime.v2_m8_state_rotation_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraAuthoredRotationTests AuthoredRotationTests.cpp)
  target_link_libraries(NexoraAuthoredRotationTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraAuthoredRotationTests)
  add_test(NAME runtime.v2_m8_authored_rotation COMMAND NexoraAuthoredRotationTests model)
  add_test(NAME runtime.v2_m8_authored_rotation_limits COMMAND NexoraAuthoredRotationTests limits)
  add_test(NAME runtime.v2_m8_authored_rotation_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/AuthoredRotationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraAuthoredRotationTests>")
  set_tests_properties(runtime.v2_m8_authored_rotation runtime.v2_m8_authored_rotation_limits
    runtime.v2_m8_authored_rotation_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraTransformRetargetTests TransformRetargetTests.cpp)
  target_link_libraries(NexoraTransformRetargetTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraTransformRetargetTests)
  add_test(NAME runtime.v2_m8_transform_retarget COMMAND NexoraTransformRetargetTests model)
  add_test(NAME runtime.v2_m8_transform_retarget_limits COMMAND NexoraTransformRetargetTests limits)
  add_test(NAME runtime.v2_m8_transform_retarget_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/TransformRetargetProcessTests.py"
      --exe "$<TARGET_FILE:NexoraTransformRetargetTests>")
  set_tests_properties(runtime.v2_m8_transform_retarget runtime.v2_m8_transform_retarget_limits
    runtime.v2_m8_transform_retarget_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraContinuousRotationTests ContinuousRotationTests.cpp)
  target_link_libraries(NexoraContinuousRotationTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraContinuousRotationTests)
  add_test(NAME runtime.v2_m8_continuous_rotation COMMAND NexoraContinuousRotationTests model)
  add_test(NAME runtime.v2_m8_continuous_rotation_limits COMMAND NexoraContinuousRotationTests limits)
  add_test(NAME runtime.v2_m8_continuous_rotation_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ContinuousRotationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraContinuousRotationTests>")
  set_tests_properties(runtime.v2_m8_continuous_rotation runtime.v2_m8_continuous_rotation_limits
    runtime.v2_m8_continuous_rotation_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraRotationRetargetTests RotationRetargetTests.cpp)
  target_link_libraries(NexoraRotationRetargetTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraRotationRetargetTests)
  add_test(NAME runtime.v2_m8_rotation_retarget COMMAND NexoraRotationRetargetTests model)
  add_test(NAME runtime.v2_m8_rotation_retarget_limits COMMAND NexoraRotationRetargetTests limits)
  add_test(NAME runtime.v2_m8_rotation_retarget_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RotationRetargetProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRotationRetargetTests>")
  set_tests_properties(runtime.v2_m8_rotation_retarget runtime.v2_m8_rotation_retarget_limits
    runtime.v2_m8_rotation_retarget_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraOrientedCharacterTests OrientedCharacterTests.cpp)
  target_link_libraries(NexoraOrientedCharacterTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraOrientedCharacterTests)
  add_test(NAME runtime.v2_m8_oriented_character COMMAND NexoraOrientedCharacterTests model)
  add_test(NAME runtime.v2_m8_oriented_character_limits COMMAND NexoraOrientedCharacterTests limits)
  add_test(NAME runtime.v2_m8_oriented_character_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/OrientedCharacterProcessTests.py"
      --exe "$<TARGET_FILE:NexoraOrientedCharacterTests>")
  set_tests_properties(runtime.v2_m8_oriented_character runtime.v2_m8_oriented_character_limits
    runtime.v2_m8_oriented_character_process PROPERTIES TIMEOUT 120)
  add_executable(NexoraWarpedCharacterRuntimeTests WarpedCharacterRuntimeTests.cpp)
  target_link_libraries(NexoraWarpedCharacterRuntimeTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraWarpedCharacterRuntimeTests)
  add_test(NAME runtime.v2_m8_warped_character_motor COMMAND NexoraWarpedCharacterRuntimeTests)
  add_executable(NexoraRetargetedCharacterRuntimeTests RetargetedCharacterRuntimeTests.cpp)
  target_link_libraries(NexoraRetargetedCharacterRuntimeTests PRIVATE Nexora::AnimationIntegration)
  nexora_apply_defaults(NexoraRetargetedCharacterRuntimeTests)
  add_test(NAME runtime.v2_m8_retargeted_character_motor COMMAND NexoraRetargetedCharacterRuntimeTests)
  set_tests_properties(runtime.v2_m8_retargeted_character_motor PROPERTIES TIMEOUT 45)
endif()

if(NEXORA_ENABLE_LARGE_WORLD)
  add_executable(NexoraV1M10Tests V1M10Tests.cpp)
  target_link_libraries(NexoraV1M10Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M10Tests)
  add_test(NAME runtime.v1_m10_large_world COMMAND NexoraV1M10Tests)
else()
  add_test(NAME runtime.v1_m10_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M10 large world stripped")
endif()

if(NEXORA_ENABLE_PLATFORM)
  add_executable(NexoraV1M11Tests V1M11Tests.cpp)
  target_link_libraries(NexoraV1M11Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M11Tests)
  add_test(NAME runtime.v1_m11_platform COMMAND NexoraV1M11Tests)
else()
  add_test(NAME runtime.v1_m11_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M11 platform integration stripped")
endif()

if(NEXORA_ENABLE_PRESENTATION)
  if(NEXORA_ENABLE_ANIMATION_V2)
    if(NEXORA_ENABLE_GAMEPLAY_SIMULATION)
      add_executable(NexoraCharacterAnimationTests CharacterAnimationTests.cpp)
      target_link_libraries(NexoraCharacterAnimationTests PRIVATE Nexora::Runtime Nexora::Animation)
      nexora_apply_defaults(NexoraCharacterAnimationTests)
      add_test(NAME animation.v2_m8_character_motor_integration COMMAND NexoraCharacterAnimationTests)
    endif()
    add_executable(NexoraSyncGroupGraphTests SyncGroupGraphTests.cpp)
    target_link_libraries(NexoraSyncGroupGraphTests PRIVATE Nexora::Runtime Nexora::Animation)
    nexora_apply_defaults(NexoraSyncGroupGraphTests)
    add_test(NAME animation.v2_m8_sync_group_graph COMMAND NexoraSyncGroupGraphTests)
  endif()

  add_executable(NexoraV1M9Tests V1M9Tests.cpp)
  target_link_libraries(NexoraV1M9Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M9Tests)
  add_test(NAME runtime.v1_m9_presentation COMMAND NexoraV1M9Tests)

  add_executable(NexoraV2M9Tests V2M9Tests.cpp)
  target_link_libraries(NexoraV2M9Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV2M9Tests)
  add_test(NAME runtime.v2_m9_timeline_ui_audio_media COMMAND NexoraV2M9Tests)
else()
  add_test(NAME runtime.v1_m9_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M9 presentation stripped")
endif()

add_executable(NexoraV1M4Tests V1M4Tests.cpp)
target_link_libraries(NexoraV1M4Tests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraV1M4Tests)
add_test(NAME runtime.v1_m4_vertical_slice COMMAND NexoraV1M4Tests)

add_executable(NexoraGameplayModuleHostTests GameplayModuleHostTests.cpp)
target_link_libraries(NexoraGameplayModuleHostTests PRIVATE Nexora::Runtime)
target_include_directories(NexoraGameplayModuleHostTests PRIVATE "${PROJECT_SOURCE_DIR}/Tests/Gameplay")
nexora_apply_defaults(NexoraGameplayModuleHostTests)
add_test(NAME runtime.gameplay_module_host COMMAND NexoraGameplayModuleHostTests)

add_executable(NexoraGameplayReloadTransactionTests GameplayReloadTransactionTests.cpp)
target_link_libraries(NexoraGameplayReloadTransactionTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayReloadTransactionTests)
add_test(NAME runtime.gameplay_reload_transaction COMMAND NexoraGameplayReloadTransactionTests)
set_tests_properties(runtime.gameplay_reload_transaction PROPERTIES TIMEOUT 60)

foreach(generation IN ITEMS First Second Failing BadAbi)
  add_library(NexoraDynamicGameplay${generation} MODULE DynamicGameplayModule.cpp)
  target_link_libraries(NexoraDynamicGameplay${generation} PRIVATE Nexora::Foundation)
  nexora_apply_defaults(NexoraDynamicGameplay${generation})
endforeach()
target_compile_definitions(NexoraDynamicGameplayFirst PRIVATE NEXORA_TEST_GENERATION=1)
target_compile_definitions(NexoraDynamicGameplaySecond PRIVATE NEXORA_TEST_GENERATION=2)
target_compile_definitions(NexoraDynamicGameplayFailing PRIVATE
  NEXORA_TEST_GENERATION=3 NEXORA_TEST_FAIL_RESTORE=1 NEXORA_TEST_HOST_FINALIZER=1)
target_compile_definitions(NexoraDynamicGameplayBadAbi PRIVATE NEXORA_TEST_BAD_ABI=1)
if(APPLE)
  add_library(NexoraDynamicGameplayPinned MODULE DynamicGameplayModule.cpp)
  target_link_libraries(NexoraDynamicGameplayPinned PRIVATE Nexora::Foundation)
  target_compile_definitions(NexoraDynamicGameplayPinned PRIVATE NEXORA_TEST_TLS_STATE=1)
  nexora_apply_defaults(NexoraDynamicGameplayPinned)
endif()

add_executable(NexoraDynamicGameplayModuleTests DynamicGameplayModuleTests.cpp)
add_dependencies(NexoraDynamicGameplayModuleTests
  NexoraDynamicGameplayFirst NexoraDynamicGameplaySecond NexoraDynamicGameplayFailing)
target_link_libraries(NexoraDynamicGameplayModuleTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraDynamicGameplayModuleTests)
add_test(NAME runtime.dynamic_gameplay_module
  COMMAND NexoraDynamicGameplayModuleTests
    $<TARGET_FILE:NexoraDynamicGameplayFirst>
    $<TARGET_FILE:NexoraDynamicGameplaySecond>
    $<TARGET_FILE:NexoraDynamicGameplayFailing>)

if(NEXORA_ENABLE_ZIG_GAMEPLAY)
  include("${PROJECT_SOURCE_DIR}/CMake/Modules/NexoraGameProject.cmake")
  if(WIN32)
    set(reload_module_directory bin)
  else()
    set(reload_module_directory lib)
  endif()
  set(reload_script_targets)
  set(reload_script_modules)
  foreach(variant IN ITEMS normal restore init start schema no-migration candidate)
    set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/GameReloadScript/project-${variant}.json")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/reload-script-${variant}")
    nexora_add_game_module(NexoraReloadScript_${variant}
      PROJECT "${manifest}" OUTPUT "${output}" ZIG "${NEXORA_ZIG_EXECUTABLE}")
    file(READ "${manifest}" project)
    string(JSON module_name GET "${project}" module_name)
    list(APPEND reload_script_targets NexoraReloadScript_${variant})
    set(module_path "${output}/${reload_module_directory}/${CMAKE_SHARED_LIBRARY_PREFIX}${module_name}${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(variant STREQUAL "candidate")
      set(reload_candidate_module "${module_path}")
    else()
      list(APPEND reload_script_modules "${module_path}")
    endif()
  endforeach()
  add_executable(NexoraZigReloadTransactionTests ZigReloadTransactionTests.cpp)
  target_link_libraries(NexoraZigReloadTransactionTests PRIVATE Nexora::Runtime ${CMAKE_DL_LIBS})
  add_dependencies(NexoraZigReloadTransactionTests ${reload_script_targets}
    NexoraDynamicGameplayBadAbi NexoraDynamicGameplayFailing)
  set(reload_pinned_module)
  if(APPLE)
    add_dependencies(NexoraZigReloadTransactionTests NexoraDynamicGameplayPinned)
    list(APPEND reload_pinned_module $<TARGET_FILE:NexoraDynamicGameplayPinned>)
  endif()
  nexora_apply_defaults(NexoraZigReloadTransactionTests)
  add_test(NAME runtime.zig_reload_transaction COMMAND NexoraZigReloadTransactionTests
    ${reload_script_modules} $<TARGET_FILE:NexoraDynamicGameplayBadAbi>
    $<TARGET_FILE:NexoraDynamicGameplayFailing> ${reload_pinned_module} "${reload_candidate_module}")
  set_tests_properties(runtime.zig_reload_transaction PROPERTIES TIMEOUT 120)
endif()

if(NEXORA_ENABLE_ASSET_PIPELINE)
  add_executable(NexoraGameLaunchTests GameLaunchTests.cpp)
  target_link_libraries(NexoraGameLaunchTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraGameLaunchTests)
  if(MINGW)
    target_link_options(NexoraGameLaunchTests PRIVATE -municode)
  endif()
  add_test(NAME runtime.game_launch_descriptor COMMAND NexoraGameLaunchTests)
  add_executable(NexoraGameSceneSessionTests GameSceneSessionTests.cpp)
  if(MINGW)
    target_link_options(NexoraGameSceneSessionTests PRIVATE -municode)
  endif()
  target_link_libraries(NexoraGameSceneSessionTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraGameSceneSessionTests)
  add_test(NAME runtime.game_scene_session COMMAND NexoraGameSceneSessionTests)
  set_tests_properties(runtime.game_scene_session PROPERTIES TIMEOUT 120)
  if(NEXORA_ZIG_EXECUTABLE)
    include("${PROJECT_SOURCE_DIR}/CMake/Modules/NexoraGameProject.cmake")
    nexora_add_game_module(NexoraGameSceneScriptFixture
      PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/GameSceneScript/project.json"
      OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/game-scene-script"
      ZIG "${NEXORA_ZIG_EXECUTABLE}")
    add_dependencies(NexoraGameSceneSessionTests NexoraGameSceneScriptFixture)
    if(NEXORA_ENABLE_PROJECT_PLAYER_NATIVE)
      foreach(scene_fixture IN ITEMS visual stress)
        nexora_add_game_module(NexoraGameScene${scene_fixture}Fixture
          PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/GameSceneScript/project-${scene_fixture}.json"
          OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/game-scene-${scene_fixture}"
          ZIG "${NEXORA_ZIG_EXECUTABLE}")
        add_dependencies(NexoraGameSceneSessionTests NexoraGameScene${scene_fixture}Fixture)
      endforeach()
    endif()
    if(WIN32)
      set(scene_module_directory bin)
    else()
      set(scene_module_directory lib)
    endif()
    add_test(NAME runtime.game_scene_zig_module COMMAND NexoraGameSceneSessionTests
      "${CMAKE_CURRENT_BINARY_DIR}/game-scene-script/${scene_module_directory}/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneFixture${CMAKE_SHARED_LIBRARY_SUFFIX}")
    set_tests_properties(runtime.game_scene_zig_module PROPERTIES TIMEOUT 120)
  endif()
  add_executable(NexoraV1M5Tests V1M5Tests.cpp)
  target_link_libraries(NexoraV1M5Tests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraV1M5Tests)
  add_test(NAME runtime.v1_m5_asset_pipeline COMMAND NexoraV1M5Tests)

  add_executable(NexoraBundleMountTests BundleMountTests.cpp)
  target_link_libraries(NexoraBundleMountTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraBundleMountTests)
  add_test(NAME api.bundle_mount COMMAND NexoraBundleMountTests)
else()
  add_test(NAME runtime.v1_m5_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M5 asset pipeline stripped")
endif()

if(NEXORA_ENABLE_EDITOR_SDK)
  find_package(Threads REQUIRED)
  add_executable(NexoraRuntimeConsoleTests RuntimeConsoleTests.cpp)
  target_link_libraries(NexoraRuntimeConsoleTests PRIVATE Nexora::Runtime Threads::Threads)
  nexora_apply_defaults(NexoraRuntimeConsoleTests)
  add_test(NAME runtime.console_record_admission COMMAND NexoraRuntimeConsoleTests)
  add_executable(NexoraV1M6Tests V1M6Tests.cpp)
  target_link_libraries(NexoraV1M6Tests PRIVATE Nexora::Runtime)
  if(WIN32)
    target_compile_definitions(NexoraV1M6Tests PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  nexora_apply_defaults(NexoraV1M6Tests)
  add_test(NAME runtime.v1_m6_editor_sdk COMMAND NexoraV1M6Tests)
  find_package(Threads REQUIRED)
  add_executable(NexoraPluginLifecycleTests PluginLifecycleTests.cpp)
  target_link_libraries(NexoraPluginLifecycleTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraPluginLifecycleTests)
  set(nexora_plugin_lifecycle_fixtures)
  foreach(nexora_plugin_mode RANGE 1 14)
    set(nexora_plugin_fixture "NexoraPluginLifecycleFixture${nexora_plugin_mode}")
    add_library(${nexora_plugin_fixture} MODULE PluginLifecycleFixture.cpp)
    target_compile_definitions(${nexora_plugin_fixture} PRIVATE NEXORA_PLUGIN_FIXTURE_MODE=${nexora_plugin_mode})
    if(WIN32)
      target_compile_definitions(${nexora_plugin_fixture} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    target_link_libraries(${nexora_plugin_fixture} PRIVATE Nexora::Foundation Threads::Threads)
    nexora_apply_defaults(${nexora_plugin_fixture})
    add_dependencies(NexoraPluginLifecycleTests ${nexora_plugin_fixture})
    list(APPEND nexora_plugin_lifecycle_fixtures "$<TARGET_FILE:${nexora_plugin_fixture}>")
  endforeach()
  add_test(NAME runtime.plugin_lifecycle COMMAND NexoraPluginLifecycleTests ${nexora_plugin_lifecycle_fixtures})
  set_tests_properties(runtime.plugin_lifecycle PROPERTIES TIMEOUT 30)
  add_executable(NexoraPluginLifecycleC PluginLifecycleC.c)
  target_include_directories(NexoraPluginLifecycleC PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Foundation/include")
  nexora_apply_defaults(NexoraPluginLifecycleC)
  add_test(NAME runtime.plugin_lifecycle_c_abi COMMAND NexoraPluginLifecycleC)
  # The example plugin is the real .so/.dll PluginHost loads to prove the
  # stable-ABI contract end-to-end; it is optional (NEXORA_FEATURE_EXAMPLE_PLUGIN),
  # so only wire its path in when the target actually exists.
  if(TARGET NexoraExamplePlugin)
    add_dependencies(NexoraV1M6Tests NexoraExamplePlugin)
    set_property(TEST runtime.v1_m6_editor_sdk APPEND PROPERTY ENVIRONMENT
      "NEXORA_EXAMPLE_PLUGIN_PATH=$<TARGET_FILE:NexoraExamplePlugin>")
    add_executable(NexoraPluginServiceOwnershipTests PluginServiceOwnershipTests.cpp)
    target_link_libraries(NexoraPluginServiceOwnershipTests PRIVATE Nexora::Runtime)
    nexora_apply_defaults(NexoraPluginServiceOwnershipTests)
    add_dependencies(NexoraPluginServiceOwnershipTests NexoraExamplePlugin
      NexoraPluginLifecycleFixture2 NexoraPluginLifecycleFixture3 NexoraPluginLifecycleFixture13)
    add_test(NAME runtime.plugin_service_ownership
      COMMAND NexoraPluginServiceOwnershipTests "$<TARGET_FILE:NexoraExamplePlugin>"
        "$<TARGET_FILE:NexoraPluginLifecycleFixture2>" "$<TARGET_FILE:NexoraPluginLifecycleFixture3>"
        "$<TARGET_FILE:NexoraPluginLifecycleFixture13>")
    set_tests_properties(runtime.plugin_service_ownership PROPERTIES TIMEOUT 30)
  endif()
else()
  add_test(NAME runtime.v1_m6_feature_strip
    COMMAND "${CMAKE_COMMAND}" -E echo "V1-M6 editor SDK stripped")
endif()

if(NEXORA_ENABLE_ASSET_PIPELINE)
  add_executable(NexoraGameProjectPackageTests GameProjectPackageTests.cpp)
  target_link_libraries(NexoraGameProjectPackageTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraGameProjectPackageTests)
  add_test(NAME runtime.game_project_package COMMAND NexoraGameProjectPackageTests)
  if(NEXORA_BUILD_PROJECT_PLAYER)
    add_test(NAME runtime.game_project_player_cli
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GameProjectPlayerCli.py"
        "$<TARGET_FILE:NexoraGameProjectPackageTests>" "$<TARGET_FILE:NexoraProjectPlayer>")
  endif()
  add_executable(NexoraCookedSceneAssetTests CookedSceneAssetTests.cpp)
  target_link_libraries(NexoraCookedSceneAssetTests PRIVATE Nexora::Runtime)
  nexora_apply_defaults(NexoraCookedSceneAssetTests)
  add_test(NAME runtime.cooked_scene_assets COMMAND NexoraCookedSceneAssetTests)

  add_executable(NexoraProjectPackageTests ProjectPackageTests.cpp)
  target_link_libraries(NexoraProjectPackageTests PRIVATE Nexora::Runtime)
  if(MINGW)
    target_link_options(NexoraProjectPackageTests PRIVATE -municode)
  endif()
  nexora_apply_defaults(NexoraProjectPackageTests)
  add_test(NAME runtime.static_project_package COMMAND NexoraProjectPackageTests)
  if(NEXORA_BUILD_PROJECT_PLAYER)
    add_test(NAME runtime.static_project_player_cli
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ProjectPlayerCli.py"
        "$<TARGET_FILE:NexoraProjectPackageTests>" "$<TARGET_FILE:NexoraProjectPlayer>")
  endif()
  if(NEXORA_ENABLE_PROJECT_PLAYER_NATIVE)
    if(WIN32)
      add_test(NAME runtime.windows_game_entry
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Editor/WindowsGameEntry.py"
          "$<TARGET_FILE:NexoraProjectPlayer>" "${CMAKE_CURRENT_BINARY_DIR}/windows-game-entry")
      set_tests_properties(runtime.windows_game_entry PROPERTIES TIMEOUT 60)
    endif()
    add_library(NexoraProjectPlayerGameplayFixture MODULE ProjectPlayerGameplayFixture.cpp)
    target_link_libraries(NexoraProjectPlayerGameplayFixture PRIVATE Nexora::Foundation)
    nexora_apply_defaults(NexoraProjectPlayerGameplayFixture)
    add_executable(NexoraNativeProjectPlayerTests NativeProjectPlayerTests.cpp)
    target_include_directories(NexoraNativeProjectPlayerTests PRIVATE "${PROJECT_SOURCE_DIR}/Apps/ProjectPlayer")
    target_link_libraries(NexoraNativeProjectPlayerTests PRIVATE Nexora::Runtime Nexora::Presentation)
    if(MINGW)
      target_link_options(NexoraNativeProjectPlayerTests PRIVATE -municode)
    endif()
    nexora_apply_defaults(NexoraNativeProjectPlayerTests)
    add_test(NAME runtime.native_static_view COMMAND NexoraNativeProjectPlayerTests)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NEXORA_ENABLE_NATIVE_BACKENDS AND NEXORA_ENABLE_VULKAN_BACKEND)
      find_program(NEXORA_PLAYER_XVFB Xvfb)
      find_program(NEXORA_PLAYER_XDOTOOL xdotool)
      if(NEXORA_PLAYER_XVFB AND NEXORA_PLAYER_XDOTOOL)
        add_test(NAME runtime.linux_native_static_player
          COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProjectPlayerLinux.py"
            --fixture "$<TARGET_FILE:NexoraNativeProjectPlayerTests>"
            --player "$<TARGET_FILE:NexoraProjectPlayer>"
            --gameplay-fixture "$<TARGET_FILE:NexoraProjectPlayerGameplayFixture>"
            --xvfb "${NEXORA_PLAYER_XVFB}" --xdotool "${NEXORA_PLAYER_XDOTOOL}")
        set_tests_properties(runtime.linux_native_static_player PROPERTIES TIMEOUT 60 LABELS "vulkan;virtual-display")
        if(NEXORA_ZIG_EXECUTABLE)
          add_test(NAME runtime.linux_native_game_player
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeGamePlayerLinux.py"
              --fixture "$<TARGET_FILE:NexoraGameSceneSessionTests>"
              --player "$<TARGET_FILE:NexoraProjectPlayer>"
              --module "${CMAKE_CURRENT_BINARY_DIR}/game-scene-script/lib/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneFixture${CMAKE_SHARED_LIBRARY_SUFFIX}"
              --visual-module "${CMAKE_CURRENT_BINARY_DIR}/game-scene-visual/lib/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneVisualFixture${CMAKE_SHARED_LIBRARY_SUFFIX}"
              --stress-module "${CMAKE_CURRENT_BINARY_DIR}/game-scene-stress/lib/${CMAKE_SHARED_LIBRARY_PREFIX}GameSceneStressFixture${CMAKE_SHARED_LIBRARY_SUFFIX}"
              --xvfb "${NEXORA_PLAYER_XVFB}" --xdotool "${NEXORA_PLAYER_XDOTOOL}")
          set_tests_properties(runtime.linux_native_game_player PROPERTIES TIMEOUT 180 LABELS "vulkan;virtual-display")
        endif()
      endif()
    endif()
  endif()
endif()

add_executable(NexoraGameplayInputTests GameplayInputTests.cpp)
target_link_libraries(NexoraGameplayInputTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayInputTests)
add_test(NAME runtime.gameplay_action_input COMMAND NexoraGameplayInputTests)

add_executable(NexoraGameplayAudioTests GameplayAudioTests.cpp)
target_link_libraries(NexoraGameplayAudioTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayAudioTests)
add_test(NAME runtime.gameplay_audio COMMAND NexoraGameplayAudioTests)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(NexoraGameplayAlsaTests GameplayAlsaTests.cpp)
  target_link_libraries(NexoraGameplayAlsaTests PRIVATE Nexora::Runtime ${CMAKE_DL_LIBS})
  nexora_apply_defaults(NexoraGameplayAlsaTests)
  add_test(NAME runtime.gameplay_alsa_lifetime COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/GameplayAlsaAcceptance.py"
    --test "$<TARGET_FILE:NexoraGameplayAlsaTests>"
    --evidence-dir "${CMAKE_BINARY_DIR}/artifacts/gameplay-alsa")
  set_tests_properties(runtime.gameplay_alsa_lifetime PROPERTIES TIMEOUT 120 LABELS "runtime;audio")
endif()

add_executable(NexoraGameplayStorageTests GameplayStorageTests.cpp)
target_link_libraries(NexoraGameplayStorageTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayStorageTests)
add_test(NAME runtime.gameplay_persistent_storage COMMAND NexoraGameplayStorageTests)

add_executable(NexoraGameplayGamepadTests GameplayGamepadTests.cpp)
target_link_libraries(NexoraGameplayGamepadTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayGamepadTests)
add_test(NAME runtime.gameplay_gamepad_routing COMMAND NexoraGameplayGamepadTests)

add_executable(NexoraGameplayAudioQueueTests GameplayAudioQueueTests.cpp)
nexora_apply_defaults(NexoraGameplayAudioQueueTests)
add_test(NAME runtime.gameplay_audio_queue COMMAND NexoraGameplayAudioQueueTests)

add_executable(NexoraGameplayAudioResidencyTests GameplayAudioResidencyTests.cpp)
target_link_libraries(NexoraGameplayAudioResidencyTests PRIVATE Nexora::Runtime Nexora::Core)
nexora_apply_defaults(NexoraGameplayAudioResidencyTests)
add_test(NAME runtime.gameplay_audio_residency COMMAND NexoraGameplayAudioResidencyTests)
set_tests_properties(runtime.gameplay_audio_residency PROPERTIES TIMEOUT 180 LABELS "audio;stress")

add_executable(NexoraGameplayLifecycleTests GameplayLifecycleTests.cpp)
target_link_libraries(NexoraGameplayLifecycleTests PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraGameplayLifecycleTests)
add_test(NAME runtime.gameplay_lifecycle COMMAND NexoraGameplayLifecycleTests)

add_library(NexoraCrashGameplayModule MODULE CrashGameplayModule.cpp)
target_link_libraries(NexoraCrashGameplayModule PRIVATE Nexora::Foundation)
nexora_apply_defaults(NexoraCrashGameplayModule)
add_executable(NexoraCrashDiagnosticsFixture CrashDiagnosticsFixture.cpp)
target_link_libraries(NexoraCrashDiagnosticsFixture PRIVATE Nexora::Runtime)
nexora_apply_defaults(NexoraCrashDiagnosticsFixture)
add_dependencies(NexoraCrashDiagnosticsFixture NexoraCrashGameplayModule)
add_test(NAME runtime.crash_diagnostics
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/CrashDiagnostics.py"
    $<TARGET_FILE:NexoraCrashDiagnosticsFixture> $<TARGET_FILE:NexoraCrashGameplayModule>)
set_tests_properties(runtime.crash_diagnostics PROPERTIES TIMEOUT 120)
