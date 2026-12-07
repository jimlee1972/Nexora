include(NexoraTarget)
add_executable(NexoraV2M7Tests V2M7Tests.cpp)
target_link_libraries(NexoraV2M7Tests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraV2M7Tests)
add_test(NAME ai.v2_m7_navigation_crowd_policy COMMAND NexoraV2M7Tests)

add_executable(NexoraNavigationJobsTests NavigationJobsTests.cpp)
target_link_libraries(NexoraNavigationJobsTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavigationJobsTests)
add_test(NAME ai.navigation_jobs COMMAND NexoraNavigationJobsTests)
set_tests_properties(ai.navigation_jobs PROPERTIES TIMEOUT 45)

add_executable(NexoraNavMeshStreamingTests NavMeshStreamingTests.cpp)
target_link_libraries(NexoraNavMeshStreamingTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavMeshStreamingTests)
add_test(NAME ai.navmesh_streaming COMMAND NexoraNavMeshStreamingTests)
set_tests_properties(ai.navmesh_streaming PROPERTIES TIMEOUT 45)

add_executable(NexoraNavMeshBatchTests NavMeshBatchTests.cpp)
target_link_libraries(NexoraNavMeshBatchTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavMeshBatchTests)
add_test(NAME ai.navmesh_batch COMMAND NexoraNavMeshBatchTests)
add_test(NAME ai.navmesh_batch_limits COMMAND NexoraNavMeshBatchTests limits)
add_test(NAME ai.navmesh_batch_jobs COMMAND NexoraNavMeshBatchTests jobs)
add_test(NAME ai.navmesh_batch_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NavMeshBatchProcessTests.py"
    --exe "$<TARGET_FILE:NexoraNavMeshBatchTests>")
set_tests_properties(ai.navmesh_batch ai.navmesh_batch_limits ai.navmesh_batch_jobs ai.navmesh_batch_process PROPERTIES TIMEOUT 180)

add_executable(NexoraNavMeshFunnelTests NavMeshFunnelTests.cpp)
target_link_libraries(NexoraNavMeshFunnelTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavMeshFunnelTests)
add_test(NAME ai.navmesh_funnel COMMAND NexoraNavMeshFunnelTests)
set_tests_properties(ai.navmesh_funnel PROPERTIES TIMEOUT 45)

add_executable(NexoraNavMeshOffMeshTests NavMeshOffMeshTests.cpp)
target_link_libraries(NexoraNavMeshOffMeshTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavMeshOffMeshTests)
add_test(NAME ai.navmesh_offmesh_links COMMAND NexoraNavMeshOffMeshTests)
set_tests_properties(ai.navmesh_offmesh_links PROPERTIES TIMEOUT 45)

