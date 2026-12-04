include(NexoraTarget)
if(NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT OR NEXORA_RUNTIME_TEXT_LAYOUT_PROFILE_TESTS)
  add_test(NAME build.runtime_text_layout_profiles
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyRuntimeTextLayoutProfiles.py"
      --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
  set_tests_properties(build.runtime_text_layout_profiles PROPERTIES TIMEOUT 120)
endif()
if(NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT)
  find_file(NEXORA_LAYOUT_SERIF_FONT DejaVuSerif.ttf
    PATHS /usr/share/fonts/truetype/dejavu /usr/share/fonts/dejavu NO_DEFAULT_PATH REQUIRED)
  find_file(NEXORA_LAYOUT_SANS_FONT DejaVuSans.ttf
    PATHS /usr/share/fonts/truetype/dejavu /usr/share/fonts/dejavu NO_DEFAULT_PATH REQUIRED)
  add_executable(NexoraParagraphTests ParagraphTests.cpp)
  target_link_libraries(NexoraParagraphTests PRIVATE Nexora::RuntimeTextLayout)
  nexora_apply_defaults(NexoraParagraphTests)
  add_test(NAME runtime_text.paragraph_layout COMMAND NexoraParagraphTests
    "${NEXORA_LAYOUT_SERIF_FONT}" "${NEXORA_LAYOUT_SANS_FONT}")
  add_test(NAME runtime_text.paragraph_cpu_packets COMMAND NexoraParagraphTests
    "${NEXORA_LAYOUT_SERIF_FONT}" "${NEXORA_LAYOUT_SANS_FONT}" --packets)
  set_tests_properties(runtime_text.paragraph_layout runtime_text.paragraph_cpu_packets PROPERTIES TIMEOUT 45)
endif()
