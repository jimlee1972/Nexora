include(NexoraTarget)
if(NEXORA_ENABLE_MEDIA_DECODER OR NEXORA_MEDIA_DECODER_PROFILE_TESTS)
  add_test(NAME build.media_decoder_profiles
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyMediaDecoderProfiles.py"
      --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
  set_tests_properties(build.media_decoder_profiles PROPERTIES TIMEOUT 120)
endif()
if(NEXORA_ENABLE_MEDIA_DECODER)
  find_program(NEXORA_DECODER_FFMPEG ffmpeg REQUIRED)
  find_program(NEXORA_DECODER_FFPROBE ffprobe REQUIRED)
  set(nexora_decoder_fixtures "${CMAKE_CURRENT_BINARY_DIR}/video-fixtures")
  add_custom_command(OUTPUT "${nexora_decoder_fixtures}/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GenerateFixtures.py"
      --output "${nexora_decoder_fixtures}" --ffmpeg "${NEXORA_DECODER_FFMPEG}" --ffprobe "${NEXORA_DECODER_FFPROBE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GenerateFixtures.py" VERBATIM)
  add_custom_target(NexoraDecoderFixtures DEPENDS "${nexora_decoder_fixtures}/manifest.json")
  add_executable(NexoraMediaDecoderTests DecoderTests.cpp)
  target_link_libraries(NexoraMediaDecoderTests PRIVATE Nexora::MediaDecoder)
  nexora_apply_defaults(NexoraMediaDecoderTests)
  add_dependencies(NexoraMediaDecoderTests NexoraDecoderFixtures)
  add_test(NAME media_decoder.cpu_h264 COMMAND NexoraMediaDecoderTests --cpu "${nexora_decoder_fixtures}")
  add_test(NAME media_decoder.jobs COMMAND NexoraMediaDecoderTests --jobs "${nexora_decoder_fixtures}")
  add_test(NAME media_decoder.http_pipeline
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/HttpPipeline.py"
      --exe "$<TARGET_FILE:NexoraMediaDecoderTests>" --root "${nexora_decoder_fixtures}")
  set_tests_properties(media_decoder.cpu_h264 media_decoder.jobs media_decoder.http_pipeline PROPERTIES TIMEOUT 45)
endif()
