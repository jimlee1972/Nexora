# Zig 0.14's Mach-O linker cannot resolve libSystem on newer macOS SDKs.
# Keep the real Zig test runner, but let Apple Clang assemble and link it.
function(nexora_add_zig_test name)
  cmake_parse_arguments(PARSE_ARGV 1 zig "" "C_HEADER" "")
  if(zig_C_HEADER)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(host_args)
    if(APPLE)
      list(APPEND host_args --cxx "${CMAKE_CXX_COMPILER}")
      if(IS_DIRECTORY "${CMAKE_OSX_SYSROOT}")
        list(APPEND host_args --sysroot "${CMAKE_OSX_SYSROOT}")
      endif()
    endif()
    add_test(NAME "${name}" COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/Tools/Build/RunZigAbiTest.py"
      --zig "${NEXORA_ZIG_EXECUTABLE}" --header "${zig_C_HEADER}"
      --include "${PROJECT_SOURCE_DIR}/Engine/API/include"
      --output-dir "${CMAKE_CURRENT_BINARY_DIR}/${name}-c-abi" ${host_args}
      -- ${zig_UNPARSED_ARGUMENTS})
  elseif(APPLE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(sysroot_args)
    if(IS_DIRECTORY "${CMAKE_OSX_SYSROOT}")
      list(APPEND sysroot_args --sysroot "${CMAKE_OSX_SYSROOT}")
    endif()
    add_test(NAME "${name}" COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/Tools/Build/RunZigTestWithHostLinker.py"
      --zig "${NEXORA_ZIG_EXECUTABLE}" --cxx "${CMAKE_CXX_COMPILER}"
      --output-dir "${CMAKE_CURRENT_BINARY_DIR}/${name}-host-link" ${sysroot_args}
      -- ${zig_UNPARSED_ARGUMENTS})
  else()
    add_test(NAME "${name}" COMMAND "${NEXORA_ZIG_EXECUTABLE}" test ${zig_UNPARSED_ARGUMENTS})
  endif()
endfunction()
