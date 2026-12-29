add_executable(NexoraCommandHost CommandHost.cpp)
target_link_libraries(NexoraCommandHost PRIVATE Nexora::Editor Nexora::Runtime Nexora::Foundation)
if(TARGET Nexora::TwoD AND TARGET Nexora::Physics2D)
  target_link_libraries(NexoraCommandHost PRIVATE Nexora::TwoD Nexora::Physics2D)
endif()
nexora_apply_defaults(NexoraCommandHost)

# Keep the standard-library client beside the host even for multi-config generators.
add_custom_target(NexoraCommandClient ALL
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/nexora.py" "$<TARGET_FILE_DIR:NexoraCommandHost>/nexora.py"
  DEPENDS NexoraCommandHost "${CMAKE_CURRENT_SOURCE_DIR}/nexora.py"
  VERBATIM)
