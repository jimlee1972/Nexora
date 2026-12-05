include(NexoraTarget)
add_library(NexoraNetwork ${NEXORA_MODULE_LIBRARY_TYPE} src/Dormancy.cpp src/EntityMapping.cpp src/Prediction.cpp
                                              src/Replication.cpp src/ServerRuntime.cpp src/SocketProvider.cpp
                                              src/Transport.cpp src/RemoteDiagnostics.cpp src/NativeSocketProvider.cpp src/DatagramTransport.cpp src/DtlsSocket.cpp src/DatagramRouter.cpp src/MessageChannel.cpp src/SnapshotStream.cpp)
add_library(Nexora::Network ALIAS NexoraNetwork)
target_include_directories(NexoraNetwork PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(NexoraNetwork PUBLIC Nexora::Core)
target_compile_definitions(NexoraNetwork PRIVATE NEXORA_NETWORK_EXPORTS)
if(NEXORA_LINK_MODE STREQUAL "Monolithic")
  target_compile_definitions(NexoraNetwork PUBLIC NEXORA_NETWORK_STATIC=1)
endif()
nexora_apply_defaults(NexoraNetwork)

# Optional native DTLS backend; AUTO never consumes host libraries when cross compiling.
set(NEXORA_NETWORK_DTLS_BACKEND "AUTO" CACHE STRING "DTLS provider: AUTO, OPENSSL or NONE")
set_property(CACHE NEXORA_NETWORK_DTLS_BACKEND PROPERTY STRINGS AUTO OPENSSL NONE)
if(NOT NEXORA_NETWORK_DTLS_BACKEND MATCHES "^(AUTO|OPENSSL|NONE)$")
  message(FATAL_ERROR "NEXORA_NETWORK_DTLS_BACKEND must be AUTO, OPENSSL or NONE")
endif()
if(NEXORA_NETWORK_DTLS_BACKEND STREQUAL "OPENSSL")
  find_package(OpenSSL 3.0 REQUIRED COMPONENTS SSL Crypto)
elseif(NEXORA_NETWORK_DTLS_BACKEND STREQUAL "AUTO" AND NOT CMAKE_CROSSCOMPILING)
  find_package(OpenSSL 3.0 QUIET COMPONENTS SSL Crypto)
endif()
if(TARGET OpenSSL::SSL AND (NEXORA_NETWORK_DTLS_BACKEND STREQUAL "OPENSSL" OR
    (NEXORA_NETWORK_DTLS_BACKEND STREQUAL "AUTO" AND NOT CMAKE_CROSSCOMPILING)))
  target_link_libraries(NexoraNetwork PRIVATE OpenSSL::SSL OpenSSL::Crypto)
  target_compile_definitions(NexoraNetwork PRIVATE NEXORA_NETWORK_OPENSSL_DTLS=1)
  # Record the files selected by the imported targets for this actual configuration. Windows
  # FindOpenSSL cache keys/layout differ from Unix; consumers must not guess import-library paths.
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/NativeDtlsSdk-$<CONFIG>.json"
    CONTENT "{\n  \"configuration\": \"$<CONFIG>\",\n  \"ssl\": \"$<TARGET_FILE:OpenSSL::SSL>\",\n  \"crypto\": \"$<TARGET_FILE:OpenSSL::Crypto>\",\n  \"include\": \"${OPENSSL_INCLUDE_DIR}\"\n}\n")
endif()
if(WIN32)
  target_link_libraries(NexoraNetwork PRIVATE ws2_32)
endif()
