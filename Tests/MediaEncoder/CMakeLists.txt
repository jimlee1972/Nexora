include(NexoraTarget)
if(NEXORA_ENABLE_MEDIA_ENCODER OR NEXORA_MEDIA_ENCODER_PROFILE_TESTS)
  add_test(NAME build.media_encoder_profiles
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyMediaEncoderProfiles.py"
      --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
  set_tests_properties(build.media_encoder_profiles PROPERTIES TIMEOUT 120)
endif()
if(NEXORA_ENABLE_MEDIA_ENCODER)
  find_program(NEXORA_ENCODER_FFMPEG ffmpeg REQUIRED)
  find_program(NEXORA_ENCODER_FFPROBE ffprobe REQUIRED)
  add_executable(NexoraMediaEncoderTests EncoderTests.cpp)
  target_link_libraries(NexoraMediaEncoderTests PRIVATE Nexora::MediaEncoder)
  nexora_apply_defaults(NexoraMediaEncoderTests)
  add_test(NAME media_encoder.cpu COMMAND NexoraMediaEncoderTests)
  add_test(NAME media_encoder.jobs COMMAND NexoraMediaEncoderTests --jobs)
  add_test(NAME media_encoder.round_trip COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RoundTrip.py"
    --exe "$<TARGET_FILE:NexoraMediaEncoderTests>" --ffmpeg "${NEXORA_ENCODER_FFMPEG}" --ffprobe "${NEXORA_ENCODER_FFPROBE}"
    --output "${PROJECT_BINARY_DIR}/cloud-acceptance/encoder")
  set_tests_properties(media_encoder.cpu media_encoder.jobs media_encoder.round_trip PROPERTIES TIMEOUT 60)
endif()
