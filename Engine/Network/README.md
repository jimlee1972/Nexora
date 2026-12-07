# Network contract

`NexoraNetwork` is the portable V2-M5 transport boundary. It depends only on Core and therefore can
be linked by a headless server without Renderer, RHI, Presentation, UI, audio, GPU assets, or Editor.

`INetTransport` owns datagram delivery and is advanced and polled synchronously by its caller.
`Connection` borrows its transport for its whole lifetime; neither object is thread-safe. Handshake
traffic validates both protocol version and build ID before user packets are accepted. Rejection,
disconnect, channel semantics, and sequencing are explicit state rather than transport exceptions.

`NetworkEntityID` is a server-allocated, session-scoped index plus generation and is never a local
ECS `EntityID` or authoring UUID. `ServerEntityMap` exclusively allocates IDs and owns the server
local-to-network binding. `ClientEntityMap` consumes spawn/despawn identities and owns an independent
bidirectional local mapping, so peer-local handles need not match. Despawn tombstones generations and
rejects delayed lookup, spawn, or despawn operations. On reconnect, callers reset both maps: the server
advances live generations before reuse, while the client discards the old session namespace and its
tombstones. Both maps are caller-owned, synchronous, and not thread-safe. A successful client spawn
binding transfers no ownership of the local ECS entity; callers remain responsible for creating it
before binding and destroying it after removing the binding.

`ReplicationSchema` defines a stable schema ID and monotonically increasing version, immutable
16-bit field IDs, wire types, optional quantization bounds/bit counts, and required-versus-optional
compatibility. Schema hashes use a specified field-order-independent FNV-1a byte stream, so the same
contract has the same hash across compilers and builds. A newer schema is backward compatible only
when every old field retains its ID, wire type, and quantization and every added field is optional.
Snapshot encoding is canonical little-endian TLV ordered by field ID. Decoders reject malformed,
duplicate, wrong-wire, and missing-required data; well-formed unknown fields are preserved as opaque
wire values. Encoding and decoding are synchronous, allocate into caller-owned values, and retain no
input spans.

Delta packets identify both snapshot and baseline IDs and use a schema-ordered changed-field bitset.
A missing or expired baseline returns `BaselineMissing`, after which the sender can use the explicit
full-snapshot encoding. `BaselineStore` is caller-owned and capacity-bounded, evicting the oldest
snapshot. Corrupt or truncated inputs are rejected without publishing a partially decoded snapshot.

`InterestManager` owns a separate interest set and resumable scan per connection. It borrows an
`IInterestProvider` only for a synchronous update; spatial indices and explicit subscriptions are
provider implementations rather than Network-owned world state. Providers inspect no more than the
requested budget, and changes become visible atomically after a complete bounded scan: entries emit
spawn semantics and departures emit despawn semantics. An entity never enters a connection's set
unless that connection's provider returned it, preventing fallback to global replication. The
manager and providers are caller-synchronized and not thread-safe.

`DormancyManager` assigns a monotonic dirty generation to each registered network entity and keeps
acknowledged generations and baseline IDs independently for every connection. Clean acknowledged
entities produce no replication work. Mutating a dormant entity wakes it; an interest departure
emits despawn semantics and invalidates that connection's baseline, so re-entry always requests a
full snapshot before deltas resume. Invalid, stale, or future acknowledgements do not advance state.
Entity and connection removal explicitly release their tracking state. The manager is caller-owned,
synchronous, and not thread-safe.

`PredictionBuffer` assigns monotonically increasing client input sequences, applies the fixed-point
reference simulation immediately, and retains commands until an authoritative correction
acknowledges them. Reconciliation restores authoritative state and deterministically replays only
pending input. The reference simulation uses saturating integer arithmetic and does not claim that a
physics backend is bitwise deterministic. `ReplayLog` captures input/correction delivery ticks and
payloads in a versioned canonical little-endian format; strict decoding rejects truncated, trailing,
or unknown event data, allowing the captured network ordering to reproduce bugs offline. These
objects are caller-owned, synchronous, and not thread-safe.

An optional higher-level [NetworkIntegration bridge](../NetworkIntegration/README.md) now supplies
bounded fixed-step prediction/reconciliation over actual Runtime CharacterMotor/controller physics,
strict application epochs and correction identity, and canonical command/state wire payloads.
Network retains its existing reference and acquires no Runtime dependency. ✅ Selected Linux native
validation passed in both client link modes; see [the source-bound physics/UDP/DTLS evidence](../../Tests/Runtime/character-prediction-validation.md).
Historical world rollback, Jolt, renderer-free physics hosting and production acceptance remain open.

The included loopback pair delivers in-process datagrams immediately. The deterministic simulated
pair models a UDP-oriented unreliable datagram boundary and supports seeded loss, latency, and
jitter. Both perform no socket or background-thread work. Disconnect and a newly accepted handshake
reset per-session sequencing and queued application packets so the same `Connection` objects can be
reused for the portable reference. The native transport described below preserves explicit ownership
and polling; console adapters and production hosting remain separate gates.

`ServerRuntime` is the single-threaded owner of authoritative fixed-step scheduling. It borrows
already-connected `Connection` objects, closes admission at a configured capacity or once draining
begins, applies independent packet-count and byte budgets per client per tick, and caps catch-up work.
Both budgets defer excess work to a later tick rather than dropping it: the pending packet is only
dequeued once it is known to fit the tick's remaining byte budget, so a single packet larger than
what remains this tick (but not larger than the full per-tick budget) is delivered on the next tick
instead of being silently discarded. A single packet larger than the *entire* per-tick byte budget
is still taken on a tick that has not yet accepted any packet (zero-byte packets count as
accepted work) rather than deferred forever, guaranteeing at least one
packet's progress per tick and bounding the connection to at most one such oversized packet instead
of head-of-line-blocking every packet queued behind it.
Simulation sees only a monotonic tick index, never wall-clock time. Every accepted packet is retained
in an ordered replay capture, and each completed tick hashes simulation-provided canonical state with
specified FNV-1a bytes. Shutdown first enters `Draining`, continues bounded fixed ticks for clients to
depart, then disconnects remaining clients and becomes `Stopped`; no callbacks run afterward.

`ISocketProvider` and `IDatagramSocket` define the portable datagram creation, bind, send, poll, and
close boundary before any native adapter is selected. Providers own platform initialization; returned
sockets are caller-owned and generally cannot outlive their provider. The native provider retains
shared platform initialization in its sockets, so its factory may be destroyed first. Loopback and
simulated transport tests alone do not certify native networking; separate native tests are listed
below.

The `linux-headless` configure, build, and test presets set `NEXORA_HEADLESS=ON`. This profile builds
the Foundation → Core → Network → DedicatedServer closure and its contract tests without
configuring RHI, Renderer, Runtime, presentation, Editor, or client application targets.
The Network contract suite runs headlessly and covers repeatable seeded traces, loopback delivery,
loss/latency/jitter boundaries, a 4,096-input malformed packet corpus, protocol/build mismatch
rejection, and 10,000 disconnect/reconnect cycles. Server-runtime coverage gates fixed scheduling,
bounded catch-up/drain, admission and per-client budgets, replay capture, and state hashing. V2-M6
coverage additionally gates dirty-generation wake-up,
connection-local acknowledgements, baseline invalidation on interest re-entry, authoritative
correction with pending-input replay, deterministic latency simulation, and replay-log round trips.
Its dependency check validates both the declared module closure and the targets exposed by an actual `NEXORA_HEADLESS` configuration.

## Native datagram transport

`CreateNativeSocketProvider` provides nonblocking UDP sockets on the supported native OS branches.
`Bind` opens a socket, accepts numeric IPv4/IPv6 addresses and port zero, and publishes its canonical
bound address through `LocalEndpoint`. No DNS lookup, background thread or implicit bind occurs.
IPv6 sockets are IPv6-only; zone-scoped addresses are not supported. Bind failure leaves a reusable
closed object. Native sends support empty datagrams and at most 65,507 bytes; oversized/truncated
receives are discarded. `Close` is idempotent, closes the OS handle and clears endpoint discovery.
Handles are non-inheritable; Windows binds select exclusive ownership. API objects are synchronous
and caller-serialized. Public C++ consumers must rebuild for the socket vtable/Connection layout
changes; no stable C ABI is added.

`CreateDatagramTransport` takes ownership of a bound socket and one numeric peer, normalized before
source matching. Ownership transfers even on factory rejection. Packets use a versioned 28-byte
little-endian envelope, with at most 996 payload bytes (962 user bytes through Connection's
34-byte versioned session header). Invalid magic/version/kind/semantics/reserved bytes, length mismatches, truncation,
trailing bytes and wrong peers never publish packets. Unreliable traffic can be dropped under
receive pressure. ReliableOrdered uses one ordered stream across channels, distinct wire IDs,
ACKs, duplicate suppression, bounded reordering and retry. ACKs cover only retained/previously
accepted packets. A receive slot is reserved for a missing in-order packet to avoid a full-window
gap deadlock. `Send` rejects queue pressure rather than accepting an unbounded backlog.

`Advance` uses a monotonically clamped caller millisecond clock and bounded receive/transmit work;
`Poll` transfers ready packets. Defaults bound outgoing/receive windows and each advance to 64
packets. Accepted sends retry every 100 ms up to 20 send attempts; retry exhaustion closes the
channel. Idle peers exchange heartbeat/pong control frames at 1 s and expire after 10 s without
valid peer traffic. Options bound counts to 4,096, heartbeat to 60 s and peer timeout to one hour;
callers must pump within their configured deadlines. Close notices are best effort. Local socket
closure, DTLS failure, retry exhaustion and peer timeout reset Connection to Disconnected.

Connection admission and application sequences commit only when a packet is accepted. One bounded
pending control packet preserves accept/reject/disconnect messages under backpressure; application
sends cannot overtake a pending control. `Disconnect` resets local state immediately and tries to
admit its notice; continue Tick to retry a blocked notice. Connect rejects a still-pending control
notice and remains retryable. A socket/transport close is the explicit final teardown boundary.
Connection wire version 2 uses Hello → Challenge → Confirm → Accept admission. Both peers contribute
16-byte public freshness nonces; every control and user packet carries their pair. The server stages
one candidate and replaces its active session only after the matching confirmation. Duplicate active
Hello/Confirm packets resend Accept without clearing inboxes or sequence counters. Old session data,
accept/reject/disconnect controls, malformed headers and incompatible user wire versions cannot
mutate current delivery state. A replayed old Hello requires a fresh server challenge, so its old
Confirm cannot resurrect the session. A candidate may expire while the active connection continues.
This is a wire-breaking change: both peers must upgrade. Legacy short packets never admit a session;
a structurally versioned incompatible Hello receives WireVersionMismatch.

ConnectionOptions defaults to a 100 ms Hello retry and 10 s handshake deadline. Retry must be
1–30,000 ms and timeout must be at least twice retry and at most 60,000 ms; invalid options throw
invalid_argument. Tick clamps caller time monotonically, starts the client clock on its first Tick,
and expires attempts/candidates before polling queued confirmations or accepts. Lost stages recover
through repeated Hello and idempotent replies. Retained handshake state is bounded to one Hello,
one pending control and one candidate. Client entropy failure makes Connect return false without
admission; server failure returns SessionUnavailable, and expiry reports HandshakeTimeout.

The default nonce source uses synchronous std::random_device for eight salt bytes plus a library-wide
non-wrapping 64-bit counter. It may access OS entropy. The optional entropy_source callback receives a
borrowed eight-byte writable span only during the call; it must not retain it or reenter Connection.
False/throwing sources fail closed without a deterministic fallback. The counter also spans recreated
Connection objects in the same loaded library. Hosts supplying a source must provide fresh salts
across process restarts or separately loaded library copies. These public tags isolate sessions;
they are not credentials or authentication. Use DTLS for authenticated peer traffic.

## Optional DTLS backend

`NEXORA_NETWORK_DTLS_BACKEND` selects AUTO, OPENSSL or NONE. OPENSSL requires installed OpenSSL >=3.0
SSL/Crypto libraries; AUTO uses available native libraries and never selects host OpenSSL while
cross compiling. NONE compiles an unavailable implementation even if another module found OpenSSL.
OpenSSL types stay private, and its targets are declared as external module dependencies. The engine
closure remains Foundation/Core/Network with no rendering dependency. Backend capability reports
compile-time selection; cipher/provider initialization can still reject factory creation.

`CreateDtlsDatagramSocket` wraps an owned bound socket and one canonical peer. It uses OpenSSL's
DTLS 1.2 `PSK-AES128-GCM-SHA256` implementation for mutual PSK authentication, authenticated
encryption and record replay protection. Each peer pair supplies a high-entropy 32-byte PSK and a
nonempty opaque identity of at most 127 bytes. Empty/all-zero keys and embedded-NUL identities are
rejected. Keys are neither generated nor persisted by the SDK. The adapter owns one PSK copy,
erased on destruction; callers own the lifetime of their original options/key storage. This cipher
does not provide forward secrecy. PKI/certificates, key provisioning/rotation, listeners with cookie
admission, endpoint migration, discovery and multi-client multiplexing remain host/backend work.

There is no plaintext fallback on absent backend, initialization failure, wrong identity/key,
handshake failure or timeout. `IsOpen` reports local channel lifetime; `IsReady` remains false until
mutual handshake completion. Advance drives handshake, OpenSSL's real-time DTLS retransmission,
fixed 1,200-byte datagram BIO queues and pending writes. Handshake deadlines use the caller clock;
OpenSSL retransmission timers also require actual elapsed time. Queues are bounded to 64 datagrams
and plaintext writes, with at most 1,024 application bytes per record. Retry buffers remain stable
across OpenSSL WANT_READ/WANT_WRITE. Unauthenticated, oversized, tampered and replayed records never
publish application traffic. Poll/Send are nonblocking, and no internal workers are created.
Close sends a best-effort TLS close notification, drops queued data and closes the owned socket;
destroy objects before unloading Network code. The wrapper cannot be rebound.

`network.native_udp`, `network.native_ipv6`, `network.native_dtls` and the two `*_process` tests
exercise real sockets, canonical peers, bounds, loss/reordering, reply/close backpressure, idle
liveness, protocol/build rejection, reliable reconnect, mutual authentication, dropped initial
handshake retransmission, ciphertext tampering/replay, encrypted maximum-size records and two
independent processes. The three `network.session_epoch_*` cases cover delayed prior-session
unreliable traffic and control replay over portable, UDP and DTLS channels; portable tests additionally
cover lost admission stages, entropy failure, incompatible wire version and strict deadlines. Test PSKs are generated at runtime and sent to children only over stdin.
IPv6/DTLS cases explicitly skip when unavailable. See
[native acceptance](../../Tests/Network/native-transport-acceptance.md) for exact validation scope.

## Remote diagnostics reference transport (manual acceptance pending)

`Nexora/Network/RemoteDiagnostics.h` carries Core's unchanged diagnostics-v1 trace and metric
records through a caller-owned `RemoteSession`. The dependency remains Network → Core;
`Config/Modules/modules.json` needs no new module or dependency. This code and its test matrix
have static checks only; see [validation status](../../Tests/Network/remote-diagnostics-validation.md).

The factory takes ownership of an already-bound socket and one numeric peer even on failure.
DTLS is mandatory and the existing OPENSSL/AUTO/NONE capability gate applies: absent backend,
invalid PSK/identity, role mismatch or invalid endpoint returns null without a plaintext fallback.
Both sides externally provision the same independent 256-bit peer key. `authentication.server`
must equal `server`; the PSK identity is the producer's device ID (`local_device_id` on the client,
`expected_device_id` on the server). Both device IDs use 1–127 ASCII letters, digits, `.`, `_`, `-`.
The factory retains no additional caller options/key copy beyond the existing DTLS owner. Keys
must be provisioned and rotated outside this API. This is a fixed-peer reference, not a public
UDP listener, PKI service or fleet authentication system.

Connection admission uses protocol 1 / build `Nexora.Diagnostics.v1`, the existing wire-v2 nonce
pair and a reliable ordered channel 1. Each peer must first send a device registration exactly
matching the configured expected label. Metrics must use that label; the producer also rejects
mismatched local metric labels before queueing. `Ready` requires receiving the expected registration
and admitting the local registration to the transport. Freshness nonces do not replace DTLS.

Records use `NXR`, version byte 1, kind byte (registration=1, Core trace=2, Core metric=3,
host counters=4), little-endian 64-bit record ID, 32-bit total size and 32-bit fragment offset.
IDs start at 1 and advance without wrapping. The 21-byte envelope leaves 941 bytes per fragment
inside the native 962-byte Connection payload. Full-size fragments except the last, contiguous
zero-based offsets, exact matching kinds/totals, and strict record ordering are mandatory. Only
one record may be partially assembled; size is 1–16 KiB and registration is at most 127 bytes.
Malformed, mixed, duplicate, skipped, truncated, trailing or unknown envelopes close the session.
Core records are decoded and validated before publication. Core resource strings are limited to
8 KiB and plugin strings to 127 bytes. Counter admission is additionally limited to
`UINT64_MAX / 256` for summed cost fields, so bounded correlation cannot overflow.

