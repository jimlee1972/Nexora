include(NexoraTarget)
if(NEXORA_ENABLE_NAVMESH_COOK OR NEXORA_NAVMESH_COOK_PROFILE_TESTS)
  add_test(NAME build.navmesh_cook_profiles
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyNavMeshCookProfiles.py"
      --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
  set_tests_properties(build.navmesh_cook_profiles PROPERTIES TIMEOUT 120)
endif()
if(NEXORA_ENABLE_NAVMESH_COOK)
  add_executable(NexoraNavMeshCookTests CookTests.cpp)
  target_link_libraries(NexoraNavMeshCookTests PRIVATE Nexora::NavMeshCook)
  nexora_apply_defaults(NexoraNavMeshCookTests)
  add_test(NAME navmesh_cook.native_recast COMMAND NexoraNavMeshCookTests)
  set_tests_properties(navmesh_cook.native_recast PROPERTIES TIMEOUT 90)
endif()
