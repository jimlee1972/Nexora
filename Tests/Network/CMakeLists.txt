include(NexoraTarget)
add_executable(NexoraNetworkTests NetworkTests.cpp)
target_link_libraries(NexoraNetworkTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraNetworkTests)
add_test(NAME network.v2_m5_transport COMMAND NexoraNetworkTests)
add_test(NAME network.v2_m6_entity_mapping COMMAND NexoraNetworkTests)
add_test(NAME network.v2_m6_replication_interest COMMAND NexoraNetworkTests)
add_test(NAME network.v2_m6_dormancy COMMAND NexoraNetworkTests)
add_test(NAME network.v2_m6_prediction_replay COMMAND NexoraNetworkTests)
add_test(NAME network.server_runtime_contract COMMAND NexoraNetworkTests)
add_executable(NexoraMessageChannelTests MessageChannelTests.cpp)
target_link_libraries(NexoraMessageChannelTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraMessageChannelTests)
add_test(NAME network.message_channel COMMAND NexoraMessageChannelTests model)
add_test(NAME network.message_channel_limits COMMAND NexoraMessageChannelTests limits)
add_executable(NexoraMessageChannelNativeTests MessageChannelNativeTests.cpp)
target_link_libraries(NexoraMessageChannelNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraMessageChannelNativeTests)
add_test(NAME network.message_channel_udp COMMAND NexoraMessageChannelNativeTests udp)
add_test(NAME network.message_channel_dtls COMMAND NexoraMessageChannelNativeTests dtls)
add_test(NAME network.message_channel_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/MessageChannelProcessTests.py"
    --exe "$<TARGET_FILE:NexoraMessageChannelNativeTests>")
add_test(NAME network.message_channel_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/MessageChannelProcessTests.py"
    --exe "$<TARGET_FILE:NexoraMessageChannelNativeTests>" --secure)
set_tests_properties(network.message_channel network.message_channel_limits network.message_channel_udp
  network.message_channel_dtls network.message_channel_udp_process network.message_channel_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraDeltaPacketTests DeltaPacketTests.cpp)
