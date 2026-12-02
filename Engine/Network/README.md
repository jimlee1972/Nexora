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

The Linux [continuous headless harness](../../Tools/Hardening/README.md) additionally prepares one
long-lived AI/DTLS/mapping/process-metric workload and strict uninterrupted evidence collection.
It is unbuilt/unexecuted pending explicit manual acceptance and does not replace cross-device/fleet
gates or claim actual 24h success.