`Tick` clamps its caller clock monotonically, expires registration after 15 s and partial records
after 5 s *before* polling. It sends/receives at most 32 fragments per tick. The owned native
transport also admits at most 32 datagrams/receive packets per advance, keeping Connection's inbox
bounded as it is drained. DTLS/native queues, retries, liveness and actual retransmission clocks
retain their existing limits. Queue admission is bounded independently to 64 records / 256 KiB;
`Publish(false)` leaves work with the caller. A successful publish means owning queue admission,
not remote retention or durable acknowledgment. `QueuedBytes` excludes fragments already owned by
the bounded transport. `PartialRecordBytes` exposes incomplete reception without publishing it.

`TraceCollector` owns at most 16 traces, 256 accepted records and 256 KiB of encoded records.
These are logical payload limits, not an RSS claim: decoded objects also have bounded allocation
overhead. New trace IDs evict whole oldest trace buckets until they fit. An existing trace rejects
additional records on global pressure or duplicate span ID, preserving its previous data. `Erase`
explicitly releases a bucket; `Correlate` returns an owning copy from the existing Core aggregator.
Remote collector rejection increments a saturating `DroppedRecords` count, without claiming reliable
storage. A single latest host counter sample is retained separately. There is no background worker,
file persistence, automatic disk export, remote command execution or renderer dependency.

`Close` is terminal/idempotent and clears producer queues and partial records. Bounded accepted
traces and the latest host sample remain readable until object destruction. Reconnect creates a
new bound socket and new session, thereby discarding old admission/partial/collector state and using
fresh Connection nonces; there is no implicit resume. Caller code serializes all APIs and destroys
the session before unloading Network. A host may copy accepted results before replacing it.

`AuthenticatedPeer` returns an owning canonical numeric endpoint/device snapshot only while Ready.
`DeviceDirectory` admits at most 16 such observations, expires them 10 s after the source session's
last healthy Tick, rejects replacement of an unexpired label by a different endpoint and never
refreshes stale observations from lookup time. Callers use the same monotonic clock, tick live
sessions before observing, and `Forget` explicitly on teardown. Lookup is local authenticated-peer
discovery; initial endpoints, key distribution, broadcast/mDNS, NAT traversal and production fleet
discovery remain host work. A retained observation is not proof that an idle device is still alive.

`SampleLinuxProcess` synchronously reads process CPU time via `CLOCK_PROCESS_CPUTIME_ID`, resident
pages via `/proc/self/statm` and physical storage counters via `/proc/self/io`. Each availability
flag is independent; denied/missing IO exposes zero with `io_available=false`. CPU/IO fields are
absolute process counters, not wall spans, deltas or utilization. The timestamp is steady-clock
nanoseconds with a process/host-specific epoch; cross-device clock synchronization is not inferred.
Other OS branches return unavailable. Host wire bytes are an availability bitset (CPU=1, RSS=2,
IO=4) followed by five LE uint64 values: timestamp, CPU ns, RSS bytes, read bytes, written bytes.
Unknown flags, unavailable nonzero counters or decreasing timestamps close the channel. GPU and
network measurements are not provided or inferred. To attribute RSS through Core, a caller explicitly
publishes a MetricSample with the same measured RSS and context; zero GPU is an unobserved value,
not hardware acceptance. This adapter does not automatically instrument Engine scopes or attach to
another process. Desktop/mobile hosts, global discovery and device thermal/GPU evidence remain open.

The Linux [continuous headless harness](../../Tools/Hardening/README.md) additionally prepares one
long-lived AI/DTLS/mapping/process-metric workload and strict uninterrupted evidence collection.
It is unbuilt/unexecuted pending explicit manual acceptance and does not replace cross-device/fleet
gates or claim actual 24h success.


## Focused Linux/macOS native liveness acceptance

