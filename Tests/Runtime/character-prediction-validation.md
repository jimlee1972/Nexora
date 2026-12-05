# Character physics prediction — selected Linux native acceptance ✅

The optional [NetworkIntegration bridge](../../Engine/NetworkIntegration/README.md) joins actual
StandardCharacterMotor/controller PhysicsWorld steps to bounded input prediction and reconciliation.
It retains Network's original fixed-point reference and introduces no reverse Runtime dependency.

The required `runtime.v1_m8_gameplay_simulation` regression additionally checks 20 fixed-speed
walking intervals, direction change, sprint, release to rest and repeated/removal of explicit planar
external velocity. Locomotion no longer feeds last-frame resolved X/Z velocity into the next intent;
vertical jump/gravity and authored root-motion authority remain separate.


`runtime.v2_m6_character_prediction` passed independent motor displacement and jump/gravity
expectations, a client missing the authority's wall, correction against a changed collision revision,
remaining-input replay, original/current streaming holds, session reset and old-epoch refusal,
duplicate/out-of-order server ticks, retained-ack corrections, backward/future acks, quota recovery,
invalid axes/flags/state and transactional failed replay. Exact-length wire cases check independent
magic/LE identity bytes, round trips, every truncated prefix, trailing data, unknown flags/versions,
ground enums and noncanonical booleans.

`runtime.v2_m6_character_prediction_udp` and `_dtls` create real ephemeral IPv4 sockets, existing
DatagramTransport and Connection handshakes. Six inputs predict ahead of delayed server admission;
the server validates contiguous command order, runs real motor steps against a tall wall, and sends
an authoritative binary correction after three commands. The client replays the remaining three
against authority collision, then converges with an empty queue at ack six. DTLS uses fresh
runtime-generated test keys. This is same-process native socket exchange; the separate-process
transport foundation retains its own existing tests. No production or cross-device result is inferred.
The DTLS case is registered only when OpenSSL is configured; the strict cloud recipe requires its
presence and successful execution, so an unavailable backend cannot silently pass this gate.

`build.network_integration_profiles` inspects actual CMake File API and compile-source graphs in
eight configurations: Development, bridge OFF, Network OFF, Gameplay Simulation OFF, Shipping
Minimal, Full Monolithic, Dedicated and headless. It verifies linkage, prerequisites, implementation
stripping and absence of reverse dependencies. This is a manually invoked cloud test; it was not
configured or executed locally.

The selected recipe now requires 35 client cases per link mode and 16 headless cases: 102 required
executions across four jobs. Historical 94-case [warp acceptance](../Hardening/warped-character-native-acceptance-2026-12-04.json)
remains valid only for its pinned source/recipe. ✅ Manual [Cloud Action 47255917761](https://github.com/jimlee1972/Nexora/actions/runs/47255917761) passed at source `b02d442f2f3dbfe69d907a5251529347b39eab8c`: all four
Linux Development profiles, 35 + 35 + 16 + 16 = 102 required executions with zero skips, failures
or errors. The portable character case, real UDP/DTLS exchange and eight-profile graph check ran
in both client link modes. All four downloaded JSON/JUnit sets were independently verified against
the exact source/recipe/test names; client optional text/media stripping retained Runtime.
The unselected diagnostics job was skipped. [PR861](https://github.com/jimlee1972/Nexora/pull/861)
merged as `a02d7ed10a0eba7781839a2a2dacbc2b875d3932`, with the same tree as the tested source. The
[source-bound receipt](../Hardening/character-prediction-native-acceptance-2026-12-04.json) records
artifact IDs and evidence SHA256 digests. No local configure/build/CTest/packaging ran. Full V2-M6/production physics, historical/dynamic-world rollback, renderer-free
physics hosting, Jolt, non-Linux/device/GPU and 24h gates remain open.
