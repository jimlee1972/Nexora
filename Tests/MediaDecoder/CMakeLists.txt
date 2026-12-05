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
  set(nexora_audio_fixtures "${CMAKE_CURRENT_BINARY_DIR}/audio-fixtures")
  add_custom_command(OUTPUT "${nexora_audio_fixtures}/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GenerateAudioFixtures.py"
      --output "${nexora_audio_fixtures}" --ffmpeg "${NEXORA_DECODER_FFMPEG}" --ffprobe "${NEXORA_DECODER_FFPROBE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GenerateAudioFixtures.py" VERBATIM)
  add_custom_target(NexoraAudioDecoderFixtures DEPENDS "${nexora_audio_fixtures}/manifest.json")
  add_executable(NexoraAudioDecoderTests AudioTests.cpp)
  target_link_libraries(NexoraAudioDecoderTests PRIVATE Nexora::MediaDecoder Nexora::Runtime)
  nexora_apply_defaults(NexoraAudioDecoderTests)
  add_dependencies(NexoraAudioDecoderTests NexoraAudioDecoderFixtures NexoraDecoderFixtures)
  add_test(NAME media_decoder.cpu_aac COMMAND NexoraAudioDecoderTests --cpu "${nexora_audio_fixtures}")
  add_test(NAME media_decoder.audio_jobs COMMAND NexoraAudioDecoderTests --jobs "${nexora_audio_fixtures}")
  add_test(NAME media_decoder.audio_http_mixer
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/HttpPipeline.py"
      --exe "$<TARGET_FILE:NexoraAudioDecoderTests>" --root "${nexora_audio_fixtures}" --audio)
  set_tests_properties(media_decoder.cpu_aac media_decoder.audio_jobs media_decoder.audio_http_mixer PROPERTIES TIMEOUT 45)
  set(nexora_av_fixtures "${CMAKE_CURRENT_BINARY_DIR}/av-fixtures")
  add_custom_command(OUTPUT "${nexora_av_fixtures}/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GenerateAvFixtures.py"
      --output "${nexora_av_fixtures}" --ffmpeg "${NEXORA_DECODER_FFMPEG}" --ffprobe "${NEXORA_DECODER_FFPROBE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GenerateAvFixtures.py" VERBATIM)
  add_custom_target(NexoraAvDecoderFixtures DEPENDS "${nexora_av_fixtures}/manifest.json")
  add_executable(NexoraAvDecoderTests AvTests.cpp)
  target_link_libraries(NexoraAvDecoderTests PRIVATE Nexora::MediaDecoder Nexora::Runtime)
  nexora_apply_defaults(NexoraAvDecoderTests)
  add_dependencies(NexoraAvDecoderTests NexoraAvDecoderFixtures NexoraAudioDecoderFixtures NexoraDecoderFixtures)
  add_test(NAME media_decoder.av_cpu COMMAND NexoraAvDecoderTests --cpu "${nexora_av_fixtures}")
  add_test(NAME media_decoder.av_limits COMMAND NexoraAvDecoderTests --limits "${nexora_av_fixtures}")
  add_test(NAME media_decoder.av_jobs COMMAND NexoraAvDecoderTests --jobs "${nexora_av_fixtures}")
  add_test(NAME media_decoder.av_http_player_mixer
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/HttpPipeline.py"
      --exe "$<TARGET_FILE:NexoraAvDecoderTests>" --root "${nexora_av_fixtures}" --av)
  set_tests_properties(media_decoder.av_cpu media_decoder.av_limits media_decoder.av_jobs media_decoder.av_http_player_mixer PROPERTIES TIMEOUT 90)
endif()
