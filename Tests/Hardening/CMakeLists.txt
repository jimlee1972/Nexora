include(NexoraTarget)
add_executable(NexoraHeadlessSoak HeadlessSoak.cpp)
target_link_libraries(NexoraHeadlessSoak PRIVATE Nexora::AI Nexora::Network)
nexora_apply_defaults(NexoraHeadlessSoak)
add_test(NAME hardening.headless_integration_smoke
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Hardening/RunHeadlessSoak.py"
    --exe "$<TARGET_FILE:NexoraHeadlessSoak>" --seconds 3
    --output "${CMAKE_CURRENT_BINARY_DIR}/smoke-evidence")
set_tests_properties(hardening.headless_integration_smoke PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)
add_test(NAME hardening.soak_evidence_contract
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EvidenceTests.py")
