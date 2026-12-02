include(NexoraTarget)
add_executable(NexoraMediaStreamingTests MediaStreamingTests.cpp)
target_link_libraries(NexoraMediaStreamingTests PRIVATE Nexora::MediaStreaming)
nexora_apply_defaults(NexoraMediaStreamingTests)
add_test(NAME media_streaming.policy COMMAND NexoraMediaStreamingTests)
add_test(NAME media_streaming.http_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/HttpProcessTests.py"
    --exe "$<TARGET_FILE:NexoraMediaStreamingTests>")
set_tests_properties(media_streaming.http_process PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)
