include(NexoraTarget)
add_test(NAME build.audio_playback_profiles
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyAudioPlaybackProfiles.py"
    --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
set_tests_properties(build.audio_playback_profiles PROPERTIES TIMEOUT 120)
if(NEXORA_ENABLE_AUDIO_PLAYBACK)
  add_executable(NexoraAudioPlaybackTests AudioPlaybackTests.cpp)
  target_link_libraries(NexoraAudioPlaybackTests PRIVATE Nexora::AudioPlayback)
  nexora_apply_defaults(NexoraAudioPlaybackTests)
  add_test(NAME audio_playback.events COMMAND NexoraAudioPlaybackTests)
  add_test(NAME audio_playback.rooms_lifecycle COMMAND NexoraAudioPlaybackTests --rooms)
  set_tests_properties(audio_playback.events audio_playback.rooms_lifecycle PROPERTIES TIMEOUT 45)
endif()