The [cloud liveness gate](../../Tests/Network/native-udp-liveness-cloud-validation.md) retains the
original5ms heartbeat/25ms timeout/100tick assertion and existing1ms kernel turn. Transparent native
send observation additionally requires bounded positive ping/pong traffic in both directions,
no application delivery and exact24/25ms silent/lost-close boundaries. Production transport,
caller-pump deadlines, ownership and DTLS policies are unchanged. A separate unpaced diagnostic
measures old-fixture closure/real elapsed time and never contributes to passing native test counts.
Four isolated Linux/macOS link-mode profiles require mimalloc/OpenSSL, nineteen Core/Network cases
plus fifty original UDP repetitions each (276), with no skips. All276 focused plus240 regular cloud
executions passed ✅ at `b011230e` in [manual Cloud Action 47369751363](https://github.com/jimlee1972/Nexora/actions/runs/47369751363), zero selected skips/
failures/errors. Actual macOS unpaced diagnostics reproduced `Monolithic:8/50 closures; Modular:1/50 closures`; all51 paced original UDP
executions per native profile passed. The [source-bound receipt](../../Tests/Hardening/native-network-macos-liveness-acceptance-2026-12-04.json)
retains eight verified successful jobs/artifacts, SDK/JUnit/raw-log/source identities and diagnostic
measurements excluded from successful test counts. Windows, physical-device and full V2 networking/delivery gates remain open.


## Portable native SDK and Windows cloud reference

When OpenSSL DTLS is selected, CMake emits build-tree NativeDtlsSdk-<configuration>.json from the
actual imported SSL/Crypto target files plus include directory. This supplies cross-platform SDK
identity, including Windows import libraries; NONE/cross-compiling AUTO behavior and public ABI/
dependencies remain unchanged. The generated file contains local SDK paths and belongs only to
ignored build/evidence output. No source preset or runtime packaging assumption is added.

The [Windows cloud gate](../../Tests/Network/native-windows-cloud-validation.md) uses configured
CTest executable identity instead of Unix path assumptions, explicit MSVC/mimalloc/OpenSSL and
actual Windows runtime DLL/CLI identities. All six Linux/macOS/Windows link-mode profiles retain19
Core/Network cases and50 original UDP repetitions each, unchanged deadlines/pacing and no-skip
policy. All414 focused plus240 regular executions passed ✅ at `e6c28004` in
[manual Cloud Action 47374483409](https://github.com/jimlee1972/Nexora/actions/runs/47374483409),654 required executions with zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/native-network-windows-cloud-acceptance-2026-12-04.json) retains ten actual successful jobs and
independently verified artifact/SDK/runtime/CTest-command/source/JUnit/raw-log identities. Windows
Modular/Monolithic each passed69 actual executions, including real IPv4/IPv6/DTLS/process/session/
diagnostics/allocator checks and50 original UDP repeats. This accepts the bounded Windows cloud
reference; physical-device and broader production/V2 capabilities remain open. Physical-device, hosted production,
listener/key/PKI/NAT/physics and full V2 gates remain open.


## Shared-port datagram routing

`CreateDatagramRouter` owns one already-bound, open, ready datagram socket and its native port.
Ownership transfers on factory rejection too. A discovered numeric IPv4/IPv6 local endpoint with
nonzero port is required; wildcard local bind addresses remain their actual reported addresses.
`OpenPeer` explicitly admits a canonical numeric, nonzero-port, same-family remote endpoint.
DNS, scoped addresses, wildcard remote addresses, duplicates and capacity overflow refuse without
publishing a partial peer. Defaults allow64 peers,64 queued packets per peer,1024 aggregate packets,
1MiB aggregate payload bytes,1200 bytes per datagram and64 receives per Pump. Hard maxima are256,
4096,16384,16MiB,65507 and4096 respectively; every option must be positive. Queue/endpoint bookkeeping
and one input receive are outside the payload-byte counter, and are bounded by packet/peer limits.
The router copies admitted packet bytes and canonical endpoints into fresh owning storage, avoiding
retention of an input provider's oversized spare vector/string capacity.

Every returned `IDatagramSocket` is already bound to the parent's one local port and pins one peer.
Bind refuses. SendTo accepts only that canonical peer and configured MTU, forwards one immediate
physical send and returns actual backpressure; it adds no outgoing retry queue. Existing UDP/DTLS
layers retain retry/handshake policy. LocalEndpoint/IsReady reflect active parent/peer state; Poll
transfers a complete owning datagram in peer FIFO order and leaves its output unchanged on refusal.
A child Advance does no shared IO. The host calls `router.Pump(now)` explicitly, then advances its
peer transports/connections. One Pump clamps caller time, advances the physical provider once and
consumes at most its configured datagram budget, including invalid/unknown/oversized/full drops.
Unknown sources never allocate peers. Admission requires only endpoint identity; the existing DTLS
layer supplies cryptographic authentication when requested. Queue admission drops newest input on
per-peer/global packet or aggregate-byte pressure. Empty datagrams consume packet quota. Counters
saturate at uint64 max; live peer/packet/payload-byte counts remain exact.

Close/destruction of a child or RemovePeer releases only that peer's queue and admission slot.
Old children stay closed after explicit endpoint re-admission; their later Close cannot remove the
replacement. Already queued packets are retired on removal. The router adds no wire epochs, so old
packets still in the OS/network can reach a newly admitted endpoint; existing Connection nonce pairs
and DTLS session/replay policy retain that responsibility. Root Close/destruction invalidates every
child, frees all owned queues and closes the physical socket. Children use weak parent ownership
and cannot keep the OS port alive. Physical closure is observed by IsOpen and the next Pump releases
queues; closure during Pump also retires them. Objects are caller-serialized/non-reentrant; transferred
physical socket state is exclusively owned by the router. Network code outlives parent/children.
Allocation errors propagate without changing already-owned queues/live quota counters; the consumed
current UDP input may be lost. No callbacks, internal workers, new module dependency, wire format,
existing socket vtable or stable C ABI change is added.

The [shared-port validation](../../Tests/Network/datagram-router-validation.md) passed ✅ at
`c98e9d54` in [manual Cloud Action 47384498945](https://github.com/jimlee1972/Nexora/actions/runs/47384498945):252 regular and432 focused executions,
684 total with zero selected skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/datagram-router-native-acceptance-2026-12-04.json)
retains all ten successful jobs and independently verified ZIP/JUnit/log/SDK/source/proof identities. It covers actual three-peer shared-port IPv4/
IPv6 UDP/DTLS plus independent four-process plain/encrypted hosts. Automatic listeners, DTLS cookie
admission, key/PKI/NAT/discovery/migration, physical/performance/production and full V2 gates remain open.


The optional higher-level [owned character authority](../NetworkIntegration/README.md#owned-authoritative-character-runtime)
now admits contiguous same-epoch commands at explicit host ticks, stages actual Runtime motor
simulation, and owns correction publication for the existing prediction buffer. Transport/session
security and NPC1/NPR1 encoding stay unchanged; Network retains its Runtime-independent boundary.
[Authority validation](../../Tests/Runtime/character-authority-validation.md) passed ✅672 required executions
at `e2cc8667` in [manual Action 47525400456](https://github.com/jimlee1972/Nexora/actions/runs/47525400456) (two actual Linux authority profiles); production hosting and other platform/physical gates remain open.


## Bounded reliable application messages

`MessageChannel.h` adds explicitly used ReliableMessageChannel over one borrowed Connection and an
exclusive ReliableOrdered application channel(default3). No Connection/socket ownership, polling,
thread, timeout callback, automatic routing or transport replacement occurs. The host drives the
Connection, advances this channel's monotonic millisecond clock and routes incoming Packet values.
Consume borrows a const Packet; Backpressure requires keeping it and retrying before later packets
on that channel after taking ready output. OtherChannel traffic stays with the host dispatcher.

The independent NXR1 envelope is28 little-endian bytes: four magic/version bytes, uint64 application
epoch, uint64 message ID, uint32 total and uint32 offset. At most934 content bytes per fragment fit
alongside the existing34-byte Connection header within the996-byte native packet payload. Exact
full nonfinal fragments, aligned offsets, consistent totals and contiguous prefixes are required.
An empty message has one header-only packet. Existing Connection wire2 and diagnostics framing are
unchanged. These checks are framing/resource admission; UDP is unauthenticated and this adds no
checksum/signature or delivery/congestion protocol beyond the borrowed reliable transport.

Options lower positive hard limits:64KiB/message,8 messages/128KiB TX bodies and8 slots/128KiB RX
ready plus one fully reserved assembly. The byte budget must fit one maximum-sized message. Empty
messages still charge slots. PumpSends admits at most32 fragments(default;1..64) and retains the
whole TX charge until its final Connection admission; that does not acknowledge remote processing.
Queue copies content before changing IDs. RX reserves the entire declared body before allocating;
completion allocates the ready slot before changing a retained prefix and moves complete owning
content only. Refusals preserve owned queues/content; standard allocation exceptions may propagate
before publication. Native/host queues, copies/capacity/allocator overhead are additional; there is
no hard RSS, realtime or throughput guarantee. All calls/destruction are externally serialized.

Consume ignores identical existing prefixes and completed/expired old IDs, rejects conflicting
bytes/gaps/future IDs and mismatched totals, and never renews a deadline on duplicates. Only explicit
Advance changes time; Consume needs an initialized clock and live Connection. The fixed first-prefix
timeout(default5s;1..60000ms) discards one partial body/charge and advances its expected ID, so later
messages can resume. Backward clocks refuse. Elapsed subtraction never adds an overflowing deadline;
a UINT64_MAX clock needs a fresh coordinated epoch/owner to continue. Expiry is an explicit lossy
application policy even though the underlying packet channel is reliable.

Reset requires a strictly newer nonzero application epoch and clears TX/RX/partial content, IDs,
clock and expiry count, without driving/resetting Connection. Hosts coordinate this on reconnect
or owner replacement and must not reuse prior namespaces. Mismatched packet epochs refuse before
allocation. IDs never wrap; exhausted IDs need a fresh epoch, and exhausted epoch requires a new
session/namespace. TakeReady returns owning epoch/ID/content surviving source mutation, reset or
owner destruction; destruction closes no Connection. No new SDK/module/Runtime dependency/stable
C ABI change; Network now has13 sources and public C++ consumers rebuild.

[Large-message validation](../../Tests/Network/message-channel-validation.md) passed ✅718 required
executions at `9b333c98` in [manual Action 47542259366](https://github.com/jimlee1972/Nexora/actions/runs/47542259366) (464 regular+254 focused), zero selected
skips/failures/errors. All four Linux client/headless profiles passed actual Connection/golden71
framing/capacity/clock/reconnect/ownership, native UDP/DTLS loss/backpressure/large replication/epoch2
and two-process duplex cases. Ten artifact identities and229 canonical hashes(25 message inputs),
plus five control hashes, independently verified in the
[source-bound receipt](../../Tests/Hardening/message-channel-native-acceptance-2026-12-05.json), including configured OpenSSL imported
manifest/file identities and copied header bytes/hash. Retained native GPU/offline Metal
regressions have separate scope. Hosted production, key/PKI/NAT/congestion/fairness, console/mobile/
physical devices and complete V2 networking remain open.


## Bounded replication delta envelopes

EncodeDelta compares canonical foreign fields from both input vectors. Any foreign addition, removal,
wire-type or byte change uses its existing full-snapshot NDLT representation with baseline0. Equal
foreign data, including different order/container placement, keeps the original schema bitset and
known-only delta bytes. Standalone snapshot/backward-compatibility rules remain unchanged.

The explicit EncodeDeltaPacket/DecodeDeltaPacket functions add optional NDP1 framing:38 canonical
little-endian bytes containing magic/version, uint32 schema ID, uint16 schema version, uint64 schema
hash, uint64 snapshot ID, uint64 baseline ID and uint32 inner NDLT byte count, followed by unchanged
NDLT bytes. It requires an exact local schema; this profile does not negotiate schema evolution.
Snapshot IDs are nonzero; full packets require baseline0 and the same embedded snapshot ID; sparse
packets require a nonzero distinct baseline ID. Metadata does not authenticate data; authenticated
transport remains a host choice.

Lower positive maxima cap the complete envelope at65536 bytes and schema/full-TLV fields at256.
Structural preflight checks exact extents, schema/identity agreement, flags, strictly increasing
nonzero full-field IDs, wire types, required full fields and deletion policy, and zero unused bitset
padding before copying any decoded payload. Rejection preserves the caller's owning DeltaPacket;
allocation exceptions propagate before publication. Success owns bytes, including with aliased input.
Existing standalone encoders remain general and allocate independently; applying a sparse packet can
copy larger baseline content, so this is a wire/preflight bound rather than an application/RSS bound.
All functions are synchronous and caller-serialized and retain no borrowed spans or background work.

The host explicitly routes these bytes through ReliableMessageChannel, scopes baselines to its
coordinated application epoch, applies DecodeDelta and handles BaselineMissing with explicit full
recovery. This codec supplies no remote ACK, interest/dormancy/world ownership or automatic routing.
Connection wire2, NXR1, socket/diagnostic contracts, module edges and stable C ABI stay unchanged.
[Delta validation](../../Tests/Network/delta-packet-validation.md) passed ✅746 required executions at
`3e8df5bc` in [manual Action 47545953427](https://github.com/jimlee1972/Nexora/actions/runs/47545953427) (492 regular+254 focused), zero selected skips/failures/errors.
All four Linux client/headless link profiles passed independent bytes/process/boundaries and actual
UDP/DTLS/duplex foreign updates, sparse/full, expired-baseline refusal/recovery and epoch cases.
Ten artifact identities and234 canonical source hashes(27 delta inputs), plus five controls and
configured OpenSSL imported-manifest/file/header identities, independently verified in the
[source-bound receipt](../../Tests/Hardening/delta-packet-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes are separate;
production/platform/physical and full V2 networking gates remain open.


## Remote-confirmed snapshot streams

SnapshotStream.h adds explicit SnapshotReplicationStream over one borrowed, exclusively used
ReliableMessageChannel and a copied exact ReplicationSchema. It never polls, drives a Connection,
advances time, opens a socket or retries automatically. The host routes complete ReliableMessage
values, pumps the borrowed channel, drains owning TakeReady snapshots and serializes all calls and
destruction. The channel outlives the owner. On reconnect or stream-owner replacement, the host first
coordinates a fresh channel application epoch; reusing a prior namespace can admit delayed old
controls against reused snapshot IDs. Schema names are bounded to64 bytes and fields to256.
The channel's read-only MaximumMessageBytes query validates the chosen stream wire limit.

Submit requires nonzero strictly increasing snapshot IDs in the current application epoch, bounds
input traversal before codec copies, and stages canonical owned content and NDP1 bytes before
channel admission. Only a remotely confirmed retained TX snapshot selects a sparse baseline. Full
entry, foreign changes, missing-baseline requests and explicit abandonment select existing full
NDP1. Success admits a message locally and retains its canonical snapshot; this does not confirm
remote decoding or application consumption. A failed admission does not advance IDs or charges.

NRA1 and NRR1 controls are12 little-endian bytes: four magic/version bytes and uint64 nonzero
snapshot ID. The shared ReliableMessage epoch and exclusive stream channel supply their namespace;
NDP1 binds exact schema identity. NRA1 selects only an actually pending TX record and retires its
older prefix. Duplicate/older/abandoned controls are ignored; zero or future IDs refuse. NRR1 must
name an actually pending record and forces the next explicitly submitted newer full snapshot.
These controls are protocol state, not authentication: hosts choose authenticated transport when
required. No signature, checksum, schema negotiation or peer trust policy is introduced.

Receive decodes against an owned bounded RX baseline. It stages independent baseline and ready
copies before admitting NRA1, then publishes using reserved nonthrowing moves. ACK means decoded
and retained baseline; the application may still not have consumed or applied its ready snapshot.
A missing baseline instead admits NRR1 without publishing any state. Backpressure retains all old
state; the host retains/retries that complete message before later stream messages after draining
ready output or pumping channel TX. Allocation exceptions propagate before publication/admission.

TX retains at most8 canonical snapshots including its one acknowledged baseline; RX retains at
most8 baselines. Each ledger shares a separate128KiB canonical serialized-byte cap (28-byte PRSN
header,7 bytes/TLV and payload). One additional ready snapshot is owned independently. Old RX
baselines evict on count/byte pressure. Complete NDP1 remains<=65536 bytes; canonical snapshot
content is bounded by that wire limit minus43 bytes. Lower options allow78..65536 wire bytes,
1..256 fields,2..8 total TX slots,1..8 RX slots and retained bytes between twice the wire limit
and131072. At least two TX slots/maximum bodies allow a confirmed baseline plus pending update.
Baseline+changed-field decode staging can transiently copy at most two bounded snapshot payloads
and up to512 intermediate fields before final256-field/serialized-byte validation. Channel queues,
input/wire/staging copies, schema names, vector capacity and allocators are additional; no hard RSS
or realtime guarantee is claimed.

AbandonPending explicitly retires only unacknowledged TX records, preserves its acknowledged
baseline and last submitted ID, and forces the next newer full snapshot. Already queued messages
belong to the borrowed channel and can still arrive; their delayed ACKs cannot revive retired
records. The host uses abandonment or a fresh coordinated epoch when stalled; no hidden retry
clock or liveness guarantee exists. Reset requires the channel first reset to the same strictly
newer epoch and clears TX/RX/ready/IDs. An epoch mismatch refuses submission/consumption and taking
old ready output. IDs and epochs never wrap. Taken output outlives source mutation/reset/teardown.

[Stream validation](../../Tests/Network/snapshot-stream-validation.md) passed ✅774 required executions
at `ffd95447` in [manual Action 47549747184](https://github.com/jimlee1972/Nexora/actions/runs/47549747184) (520 regular+254 focused), zero selected skips/failures/errors.
All four Linux link profiles passed actual ACK/delta/foreign/eviction/full request/recovery/abandon/
late controls, exact capacity/exception/ownership/epochs, independent process bytes and real UDP/
DTLS/duplex two-process cases. Eight configured graphs prove14 Network sources/stripping/no reverse
edges; ten artifact identities and242 canonical hashes(36 stream inputs), plus five controls and
configured OpenSSL imported-manifest/file/header identities, independently verified in the
[source-bound receipt](../../Tests/Hardening/snapshot-stream-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes are separate.
Network has14 sources and still depends only on Core. Existing wire2/NXR1/NDP1/
standalone codecs/Dormancy/interest/socket contracts and stable C ABI are unchanged. Entity/world/
interest/dormancy integration, game-state commit ACK, production/platform/physical/full networking
remain open.


## Optional native datagram data pacing

DatagramTransportOptions.data_bytes_per_second and burst_data_bytes both default to0, retaining
the prior unpaced path. Enabled values require1..16777216 bytes/s and1024..1048576 burst bytes;
partial/invalid settings reject the factory and consume its socket as before. Options are copied
for the owner's lifetime. Public C++ consumers rebuild for the extended options layout; the
stable C ABI, NXD/wire2/NXR1/NDP1 framing, queue bounds and module/SDK/source counts stay unchanged.

The token bucket charges each successfully accepted NXD Data write, including its28-byte transport
envelope and every retransmission. Connection handshake/application/replication-control packets
inside Data also charge this budget. Socket refusal and waiting for credit consume no tokens or
send attempts and do not change retry timestamps. The first eligible outgoing Data packet waits
for sufficient credit, so smaller later packets cannot indefinitely consume its refill. Existing
per-advance packet work and queue admission bounds still apply independently. Send admits to the
bounded queue; it does not wait for tokens or acknowledge actual socket emission.

The caller still drives Advance with a monotonically clamped millisecond clock. The bucket starts
full when the backend first becomes ready and uses integer1/1000-byte credits, preserving fractional
refills even below1 byte/ms. Refill compares bounded remaining capacity against elapsed time before
multiplying, saturating safely even at UINT64_MAX; repeated/backward times mint no credit. Idle
time never accumulates more than the burst. A terminal exhausted clock needs a fresh transport/
clock namespace. No worker, sleep, new queue, callback or wall-clock query is added. All methods
and destruction remain externally serialized.

Transport ACK/Ping/Pong/Close stay unpaced and retain existing bounded receive/work/heartbeat
behavior, allowing maintenance while Data is waiting. DTLS handshake traffic, encrypted record
overhead and IP/UDP headers are additional. This is static Data shaping rather than a total-egress
limit, adaptive congestion control, fairness across peers or a delivery deadline. Hosts provision
rates/bursts and pump intervals compatible with Connection/reassembly/retry/peer timeouts; options
do not silently retune those policies. Changing rates requires a new transport/session owner.

[Pacing validation](../../Tests/Network/datagram-pacing-validation.md) passed ✅802 required executions
at `0c80e7b7` in [manual Action 47553533669](https://github.com/jimlee1972/Nexora/actions/runs/47553533669) (548 regular+254 focused), zero selected skips/failures/errors.
All four Linux client/headless link profiles passed independent actual socket/golden/schedule/
fractional/retry/blocked/control/clock/MAX/bounds/work references, Python big-integer process oracle
and paced real UDP/DTLS/two-process snapshot recovery/epochs. Above-DTLS plaintext Data witnesses
checked every accepted contiguous interval at128KiB/s and2048-byte burst; configured14-source
stripping/no-reverse graphs retained. Ten artifact identities and248 canonical hashes(42 pacing
inputs), plus five controls and configured OpenSSL imported-manifest/file/header identities,
independently verified in the [source-bound receipt](../../Tests/Hardening/datagram-pacing-native-acceptance-2026-12-05.json).
Focused Windows/macOS scopes are separate. Physical/platform/production/adaptive-congestion and full
V2 networking gates remain open.

## Optional adaptive reliable datagram control

CreateAdaptiveDatagramTransport (DatagramCongestion.h) explicitly opts one socket/peer owner into
ACK-driven reliable packet control. It returns IAdaptiveDatagramTransport with an owning value
CongestionState query. The original factory, DatagramTransportOptions layout, INetTransport vtable,
wire formats, C ABI, module dependencies, SDK and14-source Network list stay unchanged. The new
factory consumes its socket even on refusal. Options are copied; all operations and destruction
are externally serialized, with the caller still driving Advance. No callback, worker, clock query,
new queue or borrowed observer is added.

Controls require initial window1..maximum, maximum2..64, slow-start threshold2..maximum, minimum
RTO1..maximum RTO<=60000ms; the initial transport retry interval must lie in that range. A successful
reliable first socket acceptance starts flight ownership and the oldest timer. Only matching ACKs
for actually sent records release flight and grow the window. Duplicate/zero/future/unsent/wrong-peer
or malformed ACKs do not advance control. Unreliable Data and low-level ACK/Ping/Pong/Close do not
consume reliable flight slots. Queue/receive/per-advance work bounds still apply separately.

Only first-attempt ACKs sample RTT (Karn exclusion after any retry). Samples clamp to1..maximum RTO
before multiplication. SRTT and RTTVAR use eighth-millisecond integers: first SRTT=sample and
RTTVAR=sample/2; then variance=(3*variance+abs(old SRTT-sample))/4 before
SRTT=(7*old SRTT+sample)/8, each floored in eighth units. RTO is the ceiling of
SRTT+max(1ms,4*RTTVAR), clamped to configured bounds. The1ms clock-granularity term persists even
when variance rounds to zero. Saturating historical counters never wrap.

One timer follows the oldest outstanding reliable record. Its scheduled interval is captured when
started; a selective ACK can update the current RTT estimate without changing that active interval
or its start. ACK of the oldest starts a new interval for the remaining oldest flight. Only the
oldest may retry after expiry. An accepted retry doubles max(current estimate,scheduled interval),
capped at maximum RTO, sets the threshold to max(2,flight size/2), resets the window to1 and starts
one new timer. A repeated Advance at the same time cannot duplicate a timeout. ACKs through the
highest ID sent at that timeout drain old flight without increasing the window. Fresh ACKs grow
one packet below threshold, then one packet per full window of ACK credit, up to maximum. Existing
flight can exceed the reduced window while draining; it is never forcibly forgotten.

Optional Data pacing continues to charge accepted first sends and retries. Window/token waiting
and socket refusal commit no send attempts, timeout events, timers or flight. The original static
pacing ordering still applies. Send means bounded admission, not network emission or delivery.
Hosts coordinate the window, queues, pacing, retry-attempt budget, reassembly and session timeouts;
the new factory does not silently change those policies. CongestionState separates current RTO,
scheduled interval, oldest ID, queued versus in-flight count, peaks, samples, ACKs and retries.
Close releases queued/flight state and retains historical values. At an exhausted terminal clock,
continued progress needs a fresh transport/clock namespace.

[Adaptive validation](../../Tests/Network/datagram-congestion-validation.md) passed ✅830 required
executions at `e46e32bd` in [manual Action 47558222342](https://github.com/jimlee1972/Nexora/actions/runs/47558222342) (576 regular+254 focused),
zero selected skips/failures/errors. All four Linux link profiles passed independent exact state/
wire/rational/big-integer process references and real paced UDP/DTLS/two-peer snapshot recovery,
loss/Karn/RTT/window/epoch and Data interval witnesses. Eight14-source configured graphs, ten ZIP
identities and254 canonical hashes(48 adaptive inputs), plus five controls and selected OpenSSL
identities, were independently checked in the [source-bound receipt](../../Tests/Hardening/datagram-congestion-native-acceptance-2026-12-05.json).
Focused Windows/macOS scopes are separate. This bounded reliable control does not provide TCP/QUIC interoperability,
fast retransmit, ECN, unreliable traffic fairness, total-egress limits, cross-peer fairness or a
realtime delivery guarantee. DTLS record/IP/UDP overhead and handshake traffic remain additional.
Other-platform/physical/production/full networking gates remain open.

## Owned spatial and subscription interest snapshots

CreateInterestSnapshot (InterestSnapshot.h) returns an owning immutable IInterestProvider over a
copied host candidate/viewer snapshot. No input span, nested subscription vector, world pointer,
callback, job or mutable spatial index survives construction. Limits are4096 active entities,
64 viewers and64 explicit subscriptions per viewer, checked before retained copying. Invalid IDs,
duplicate active indices (even different generations), duplicate/zero viewer IDs, out-of-range
positions/radii or over-capacity inputs refuse the factory; allocation exceptions propagate before
publication. Active entities carry authoritative NetworkEntityID values supplied by the host; this
provider never allocates, spawns, retires or authenticates those identities.

Positions are three host-agreed integer coordinates in[-1e9,+1e9] and radius is0..2e9 in those same
units. The exact closed-sphere squared-distance comparison includes its boundary and uses a bounded
unsigned64 sum, avoiding floating point, square roots and overflow even when the three-axis sum
exceeds signed64. Radius0 selects coincident positions. Zone/team constraints are optional exact
uint32 matches, applied first. Within those constraints, distance OR exact generational subscription
OR explicitly enabled connection ownership admits a candidate. Ownership and subscriptions cannot
cross enabled zone/team gates. Absent/stale subscriptions never fabricate a candidate or revive an
old generation; duplicate subscriptions canonicalize. Hosts derive zones/teams/ownership and
subscriptions from trusted gameplay rules; these filters do not perform authentication or permissions.

Setup sorts entities and viewers and canonicalizes copied subscriptions. Query is independent per
caller cursor, inspecting at most min(requested work,64) candidates, with at most64 emitted IDs in
canonical index/generation order. A cursor denotes inspected candidate position, including rejected
candidates. A positive-budget known-viewer scan advances across empty result pages. Zero work or an
invalid cursor is incomplete and cannot publish an empty scan. A valid end cursor completes;
unknown connections complete with an empty set rather than global replication. No per-query cache
or connection state is retained in this provider. Calls/destruction remain externally serialized.

Keep the same snapshot owner through each complete InterestManager scan and replace it only at that
scan's boundary. Retain old owners for other scans still in progress. The existing manager stages
partial results and publishes spawn/despawn together on completion. Its legacy InterestChanges.work
counts emitted entries, not inspected candidates; this provider's cursor delta independently supplies
the inspected count. Neither the old interface/layout nor that legacy behavior changes. The host
still admits complete transitions to Dormancy, invalidates departure baselines, binds local entities,
chooses actual state payloads and coordinates epochs. No automatic mutable-world or reflected-field
routing is added. Setup is bounded O(N log N); full queries scan candidates linearly, not a spatial
tree or a realtime/no-allocation guarantee. Input, sorting, output and old/new owner storage add to RSS.

[Interest snapshot validation](../../Tests/Network/interest-snapshot-validation.md) passed ✅846 required
executions at `0e392f3a` in [manual Action 47560582090](https://github.com/jimlee1972/Nexora/actions/runs/47560582090) (592 regular+254 focused),
zero selected skips/failures/errors. All four Linux link profiles passed exact factory/geometry/
gates/ownership/subscription/copy/boundary/cursor/MAX references, independent bigint process pages
and actual manager/Dormancy/generation/Connection/message/snapshot scoped aggregate/ACK/epoch tests.
Eight14-source configured graphs, ten ZIP identities and262 canonical hashes(56 interest inputs),
plus five controls and selected OpenSSL identities, were independently checked in the
[source-bound receipt](../../Tests/Hardening/interest-snapshot-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes are separate. Network still has14 sources and depends only on Core; no SDK/module/
Runtime/wire/C ABI dependency change. Portal/custom predicates, live world updates, accelerated
indices, production/platform/physical and full replication integration remain open.

## Complete generational entity views

EntityView.h adds explicit bounded complete-view values over host-supplied entities and schema
fields. BuildEntityViewFrame borrows a stable world span of at most4096 unique active indices and
one stable provider only during this synchronous call. It starts a fresh inspected-candidate cursor
and requests64 candidates per query, with cursor0..4096, positive incomplete progress and at most
4097 calls. Returned IDs must exist with the exact generation in the supplied world, must not repeat
an active index and must fit the complete64-entity/64KiB view; refusal never silently truncates or
falls back to the world. Only selected fields are copied. Invalid invisible field payloads are not
inspected/copied, but all world identities must be valid and unique. Query allocation/work inside
an arbitrary custom provider remains that provider's responsibility. Complete selection is synchronous,
not an incremental frame/job budget. Sources must describe the same host snapshot throughout the call.

NEV1 is a new optional complete-view envelope, independent of unchanged NXD/wire2/NXR1/NDP1/PRSN.
Its40-byte little-endian header binds magic, exact schema ID/version/hash, nonzero negotiated epoch,
nonzero frame ID, entity count and payload length. Each canonical ascending unique index carries
uint32 index/generation and a uint32-length PRSN body. Every nested PRSN ID must equal the enclosing
frame ID. Known/opaque fields use the existing canonical TLV encoding; unknown values are retained.
The entire frame is at most65536 bytes and64 active entities, with at most256 fields per record.
Lower limits allow40..65536 bytes,1..64 active entities and1..256 fields. Field/payload/count/identity/
order/schema/length/required-field preflight completes before decoding payload allocations. Refusal
or allocation exception preserves old owning output even when source bytes alias its payload.

An explicit EntityViewReceiver copies the schema (at most256 fields with64-byte names) and binds
one nonzero host-negotiated epoch. Apply accepts only that epoch and a strictly newer nonzero frame
ID. Payloads cannot choose a new session namespace. It stages complete decode, generation history
and owning spawn/update/departure lists before publishing once. No callbacks, worker, clock query,
transport polling or mutable ECS operations run implicitly. Current() is borrowed until successful
Apply/ResetEpoch/destruction; returned changes are owning. Identical live fields generate no update.
Replacing a live generation emits old departure plus new spawn. Empty views are complete and emit
membership departures. Absence means interest departure, not authoritative world destruction.

Generation high-water history retains up to4096 actually seen indices per epoch, independent of
current visibility. A lower seen generation refuses the entire frame without consuming its ID;
equal-generation re-entry is allowed after leaving interest. History exhaustion refuses instead of
evicting freshness fences; hosts explicitly negotiate/reset a newer epoch to recover. Configured
history may be1..4096 and must fit the configured active-entity maximum. ResetEpoch requires a
strictly newer nonzero value and clears view/history. Terminal uint64 epoch/frame values are accepted
once and never wrap. Epoch and schema assertions are host identities, not authentication or permissions.

Hosts wrap NEV1 in their chosen reliable message/Connection transport, supply fixed-step scheduling,
route complete messages, negotiate epochs and explicitly apply accepted changes to local bindings/
world state. A network ACK or decoded view is not application commit. The64KiB limit fits the existing
ReliableMessageChannel; another envelope needs its own additional budget. This path sends complete
selected field states, not per-entity sparse deltas, reflected field policies, interpolation or automatic
Dormancy/world ownership. Canonical state, input/output, staging, sorted pointer arrays, schema,
history and change vectors are additional memory; no hard RSS/no-allocation/realtime guarantee.
All calls/destruction remain externally serialized. No module/SDK/Runtime/C ABI dependency changes;
Network stays Core-only with14 sources.

[Entity-view validation](../../Tests/Network/entity-view-validation.md) passed ✅874 required executions
at `cb277054` in [manual Action 47564181510](https://github.com/jimlee1972/Nexora/actions/runs/47564181510) (620 regular+254 focused), zero selected skips/failures/errors.
All four Linux link profiles passed actual selected-field codec/receiver/generation/high-water/
re-entry/epoch/alias/boundary/provider/transaction/allocation rollback references, independent exact
wire/process oracle and real UDP/DTLS/two-process complete-view transitions/loss/retry/backpressure.
Eight14-source graphs, ten ZIP identities and268 canonical hashes(62 view inputs), plus five controls
and configured OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes are separate. Production/platform/physical/full replication integration remains open.

The optional [replicated transform World](../NetworkIntegration/README.md#owned-replicated-transform-world)
now supplies a typed TRS schema and atomic actual Runtime entity/local-ID lifecycle above NEV1.
It owns a dedicated client Play World; neither Network nor Runtime acquires a reverse dependency.
[Validation](../../Tests/Runtime/replicated-world-validation.md) passed ✅888 required executions at
`37739bec` in [manual Action 47567597476](https://github.com/jimlee1972/Nexora/actions/runs/47567597476) (634 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles exercised actual World lifecycle/poses/local IDs/rollback and real
UDP/DTLS/two-process publication; all four regular profiles proved bridge stripping/no reverse edges.
Headless/focused Windows/macOS scopes are separate; source/recipe/JUnit/SDK/ten ZIP/278 canonical
hashes(76 owner inputs)+five controls independently verified in the
[source-bound receipt](../../Tests/Hardening/replicated-world-native-acceptance-2026-12-05.json).
Generic reflected components, separate GameWorld application and renderer-free hosting remain open.

The optional [replicated pose presentation timeline](../NetworkIntegration/README.md#replicated-pose-presentation-interpolation)
adds copied bounded actual World captures and latest-lifetime lerp/SLERP sampling above the client
transform owner. [Validation](../../Tests/Runtime/replicated-interpolation-validation.md) passed ✅902 required executions at `95a452bb` in
[manual Action 47571040079](https://github.com/jimlee1972/Nexora/actions/runs/47571040079) (648 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World capture, analytic lerp/shortest-arc SLERP,
latest generation/local lifetime, re-entry/mirror snap, clamp/no extrapolation, epoch/time/MAX and
owning/allocation rollback cases; independent Python math process and real UDP/DTLS/two-process
World/capture/midpoint references retained authority/generation/typed retry/opaque/loss/backpressure/
old epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and284 canonical hashes(82 interpolation
inputs), plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-interpolation-native-acceptance-2026-12-05.json). Headless and focused Windows/macOS scopes remain separate.
Network acquires no Runtime or presentation dependency. Source authority
is not rewound and extrapolation/historical rollback/render-device acceptance remain separate.

The optional [authoritative transform capture](../NetworkIntegration/README.md#authoritative-transform-view-capture)
resolves real Runtime scene poses through ServerEntityMap and explicit local candidates before the
existing complete Interest/NEV1 selection. It does not mutate or allocate network identities, infer
interest coordinates, own scheduling or add a Runtime dependency to Network.
[Validation](../../Tests/Runtime/replicated-capture-validation.md) passed ✅916 required executions at `5549a8b7` in
[manual Action 47573948211](https://github.com/jimlee1972/Nexora/actions/runs/47573948211) (662 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World/server map/hierarchy/scoped capture, canonical/
owning/generation/re-entry/empty and remote World/presentation references, source/mapping/scene/
candidate/selected/typed/byte/provider/MAX bounds and complete allocation rollback. Independent
Python affine/rotation/mirror IEEE754 process references and real UDP/DTLS/two-process source World
capture to remote World/midpoint retained typed/opaque/generation/stale/retry/loss/backpressure/
epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and290 canonical hashes(88 capture inputs),
plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-capture-native-acceptance-2026-12-05.json). Headless/focused Windows/macOS scopes remain separate.

## Complete entity views over acknowledged snapshot deltas

EntityViewSnapshot.h adds an explicit stateless EVS1 conversion between complete generational
EntityViewFrame values and the existing SnapshotReplicationStream/NDP1 path. EntityViewSnapshotSchema
is fixed schema0x31535645/version1: optional Bytes fields1..64 are canonical ascending-network-index
slots, and required Bytes65 is28-byte metadata (EVS1 magic, exact inner schema ID/version/hash,
nonzero epoch and uint16 entity count). Outer Snapshot.id is the nonzero view frame ID. Each record
contains uint32 index/generation followed by canonical inner-schema PRSN with ID0. Decode restores
the outer frame ID into all nested PRSN bodies before the existing complete NEV1 decoder runs.

Unchanged complete entity records keep identical bytes across frames. The existing acknowledged
stream can send only changed record slots/removals; unchanged30KiB records need not be resent.
Membership insertion/removal may repack canonical slots and resend later records. This is stateless
per-record sparseness, not persistent slot assignment or per-field deltas inside one record. Inner
unknown fields remain byte-exact opaque data, including type changes/empty payloads; outer unknown
fields are refused. Existing NEV1/PRSN/NDLT/NDP1/NXR1/NXD/wire2 formats remain unchanged.

Encode validates/canonicalizes a complete bounded view and requires both NEV1 and the full NDP1
wrapper to fit EntityViewLimits.maximum_bytes (up to65536); it never truncates membership. A raw
NEV1 near its byte limit may not fit this extra wrapper. maximum_entities stays1..64 and each inner
record uses maximum_fields1..256. The outer stream separately needs a field budget>=65, even for
fewer live slots. Metadata/count/slot/type/order/schema/epoch/inner-ID0/required-field/byte preflight
runs before Decode allocates payload copies. Missing/duplicate/surplus/sparse slots, stale-shaped
record IDs, malformed nested bodies or mismatched inner schema refuse. Generation freshness itself
still belongs to EntityViewReceiver. Both conversions stage all allocation before owning output
publication; refusal/exception preserves previous output and const input. Standard exceptions propagate.

Hosts negotiate the exact inner schema/epoch, serialize conversion/source/output access, and retain
explicit stream/channel/Connection routing, polling, clock, retry and application publication. The
converter owns no baseline, history, transport, World, task or callback. It does not select epochs,
assign identities or ACK packets. Stream ACK still means retained decoded outer Snapshot, not valid
inner application content or World commit; the explicit generational receiver may reject a stale
entity after the stream has decoded/retained/ACKed its snapshot. Hosts handle that refusal and may
request recovery/disconnect using their existing policy. No rejected application state is published.

The renderer-free Network/Core dependency closure and14 implementation sources remain. Retained
snapshots, complete views, wire copies, schema, staging and outputs are additional bounded logical
storage, not a hard RSS/realtime/no-allocation claim. No reflection field-policy generation, reliable
gameplay-event owner, dormancy scheduler, multi-client fan-out or automatic Runtime integration is
introduced. [Entity view snapshot validation](../../Tests/Network/entity-view-snapshot-validation.md) passed ✅944 required executions at `9a56f2a2` in
[manual Action 47577209419](https://github.com/jimlee1972/Nexora/actions/runs/47577209419) (690 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed canonical EVS1/inner ID0/frame restore/owning/opaque/schema
references, actual ACKed channel/stream/complete generational receiver and unchanged30KiB record
exclusion,64 entities/65 outer fields/separate inner quotas, exact/one-byte-short full NDP1/NDLT/PRSN
byte budgets, structural allocation-free preflight/MAX and complete encode/decode allocation rollback.
Independent Python FNV/PRSN/EVS1 golden bytes and real UDP/DTLS/two-process remote-ACK/sparse/baseline
expiry/full-request/recovery/abandon/late ACK/epoch/backpressure/loss/MTU references retained actual
replacement/empty/re-entry/opaque views and stale-generation application rejection after stream
baseline decode/ACK. Eight configured14-source/stripping/no-reverse graphs passed in every regular
profile. Ten ZIP identities and296 canonical hashes(94 adapter inputs), plus five controls and
selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-snapshot-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate.
Production/platform/physical/full replication remain open.

## Owned entity-view stream application lifecycle

EntityViewReplicationStream (EntityViewStream.h) owns a copied bounded inner schema, the existing
EVS1 SnapshotReplicationStream, one EntityViewReceiver, a raw application retry slot and one owning
event. It borrows an exclusively used ReliableMessageChannel that outlives it. Calls/destruction,
channel use and source/output mutation are externally serialized; no worker, transport/clock/poll,
callback, identity allocator, mutable World or server loop is introduced. Network remains14 sources
and depends only on Core; existing wire/EVS1 formats and stable C ABI are unchanged.

Construction bounds inner fields1..256 and names<=64 bytes before copying. View entities1..64 and
history1..4096 retain the existing minimum-history rule. Effective view/full-wire bytes are
min(view maximum_bytes, snapshot maximum_wire_bytes),106..65536, and must fit the borrowed channel;
106 is the exact empty EVS1 full NDP1/NDLT/PRSN size. The outer schema needs65..256 fields, separate
from the inner field budget. Existing2..8 TX,1..8 RX and effective2*wire..131072 retained-byte bounds
remain enforced by the snapshot owner. Invalid configuration throws invalid_argument; standard
allocation exceptions propagate before ownership publication. No schema/option fallback is inferred.

Submit checks current borrowed-channel epoch, explicit view epoch and strictly newer nonzero frame
before EVS1/stream admission. Only Accepted advances LastSubmitted. Typed/schema/quota/freshness
refusal, Backpressure or allocation exception consumes no owner/channel admission or frame fence.
AbandonPending delegates TX recovery only and preserves received application/raw/event work; late
ACK cannot revive retired TX. Exposed byte/count/baseline/full diagnostics are scalar observations.

Consume performs only decoder-baseline message admission and ACK/full-request handling. A returned
SnapshotReady does not apply Current. The host explicitly calls PumpViews: it moves backend ready
ownership into its raw retry slot, stages complete EVS1 decode/NEV1 and an owning event, then admits
the generational receiver. Following receiver publication, only statically proven nonthrowing moves
publish the event and clear raw retry storage. Allocation exceptions retain the same raw observation
and preserve Current/history/event/channel/decoder baselines; retry PumpViews rather than Consume.
No message is consumed or ACKed twice by this application retry.

One untaken event makes PumpViews return Backpressure. The backend may independently retain one
ready snapshot; a further data message returns existing Consume Backpressure and must be retained/
retried exactly before later data. Control ACKs can progress while application events are held.
Raw retry and published event slots are mutually exclusive, so at most one additional application
observation plus the backend ready slot is retained. Baseline stores and host-held outputs/messages
are separately bounded/owned; these logical quotas do not imply a process RSS or realtime guarantee.

TakeEvent returns owning negotiated epoch/snapshot ID, conversion-vs-admission stage, detailed error,
complete attempted view when decoded and owning spawn/update/departure changes. Conversion rejection
has no decoded view; admission rejection preserves accepted Current/history. Events outlive later
publication/reset/destruction. Borrowed Current expires only on accepted application publication,
successful reset or destruction. A decoded-baseline ACK, accepted Current and actual Runtime World
commit remain distinct. The host can hold an owning event while retrying its own World application;
this stream never mutates ECS resources or rolls back decoder ACK for application refusal.

Host resets the channel first, then calls Reset with that same strictly newer epoch. Reset clears
TX/RX/ready/raw/event/application/history/submitted IDs and requires explicit renegotiation policy.
Wrong reset preserves every owner-controlled state. A channel epoch mismatch fences Submit/Consume/
PumpViews until reset; retained old events keep their original identities. Reset is an explicit drop
of old work, not automatic recovery or process-restart authentication.

[Owned entity view stream validation](../../Tests/Network/entity-view-stream-validation.md) passed ✅972 required executions at `1cbce9e3` in
[manual Action 47580442924](https://github.com/jimlee1972/Nexora/actions/runs/47580442924) (718 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed actual owned channel/ACK/application pump and owning epoch/
view/change/error events, event/backend/same-message backpressure, generation/empty/re-entry/opaque/
reset/lifetime references, codec/admission rejection, effective106/schema/field/count/identity/MAX
bounds and complete Submit/Pump allocation sweeps retaining raw work for retry without re-ACK.
Independent Python event/history/application-state process references and actual UDP/DTLS/two-process
owner Submit/Consume/PumpViews/events retained unchanged30KiB sparse exclusion, ACKed baseline expiry/
full request/recovery/abandon/late ACK/app-generation rejection/epoch/stale fragments/backpressure/
loss/MTU assertions. Eight configured14-source/stripping/no-reverse graphs passed per regular profile.
Ten ZIP identities and302 canonical hashes(100 owner inputs), plus five controls and selected
OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-stream-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate. Physical/platform/production/full replication, generic reflected
policies, multi-client scheduling and renderer-free Runtime hosting remain open.

## Explicit per-peer entity field policies

`BuildPeerEntityView` in `EntityViewPolicy.h` synchronously borrows a complete source view, explicit
policy table, complete ownership table and optional actually ACKed `PeerEntityView` baseline. The
caller serializes all access and authenticates the nonzero viewer and ownership. Every schema field
requires exactly one policy row (maximum256); missing/duplicate/foreign rules fail closed. OwnerOnly
fields must be optional and are emitted only to the exact owner. Known field IDs in either source
vector are canonicalized before filtering; unclassified foreign fields reject, including hidden ones.

InitialOnly freezes value **or absence** for the same generation and confirmed visible membership.
OwnerOnly+InitialOnly freezes only when this viewer was already owner in the baseline. Newly granted
access seeds current private values/absence; loss removes them. Confirmed departure/re-entry and
new generations start new initial lifetimes. Source, baseline and filtered complete output each obey
64-entity/256-field/64KiB limits; frozen+current fields must fit together without truncation.

`PeerEntityView` owns viewer, policy/schema fingerprint, canonical ownership and filtered frame.
Only `.view` is sent through NEV1/EVS1. The fingerprint identifies a cache, never authenticates it.
ACK0 requires a null baseline; otherwise viewer/fingerprint/epoch/exact acknowledged frame must match
and precede the current frame. Host keeps a bounded cache of produced candidates after accepted
Submit, chooses the actual stream `AcknowledgedBaseline`, and refuses a missing cache rather than
substituting the latest unconfirmed candidate. Decoder ACK, view admission and actual World commit
remain separate. Policy/schema changes need explicitly scoped fresh baselines/epochs.

All inputs remain borrowed through return. Owning output publishes only after complete validation;
refusal/allocation exceptions preserve prior output and inputs, including aliased output/baseline/
ownership. Identical inputs retry. There is no retained state, callback, clock, worker, transport IO,
stream ownership, automatic World mutation, wire/C ABI or dependency change.
[Field policy validation](../../Tests/Network/entity-view-policy-validation.md) passed ✅1000 required executions at `cd538520` in
[manual Action 47584434458](https://github.com/jimlee1972/Nexora/actions/runs/47584434458) (746 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed explicit known-field/ownership/privacy/initial-value/absence/
grant/loss/re-entry/generation/canonical policies, exact actual-ACK/unconfirmed-cache refusal,
complete256-row/64-entity/source/baseline/combined quotas/MAX and full alias/allocation rollback.
Independent Python policy/state/fingerprint reference and real UDP/DTLS/two OS peers selected actual
ACKed bounded candidates and compared complete per-viewer views, retaining unchanged30KiB sparse
exclusion/baseline expiry/full request/recovery/abandon/lateACK/app rejection/epochs/stale fragments/
backpressure/loss/MTU. Eight configured14-source/stripping/no-reverse graphs passed per profile.
Ten ZIP identities and308 canonical hashes(106 policy inputs), plus five controls and selected
OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-policy-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate. Reflection/codegen, reliable event policy, multi-client scheduling,
physical/production/full replication and renderer-free World hosting remain open.

## Explicit integer quantized replication fields

`EncodeQuantizedField` / `DecodeQuantizedField` in `QuantizedReplication.h` execute optional integer
quantization metadata for a known Signed/Unsigned schema field. The host opts in explicitly; generic
PRSN/NDLT/NDP1/NEV1/EVS1 codecs keep their existing opaque payload and relay behavior. Numeric bounds
are int64, bits1..63; Unsigned additionally requires nonnegative minimum. Unsupported/missing field
metadata refuses. Out-of-range input refuses without implicit clamp.

Code is nearest `(value-minimum)*(2^bits-1)/(maximum-minimum)`; ties choose the greater value.
Reconstruction is `minimum+nearest(code*(maximum-minimum)/(2^bits-1))`. A constant interval accepts
only code0 and reconstructs its endpoint. The payload uses exactly ceil(bits/8) little-endian bytes
(maximum8), including zero unused high bits. Wrong ID/type/length/padding/noncanonical constant
refuses. Portable bounded integer arithmetic supports the full INT64_MIN..INT64_MAX interval without
floating point or compiler-specific128-bit arithmetic. This is deliberately lossy when code levels
cannot represent every integer; the host chooses bounds/precision and owns schema/session identity.

Inputs are synchronously borrowed, outputs caller-serialized. Encode stages at most8 allocated
payload bytes before a proven nonthrowing owning field move; refusal/allocation exceptions preserve
old output and identical inputs retry. Decode allocates nothing and only publishes its scalar on
success. No retained cache, callback, worker, clock, transport IO, reflection traversal or World writes.
Host may quantize before per-peer field policy and owned ACKed view submission, then explicitly decode
accepted view fields. No automatic World field application or changed wire/ABI/dependency contract.
[Quantized field validation](../../Tests/Network/quantized-fields-validation.md) passed ✅1028 required executions at `49b516c1` in
[manual Action 47586846212](https://github.com/jimlee1972/Nexora/actions/runs/47586846212) (774 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual integer golden/signed/endpoints/ties/full-int64/all63 widths/
8193-input monotonic/constant/schema/wire/range/padding/strong-output/encoder-allocation and noalloc-
decode references. A separate native process matched8192 independent Python bigint input/code-byte/
reconstruction/error rows. Actual quantized fields composed per-viewer policies/ACKed owned streams,
UDP/DTLS/two OS peers and independent full-view code/reconstruction tables, preserving unchanged30KiB
sparse exclusion/baseline expiry/full recovery/abandon/lateACK/app rejection/epoch/stale fragments/
backpressure/loss/MTU. Eight14-source/stripping/no-reverse graphs passed per profile. Ten ZIP identities
and314 canonical hashes(112 codec inputs), five controls and selected OpenSSL identities independently
checked in the [source-bound receipt](../../Tests/Hardening/quantized-fields-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Float/vector codecs, reflection/codegen, physical/production/full replication
and multi-client scheduling remain open.

Adopting this codec for an existing raw payload field requires an explicit schema ID/version
migration and agreement at both endpoints. Metadata hashes alone cannot distinguish a raw payload
from a quantized code with the same length; this helper cannot negotiate that selection.

## Owned per-peer policy view stream

`PeerEntityViewReplicationStream` in `PeerEntityViewStream.h` owns copied bounded schema and explicit
field policies, an immutable nonzero viewer, `EntityViewReplicationStream` and a reserved candidate
metadata cache. Host authenticates/binds viewer and ownership, exclusively lends one RMC for the
owner lifetime and serializes calls/destruction/source access. It still drives IO/clocks/pumping;
there is no callback, worker, implicit World commit, wire/C ABI or dependency change.

Submit accepts a complete source view and ownership table, internally selecting only the actual
stream ACK and its retained `PeerEntityView`. No unconfirmed baseline or mutable backend is exposed.
It stages complete field-policy filtering and logical charge before backend Submit; only Accepted
publishes metadata through a reserved, proven nonthrowing move. Slot/byte backpressure, invalid
source/policy/epoch/ID and allocation exceptions preserve cache/backend/channel/source fences.
Actual ACK retires older candidate metadata without allocation, preserving later unacknowledged work.

Cache entry count matches the backend TX cap2..8, including its confirmed baseline. The separate
logical policy budget is at most262144 bytes (default262144), at least two effective maximum charges:
`2*(effective_view_maximum_bytes+16+16*maximum_entities)`. Each retained charge is canonical NEV1 bytes
plus16 viewer/fingerprint identity bytes and16 per ownership row. Schema/policy copies, backend
TX/RX/event/raw storage, caller-held outputs and allocator/RSS overhead remain separately bounded.
ACK pruning releases exact charges. No implicit eviction of unacknowledged candidates occurs.

`AcknowledgedView` borrows only the actual confirmed candidate, null before ACK; its epoch remains
observable across channel mismatch until successful Reset. The borrow expires on accepted Submit,
ACK, AbandonPending, Reset or destruction. Viewer/schema/policy remain fixed; host performs explicit
schema/policy/session migration by coordinated epoch/channel ownership changes. Fingerprints identify
metadata and never authenticate a peer. Only the filtered view is wire data; cache metadata is host-only.

Consume keeps existing exact-message retry/decoder-ACK semantics. PumpViews and owning events remain
separate from ACK and actual World publication, including event/ready backpressure and raw allocation
retry. AbandonPending retires only unacknowledged metadata/TX and forces full wire recovery, preserving
confirmed policy lifetime/source fence/RX/application/events. Already queued messages remain channel-
owned and late retired ACKs cannot revive metadata. Channel-first same newer Reset explicitly clears
both caches/application/history/work/fences; wrong resets preserve all owner-controlled publication.
[Peer policy stream validation](../../Tests/Network/peer-view-stream-validation.md) passed ✅1056 required executions at `df458c07` in
[manual Action 47590233754](https://github.com/jimlee1972/Nexora/actions/runs/47590233754) (802 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual owned policy cache/ACK/unconfirmed batches/slot and byte quotas/
exact charges/ACK release/Abandon/lateACK/reset/application backpressure/owning events/schema-policy
copies/constructor/default-deny/epoch/MAX references and full Submit allocation sweeps preserving
metadata/backend/channel admission/fences before reserved nonthrowing cache publication. A separate
native process matched independent Python cache/charge/initial-value transitions. Real UDP/DTLS/two
OS peers replaced fixture-managed metadata caches with this owner and retained actual quantized
per-viewer code/reconstruction/ACK/baseline expiry/full recovery/abandon/lateACK/app rejection/epochs/
stale fragments/backpressure/loss/MTU/unchanged30KiB sparse exclusion and bounded cache invariants.
Eight14-source/stripping/no-reverse graphs per profile; ten ZIPs and320 canonical hashes(118 owner
inputs), five controls and OpenSSL identities independently checked in the
[source-bound receipt](../../Tests/Hardening/peer-view-stream-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Multi-client scheduling, reflected codecs, reliable events, renderer-free
World hosting and physical/production/full replication remain open.

## Bounded fair entity view fanout

`EntityViewFanout` owns one bounded cycle of already-scoped source frames and ownership rows, while
borrowing1..64 distinct nonmovable per-peer policy streams/viewers. Host owns source/Interest selection,
authentication, peer lifetime and caller-driven IO/clocks/pumping. Options cap offers1..64, logical
source bytes56..4260864(default262144) and attempts1..65535(default64). No worker, callback, global
tick/byte scheduler, automatic World mutation, wire/C ABI or module dependency change is introduced.

Begin requires an idle scheduler with no held event and a nonzero strictly increasing cycle ID.
It preflights per-source64 entities/256 fields/64KiB, unique active indices/field IDs, valid shapes and
complete matching ownership before copying payloads. Unique peer pointers/viewers prevent duplicate
admission. Logical source charge is NEV1 bytes+16 identity tags+16 per ownership row; aggregate must
fit without truncation. All source/ownership copies stage before nonthrowing cycle publication.
Refusal/allocation exceptions preserve prior scheduler and peer admission. Source spans need not
outlive Begin; raw sources remain frozen during later retries. Schema/policy semantics stay explicit
per-peer Submit results at Pump rather than silently applying a different codec/interest policy.

Pump attempts at most one pending target, rotating after backpressure and skipping completed ones.
One held owning scalar event backpressures with no work; host drains it before another attempt.
Events carry cycle/viewer/source epoch-frame/actual peer epoch/attempt/result/retry, outliving both
scheduler and target. Backpressure below the attempt cap stays pending; acceptance, refusal or final
exhaustion releases that source charge. Exhaustion is a terminal observable backpressure result,
not silent indefinite retention. Retry describes publication time; cancellation preserves held events.

All throwing peer Submit work precedes scheduler cursor/attempt/accounting/event changes. Following
peer admission, only proven nonthrowing publication/destruction/scalars remain. Exceptions retry the
same pending target/source without consuming an attempt; earlier accepted peers stay committed.
This is deliberately per-target atomicity, not a cross-peer transaction. Host may Consume/Reset peers
between Pump calls; stale source epochs are terminal visible refusals. Competing direct Submit can
similarly produce stale-frame refusal. Peers outlive their active offers, until terminal result,
Cancel or scheduler destruction; completed targets are never accessed again.

Cancel drops pending data/references and retains the last cycle fence plus any held owning event.
Already admitted peer/channel data is unaffected. New cycles wait for the held event to be taken;
cycle IDs never wrap. Source budgets exclude peer/backend/caller storage and allocator/RSS overhead.
[Fanout validation](../../Tests/Network/entity-view-fanout-validation.md) passed ✅1084 required executions at `80e73579` in
[manual Action 47594857465](https://github.com/jimlee1972/Nexora/actions/runs/47594857465) (830 regular+254 focused), zero selected skips/failures/errors.
Four Linux profiles passed actual two-peer round-robin/backpressure/frozen-source/ACK release/owning
 event/cancel/initial-policy references,64-target/source-byte/shape/semantic/epoch/MAX/options bounds,
full Begin/Pump allocation sweeps including partial-admission/backend-channel rollback, and separate
native process observations versus an independent Python scheduling/charge/finite-attempt/frozen-
frame/cancel/epoch/MAX ledger. Real UDP/DTLS server with two borrowed channels/two clients and three
OS peers proved peer1 completes while peer0 decode/ACK is paused, then peer0 retries the exact frozen
source after actual ACK release. Independent complete private/initial/quantized code/reconstruction,
unchanged30KiB sparse exclusion, real queue pressure/loss/MTU and fresh per-link stdin PSKs passed.
Eight14-source/stripping/no-reverse graphs per profile; ten ZIPs and326 canonical hashes(124 fanout
inputs), five controls and OpenSSL identities independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-fanout-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Large-world Interest capture, global scheduling, single-port router hosting,
codegen/reliable events/World hosting and physical/production/full replication remain open.

## Shared-port fair entity view fanout

The explicit host composition connects [DatagramRouter](../Network/README.md#shared-port-datagram-routing)
to two independent UDP/DTLS transports, Connections, reliable channels and per-viewer policy streams,
then drives `EntityViewFanout`. The router owns the one physical bound server socket; host admits
both numeric client endpoints, pumps the router before advancing peer clocks and supplies independent
PSKs for DTLS. Distinct per-peer ACKs, queues, policies and source lifetimes remain authoritative.
No implicit listener, automatic admission, authentication change, shared ACK, World mutation or new
wire/C ABI/module dependency is introduced. Existing caller-serialized lifetime rules apply.

Four extra cases retain the original unshared host cases. They pause one receiver's decode/ACK,
prove the other completes first on the same server port, then retry the frozen source against the
released actual ACK. Complete independent private/initial/quantized and30KiB sparse references,
per-link loss/queue pressure/MTU and three OS peers with fresh per-link stdin PSKs remain required.
After full fanout, closing the first child must leave exactly one live route and the physical port;
the second completes a new actual request/reply. Parent close invalidates that remaining child and
retires all packet/payload counters. Host owns endpoint/session/IO/clock and source publication.
[Shared-port fanout validation](../../Tests/Network/routed-fanout-validation.md) passed ✅1100 required executions at `1ea966e2` in
[manual Action 47597817720](https://github.com/jimlee1972/Nexora/actions/runs/47597817720) (846 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual shared-port UDP/DTLS, two distinct clients/three OS processes,
paused-peer fairness and frozen actual-ACK retry with complete private/initial/quantized/30KiB sparse
references, real per-link queue pressure/loss/MTU and fresh per-link stdin PSKs. Closing child0 retained
one live route; child1 completed a new actual request/reply before parent closure retired all queues.
Ten ZIPs/JUnit/SDK/all prior proofs and328 canonical source hashes(126 domain inputs), five controls
independently verified in the [source-bound receipt](../../Tests/Hardening/routed-fanout-native-acceptance-2026-12-06.json). Eight14-source/Core-only/stripping/
no-reverse graphs and original unshared cases remain required. Focused Windows/macOS scopes separate. Automatic listener/cookie/key/PKI/NAT/discovery/migration, large-world
capture/global scheduling/codegen/reliable events/World hosting/physical/production/full replication
remain open. This validates explicit composition of existing production owners, not a new host API.

The receive fixture drains older completed owning messages before applying newly ready messages
when a release control overtakes not-yet-queued fragments. A deterministic actual loopback/RMC
regression stages full source0, holds it, releases, then supplies source1 before a separate drain;
both complete independent references and source order must pass. No sleep-based ordering assumption
or weakened value oracle is used. This check precedes every native and process server sequence.

## Reliable entity events with explicit application commit

`ReliableEntityEventStream` owns a bounded checked schema, reserved pending TX metadata and one RX
event/commit identity over an exclusive borrowed ReliableMessageChannel. Host serializes access,
authenticates/scopes generational targets and owns IO/clocks/application effects. A channel cannot
also belong to a snapshot/policy stream: hosts use separate explicitly routed RMC application
channels. No callbacks, workers, automatic retries/timeouts, persistence or World mutation occur.

Submit requires matching bound epoch, nonzero strictly increasing event IDs(gaps allowed), valid
NetworkEntityID and payload.id equal to event ID. Source field/count/byte/required/known-type/foreign-
type/duplicate validation precedes bounded canonical PRSN serialization and channel admission.
Owning NRE1 bytes stage before admission; reserved scalar metadata publication afterward cannot
throw. Queue refusal/allocation exceptions preserve stream fence/pending charge/backend/input.
TX obligations retain logical full event-wire charges until exact remote application commit ACKs,
even after RMC transfers fragments. ACK of a newer event never evicts an older pending event.

NRE1 is32 canonical little-endian header bytes:magic4/epoch8/eventID8/target index4/generation4/
PRSN byte length4, then exact PRSN schema ID/version/hash and matching snapshot ID. New IDs accept
only within configured60..65536 total wire bytes/1..256 fields; defaults65536/256. Schema names<=64
and fields fit limits before copying. TX options allow1..8 pending events(default8), total logical
outstanding wire..524288 bytes(default131072); wire must also fit the borrowed RMC. Invalid options/
schema throw. TLV counts/lengths preflight before decode allocations. Foreign well-formed fields
remain owning opaque values; source serialization sorts canonical IDs. No implicit quantized codec.

Consume publishes one owning typed event without ACK. TakeEvent moves it to the host, retains the
pending epoch/ID/charge and performs no allocation. New event data backpressures until Commit;
structurally valid stale IDs discard before payload decoding, never redeliver or re-ACK. Host keeps
unaccepted complete input and retries it before taking later event data. Host may still explicitly
route separate control traffic. Exact-current-schema refusal/allocation failure preserves RX state.

Commit(epoch,id) is valid only for the taken pending event. Host applies effects once, then retries
Commit if ACK queueing refuses/throws; it must not reapply effects. Only successful ACK admission
publishes LastCommitted and frees RX obligation. NRC1 is exactly20 bytes:magic4/epoch8/eventID8.
Only an exact admitted pending source ACK retires its charge; future/duplicate/unadmitted ACKs do no
work. LastAcknowledged is the maximum observed ACK, not cumulative eviction. No ACK before Take.
Explicit epoch prevents an old taken event from committing the same ID in a new session.

Strictly newer channel-first Reset clears both-direction obligations/events/ID fences and RMC clock.
Taken owning values survive reset/destruction. Never silently abandon an individual event. Host
coordinates reconnection/schema/session migration, retains sources if its recovery policy needs
resubmission and decides target generation/application validity. ReliableOrdered/RMC retain their
bounded delivery/expiry/failure contracts; outstanding uncommitted events remain observable until
explicit reset. This is not durable or cross-crash exactly-once execution. Charges exclude RMC/
transport/caller storage and allocator/RSS overhead, including payload already transferred to caller.
Existing state wires/C ABI/module dependencies/Network14-source graph remain unchanged.

[Reliable entity event validation](../../Tests/Network/reliable-entity-events-validation.md) passed ✅1128 required executions at `5a2b1ab8` in
[manual Action 47600491905](https://github.com/jimlee1972/Nexora/actions/runs/47600491905) (874 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed application commit versus Take/reassembly/transport ACK, individual
pending-ID eviction/byte and slot caps/required-opaque/type/strict schema-version-hash/target/length/
epoch/MAX/owning lifetime and full constructor/Submit/Consume/Commit allocation rollback, noalloc
Take. Native process matched768 independent Python FNV/NRE1/PRSN/NRC1 byte and commit rows plus
malformed identity/schema refusal/state corpus. Actual UDP/DTLS duplex50KiB/empty events and two
OS peers passed explicit host commit/reset-ready barriers, exact ACK/owning opaque references/old
complete event and old commit epoch refusal/epoch2/loss/queue pressure/MTU/fresh stdin PSK.
Ten ZIPs/JUnit/SDK/all retained-new proofs,334 canonical source hashes(132 event inputs), five controls
independently verified in the [source-bound receipt](../../Tests/Hardening/reliable-entity-events-native-acceptance-2026-12-06.json). Eight14-source/Core-only/stripping/
no-reverse graphs remain required. Focused Windows/macOS scopes separate. Reflection/codegen/ReliableEvent authorization policy, World hosting,
production/durable delivery and physical/full replication acceptance remain open.

## Generated typed replication codecs

[ReplicationCodegen](../../Tools/Production/README.md#generated-typed-replication-codecs) connects
canonical Clang metadata and explicit stable field-ID bindings to compiled C++20 state/event
adapters. Generated Schema/Policies/FieldIDs/Kind/ContractHash are immutable; Value owns source ID,
typed fields, per-ID optional presence and opaque foreign fields. Presence ordinals follow sorted
FieldIDs, not declaration order. Absent optional members decode to zero/empty and remain absent on
re-encode, preserving ACK-baseline InitialOnly absence. Unknown IDs never impersonate known members.
Host binds actual schemas/peers/targets and owns migration/authorization/World effects/IO/clocks.

Encode/EncodeWire and Decode/DecodeWire stage bounded outputs before nonthrowing move publication.
Errors/allocation exceptions preserve prior output; wire spans and outputs may alias typed byte
storage. Limits cap256 total known+foreign fields/64KiB canonical PRSN, with explicit per-byte-field
caps and integer quantization range checks. Raw signed/unsigned64 use canonical LE8; quantized
integers use the existing exact codec, with malformed length/padding refused. Owning unknown fields
survive canonical wire round trips. DecodeWire requires exact schema ID/version/hash; Decode of an
already bound Snapshot validates its fields under the chosen schema (Snapshot has no schema header).
No input spans or runtime Clang metadata are retained. Generated direct-member/switch paths use the
existing immutable numeric schema table, no slow runtime reflection member traversal.

Generated state policy tables compose with actual per-peer owned ACK streams, including OwnerOnly
and InitialOnly value/absence. Event adapters encode typed payloads for the existing explicit
application-commit event owner; event scope/authorization and effects remain host decisions. No
implicit packet routing, World writes, dependency/C ABI or existing wire change. Network remains14
sources/Core-only; generated headers live only in the build tree. These are bounded public aggregate
integer/byte adapters, not all reflection attributes/type families or production migration tooling.
[Generated replication validation](../../Tests/Network/generated-replication-validation.md) passed ✅1156 required executions at `65a7bf0d` in
[manual Action 47605135823](https://github.com/jimlee1972/Nexora/actions/runs/47605135823) (902 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles ran real Clang metadata/generation and compiled both consumers, validating
independent schema/policy/IDs/typed integer-byte-quantized/opaque/optional-absence/actual privacy and
ACK-initial absence, aliases and full four-entry-point allocation rollback. Native process matched
768 independent Python FNV/PRSN/typed/presence rows and real renamed-source/reordered-spec byte
reproduction, bounded invalid manifest/JSON/type/retired-ID/token/path and atomic-publication faults.
Generated actual UDP/DTLS reliable events/two OS peers passed independent full payload and typed
reconstruction/commit-reset barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIPs/JUnit/SDK/all
retained-new proofs and344 canonical hashes(142 generator inputs), five controls independently
verified in the [source-bound receipt](../../Tests/Hardening/generated-replication-native-acceptance-2026-12-06.json). Captured actual Clang driver/version/size/hash,
reflection and compiled-header bytes agree with source/JUnit/artifact witnesses; this is not full
toolchain pinning. Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Focused Windows/
macOS scopes separate; reference fixtures are native Linux only. Broader type/PredictionState/RPC/codegen migration/World hosting/physical/
production/full replication remain open.

ContractHash covers the versioned generator/binding semantics and is host metadata, not a PRSN wire
field, authentication or implicit negotiation. Adopting/changing typed codec, byte/presence/policy
semantics against existing raw fields requires explicit schema ID/version migration and host
agreement; the ordinary schema hash alone cannot establish that agreement.

## Finite floating replication codecs

The generated codec supports explicit `float32`, `float64`, `float32x3` bindings for public
aggregate `float`, `double`, `std::array<float,3>` members. IEEE754 binary32/binary64 support is
checked at compilation. Fixed existing Bytes fields carry4/8/12 canonical little-endian bytes;
no new WireType or packet format. Finite representations preserve exact bits, including signed
zero, subnormals and finite endpoints. Integer-bit exponent checks reject NaN/infinity on encode
and before constructing incoming values. All three vector components validate before publication;
raw finite fields perform no rounding or clamp. The integer-only quantization key and
maximum_bytes on these fixed numeric types still refuse; explicit floating_quantization
opt-in is described below. Existing integer
bindings and semantics remain unchanged. Unsupported vector sizes/element types still refuse.

The existing256-field/64KiB bounds, owning unknown values, per-ID optional absence, actual ACK
OwnerOnly/InitialOnly policies and all four staged output/alias/allocation contracts apply.
Absent optional members decode to positive zero and stay absent; latent nonfinite source values
in absent fields are ignored. Immutable code/schema/policy tables own no runtime source spans or
reflection metadata. Caller serializes access and owns binding agreement/schema migration, peer/
target authorization, event effect/commit ordering, clocks/IO and World publication. ContractHash
identifies typed binding semantics as host metadata, not authentication or wire negotiation;
Bytes schema hash alone cannot distinguish opaque and floating codecs. Adopting a typed codec
requires explicit schema ID/version migration and host contract agreement. Runtime FP environment
control, other type families/PredictionState/RPC, production/full replication
and physical acceptance remain open.

[Floating replication validation](../../Tests/Network/floating-replication-validation.md) passed ✅1184 required executions at `1856810b` in
[manual Action 47608458579](https://github.com/jimlee1972/Nexora/actions/runs/47608458579):930 regular+254 focused, zero selected skips/failures/errors.
All four Linux profiles ran real Clang generation/compiled consumers, independent schema/policy/hash/
finite scalar-vector bits, signed zero/subnormal/endpoints, optional absence/opaque/actual ACK privacy
and initial absence, aliases and all four allocation sweeps. NaN/Infinity/bad vector components and
fixed4/8/12 lengths refuse with old output preserved. Native process matched768 independent Python
integer-bit FNV/PRSN/presence/opaque rows, renamed-source/reordered-spec byte reproduction and unsafe/
float quantization/type/atomic-publication refusal. Actual UDP/DTLS reliable events/two OS peers passed
complete independent bytes and generated bit-exact typed decode, duplex50,000-byte/empty, commit-reset
barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIP/JUnit/SDK/all retained-new proofs and351
canonical hashes(149 domain inputs), five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/floating-replication-native-acceptance-2026-12-06.json). Actual Clang driver/header/reflection identities agree with
source/JUnit/artifact witnesses; not full compiler/shared-library pinning. Eight14-source/Core-only/
stripping/no-reverse graphs unchanged. Native Linux scope, focused Windows/macOS scopes separate. Actual Clang/reflection/generated header provenance and native tests run
only in native Linux manual Actions; no new dependencies, C ABI, Network sources or reverse edges.

## Exact finite floating quantization

`FloatingQuantization.h` adds explicit stateless `EncodeFloatingQuantizedField` /
`DecodeFloatingQuantizedField` overloads for float/double/array<float,3> and known Bytes schema
fields. Integer endpoints stay within[-2^24,2^24] for binary32/vector or[-2^53,2^53] for binary64;
code bits1..24/1..53 respectively. Finite source values outside the ordered interval refuse,
without clamp. Integer-bit ordering and bounded1280-bit stack arithmetic compute the exact rational
normalized code, nearest with ties toward greater values; subnormal source values participate
exactly. Reconstruction rounds the exact endpoint/code rational to IEEE nearest-even. Quantized
zero is canonical positive zero; constant intervals use only code0. No floating arithmetic,
rounding-mode dependence or compiler-specific128-bit operations occur.

Payloads contain exactly ceil(bits/8) little-endian bytes per component with zero unused high bits,
XYZ order for vector3 (max7 scalar/9 vector bytes). Wrong schema/options/field/wire/length/padding/
constant codes refuse. Inputs are synchronously borrowed, outputs caller-serialized; encoder stages
one owning payload allocation before nonthrowing move, and errors/allocation exceptions preserve
old output. Decoder allocates nothing and publishes only a complete scalar/vector. No cache,
callback, worker, clocks, transport IO or World effects. Generic codecs and integer/raw finite
codecs retain their formats/semantics; Network remains14 sources/Core-only, no new dependency/C ABI.

Options are explicit host metadata, absent from ordinary Bytes schema hashes and packet negotiation.
Host must establish identical options/type/order, migrate schema ID/version when adopting/changing
semantics, authorize peer/target, and own event effects/commit/IO/World publication. A matching Bytes
schema hash alone cannot identify floating quantization agreement. Explicit generated bindings
can opt in through floating_quantization as described below; integer quantization remains distinct. Automatic
codegen/policy discovery, arbitrary real endpoints/other vector types, physics and production/
physical/full replication gates remain open.

[Floating quantization validation](../../Tests/Network/floating-quantization-validation.md) passed ✅1212 required executions at `b44a27b8` in
[manual Action 47611456744](https://github.com/jimlee1972/Nexora/actions/runs/47611456744):958 regular+254 focused, zero selected skips/failures/errors.
All4Linux profiles passed independent scalar/vector exact codes and Fraction-authored IEEE-bit
reconstruction, all24/53 widths/full endpoints/ties/8193 monotonic inputs/constants/subnormals/
positive quantized zero, bounds/schema/options/malformed/vector-atomic/one encoder allocation/
noalloc decoder strong output. Separate process matched768 independent Python Fraction/IEEE-bit/
FNV/PRSN rows across full exact integer bounds/all widths/random ranges/constants. Actual UDP/DTLS
reliable events/two OS peers passed complete independent encoded references and actual bit-exact typed
reconstruction, duplex50,000-byte/empty/application commit-reset barriers/old epoch/loss-pressure-MTU/
fresh stdin PSK. Ten ZIP/JUnit/SDK/all retained-new proofs and357 canonical source hashes(155 domain
inputs), five controls independently checked in the [source-bound receipt](../../Tests/Hardening/floating-quantization-native-acceptance-2026-12-06.json). Eight14-source/
Core-only/stripping/no-reverse graphs unchanged. Native Linux new fixture scope; focused Windows/
macOS evidence separate. No local configure/compiler/native execution.

## Generated floating quantization bindings

The canonical reflection generator accepts an explicit `floating_quantization` field object with
exact integer `minimum`, `maximum`, `bits` for float32/float64/float32x3 members. Bounds and precision
match the accepted standalone floating codec: exact binary32/vector integer endpoints within
[-2^24,2^24],1..24 code bits; binary64 within[-2^53,2^53],1..53 bits. Ordered constants are valid.
Non-floating fields, null/extra/wrong scalar keys, reversed/out-of-range endpoints and unsupported
widths refuse before atomic output. The existing integer `quantization` key remains integer-only;
no implicit raw-to-quantized opt-in or maximum_bytes on fixed numeric fields. Unopted fields omit
the new normalized key, preserving prior contract/header bytes and wire behavior.

Generated direct members invoke the shared exact integer floating encoder/decoder, charge actual
per-component code bytes, and retain sorted stable IDs, complete policies, owning opaque fields,
per-ID optional absence/default positive zero and all four staged output/alias/allocation contracts.
Three noexcept allocation-free `ValidateFloatingQuantizedField` overloads share the encoder's exact
schema/options/source checks and integer code preparation. Generated Encode preflights every present
quantized scalar/vector before allocating any field payload; optional latent bad values are ignored.
Validation retains no inputs or state. Encode then recomputes codes into owning staged payloads;
no saved preparation ticket or cache. Decode publishes only the whole staged typed value. Quantized
reconstruction is intentionally lossy, with normalized ties-greater codes, IEEE nearest-even values
and canonical positive quantized zero. Existing raw finite codecs preserve bits when not opted in.

Floating options participate in normalized ContractHash as host metadata; ordinary Bytes schema
hash/PRSN fields do not include them. Host must explicitly agree identical bindings/type/order/options
and migrate schema IDs/versions when adopting/changing semantics. No automatic negotiation/auth,
policy attribute discovery, World effects, IO/clocks or dependencies/C ABI/wire formats are added.
Network remains14 sources/Core-only. Full attribute/type families/PredictionState/physics/arbitrary
real endpoints/production/physical/full replication gates remain open.

[Generated quantized validation](../../Tests/Network/generated-quantized-validation.md) passed ✅1240 required executions at `ead37793` in
[manual Action 47614411888](https://github.com/jimlee1972/Nexora/actions/runs/47614411888):986 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated headers compiled and passed independent schemas/IDs/policy/contract/
Fraction code and IEEE reconstruction, actual ACK privacy/InitialOnly absence/opaque/optional values,
all3 noalloc source validators/every floating family generated pre-payload range refusal, exact byte
limits/padding/aliases/all four allocation sweeps. Compiled process matched768 independent Python
Fraction/IEEE-bit/FNV/PRSN/presence rows. Real renamed-source/reordered specs/unsafe-bounded manifests/
atomic failure, explicit option-vs-schema contract identity/no implicit opt-in and both prior accepted
integer/raw-finite compiled-header SHA256 values passed after fresh real reflection. Actual generated
UDP/DTLS reliable events/two OS peers passed complete independent code bytes and typed reconstruction,
duplex50,000-byte/empty/commit-reset barriers/old epochs/actual ACK/loss-pressure-MTU/fresh stdin PSK.
Ten ZIP/JUnit/SDK/all retained-new proofs and364 canonical source hashes(162 domain inputs), five
controls independently checked in the [source-bound receipt](../../Tests/Hardening/generated-quantized-native-acceptance-2026-12-06.json). Actual selected Clang driver/
header/reflection hashes matched source/JUnit/artifacts, not full compiler/shared-library pinning.
Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Native Linux new fixture scope;
focused Windows/macOS separate. No local configure/compiler/codegen/native execution.

## Reliable character replication session

`CharacterReplicationSession` is an optional caller-thread, noncopyable/nonmovable owner for one
client predictor or server authority on one exclusively routed borrowed ReliableMessageChannel.
The channel/Connection outlive it. Role and options are immutable; invalid role, pending capacity
outside1..1024, nonfinite/fixed step outside[1e-6,1] or maximum message below96 bytes throws
invalid_argument before construction. No command/world/controller pointers are retained.
Network remains14 Core-only sources; this bridge still has two implementation sources with no
reverse dependency. Existing headless/Dedicated/explicit-OFF stripping remains intact. The portable
CharacterController belongs to client Runtime: this is a CPU physics reference, not newly
renderer-free dedicated authority. No new module, dependency, C ABI or wire format.

Bind requires an epoch strictly newer than both owner and channel, valid complete initial state and
nonzero revision. It stages bounded client history allocation before resetting the channel; all
subsequent owner publication is nonthrowing. Success clears history, queued packets, pending work,
event and channel clock, while retaining Connection. Host negotiates peer epochs/reconnect/reset
barriers and advances the channel clock again. Outer message and inner NPC1/NPR1 epochs must both
match. Epochs are freshness identities, not authentication. Changing the channel independently
causes EpochMismatch until an explicit still-newer Bind; it is outside exclusive routing ownership.

Client Submit stages a complete predictor copy, actual motor step and existing42-byte NPC1 before
RMC.Queue. Only queue admission publishes sequence/history/state and one owning Predicted event.
Server Consume decodes/stores exactly the next contiguous command without simulation; ApplyCommand
stages authority, actual motor and96-byte NPR1 before queue admission, then publishes authority/
tick/ack/revision and AuthorityApplied event. Publish follows the same gate for an initial/idle
heartbeat with unchanged input ack and no simulation; it can coexist with a pending command.
Queue refusal or allocation exception preserves live state, fences, replay history and pending work.
CharacterPredictionBuffer value copies reserve the configured history capacity, with strong copy
assignment and noexcept moves, so staged prediction cannot silently shrink its bounded reservation.

Client Consume stores one fresh correction for a known submitted ack without replay; ApplyCorrection
explicitly replays pending input against the supplied current immutable snapshot/revision, preserving
original streaming holds and applying current readiness. Invalid replay/revision/allocation failure
retains both correction and live state/history for retry. All successful state transitions expose
one owning typed event. Its local state includes replay, while correction.state retains the received
or published authority state. A held event gates Submit/Apply/Publish until allocation-free TakeEvent;
Consume may independently fill one pending-work slot. Backpressure requires retaining/retrying the
same complete message before later ordered messages. Decode/store performs no allocations. Events
are observations, not World/gameplay effect commits or remote application acknowledgements.
Server LastAcknowledged means input included in a locally queued correction; client means a locally
applied correction ack. State/PendingInputs are borrowed until successful mutation/destruction;
all taken events/corrections own complete state across subsequent updates and epoch reset.

Host owns authenticated peer-character routing, rates/budgets, fixed scheduling/ticks/controller
agreement, trustworthy current collision snapshots/revisions/readiness, Connection IO/channel clocks,
external World/effects and visual smoothing. No worker, implicit polling, waits, historical/dynamic
world rollback, Jolt rigid-body snapshot, root-motion/external-force authority or disconnect/reset
policy is added. Non-Linux/platform determinism/physical/production/full M6 remain open.

[Character session validation](../../Tests/Runtime/character-session-validation.md) passed ✅1254 required executions at `3132673e` in
[manual Action 47619427044](https://github.com/jimlee1972/Nexora/actions/runs/47619427044):1000 regular+254 focused, zero selected skips/failures/errors.
Native Linux client Modular/Monolithic passed seven new cases:2048 delayed actual-channel steps
against independent raw floor-wall motor/jump/crouch/streaming/readiness replay; all five allocating
publication paths exhausted failure sweeps with complete state/history/fences/work/event/channel/
borrowed-view retention and exact retry; bounded event/work/history/queue pressure, noalloc consume/
event transfer, reserved predictor copies and malformed/role/epoch/ack/tick/revision/terminal guards.
Independent Python integer-bit oracle matched768 complete NPC1/NPR1 actual-channel rows, signed-zero/
subnormal/full unsigned/six ground/eight flags/full state/heartbeat-with-pending. Actual numeric UDP/
DTLS and two OS peers passed128 inputs in two epochs, raw motor authority/client replay, initial
heartbeat, retained messages/reset-ready barrier/inner-outer stale epochs/owning state/actual loss/
pressure/MTU/fresh private stdin PSK. Headless only graph evidence with false native session flags.
Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new proofs and370 canonical hashes(175 domain
inputs)/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/character-session-native-acceptance-2026-12-06.json). Network14
Core-only/bridge2/no-reverse/eight stripping graphs unchanged. Native Linux fixture scope; focused
Windows/macOS separate. No local configure/compiler/native execution. Host owns authenticated
routing/rates/ticks/config/current snapshots/revisions/readiness/IO/clocks/World effects; renderer-free
dedicated/Jolt/historical rollback/root-external authority/non-Linux/physical/production/full M6 open.

## Generated Boolean and UTF-8 members

Canonical reflection bindings additionally accept exact public `bool`/`std::string` members with
explicit JSON wires `boolean`/`utf8`. Both map to existing Bytes schema fields. Boolean has exactly
one canonical byte0 or1; every other value/length refuses before publishing typed output. UTF-8
requires maximum_bytes0..65536 (a byte bound, not character count); field and whole-wire limits both
apply. Empty text can be present, independently of optional absence. Required presence, OwnerOnly/
InitialOnly state policies, event host authorization, owning unknown fields and four staged output/
alias/allocation contracts remain unchanged. Numeric/floating quantization on either family,
maximum_bytes on Boolean and mismatched/unsupported reflected string families refuse before atomic
header output. No implicit mapping from string to arbitrary raw bytes.

Shared allocation-free `generated_detail::ValidUtf8` validates complete Unicode scalar sequences:
reject lone/truncated continuations, overlong forms, surrogate encodings and values aboveU+10FFFF.
It preserves every valid byte, including embedded NUL, BOM, combining forms and noncharacters; no
normalization, grapheme segmentation, locale or text rendering. Encoding preflights capacity and all
present UTF-8 source fields before any field payload allocation; absent latent bad strings are
ignored. Decoder validates the complete incoming string before allocating/staging its owning string,
then moves without throwing. Primitive failure/allocation preserves the old destination; generated
Decode still stages the whole aggregate before publication. Unknown opaque Bytes remain opaque.

Contracts/digests and generated output for existing integer/raw finite/quantized bindings remain
unchanged. New type/byte-limit semantics participate in ContractHash host metadata, not ordinary
Bytes schema hash or automatic wire negotiation. Host agrees identical bindings/types/options and
migrates schema IDs/versions on adoption/change; generated members do not use runtime reflection.
Network stays14 Core-only sources, with no new module/dependency/C ABI/PRSN format/World effects or
IO. Broader type-attributes/PredictionState/RPC/production/physical/full replication remain open.

[Generated text validation](../../Tests/Network/generated-text-validation.md) passed ✅1282 required executions at `58303f64` in
[manual Action 47622632039](https://github.com/jimlee1972/Nexora/actions/runs/47622632039):1028 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated Boolean/UTF8/zero-capacity headers compiled into both consumers.
Independent schemas/IDs/policy/kind/contract/complete typed bytes, all1,112,064 valid Unicode scalars,
NUL/BOM/noncharacters/combining preservation, present-empty/false versus absence/opaque, actual remote
ACK privacy/InitialOnly absence and aliases passed. All noncanonical Boolean bytes/lengths and UTF-8
lone/truncated/overlong/surrogate/above10FFFF, quotas/exact schema/required/unknown collision/zero-capacity
refusals preserve output. Immediate allocation denial confirms every present string source preflights
before payloads and malformed incoming primitive validation allocates nothing; valid string allocation
and all four generated entrypoint allocation sweeps retain whole source/output and exact retry.
Compiled process matched768 independent Python strictUTF8/FNV/PRSN/full typed/presence/opaque rows.
Fresh real reflection/renamed sources/reordered specs reproduced compiled headers and all three prior
accepted integer/raw-finite/quantized header digests. Text quota changes ContractHash while Bytes
schemas remain equal; bounded invalid spec/JSON/type/options/keys/retired-ID/tokens/path and real atomic
output failure passed. Actual generated UDP/DTLS reliable events/two OS peers passed complete independent
payload and typed Boolean/UTF8 bytes, duplex50,000-byte/empty/commit-reset barriers/old epoch/owning/
actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-
new proofs and377 canonical hashes(182 inputs)/five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/generated-text-native-acceptance-2026-12-06.json). Actual selected Clang driver/header/reflection identities matched
source/JUnit/artifacts, not full toolchain pinning. Network14 Core-only/eight stripping/no-reverse
unchanged. Native Linux fixture scope; focused Windows/macOS separate. No local configure/compiler/
codegen/native execution. Host owns binding/type/options agreement/schema migration/auth/effects/IO;
broader types-attributes/PredictionState/RPC/non-Linux/physical/production/full replication remain open.

## Reliable RPC method dispatch

`RpcDispatchStream` adds caller-thread method routing above existing reliable entity events, over
one exclusively borrowed RMC/Connection that outlives the noncopyable/nonmovable dispatcher. It
copies/sorts immutable1..64 method definitions: unique nonzero uint16 ID, ClientToServer/ServerToClient/
Both direction, explicit requires_ownership, nonzero host-assigned64-bit argument_contract and valid
argument schema. Bound options and every descriptor before copying: per-schema<=configured1..256
fields/names<=64 bytes, total<=1024 fields. Invalid role/options/definitions throw without changing
the borrowed channel. Methods/options are immutable borrowed views until dispatcher destruction.

RegistryHash is canonical FNV over RPC1/version1, argument byte/field limits and sorted method IDs/
direction/ownership/argument-contract/schema ID/version/hash. Local Client/Server role and pending
resource caps are excluded, so complementary peers with different local resource budgets agree.
The host explicitly versions argument_contract for actual typed bindings/options: Bytes schema
hash alone cannot distinguish Boolean/UTF8/quantization semantics. This consistency fingerprint is
not authentication, automatic negotiation or cryptographic collision resistance. An owning RpcCall
contains epoch/ID/registry/method/generational target/parameter Snapshot. Submit rejects a mismatched
registry stamp before encoding, including a captured call from a different contract.

New calls reuse unchanged NRE1/PRSN/NRC1 framing. Fixed RPC1 schema0x31435052/v1 has exactly three
required fields: method1U64, registry2U64, arguments3Bytes containing canonical exact current argument
PRSN. Nested/outer snapshot IDs equal NRE1/call ID; RMC message IDs are independent. Envelope overhead
is97 bytes plus nested PRSN. Options bound wire125..65536<=RMC, arguments28..wire-97(default60000),
argument fields1..256(default256), pending calls1..8(default8), pending bytes wire..524288(default131072).
Required/type/count/duplicate/byte checks and logical pending caps precede parameter serialization;
source/envelope stages before the existing event admission gate. Only accepted queueing publishes
source IDs/full-wire charges. Each source obligation persists until its exact remote application
ACK, even after RMC fragmentation completes; newer ACKs do not silently evict older calls.

Consume performs allocation-free NRE/RPC envelope/registry/method/remote-direction/trusted ownership/
bounded nested TLV/schema/id/required preflight. sender_owns_target defaults false; host supplies its
current authoritative decision after binding the authenticated peer and target. It stages owning
arguments before the existing event Consume last fallible gate, then transfers the outer event and
publishes the complete RpcCall without throwing. Refusal/exception preserves state/fences/charges/
call/channel. Structurally valid stale IDs discard before parameter decoding, without redelivery or
new ACK. New data backpressures while one application commit is pending, even after TakeCall;
unaccepted complete data must be retained/retried in order. ACK traffic can still retire local TX
while an incoming call remains untaken. Rejected unauthorized/malformed outstanding TX is never
silently acknowledged: host explicitly retries, disconnects or coordinates reset per its policy.

TakeCall moves owning parameters without allocation, does not run a callback or ACK, and preserves
the epoch/ID obligation. The generic layer checks schema/shape, not generated typed value semantics;
host must explicitly select/decode the registered typed codec and recheck current target generation/
ownership immediately before effects. Host handles a call once(applied or intentionally rejected),
then Commit(epoch,id). Commit before host Take refuses. ACK queue refusal/exception retains the exact
identity for retry without repeating effects. No handler result/request-reply/cancellation/timeout/
rate scheduler, implicit IO/clocks/workers, native function-pointer deserialization, World writes,
persistence or durable/cross-crash exactly-once behavior. Logical charges exclude RMC/transport/
decoded outputs/temporary copies/allocator/RSS overhead.

Strictly newer channel-first Reset clears both-direction obligations/call/ID fences/channel clock,
retaining immutable registry. Taken calls own parameters and registry identity across reset/destruction.
Reconnect, dispatcher or registry replacement requires a fresh coordinated epoch before reuse;
NRC1 ACKs identify epoch+ID without a registry field. Host owns authenticated routing, rates,
controller/application scheduling, current ownership/generation, binding agreement/schema migration,
IO/clocks/effects and reconnect policy. Network stays14 sources/Core-only/no reverse dependency;
implementation extends existing SnapshotStream.cpp, with no new module/dependency/C ABI/old-wire change.
Full method/function reflection-codegen, request/reply, unreliable/rate/hosting/non-Linux/physical/
production/full RPC and replication gates remain open.

[RPC dispatch validation](../../Tests/Network/rpc-dispatch-validation.md) passed ✅1310 required executions at `4e29cfef` in
[manual Action 47627490586](https://github.com/jimlee1972/Nexora/actions/runs/47627490586):1056 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual Clang-generated Boolean/UTF8 argument codecs into RPC consumers;
shared actual compiler/header/reflection/source witnesses independently verified with the retained
GeneratedText domain. Independent literal registry/schema identities,512 duplex typed-decoded/handled
calls, multiple methods/directions/default ownership denial+same-input retry, explicit Take versus
Commit/exact ACK, noalloc logical source caps/Take/registry-role-ownership-nested preflight, immutable
copied registry/owning stamps across reset and zero emitted optional parameters passed. Constructor/
Submit/Consume/Commit full allocation sweeps preserve source/registry/call/fences/charges/channel and
exact retry;64 methods/1024 fields/names/options/typed-contract mismatch/same-schema fence, malformed
nested identity/schema/type/count/order, exact125-byte minimum, retained logical TX byte charges
post-fragmentation, ACK queue pressure/retry/ACK progress while call untaken and terminal identities
passed. Host explicitly rejected malformed generated Boolean before simulated effects, confirming
schema/shape dispatch does not substitute typed semantic validation. Separate compiled process matched
768 independent Python registry-FNV/schema/nested PRSN/NRE1/NRC1/full parameter+ACK rows, four methods/
two sender roles/full unsigned identities-target generations/large-empty-zero args/opaque and actual
generated typed decode. Actual UDP/DTLS/two OS peers passed independent complete call/registry/method/
target/parameter bytes and generated typed values, real owner denial+trusted retry/duplex50,000-byte-
empty/application commit-reset-ready barriers/old epochs/owning/actual loss-pressure-MTU/private fresh
stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and383 canonical hashes
(188 inputs)/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/rpc-dispatch-native-acceptance-2026-12-06.json). Network14
Core-only/eight source-stripping/no-reverse graphs unchanged. Native Linux fixture scope; focused
Windows/macOS separate. No local configure/compiler/codegen/native execution. Host owns auth/routing/
rates/typed binding agreement/schema migration/current generation-ownership/effects/IO and fresh
coordinated epochs on reconnect/dispatcher-registry replacement. No callbacks/workers/World writes;
full method-function codegen/request-reply/unreliable-timeout/rate-hosting/non-Linux/physical/
production/full RPC-replication remain open.

## Generated typed RPC bindings

The optional exact `rpc_registry` object in ReplicationCodegen bindings has a safe unique name
ending in RpcRegistry, explicit binding_version1..uint32MAX and1..64 methods. Each method has a
unique nonzero uint16 ID/safe nested name, selected event codec name, client_to_server/
server_to_client/both direction and required boolean requires_ownership. Codec/static member/
registry-name collisions, implicit callbacks/timeouts/unknown keys/invalid scalars/duplicate IDs
and names refuse before publication. Sum of argument schema fields across methods is<=1024.
Unopted normalized models/generated headers remain byte-for-byte unchanged.

Each argument_contract is the first8 SHA-256 bytes interpreted little-endian(nonzero required)
of canonical sorted compact ASCII JSON+newline: generator nexora-rpc-binding-v1, binding_version,
relative header and the complete normalized selected codec including types, IDs, required/optional,
policy, retired IDs and byte/integer/floating quantization options. Methods sharing one codec/version
share its typed argument contract; dispatch registry separately fences method ID/direction/ownership.
Version or typed options changes alter the contract even when generic Bytes schema hash is unchanged.
This consistency identity is not authentication/cryptographic collision proof/automatic negotiation.
The host agrees versions and coordinates fresh epochs on reconnect/registry replacement.

Generated registry Methods() returns a borrowed immutable static sorted span until process teardown;
first initialization may allocate/copy schemas and throw, with normal C++ static initialization retry.
The dispatcher still copies/bounds these definitions. Each nested method exposes Id/Direction/
RequiresOwnership/ArgumentContract/Codec and direct Matches/Prepare/Decode functions. After schema
warmup, matching checks are allocation-free and compare the full descriptor/schema ID/version/hash.
Prepare requires nonzero bound epoch/ID/valid target, matching method, then actual typed Codec::Encode;
it stages owning RpcCall stamped with current stream epoch/registry and publishes by no-throw move.
It does not queue, enforce call direction/ownership, execute effects, mutate stream/channel or ACK.
Decode requires current epoch/registry/ID/method/valid target/equal argument Snapshot ID and matching
method before actual typed Codec::Decode; typed semantic errors and exceptions preserve the previous
output. Malformed identities refuse before decoding/allocation. Successful values own their data.

The host explicitly Submits prepared calls, authenticates/routes peers and supplies current ownership
to dispatcher Consume. It Takes a call, selects generated typed Decode, rechecks live target generation
and ownership, applies or intentionally rejects once, then Commits/retries ACK without repeated effects.
No callback/function-pointer serialization/World write/implicit IO/workers/automatic method discovery,
request-reply/timeouts/persistence/durable exactly-once. Existing Network14 Core-only/eight stripping/
no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. Generated output is not committed.

[Generated RPC validation](../../Tests/Network/generated-rpc-validation.md) passed ✅1338 required executions at `b882d014` in
[manual Action 47630951650](https://github.com/jimlee1972/Nexora/actions/runs/47630951650):1084 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux actual Clang generated the registry/typed wrappers and codecs compiled into both
consumers, including methods named RpcCall/std with fully qualified runtime/standard types; actual
driver/version/bytes/hash/header/reflection/fixture/binding witnesses independently
verified, shared compiler/reflection/fixture identities match retained GeneratedText. Four prior
accepted generated headers reproduced byte-for-byte. Independent literal complete typed-contract/
schema/registry references,512 duplex explicitly handled calls/generated Prepare-Decode/real channels/
full nested wire/exact ACK/owner denial-trusted retry/owning noalloc Take/two event codecs/exact empty
UTF8/old owning call refusal after fresh epoch passed. Full identity/descriptor noalloc refusals,
source UTF8/capacity/canonical Boolean semantics, both actual allocation sweeps with different prior
sentinel outputs/whole stream-channel unchanged/exact retry and no implicit queue/direction gate
passed. Actual codegen64methods1024fields bounds/rejected65methods1088fields/exact manifest/scalars/
unsafe collisions, independent canonical SHA-256 typed contracts/version-options migration beyond
same Bytes schema, reordered methods-bindings-metadata/renamed source/determinism/atomic publication
faults/bounded JSON passed. Separate compiled process matched768 independent Python complete typed-
contract/FNV/schema/registry/nested PRSN/NRE1/NRC1/full parameter+ACK rows, multiple methods/two roles/
full unsigned identities-target generations/large-empty-opaque and actual generated typed wrappers.
Actual UDP/DTLS/two OS peers passed full independent owning call/registry-method-target-param/typed
values, real ownership refusal+retry/duplex50,000-byte-empty/application commit-reset-ready barriers/
old epochs/owning/actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/
JUnit/logs/SDK/retained-new proofs and389 canonical hashes(194 inputs)/five source controls verified
in the [source-bound receipt](../../Tests/Hardening/generated-rpc-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/native execution. Native fixtures
Linux only; focused Windows/macOS separate. Host explicitly owns auth/routing/current ownership-
generation/effects/Commit/schema-version agreement/fresh coordinated epochs. No callback/implicit
queue/effects/ACK. Full function AST/attribute discovery/automatic effect binding/request-reply/
unreliable-timeout/rate hosting/non-Linux/physical/production/full RPC-replication remain open.

## Fair reliable RPC fanout

`RpcFanout` owns bounded frozen per-peer RpcCall sources and caller-thread fair admission above
existing RpcDispatchStream. Options require1..64 offers,125..4194304 logical source bytes and
1..65535 attempts. Each nonempty Begin cycle is a strictly increasing nonzero uint64 and requires
idle/no held event. Host supplies unique nonmovable borrowed stream pointers and unique nonzero
opaque peer tags; tags do not authenticate or select routes. Serialize input/peer/scheduler access.
The host keeps each peer alive until that offer completes or Cancel releases it.

Before any allocation/copy, bound the entire batch: nonnull peers/sources, nonzero call epoch/ID/
registry/method, valid generational target, argument Snapshot ID equal to call ID,<=256 known+opaque
fields with unique nonzero IDs/valid wire types, canonical PRSN charge28+7perfield+payload<=65439.
Full logical RPC wire charge is that amount+97,125..65536 per offer. Sum must fit the configured
source budget. Bounds/duplicates/cycle/busy refusal changes no scheduler/peer/channel state.
Then deep-copy every source into a staged vector before no-throw batch publication; caller source
mutation/destruction cannot affect retries. Logical caps exclude allocator/RSS/temporary/peer/RMC/
transport costs. Per-peer method/schema/typed semantics/direction/options/epoch/registry and actual
queue admission remain explicit peer Submit results at Pump; typed decoding remains host-owned.

Pump attempts at most one unfinished peer, round-robin past completed entries. Backpressure alone
retries while attempt<maximum_attempts; every other result and exhausted Backpressure finish that
offer. Exactly one held owning scalar metadata event gates further work/new batches. It contains
cycle/tag/frozen epoch-ID-registry-target-method/current peer epoch/attempt/result/retry; no source
pointer or parameter span. TakeEvent moves without allocation. A failed Submit allocation preserves
this attempt/cursor/frozen source/event/peer/channel; accepted earlier peers remain committed.
After Submit returns, only statically proven no-throw event publication/scalar/destruction remains.
An accepted/terminal offer immediately drops its borrowed peer and source charge. Acceptance means
queued RPC admission, not remote typed handling or ACK; existing exact per-peer ACK obligations remain.

Cancel drops pending data/references only, preserves cycle fence and any held event(whose retry bit
records publication time), and leaves already admitted peer/channel obligations untouched. Host may
Consume/Reset borrowed peers between pumps; frozen call epoch/registry guards report stale refusals
without automatic rewriting/retry. No cross-peer transaction, auth/routing/ownership decisions,
callbacks/IO/clocks/workers/current target checks/effects/Commit/remote ACK are implicit. Existing
Network14 Core-only/eight source-stripping/no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 remain
unchanged. Implementation extends existing SnapshotStream.cpp.

[RPC fanout validation](../../Tests/Network/rpc-fanout-validation.md) passed ✅1366 required executions at `226ccb4b` in
[manual Action 47634685559](https://github.com/jimlee1972/Nexora/actions/runs/47634685559):1112 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual retained Clang-generated typed registry/codecs into both consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
Actual blocked-peer fairness with two uncommitted source obligations, other peer full typed handling/
Commit/exact actual ACK before first retry, large frozen source surviving input mutation and512
additional typed deliveries in256 cycles passed. Whole owning parameter/wire checks, independent
peer ACKs, held owning metadata/noalloc Take and stale captured epoch refusal after host reset passed.
All noalloc batch refusal/unique peers-tags/field bounds/structural checks/125..65536 exact charges/
configured budget,64 actual owners/exact4MiB source copies, finite Backpressure attempts, Cancel
preserving held event/fence/admitted work and terminal method/direction/registry/epoch refusals passed.
Both Begin/Pump actual allocation sweeps preserve whole source/scheduler/attempt-cursor/peer/channel
and exact retry; terminal unsigned cycle/tag and noalloc cleanup passed. Separate compiled process
matched768 independent batch scenarios: Python round-robin/skip-done/finite-attempt/frozen charge-
release/cancel/owning event/full unsigned ledger, separately authored FNV registry/schema/complete
typed arguments/nested PRSN/NRE1/NRC1 accepted wire+ACK, large-empty-opaque params and actual typed
consumers. Actual shared single server port/UDP-DTLS/two clients/three OS peers passed explicit
numeric admission/router pumping/fresh per-link private stdin PSKs, full independent registry-method-
epoch-ID-target-parameter bytes/actual typed decode. Paused client0 decode-ACK allows client1 complete
first; exact frozen retry waits actual per-peer ACK, host effects/Commit explicit, complete input/raw
fragment retained under pressure. All4 outbound calls fully handled/remotely ACKed before child0
closure; child1 then completed a fresh actual C2S RPC/default ownership denial+trusted same-input
retry/typed host effects-Commit/exact remote ACK before parent invalidated the remaining child and
retired owning queues. Actual loss/queue pressure/MTU and deterministic loopback/RMC older completed
message before newly ready message on release passed without a sleep-based value/order oracle.
Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new proofs and395 canonical hashes(200 inputs)/
five source controls verified in the [source-bound receipt](../../Tests/Hardening/rpc-fanout-native-acceptance-2026-12-06.json). Network14 Core-only/eight
stripping/no-reverse/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/
native execution. Native fixtures Linux only; focused Windows/macOS separate. Host owns auth/routes/
current target-generation-ownership/typed handling/effects/Commit/epochs/lifetimes/IO. No implicit
callbacks/IO/effects/ACK or cross-peer transaction. Full global hosting/function AST/attributes/
requestreply/nonLinux/physical/production/full RPC-replication and parent remain open.

## Caller-clock RPC receive admission

RpcDispatchStream retains its old four-argument constructor symbol and unlimited default. An
additive five-argument constructor copies/sorts immutable RpcAdmissionRule entries: method0 is
this peer's aggregate, nonzero scopes must be registered methods; absent scopes are unlimited.
At most65 unique scopes(aggregate+64methods), calls per_second/burst1..65535, bytes per_second
1..4194304/burst125..4194304. Preflight all bounds/scopes/duplicates before rule copy. Local
policy is excluded from the existing registry hash; C ABI, NRE1/PRSN/NRC1, generated bindings,
old enum values, Network14 Core-only/eight source-stripping/no-reverse graphs remain unchanged.

New RateLimited is appended to RpcConsumeResult. Canonical outer identity/registry/method/role/
trusted ownership/nested schema preflight precedes a nonallocating aggregate+method eligibility
check, before decoded allocation. Charge one call and the full complete NRE1 message bytes to
both applicable scopes once, only after the existing reliable event receive succeeds. Refusal
or allocation failure changes no admission clock/credits/fractions/counters, stream/channel or
caller-owned input. ACKs, stale calls and pending-commit handling keep existing behavior without
quota accounting. Caller retains the same complete rate-limited message for ordered retry; do
not discard it or block control ACK draining behind it. A message larger than a configured byte
burst never becomes eligible; host chooses an explicit rejection/disconnection/reset policy.

AdvanceAdmissionClock(milliseconds) is explicit, monotonic, noexcept and allocation-free: backward
returns false unchanged, equal is a no-op; it reads no system clock and never advances channel/
transport IO. Integer thousandths retain fractional credit; clipping a full bucket drops excess.
Saturation precedes multiplication to handle uint64 MAX elapsed without overflow or floating point.
AdmissionRules is immutable borrowed storage for the stream lifetime; AdmissionState is an owning
optional scalar snapshot with remaining whole/fractional credit and saturating epoch-local admitted
call/byte counters. Serialize stream/clock/input access. Successful strictly newer channel-first
Reset refills bursts and clears fractions/clock/counters; failed Reset preserves all state.

Admission is not typed application acceptance. Host still TakeCall, decodes generated parameters,
checks live target generation/ownership, applies or intentionally rejects effects once, then Commit;
ACK pressure retries Commit without replaying effects. Typed rejection after admission consumes
credit; no refund. No callbacks, automatic IO/workers, authentication, global listener/transport
policing or request/reply behavior is added.

[Receive admission validation](../../Tests/Network/rpc-admission-validation.md) passed ✅1394 required executions at `02294af7` in
[manual Action 47639369254](https://github.com/jimlee1972/Nexora/actions/runs/47639369254):1140 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled retained actual Clang-generated typed bindings into both new consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
512 actual typed calls passed independent full nested wire/aggregate-method full-byte charges,
noalloc quota refusals/default ownership denial/same-input retry/stale and ACK no charge/explicit
host Take-decode-Commit-actual ACK, clock-only refill/MAX saturation/owning snapshots/epoch reset.
65 copied scopes/extreme valid rates-bursts/all bounds/fraction333-334ms/byte-ceiling boundaries/
unlisted-method independence/duplex ACK with exhausted held call/typed rejection charged/preflight
priority and both complete constructor/receive allocation-failure sweeps passed with whole input/
channel/stream/quota-clock-counter strong retry.768 independent Python Fraction scenarios matched
2304 exact observations of whole-thousandth credits/counters/status/pending obligations/equal-
backward-MAX caller clocks/permanently oversized calls/full independently authored FNV schemas-
registry/nested PRSN-NRE1-NRC1 bytes+actual ACK through compiled paired channels/typed consumers.
Actual UDP-DTLS duplex/two OS peers/50000-empty typed args/default-owner denial/trusted same-input
retry/host commit-release barriers/owning old calls/epoch2 reset-ready/loss-pressure-MTU/fresh
private stdin PSKs passed caller-clock rate-limited retries; bounded complete Data staging drains
control ACKs independently. Host remains responsible for ordered complete-input retention, current
target-generation/ownership/typed handling/effects or intentional rejection once and explicit Commit;
typed rejection never refunds admission. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new
proofs and401 canonical hashes(206 inputs)/five source controls independently verified in the
[source-bound receipt](../../Tests/Hardening/rpc-admission-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/old constructor/old enum values/registry/NRE1-PRSN-NRC1/codegen identities unchanged. No local
configure/compiler/codegen/native execution. Native fixtures Linux; focused Windows/macOS separate.
No global listener/transport policing/auth/implicit IO/clocks/workers/callbacks/effects/ACK. Full global
hosting/function AST/attributes/requestreply/nonLinux/physical/production/full RPC and parent open.

The [pending native fixture follow-up](../../Tests/Network/delta-native-follow-up-2026-12-06.md)
retains one owning encoded input across admission refusal and uses exact binary Windows
wire-process streams. Original macOS/Windows integration failures remain recorded and
unclassified; this adds no runtime contract change or current-source native acceptance.

## Pending native runtime portability follow-up (2026-12-06)

Original source7db03b56/manual47654247818 retains macOS optional-value assignment trait
failures and Windows C4805/C2220 in the policy fingerprint packer. A private owning-value
publisher now requires nonthrowing T move construction, move assignment and destruction;
it assigns an engaged value or emplaces a disengaged one. Six final publication sites and
five explicit noexcept guards use that operation without relying on optional's converting
assignment annotations. Existing staging, admission, allocation rollback and lifetime contracts
remain. Policy booleans are explicitly unsigned before packing the same four0..3 bytes.
No API/ABI/wire/limits/deadline or warning policy changes. These two runtime source hashes
are separate from eight prior portability, two delta fixture and two raw-process stream hashes.
Native acceptance is pending; original failures remain recorded. See the
[pre-native checkpoint](../../Tests/Network/delta-native-follow-up-2026-12-06.md).

✅ Scoped compiler/transport acceptance at `c0803d2a` in [manual47657169029](https://github.com/jimlee1972/Nexora/actions/runs/47657169029): both changed source objects compile in all six Linux/macOS/Windows Modular/Monolithic profiles. Each passes22 required Core/transport cases plus50 unchanged UDP repeats (432 selected executions, zero selected skips/failures). Original upload identities/digests were checked; individual ZIP/JUnit bytes were not independently read. Complete Snapshot/RPC event-model and integrated Editor validation remain pending.