add_executable(NexoraTraversalPolicyTests TraversalPolicyTests.cpp)
target_link_libraries(NexoraTraversalPolicyTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraTraversalPolicyTests)
add_test(NAME ai.navigation_traversal_policy COMMAND NexoraTraversalPolicyTests)
set_tests_properties(ai.navigation_traversal_policy PROPERTIES TIMEOUT 45)
add_executable(NexoraNavMeshBlockerTests NavMeshBlockerTests.cpp)
target_link_libraries(NexoraNavMeshBlockerTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraNavMeshBlockerTests)
add_test(NAME ai.navmesh_blockers COMMAND NexoraNavMeshBlockerTests)
set_tests_properties(ai.navmesh_blockers PROPERTIES TIMEOUT 60)
add_test(NAME build.ai_navigation_profiles
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyAINavigationProfiles.py"
    --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
set_tests_properties(build.ai_navigation_profiles PROPERTIES TIMEOUT 120)

add_executable(NexoraPolicyJobsTests PolicyJobsTests.cpp)
target_link_libraries(NexoraPolicyJobsTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraPolicyJobsTests)
add_test(NAME ai.policy_jobs COMMAND NexoraPolicyJobsTests)
set_tests_properties(ai.policy_jobs PROPERTIES TIMEOUT 45)

add_executable(NexoraSelfPlayJobsTests SelfPlayJobsTests.cpp)
target_link_libraries(NexoraSelfPlayJobsTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraSelfPlayJobsTests)
add_test(NAME ai.self_play_jobs COMMAND NexoraSelfPlayJobsTests)
add_test(NAME ai.self_play_jobs_limits COMMAND NexoraSelfPlayJobsTests limits)
add_test(NAME ai.self_play_jobs_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SelfPlayJobsProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSelfPlayJobsTests>")
set_tests_properties(ai.self_play_jobs ai.self_play_jobs_limits ai.self_play_jobs_process PROPERTIES TIMEOUT 150)

add_executable(NexoraSelfPlayOrchestrationTests SelfPlayOrchestrationTests.cpp)
target_link_libraries(NexoraSelfPlayOrchestrationTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraSelfPlayOrchestrationTests)
add_test(NAME ai.self_play_orchestration COMMAND NexoraSelfPlayOrchestrationTests)
add_test(NAME ai.self_play_orchestration_limits COMMAND NexoraSelfPlayOrchestrationTests limits)
add_test(NAME ai.self_play_orchestration_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SelfPlayOrchestrationProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSelfPlayOrchestrationTests>")
set_tests_properties(ai.self_play_orchestration ai.self_play_orchestration_limits ai.self_play_orchestration_process PROPERTIES TIMEOUT 180)

add_executable(NexoraSelfPlayExperienceTests SelfPlayExperienceTests.cpp)
target_link_libraries(NexoraSelfPlayExperienceTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraSelfPlayExperienceTests)
add_test(NAME ai.self_play_experience COMMAND NexoraSelfPlayExperienceTests)
add_test(NAME ai.self_play_experience_limits COMMAND NexoraSelfPlayExperienceTests limits)
add_test(NAME ai.self_play_experience_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SelfPlayExperienceProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSelfPlayExperienceTests>")
set_tests_properties(ai.self_play_experience ai.self_play_experience_limits ai.self_play_experience_process PROPERTIES TIMEOUT 180)

add_executable(NexoraSelfPlayEpisodesTests SelfPlayEpisodesTests.cpp)
target_link_libraries(NexoraSelfPlayEpisodesTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraSelfPlayEpisodesTests)
add_test(NAME ai.self_play_episodes COMMAND NexoraSelfPlayEpisodesTests)
add_test(NAME ai.self_play_episodes_limits COMMAND NexoraSelfPlayEpisodesTests limits)
add_test(NAME ai.self_play_episodes_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SelfPlayEpisodesProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSelfPlayEpisodesTests>")
set_tests_properties(ai.self_play_episodes ai.self_play_episodes_limits ai.self_play_episodes_process PROPERTIES TIMEOUT 240)

add_executable(NexoraSelfPlayPolicyTests SelfPlayPolicyTests.cpp)
target_link_libraries(NexoraSelfPlayPolicyTests PRIVATE Nexora::AI)
nexora_apply_defaults(NexoraSelfPlayPolicyTests)
add_test(NAME ai.self_play_policy_replacement COMMAND NexoraSelfPlayPolicyTests)
add_test(NAME ai.self_play_policy_replacement_limits COMMAND NexoraSelfPlayPolicyTests limits)
add_test(NAME ai.self_play_policy_replacement_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SelfPlayPolicyProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSelfPlayPolicyTests>")
set_tests_properties(ai.self_play_policy_replacement ai.self_play_policy_replacement_limits ai.self_play_policy_replacement_process PROPERTIES TIMEOUT 240)

if(NEXORA_ENABLE_AI_ONNX)
  set(nexora_onnx_fixtures "${CMAKE_CURRENT_BINARY_DIR}/onnx-policy-models")
  add_custom_command(OUTPUT "${nexora_onnx_fixtures}/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GenerateOnnxPolicies.py"
      --output "${nexora_onnx_fixtures}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GenerateOnnxPolicies.py" VERBATIM)
  add_custom_target(NexoraOnnxPolicyFixtures DEPENDS "${nexora_onnx_fixtures}/manifest.json")
  target_link_libraries(NexoraSelfPlayPolicyTests PRIVATE Nexora::AIInference)
  target_compile_definitions(NexoraSelfPlayPolicyTests PRIVATE NEXORA_TEST_SELF_PLAY_ONNX=1)
  add_dependencies(NexoraSelfPlayPolicyTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.self_play_policy_replacement_onnx COMMAND NexoraSelfPlayPolicyTests --onnx "${nexora_onnx_fixtures}")
  set_tests_properties(ai.self_play_policy_replacement_onnx PROPERTIES TIMEOUT 240)
  target_link_libraries(NexoraSelfPlayEpisodesTests PRIVATE Nexora::AIInference)
  target_compile_definitions(NexoraSelfPlayEpisodesTests PRIVATE NEXORA_TEST_SELF_PLAY_ONNX=1)
  add_dependencies(NexoraSelfPlayEpisodesTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.self_play_episodes_onnx COMMAND NexoraSelfPlayEpisodesTests --onnx "${nexora_onnx_fixtures}")
  set_tests_properties(ai.self_play_episodes_onnx PROPERTIES TIMEOUT 240)
  target_link_libraries(NexoraSelfPlayJobsTests PRIVATE Nexora::AIInference)
  target_compile_definitions(NexoraSelfPlayJobsTests PRIVATE NEXORA_TEST_SELF_PLAY_ONNX=1)
  add_dependencies(NexoraSelfPlayJobsTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.self_play_jobs_onnx COMMAND NexoraSelfPlayJobsTests --onnx "${nexora_onnx_fixtures}")
  set_tests_properties(ai.self_play_jobs_onnx PROPERTIES TIMEOUT 150)
  target_link_libraries(NexoraSelfPlayOrchestrationTests PRIVATE Nexora::AIInference)
  target_compile_definitions(NexoraSelfPlayOrchestrationTests PRIVATE NEXORA_TEST_SELF_PLAY_ONNX=1)
  add_dependencies(NexoraSelfPlayOrchestrationTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.self_play_orchestration_onnx COMMAND NexoraSelfPlayOrchestrationTests --onnx "${nexora_onnx_fixtures}")
  set_tests_properties(ai.self_play_orchestration_onnx PROPERTIES TIMEOUT 180)
  target_link_libraries(NexoraSelfPlayExperienceTests PRIVATE Nexora::AIInference)
  target_compile_definitions(NexoraSelfPlayExperienceTests PRIVATE NEXORA_TEST_SELF_PLAY_ONNX=1)
  add_dependencies(NexoraSelfPlayExperienceTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.self_play_experience_onnx COMMAND NexoraSelfPlayExperienceTests --onnx "${nexora_onnx_fixtures}")
  set_tests_properties(ai.self_play_experience_onnx PROPERTIES TIMEOUT 180)
  add_executable(NexoraOnnxPolicyTests OnnxPolicyTests.cpp)
  target_link_libraries(NexoraOnnxPolicyTests PRIVATE Nexora::AIInference)
  nexora_apply_defaults(NexoraOnnxPolicyTests)
  add_dependencies(NexoraOnnxPolicyTests NexoraOnnxPolicyFixtures)
  add_test(NAME ai.onnx_policy_cpu COMMAND NexoraOnnxPolicyTests "${nexora_onnx_fixtures}")
  add_test(NAME ai.onnx_policy_jobs COMMAND NexoraOnnxPolicyTests "${nexora_onnx_fixtures}" --jobs)
  set_tests_properties(ai.onnx_policy_cpu ai.onnx_policy_jobs PROPERTIES TIMEOUT 45)
  add_test(NAME build.onnx_policy_profiles
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyOnnxPolicyProfiles.py"
      --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}"
      --sdk "${NEXORA_ONNXRUNTIME_ROOT}")
endif()
