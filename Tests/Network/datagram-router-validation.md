# Bounded shared-port datagram routing — selected native cloud reference accepted ✅

The [Network contract](../../Engine/Network/README.md#shared-port-datagram-routing) adds explicit
peer routing over one owned bound socket, with bounded queues and one caller-driven physical pump.
It adds no automatic peer admission, cryptographic policy, wire epochs or protocol/vtable change.

`network.datagram_router` checks model provider ownership, invalid/duplicate/family/IPv6 canonical
admission, exact256-peer and65507-byte option boundaries, all zero/over-limit option refusals, default
and small limits, drop-inclusive per-pump budgets, monotonic time and no hidden child pumping.
Per-peer/global packet, empty-packet and payload-byte bounds, exact boundary admission, FIFO/sibling
isolation, owning output and provider spare-capacity release are verified. It checks fixed-peer/
MTU sends, real provider backpressure/readiness, unchanged false-Poll output, removal/queue cleanup,
stale-child/re-admitted endpoint isolation, child destruction capacity release, physical closure
inside a Pump, and parent destruction closing its native-port lifetime despite surviving children.

```text
DATAGRAM_ROUTER_MODEL admission=1 budgets=1 empty_quota=1 bytes=1 fifo=1 ownership=1 reuse=1 send=1 closure=1 ipv6=1
```

`network.native_datagram_router` uses actual sockets for four groups: IPv4/IPv6 × UDP/DTLS, each with
three clients sharing one server port (12 clients). Each DTLS peer owns an independent PSK/context.
Existing Connection handshakes and maximum962-byte application packets carry unique channel/payload
identity and reliable echoes. A fourth unknown sender must drop without admission. The physical
receive budget is two datagrams per explicit pump. Closing one authenticated server peer leaves
both siblings alive; they deliver another actual request. Root Close propagates through routed/
DTLS/datagram/Connection state. The valid corpus must fit native MTU/queue bounds with zero full/
oversized drops. DTLS/IPv6 unavailability cannot satisfy the required native profile.

```text
DATAGRAM_ROUTER_NATIVE groups=4 peers=12 udp=1 dtls=1 ipv6=1 one_port=1 unknown=1 sibling=1 parent_close=1
```

`network.datagram_router_process` launches four independently identified processes in each plain and
DTLS phase: one router host and three clients, all with distinct bound ports. Only one host port
serves the three clients. Fresh per-client PSKs travel only over stdin; no keys appear in arguments,
logs or artifact records. Each client independently handshakes, sends its maximum unique payload,
receives an isolated echo and disconnects. All children have bounded readiness/execution/teardown;
strict exit/output checks and final stream/thread/process cleanup are required. Diagnostic output
counts eight process instances across two phases, with six client exchanges.

```text
DATAGRAM_ROUTER_PROCESS phases=2 clients=6 process_instances=8 one_port=1 actual_udp=1 actual_dtls=1 stdin_keys=1
```

The existing manual six-profile Linux/macOS/Windows mimalloc/OpenSSL matrix now requires22 baseline
cases plus50 unchanged original UDP repetitions per profile (432 focused). Four regular cloud
profiles require85 client/41 headless cases per link mode (252). All684 required executions passed ✅ at exact source `c98e9d54dbe008c7eb020eee968c152edc62e92f` in [manual Cloud Action 47384498945](https://github.com/jimlee1972/Nexora/actions/runs/47384498945), zero selected skips/
failures/errors. All ten jobs and downloaded artifact ZIP digests were independently checked,
including all three actual model/native/process proof markers in every profile. [PR911](https://github.com/jimlee1972/Nexora/pull/911)
merged as `e52ff875118358e667fa2477b72ed46494ee18c8` with its identical tested tree. The [durable receipt](../Hardening/datagram-router-native-acceptance-2026-12-04.json)
retains the actual evidence. Exact source/recipe/SDK/imported-target/runtime/CTest-command/binary/306 baseline+repeat
JUnit/log pairs and four new router source/header/test/script hashes remain mandatory; model/native/
process proof markers are checked independently. Original5ms heartbeat/25ms timeout/100ticks/current
1ms pacing and all previous cases/oracles remain unchanged. Unpaced diagnostics stay separate.

This is explicit pre-admitted endpoint multiplexing. Automatic listeners/cookies, external key/PKI/
NAT/discovery/migration, hostile-network quality/performance, physical/production/full V2 acceptance
remain open. Router retirement does not reject already-on-wire old epochs; upper protocol/session
owners keep that policy.