target_link_libraries(NexoraDeltaPacketTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDeltaPacketTests)
add_test(NAME network.delta_packet COMMAND NexoraDeltaPacketTests model)
add_test(NAME network.delta_packet_limits COMMAND NexoraDeltaPacketTests limits)
add_test(NAME network.delta_packet_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DeltaPacketWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDeltaPacketTests>")
add_executable(NexoraDeltaPacketNativeTests DeltaPacketNativeTests.cpp)
target_link_libraries(NexoraDeltaPacketNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDeltaPacketNativeTests)
add_test(NAME network.delta_packet_udp COMMAND NexoraDeltaPacketNativeTests udp)
add_test(NAME network.delta_packet_dtls COMMAND NexoraDeltaPacketNativeTests dtls)
add_test(NAME network.delta_packet_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DeltaPacketProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDeltaPacketNativeTests>")
add_test(NAME network.delta_packet_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DeltaPacketProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDeltaPacketNativeTests>" --secure)
set_tests_properties(network.delta_packet network.delta_packet_limits network.delta_packet_wire_process
  network.delta_packet_udp network.delta_packet_dtls network.delta_packet_udp_process network.delta_packet_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraSnapshotStreamTests SnapshotStreamTests.cpp)
target_link_libraries(NexoraSnapshotStreamTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraSnapshotStreamTests)
add_test(NAME network.snapshot_stream COMMAND NexoraSnapshotStreamTests model)
add_test(NAME network.snapshot_stream_limits COMMAND NexoraSnapshotStreamTests limits)
add_test(NAME network.snapshot_stream_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SnapshotStreamWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSnapshotStreamTests>")
add_executable(NexoraSnapshotStreamNativeTests SnapshotStreamNativeTests.cpp)
target_link_libraries(NexoraSnapshotStreamNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraSnapshotStreamNativeTests)
add_test(NAME network.snapshot_stream_udp COMMAND NexoraSnapshotStreamNativeTests udp)
add_test(NAME network.snapshot_stream_dtls COMMAND NexoraSnapshotStreamNativeTests dtls)
add_test(NAME network.snapshot_stream_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SnapshotStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSnapshotStreamNativeTests>")
add_test(NAME network.snapshot_stream_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/SnapshotStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraSnapshotStreamNativeTests>" --secure)
set_tests_properties(network.snapshot_stream network.snapshot_stream_limits network.snapshot_stream_wire_process
  network.snapshot_stream_udp network.snapshot_stream_dtls network.snapshot_stream_udp_process network.snapshot_stream_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraEntityViewSnapshotTests EntityViewSnapshotTests.cpp)
target_link_libraries(NexoraEntityViewSnapshotTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewSnapshotTests)
add_test(NAME network.entity_view_snapshot COMMAND NexoraEntityViewSnapshotTests model)
add_test(NAME network.entity_view_snapshot_limits COMMAND NexoraEntityViewSnapshotTests limits)
add_test(NAME network.entity_view_snapshot_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewSnapshotWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewSnapshotTests>")
add_executable(NexoraEntityViewSnapshotNativeTests EntityViewSnapshotNativeTests.cpp)
target_link_libraries(NexoraEntityViewSnapshotNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewSnapshotNativeTests)
add_test(NAME network.entity_view_snapshot_udp COMMAND NexoraEntityViewSnapshotNativeTests udp)
add_test(NAME network.entity_view_snapshot_dtls COMMAND NexoraEntityViewSnapshotNativeTests dtls)
add_test(NAME network.entity_view_snapshot_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewSnapshotProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewSnapshotNativeTests>")
add_test(NAME network.entity_view_snapshot_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewSnapshotProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewSnapshotNativeTests>" --secure)
set_tests_properties(network.entity_view_snapshot network.entity_view_snapshot_limits network.entity_view_snapshot_wire_process
  network.entity_view_snapshot_udp network.entity_view_snapshot_dtls network.entity_view_snapshot_udp_process network.entity_view_snapshot_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraEntityViewStreamTests EntityViewStreamTests.cpp)
target_link_libraries(NexoraEntityViewStreamTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewStreamTests)
add_test(NAME network.entity_view_stream COMMAND NexoraEntityViewStreamTests model)
add_test(NAME network.entity_view_stream_limits COMMAND NexoraEntityViewStreamTests limits)
add_test(NAME network.entity_view_stream_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewStreamWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewStreamTests>")
add_executable(NexoraEntityViewStreamNativeTests EntityViewStreamNativeTests.cpp)
target_link_libraries(NexoraEntityViewStreamNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewStreamNativeTests)
add_test(NAME network.entity_view_stream_udp COMMAND NexoraEntityViewStreamNativeTests udp)
add_test(NAME network.entity_view_stream_dtls COMMAND NexoraEntityViewStreamNativeTests dtls)
add_test(NAME network.entity_view_stream_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewStreamNativeTests>")
add_test(NAME network.entity_view_stream_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewStreamNativeTests>" --secure)
set_tests_properties(network.entity_view_stream network.entity_view_stream_limits network.entity_view_stream_wire_process
  network.entity_view_stream_udp network.entity_view_stream_dtls network.entity_view_stream_udp_process network.entity_view_stream_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraEntityViewPolicyTests EntityViewPolicyTests.cpp)
target_link_libraries(NexoraEntityViewPolicyTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewPolicyTests)
add_test(NAME network.entity_view_policy COMMAND NexoraEntityViewPolicyTests model)
add_test(NAME network.entity_view_policy_limits COMMAND NexoraEntityViewPolicyTests limits)
add_test(NAME network.entity_view_policy_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewPolicyWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewPolicyTests>")
add_executable(NexoraEntityViewPolicyNativeTests EntityViewPolicyNativeTests.cpp)
target_link_libraries(NexoraEntityViewPolicyNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewPolicyNativeTests)
add_test(NAME network.entity_view_policy_udp COMMAND NexoraEntityViewPolicyNativeTests udp)
add_test(NAME network.entity_view_policy_dtls COMMAND NexoraEntityViewPolicyNativeTests dtls)
add_test(NAME network.entity_view_policy_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewPolicyProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewPolicyNativeTests>")
add_test(NAME network.entity_view_policy_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewPolicyProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewPolicyNativeTests>" --secure)
set_tests_properties(network.entity_view_policy network.entity_view_policy_limits network.entity_view_policy_wire_process
  network.entity_view_policy_udp network.entity_view_policy_dtls network.entity_view_policy_udp_process network.entity_view_policy_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraQuantizedFieldTests QuantizedFieldTests.cpp)
target_link_libraries(NexoraQuantizedFieldTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraQuantizedFieldTests)
add_test(NAME network.quantized_field COMMAND NexoraQuantizedFieldTests model)
add_test(NAME network.quantized_field_limits COMMAND NexoraQuantizedFieldTests limits)
add_test(NAME network.quantized_field_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/QuantizedFieldWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraQuantizedFieldTests>")
add_executable(NexoraQuantizedFieldNativeTests QuantizedFieldNativeTests.cpp)
target_link_libraries(NexoraQuantizedFieldNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraQuantizedFieldNativeTests)
add_test(NAME network.quantized_field_udp COMMAND NexoraQuantizedFieldNativeTests udp)
add_test(NAME network.quantized_field_dtls COMMAND NexoraQuantizedFieldNativeTests dtls)
add_test(NAME network.quantized_field_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/QuantizedFieldProcessTests.py"
    --exe "$<TARGET_FILE:NexoraQuantizedFieldNativeTests>")
add_test(NAME network.quantized_field_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/QuantizedFieldProcessTests.py"
    --exe "$<TARGET_FILE:NexoraQuantizedFieldNativeTests>" --secure)
set_tests_properties(network.quantized_field network.quantized_field_limits network.quantized_field_wire_process
  network.quantized_field_udp network.quantized_field_dtls network.quantized_field_udp_process network.quantized_field_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraPeerViewStreamTests PeerViewStreamTests.cpp)
target_link_libraries(NexoraPeerViewStreamTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraPeerViewStreamTests)
add_test(NAME network.peer_view_stream COMMAND NexoraPeerViewStreamTests model)
add_test(NAME network.peer_view_stream_limits COMMAND NexoraPeerViewStreamTests limits)
add_test(NAME network.peer_view_stream_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/PeerViewStreamWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraPeerViewStreamTests>")
add_executable(NexoraPeerViewStreamNativeTests PeerViewStreamNativeTests.cpp)
target_link_libraries(NexoraPeerViewStreamNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraPeerViewStreamNativeTests)
add_test(NAME network.peer_view_stream_udp COMMAND NexoraPeerViewStreamNativeTests udp)
add_test(NAME network.peer_view_stream_dtls COMMAND NexoraPeerViewStreamNativeTests dtls)
add_test(NAME network.peer_view_stream_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/PeerViewStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraPeerViewStreamNativeTests>")
add_test(NAME network.peer_view_stream_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/PeerViewStreamProcessTests.py"
    --exe "$<TARGET_FILE:NexoraPeerViewStreamNativeTests>" --secure)
set_tests_properties(network.peer_view_stream network.peer_view_stream_limits network.peer_view_stream_wire_process
  network.peer_view_stream_udp network.peer_view_stream_dtls network.peer_view_stream_udp_process network.peer_view_stream_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraEntityViewFanoutTests EntityViewFanoutTests.cpp)
target_link_libraries(NexoraEntityViewFanoutTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewFanoutTests)
add_test(NAME network.entity_view_fanout COMMAND NexoraEntityViewFanoutTests model)
add_test(NAME network.entity_view_fanout_limits COMMAND NexoraEntityViewFanoutTests limits)
add_test(NAME network.entity_view_fanout_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewFanoutWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewFanoutTests>")
add_executable(NexoraEntityViewFanoutNativeTests EntityViewFanoutNativeTests.cpp)
target_link_libraries(NexoraEntityViewFanoutNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewFanoutNativeTests)
add_test(NAME network.entity_view_fanout_udp COMMAND NexoraEntityViewFanoutNativeTests udp)
add_test(NAME network.entity_view_fanout_dtls COMMAND NexoraEntityViewFanoutNativeTests dtls)
add_test(NAME network.entity_view_fanout_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewFanoutProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewFanoutNativeTests>")
add_test(NAME network.entity_view_fanout_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewFanoutProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewFanoutNativeTests>" --secure)
set_tests_properties(network.entity_view_fanout network.entity_view_fanout_limits network.entity_view_fanout_wire_process
  network.entity_view_fanout_udp network.entity_view_fanout_dtls network.entity_view_fanout_udp_process network.entity_view_fanout_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
  set(NEXORA_GENERATED_REPLICATION_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-replication")
  set(NEXORA_GENERATED_REPLICATION_HEADER "${NEXORA_GENERATED_REPLICATION_DIR}/GeneratedReplicationFixtureCodecs.h")
  add_custom_command(OUTPUT "${NEXORA_GENERATED_REPLICATION_HEADER}" "${NEXORA_GENERATED_REPLICATION_DIR}/reflection.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEXORA_GENERATED_REPLICATION_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      reflect "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationFixture.h"
      --output "${NEXORA_GENERATED_REPLICATION_DIR}/reflection.json" --clang clang++
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflection "${NEXORA_GENERATED_REPLICATION_DIR}/reflection.json"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationBindings.json"
      --output "${NEXORA_GENERATED_REPLICATION_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationFixture.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationBindings.json"
      "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
    VERBATIM)
  add_custom_target(NexoraGeneratedReplicationCodecs DEPENDS "${NEXORA_GENERATED_REPLICATION_HEADER}")
  add_executable(NexoraGeneratedReplicationTests GeneratedReplicationTests.cpp)
  target_link_libraries(NexoraGeneratedReplicationTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedReplicationTests)
  add_dependencies(NexoraGeneratedReplicationTests NexoraGeneratedReplicationCodecs)
  target_include_directories(NexoraGeneratedReplicationTests PRIVATE "${NEXORA_GENERATED_REPLICATION_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_replication COMMAND NexoraGeneratedReplicationTests model)
  add_test(NAME network.generated_replication_limits COMMAND NexoraGeneratedReplicationTests limits)
  add_test(NAME network.generated_replication_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedReplicationTests>"
      --generator "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflect-tool "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      --fixture "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationFixture.h"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationBindings.json"
      --generated-header "${NEXORA_GENERATED_REPLICATION_HEADER}"
      --reflection "${NEXORA_GENERATED_REPLICATION_DIR}/reflection.json"
      --provenance "${NEXORA_GENERATED_REPLICATION_DIR}/clang-identity.json")
  add_executable(NexoraGeneratedReplicationNativeTests GeneratedReplicationNativeTests.cpp)
  target_link_libraries(NexoraGeneratedReplicationNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedReplicationNativeTests)
  add_dependencies(NexoraGeneratedReplicationNativeTests NexoraGeneratedReplicationCodecs)
  target_include_directories(NexoraGeneratedReplicationNativeTests PRIVATE "${NEXORA_GENERATED_REPLICATION_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_replication_udp COMMAND NexoraGeneratedReplicationNativeTests udp)
  add_test(NAME network.generated_replication_dtls COMMAND NexoraGeneratedReplicationNativeTests dtls)
  add_test(NAME network.generated_replication_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedReplicationNativeTests>")
  add_test(NAME network.generated_replication_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedReplicationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedReplicationNativeTests>" --secure)
  set_tests_properties(network.generated_replication network.generated_replication_limits network.generated_replication_wire_process
    network.generated_replication_udp network.generated_replication_dtls network.generated_replication_udp_process network.generated_replication_dtls_process
    PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
  set(NEXORA_FLOATING_REPLICATION_DIR "${CMAKE_CURRENT_BINARY_DIR}/floating-replication")
  set(NEXORA_FLOATING_REPLICATION_HEADER "${NEXORA_FLOATING_REPLICATION_DIR}/FloatingReplicationFixtureCodecs.h")
  add_custom_command(OUTPUT "${NEXORA_FLOATING_REPLICATION_HEADER}" "${NEXORA_FLOATING_REPLICATION_DIR}/reflection.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEXORA_FLOATING_REPLICATION_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      reflect "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationFixture.h"
      --output "${NEXORA_FLOATING_REPLICATION_DIR}/reflection.json" --clang clang++
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflection "${NEXORA_FLOATING_REPLICATION_DIR}/reflection.json"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationBindings.json"
      --output "${NEXORA_FLOATING_REPLICATION_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationFixture.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationBindings.json"
      "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
    VERBATIM)
  add_custom_target(NexoraFloatingReplicationCodecs DEPENDS "${NEXORA_FLOATING_REPLICATION_HEADER}")
  add_executable(NexoraFloatingReplicationTests FloatingReplicationTests.cpp)
  target_link_libraries(NexoraFloatingReplicationTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraFloatingReplicationTests)
  add_dependencies(NexoraFloatingReplicationTests NexoraFloatingReplicationCodecs)
  target_include_directories(NexoraFloatingReplicationTests PRIVATE "${NEXORA_FLOATING_REPLICATION_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.floating_replication COMMAND NexoraFloatingReplicationTests model)
  add_test(NAME network.floating_replication_limits COMMAND NexoraFloatingReplicationTests limits)
  add_test(NAME network.floating_replication_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingReplicationTests>"
      --generator "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflect-tool "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      --fixture "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationFixture.h"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationBindings.json"
      --generated-header "${NEXORA_FLOATING_REPLICATION_HEADER}"
      --reflection "${NEXORA_FLOATING_REPLICATION_DIR}/reflection.json"
      --provenance "${NEXORA_FLOATING_REPLICATION_DIR}/clang-identity.json")
  add_executable(NexoraFloatingReplicationNativeTests FloatingReplicationNativeTests.cpp)
  target_link_libraries(NexoraFloatingReplicationNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraFloatingReplicationNativeTests)
  add_dependencies(NexoraFloatingReplicationNativeTests NexoraFloatingReplicationCodecs)
  target_include_directories(NexoraFloatingReplicationNativeTests PRIVATE "${NEXORA_FLOATING_REPLICATION_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.floating_replication_udp COMMAND NexoraFloatingReplicationNativeTests udp)
  add_test(NAME network.floating_replication_dtls COMMAND NexoraFloatingReplicationNativeTests dtls)
  add_test(NAME network.floating_replication_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingReplicationNativeTests>")
  add_test(NAME network.floating_replication_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingReplicationProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingReplicationNativeTests>" --secure)
  set_tests_properties(network.floating_replication network.floating_replication_limits network.floating_replication_wire_process
    network.floating_replication_udp network.floating_replication_dtls network.floating_replication_udp_process network.floating_replication_dtls_process
    PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
  set(NEXORA_GENERATED_QUANTIZED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-quantized")
  set(NEXORA_GENERATED_QUANTIZED_HEADER "${NEXORA_GENERATED_QUANTIZED_DIR}/GeneratedQuantizedFixtureCodecs.h")
  add_custom_command(OUTPUT "${NEXORA_GENERATED_QUANTIZED_HEADER}" "${NEXORA_GENERATED_QUANTIZED_DIR}/reflection.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEXORA_GENERATED_QUANTIZED_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      reflect "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedFixture.h"
      --output "${NEXORA_GENERATED_QUANTIZED_DIR}/reflection.json" --clang clang++
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflection "${NEXORA_GENERATED_QUANTIZED_DIR}/reflection.json"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedBindings.json"
      --output "${NEXORA_GENERATED_QUANTIZED_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedFixture.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedBindings.json"
      "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
    VERBATIM)
  add_custom_target(NexoraGeneratedQuantizedCodecs DEPENDS "${NEXORA_GENERATED_QUANTIZED_HEADER}")
  add_executable(NexoraGeneratedQuantizedTests GeneratedQuantizedTests.cpp)
  target_link_libraries(NexoraGeneratedQuantizedTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedQuantizedTests)
  add_dependencies(NexoraGeneratedQuantizedTests NexoraGeneratedQuantizedCodecs)
  target_include_directories(NexoraGeneratedQuantizedTests PRIVATE "${NEXORA_GENERATED_QUANTIZED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_quantized COMMAND NexoraGeneratedQuantizedTests model)
  add_test(NAME network.generated_quantized_limits COMMAND NexoraGeneratedQuantizedTests limits)
  add_test(NAME network.generated_quantized_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedQuantizedTests>"
      --generator "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflect-tool "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      --fixture "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedFixture.h"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedBindings.json"
      --generated-header "${NEXORA_GENERATED_QUANTIZED_HEADER}"
      --reflection "${NEXORA_GENERATED_QUANTIZED_DIR}/reflection.json"
      --provenance "${NEXORA_GENERATED_QUANTIZED_DIR}/clang-identity.json")
  add_executable(NexoraGeneratedQuantizedNativeTests GeneratedQuantizedNativeTests.cpp)
  target_link_libraries(NexoraGeneratedQuantizedNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedQuantizedNativeTests)
  add_dependencies(NexoraGeneratedQuantizedNativeTests NexoraGeneratedQuantizedCodecs)
  target_include_directories(NexoraGeneratedQuantizedNativeTests PRIVATE "${NEXORA_GENERATED_QUANTIZED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_quantized_udp COMMAND NexoraGeneratedQuantizedNativeTests udp)
  add_test(NAME network.generated_quantized_dtls COMMAND NexoraGeneratedQuantizedNativeTests dtls)
  add_test(NAME network.generated_quantized_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedQuantizedNativeTests>")
  add_test(NAME network.generated_quantized_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedQuantizedProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedQuantizedNativeTests>" --secure)
  set_tests_properties(network.generated_quantized network.generated_quantized_limits network.generated_quantized_wire_process
    network.generated_quantized_udp network.generated_quantized_dtls network.generated_quantized_udp_process network.generated_quantized_dtls_process
    PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
  set(NEXORA_GENERATED_TEXT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-text")
  set(NEXORA_GENERATED_TEXT_HEADER "${NEXORA_GENERATED_TEXT_DIR}/GeneratedTextFixtureCodecs.h")
  add_custom_command(OUTPUT "${NEXORA_GENERATED_TEXT_HEADER}" "${NEXORA_GENERATED_TEXT_DIR}/reflection.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEXORA_GENERATED_TEXT_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      reflect "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      --output "${NEXORA_GENERATED_TEXT_DIR}/reflection.json" --clang clang++
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflection "${NEXORA_GENERATED_TEXT_DIR}/reflection.json"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextBindings.json"
      --output "${NEXORA_GENERATED_TEXT_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextBindings.json"
      "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
    VERBATIM)
  add_custom_target(NexoraGeneratedTextCodecs DEPENDS "${NEXORA_GENERATED_TEXT_HEADER}")
  add_executable(NexoraGeneratedTextTests GeneratedTextTests.cpp)
  target_link_libraries(NexoraGeneratedTextTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedTextTests)
  add_dependencies(NexoraGeneratedTextTests NexoraGeneratedTextCodecs)
  target_include_directories(NexoraGeneratedTextTests PRIVATE "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_text COMMAND NexoraGeneratedTextTests model)
  add_test(NAME network.generated_text_limits COMMAND NexoraGeneratedTextTests limits)
  add_test(NAME network.generated_text_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedTextTests>"
      --generator "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflect-tool "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      --fixture "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextBindings.json"
      --generated-header "${NEXORA_GENERATED_TEXT_HEADER}"
      --reflection "${NEXORA_GENERATED_TEXT_DIR}/reflection.json"
      --provenance "${NEXORA_GENERATED_TEXT_DIR}/clang-identity.json")
  add_executable(NexoraGeneratedTextNativeTests GeneratedTextNativeTests.cpp)
  target_link_libraries(NexoraGeneratedTextNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedTextNativeTests)
  add_dependencies(NexoraGeneratedTextNativeTests NexoraGeneratedTextCodecs)
  target_include_directories(NexoraGeneratedTextNativeTests PRIVATE "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_text_udp COMMAND NexoraGeneratedTextNativeTests udp)
  add_test(NAME network.generated_text_dtls COMMAND NexoraGeneratedTextNativeTests dtls)
  add_test(NAME network.generated_text_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedTextNativeTests>")
  add_test(NAME network.generated_text_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedTextNativeTests>" --secure)
  set_tests_properties(network.generated_text network.generated_text_limits network.generated_text_wire_process
    network.generated_text_udp network.generated_text_dtls network.generated_text_udp_process network.generated_text_dtls_process
    PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
  set(NEXORA_GENERATED_RPC_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-rpc")
  set(NEXORA_GENERATED_RPC_HEADER "${NEXORA_GENERATED_RPC_DIR}/GeneratedRpcFixtureCodecs.h")
  add_custom_command(OUTPUT "${NEXORA_GENERATED_RPC_HEADER}" "${NEXORA_GENERATED_RPC_DIR}/reflection.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEXORA_GENERATED_RPC_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      reflect "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      --output "${NEXORA_GENERATED_RPC_DIR}/reflection.json" --clang clang++
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflection "${NEXORA_GENERATED_RPC_DIR}/reflection.json"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcBindings.json"
      --output "${NEXORA_GENERATED_RPC_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcBindings.json"
      "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
    VERBATIM)
  add_custom_target(NexoraGeneratedRpcCodecs DEPENDS "${NEXORA_GENERATED_RPC_HEADER}")
  add_executable(NexoraGeneratedRpcTests GeneratedRpcTests.cpp)
  target_link_libraries(NexoraGeneratedRpcTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedRpcTests)
  add_dependencies(NexoraGeneratedRpcTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraGeneratedRpcTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_rpc COMMAND NexoraGeneratedRpcTests model)
  add_test(NAME network.generated_rpc_limits COMMAND NexoraGeneratedRpcTests limits)
  add_test(NAME network.generated_rpc_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedRpcTests>"
      --generator "${PROJECT_SOURCE_DIR}/Tools/Production/ReplicationCodegen.py"
      --reflect-tool "${PROJECT_SOURCE_DIR}/Tools/Production/NexoraTool.py"
      --fixture "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedTextFixture.h"
      --bindings "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcBindings.json"
      --generated-header "${NEXORA_GENERATED_RPC_HEADER}"
      --reflection "${NEXORA_GENERATED_RPC_DIR}/reflection.json"
      --provenance "${NEXORA_GENERATED_RPC_DIR}/clang-identity.json")
  add_executable(NexoraGeneratedRpcNativeTests GeneratedRpcNativeTests.cpp)
  target_link_libraries(NexoraGeneratedRpcNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraGeneratedRpcNativeTests)
  add_dependencies(NexoraGeneratedRpcNativeTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraGeneratedRpcNativeTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.generated_rpc_udp COMMAND NexoraGeneratedRpcNativeTests udp)
  add_test(NAME network.generated_rpc_dtls COMMAND NexoraGeneratedRpcNativeTests dtls)
  add_test(NAME network.generated_rpc_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedRpcNativeTests>")
  add_test(NAME network.generated_rpc_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/GeneratedRpcProcessTests.py"
      --exe "$<TARGET_FILE:NexoraGeneratedRpcNativeTests>" --secure)
  set_tests_properties(network.generated_rpc network.generated_rpc_limits network.generated_rpc_wire_process
    network.generated_rpc_udp network.generated_rpc_dtls network.generated_rpc_udp_process network.generated_rpc_dtls_process
    PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraRpcDispatchTests RpcDispatchTests.cpp)
  target_link_libraries(NexoraRpcDispatchTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcDispatchTests)
  add_dependencies(NexoraRpcDispatchTests NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcDispatchTests PRIVATE "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_dispatch COMMAND NexoraRpcDispatchTests model)
  add_test(NAME network.rpc_dispatch_limits COMMAND NexoraRpcDispatchTests limits)
  add_test(NAME network.rpc_dispatch_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcDispatchWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcDispatchTests>")
  add_executable(NexoraRpcDispatchNativeTests RpcDispatchNativeTests.cpp)
  target_link_libraries(NexoraRpcDispatchNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcDispatchNativeTests)
  add_dependencies(NexoraRpcDispatchNativeTests NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcDispatchNativeTests PRIVATE "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_dispatch_udp COMMAND NexoraRpcDispatchNativeTests udp)
  add_test(NAME network.rpc_dispatch_dtls COMMAND NexoraRpcDispatchNativeTests dtls)
  add_test(NAME network.rpc_dispatch_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcDispatchProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcDispatchNativeTests>")
  add_test(NAME network.rpc_dispatch_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcDispatchProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcDispatchNativeTests>" --secure)
  set_tests_properties(network.rpc_dispatch network.rpc_dispatch_limits network.rpc_dispatch_wire_process
    network.rpc_dispatch_udp network.rpc_dispatch_dtls network.rpc_dispatch_udp_process network.rpc_dispatch_dtls_process
    PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraRpcAdmissionTests RpcAdmissionTests.cpp)
  target_link_libraries(NexoraRpcAdmissionTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcAdmissionTests)
  add_dependencies(NexoraRpcAdmissionTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcAdmissionTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_admission COMMAND NexoraRpcAdmissionTests model)
  add_test(NAME network.rpc_admission_limits COMMAND NexoraRpcAdmissionTests limits)
  add_test(NAME network.rpc_admission_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcAdmissionWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcAdmissionTests>")
  add_executable(NexoraRpcAdmissionNativeTests RpcAdmissionNativeTests.cpp)
  target_link_libraries(NexoraRpcAdmissionNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcAdmissionNativeTests)
  add_dependencies(NexoraRpcAdmissionNativeTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcAdmissionNativeTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_admission_udp COMMAND NexoraRpcAdmissionNativeTests udp)
  add_test(NAME network.rpc_admission_dtls COMMAND NexoraRpcAdmissionNativeTests dtls)
  add_test(NAME network.rpc_admission_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcAdmissionProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcAdmissionNativeTests>")
  add_test(NAME network.rpc_admission_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcAdmissionProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcAdmissionNativeTests>" --secure)
  set_tests_properties(network.rpc_admission network.rpc_admission_limits network.rpc_admission_wire_process
    network.rpc_admission_udp network.rpc_admission_dtls network.rpc_admission_udp_process network.rpc_admission_dtls_process
    PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraRpcFanoutTests RpcFanoutTests.cpp)
  target_link_libraries(NexoraRpcFanoutTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcFanoutTests)
  add_dependencies(NexoraRpcFanoutTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcFanoutTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_fanout COMMAND NexoraRpcFanoutTests model)
  add_test(NAME network.rpc_fanout_limits COMMAND NexoraRpcFanoutTests limits)
  add_test(NAME network.rpc_fanout_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcFanoutWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcFanoutTests>")
  add_executable(NexoraRpcFanoutNativeTests RpcFanoutNativeTests.cpp)
  target_link_libraries(NexoraRpcFanoutNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraRpcFanoutNativeTests)
  add_dependencies(NexoraRpcFanoutNativeTests NexoraGeneratedRpcCodecs NexoraGeneratedTextCodecs)
  target_include_directories(NexoraRpcFanoutNativeTests PRIVATE "${NEXORA_GENERATED_RPC_DIR}" "${NEXORA_GENERATED_TEXT_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME network.rpc_fanout_udp COMMAND NexoraRpcFanoutNativeTests udp)
  add_test(NAME network.rpc_fanout_dtls COMMAND NexoraRpcFanoutNativeTests dtls)
  add_test(NAME network.rpc_fanout_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcFanoutProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcFanoutNativeTests>")
  add_test(NAME network.rpc_fanout_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/RpcFanoutProcessTests.py"
      --exe "$<TARGET_FILE:NexoraRpcFanoutNativeTests>" --secure)
  set_tests_properties(network.rpc_fanout network.rpc_fanout_limits network.rpc_fanout_wire_process
    network.rpc_fanout_udp network.rpc_fanout_dtls network.rpc_fanout_udp_process network.rpc_fanout_dtls_process
    PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  add_executable(NexoraFloatingQuantizedTests FloatingQuantizedTests.cpp)
  target_link_libraries(NexoraFloatingQuantizedTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraFloatingQuantizedTests)
  add_test(NAME network.floating_quantized COMMAND NexoraFloatingQuantizedTests model)
  add_test(NAME network.floating_quantized_limits COMMAND NexoraFloatingQuantizedTests limits)
  add_test(NAME network.floating_quantized_wire_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingQuantizedWireProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingQuantizedTests>")
  add_executable(NexoraFloatingQuantizedNativeTests FloatingQuantizedNativeTests.cpp)
  target_link_libraries(NexoraFloatingQuantizedNativeTests PRIVATE Nexora::Network)
  nexora_apply_defaults(NexoraFloatingQuantizedNativeTests)
  add_test(NAME network.floating_quantized_udp COMMAND NexoraFloatingQuantizedNativeTests udp)
  add_test(NAME network.floating_quantized_dtls COMMAND NexoraFloatingQuantizedNativeTests dtls)
  add_test(NAME network.floating_quantized_udp_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingQuantizedProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingQuantizedNativeTests>")
  add_test(NAME network.floating_quantized_dtls_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/FloatingQuantizedProcessTests.py"
      --exe "$<TARGET_FILE:NexoraFloatingQuantizedNativeTests>" --secure)
  set_tests_properties(network.floating_quantized network.floating_quantized_limits network.floating_quantized_wire_process
    network.floating_quantized_udp network.floating_quantized_dtls network.floating_quantized_udp_process network.floating_quantized_dtls_process
    PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
endif()
add_executable(NexoraReliableEntityEventTests ReliableEntityEventTests.cpp)
target_link_libraries(NexoraReliableEntityEventTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraReliableEntityEventTests)
add_test(NAME network.reliable_entity_event COMMAND NexoraReliableEntityEventTests model)
add_test(NAME network.reliable_entity_event_limits COMMAND NexoraReliableEntityEventTests limits)
add_test(NAME network.reliable_entity_event_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReliableEntityEventWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraReliableEntityEventTests>")
add_executable(NexoraReliableEntityEventNativeTests ReliableEntityEventNativeTests.cpp)
target_link_libraries(NexoraReliableEntityEventNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraReliableEntityEventNativeTests)
add_test(NAME network.reliable_entity_event_udp COMMAND NexoraReliableEntityEventNativeTests udp)
add_test(NAME network.reliable_entity_event_dtls COMMAND NexoraReliableEntityEventNativeTests dtls)
add_test(NAME network.reliable_entity_event_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReliableEntityEventProcessTests.py"
    --exe "$<TARGET_FILE:NexoraReliableEntityEventNativeTests>")
add_test(NAME network.reliable_entity_event_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ReliableEntityEventProcessTests.py"
    --exe "$<TARGET_FILE:NexoraReliableEntityEventNativeTests>" --secure)
set_tests_properties(network.reliable_entity_event network.reliable_entity_event_limits network.reliable_entity_event_wire_process
  network.reliable_entity_event_udp network.reliable_entity_event_dtls network.reliable_entity_event_udp_process network.reliable_entity_event_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_test(NAME network.entity_view_fanout_routed_udp
  COMMAND NexoraEntityViewFanoutNativeTests udp --shared-port)
add_test(NAME network.entity_view_fanout_routed_dtls
  COMMAND NexoraEntityViewFanoutNativeTests dtls --shared-port)
add_test(NAME network.entity_view_fanout_routed_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewFanoutProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewFanoutNativeTests>" --shared-port)
add_test(NAME network.entity_view_fanout_routed_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewFanoutProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewFanoutNativeTests>" --shared-port --secure)
set_tests_properties(network.entity_view_fanout_routed_udp network.entity_view_fanout_routed_dtls
  network.entity_view_fanout_routed_udp_process network.entity_view_fanout_routed_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraDatagramPacingTests DatagramPacingTests.cpp)
target_link_libraries(NexoraDatagramPacingTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDatagramPacingTests)
add_test(NAME network.datagram_pacing COMMAND NexoraDatagramPacingTests model)
add_test(NAME network.datagram_pacing_limits COMMAND NexoraDatagramPacingTests limits)
add_test(NAME network.datagram_pacing_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramPacingWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramPacingTests>")
add_executable(NexoraDatagramPacingNativeTests DatagramPacingNativeTests.cpp)
target_link_libraries(NexoraDatagramPacingNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDatagramPacingNativeTests)
add_test(NAME network.datagram_pacing_udp COMMAND NexoraDatagramPacingNativeTests udp)
add_test(NAME network.datagram_pacing_dtls COMMAND NexoraDatagramPacingNativeTests dtls)
add_test(NAME network.datagram_pacing_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramPacingProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramPacingNativeTests>")
add_test(NAME network.datagram_pacing_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramPacingProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramPacingNativeTests>" --secure)
set_tests_properties(network.datagram_pacing network.datagram_pacing_limits network.datagram_pacing_wire_process
  network.datagram_pacing_udp network.datagram_pacing_dtls network.datagram_pacing_udp_process network.datagram_pacing_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraDatagramCongestionTests DatagramCongestionTests.cpp)
target_link_libraries(NexoraDatagramCongestionTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDatagramCongestionTests)
add_test(NAME network.datagram_congestion COMMAND NexoraDatagramCongestionTests model)
add_test(NAME network.datagram_congestion_limits COMMAND NexoraDatagramCongestionTests limits)
add_test(NAME network.datagram_congestion_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramCongestionWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramCongestionTests>")
add_executable(NexoraDatagramCongestionNativeTests DatagramCongestionNativeTests.cpp)
target_link_libraries(NexoraDatagramCongestionNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDatagramCongestionNativeTests)
add_test(NAME network.datagram_congestion_udp COMMAND NexoraDatagramCongestionNativeTests udp)
add_test(NAME network.datagram_congestion_dtls COMMAND NexoraDatagramCongestionNativeTests dtls)
add_test(NAME network.datagram_congestion_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramCongestionProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramCongestionNativeTests>")
add_test(NAME network.datagram_congestion_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramCongestionProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramCongestionNativeTests>" --secure)
set_tests_properties(network.datagram_congestion network.datagram_congestion_limits network.datagram_congestion_wire_process
  network.datagram_congestion_udp network.datagram_congestion_dtls network.datagram_congestion_udp_process network.datagram_congestion_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraEntityViewTests EntityViewTests.cpp)
target_link_libraries(NexoraEntityViewTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewTests)
add_test(NAME network.entity_view COMMAND NexoraEntityViewTests model)
add_test(NAME network.entity_view_limits COMMAND NexoraEntityViewTests limits)
add_test(NAME network.entity_view_wire_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewWireProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewTests>")
add_executable(NexoraEntityViewNativeTests EntityViewNativeTests.cpp)
target_link_libraries(NexoraEntityViewNativeTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraEntityViewNativeTests)
add_test(NAME network.entity_view_udp COMMAND NexoraEntityViewNativeTests udp)
add_test(NAME network.entity_view_dtls COMMAND NexoraEntityViewNativeTests dtls)
add_test(NAME network.entity_view_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewNativeTests>")
add_test(NAME network.entity_view_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/EntityViewProcessTests.py"
    --exe "$<TARGET_FILE:NexoraEntityViewNativeTests>" --secure)
set_tests_properties(network.entity_view network.entity_view_limits network.entity_view_wire_process
  network.entity_view_udp network.entity_view_dtls network.entity_view_udp_process network.entity_view_dtls_process
  PROPERTIES TIMEOUT 50 SKIP_RETURN_CODE 77)
add_executable(NexoraInterestSnapshotTests InterestSnapshotTests.cpp)
target_link_libraries(NexoraInterestSnapshotTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraInterestSnapshotTests)
add_test(NAME network.interest_snapshot COMMAND NexoraInterestSnapshotTests model)
add_test(NAME network.interest_snapshot_limits COMMAND NexoraInterestSnapshotTests limits)
add_test(NAME network.interest_snapshot_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/InterestSnapshotProcessTests.py"
    --exe "$<TARGET_FILE:NexoraInterestSnapshotTests>")
add_executable(NexoraInterestSnapshotCompositionTests InterestSnapshotCompositionTests.cpp)
target_link_libraries(NexoraInterestSnapshotCompositionTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraInterestSnapshotCompositionTests)
add_test(NAME network.interest_snapshot_composition COMMAND NexoraInterestSnapshotCompositionTests)
set_tests_properties(network.interest_snapshot network.interest_snapshot_limits
  network.interest_snapshot_process network.interest_snapshot_composition PROPERTIES TIMEOUT 30)
add_test(NAME build.network_integration_profiles
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Build/VerifyNetworkIntegrationProfiles.py"
    --root "${PROJECT_SOURCE_DIR}" --cmake "${CMAKE_COMMAND}")
set_tests_properties(build.network_integration_profiles PROPERTIES TIMEOUT 180)

add_test(NAME network.v2_m5_headless_dependency
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/VerifyHeadlessDependency.py"
          "${PROJECT_SOURCE_DIR}/Config/Modules/modules.json" "${CMAKE_BINARY_DIR}"
          "$<BOOL:${NEXORA_HEADLESS}>")

add_executable(NexoraNativeNetworkTests NativeNetworkTests.cpp)
target_link_libraries(NexoraNativeNetworkTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraNativeNetworkTests)
add_test(NAME network.native_udp COMMAND NexoraNativeNetworkTests --udp-unit)
add_test(NAME network.native_ipv6 COMMAND NexoraNativeNetworkTests --ipv6-unit)
add_test(NAME network.native_dtls COMMAND NexoraNativeNetworkTests --dtls-unit)
add_test(NAME network.native_udp_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessTests.py"
    --exe "$<TARGET_FILE:NexoraNativeNetworkTests>")
add_test(NAME network.native_dtls_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessTests.py"
    --exe "$<TARGET_FILE:NexoraNativeNetworkTests>" --secure)
set_tests_properties(network.native_udp network.native_ipv6 network.native_dtls network.native_udp_process
  network.native_dtls_process PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)

add_executable(NexoraSessionEpochTests SessionEpochTests.cpp)
target_link_libraries(NexoraSessionEpochTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraSessionEpochTests)
foreach(backend portable udp dtls)
  add_test(NAME network.session_epoch_${backend} COMMAND NexoraSessionEpochTests ${backend})
  set_tests_properties(network.session_epoch_${backend} PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)
endforeach()

add_executable(NexoraRemoteDiagnosticsTests RemoteDiagnosticsTests.cpp)
target_link_libraries(NexoraRemoteDiagnosticsTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraRemoteDiagnosticsTests)
add_test(NAME network.remote_diagnostics_collector COMMAND NexoraRemoteDiagnosticsTests)
add_test(NAME network.remote_diagnostics_dtls COMMAND NexoraRemoteDiagnosticsTests --native)
add_test(NAME network.remote_diagnostics_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/NativeProcessTests.py"
    --exe "$<TARGET_FILE:NexoraRemoteDiagnosticsTests>" --secure)
set_tests_properties(network.remote_diagnostics_dtls network.remote_diagnostics_process
  PROPERTIES TIMEOUT 45 SKIP_RETURN_CODE 77)

add_executable(NexoraDatagramRouterTests DatagramRouterTests.cpp)
target_link_libraries(NexoraDatagramRouterTests PRIVATE Nexora::Network)
nexora_apply_defaults(NexoraDatagramRouterTests)
add_test(NAME network.datagram_router COMMAND NexoraDatagramRouterTests --model)
add_test(NAME network.native_datagram_router COMMAND NexoraDatagramRouterTests --native)
add_test(NAME network.datagram_router_process
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/DatagramRouterProcessTests.py"
    --exe "$<TARGET_FILE:NexoraDatagramRouterTests>")
set_tests_properties(network.datagram_router network.native_datagram_router network.datagram_router_process
  PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
