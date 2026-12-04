# Character physics prediction integration

Optional `NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE` builds `Nexora::NetworkIntegration` over
Network and Runtime. Neither owner acquires a reverse dependency. The bridge is forced OFF when
Network or Gameplay Simulation is OFF, in headless, and in Shipping Dedicated. Development,
Shipping Minimal and Full can retain it; explicit OFF removes its target and implementation source.
The renderer-free server closure retains the existing integer prediction reference. This module's
portable CharacterController currently belongs to client Runtime, so this is a CPU physics reference,
not a newly renderer-free authoritative physics server.

`CharacterPredictionBuffer::Bind` copies an initial complete CharacterState, nonzero collision
revision and application session epoch, fixed seconds in [1e-6, 1], and pending capacity 1–1024.
Successful rebind requires a strictly newer epoch and explicitly drops old pending input and
correction history. Failed Bind preserves state. Epochs are host-assigned monotonic identities,
independent of Connection's nonce-pair session; a restarted process must negotiate a fresh epoch
with its peer. Epoch values are freshness identities, not authentication or authorization.

`Push` assigns one sequence starting at one, simulates actual StandardCharacterMotor and
CharacterController, and owns the command and its original collision-readiness decision until
acknowledgement. Full queues refuse further prediction instead of silently losing replay history.
Rejected commands consume no sequence. The terminal uint64 sequence is refused before wrap.
Axes must be finite and within [-1, 1]; only jump/crouch/sprint flags are accepted. Authored root
motion and external forces are separate gameplay authority and are not admitted through this wire.
The controller decides whether a crouch release has clearance. StreamingPending suppresses stance
queries, movement and gravity; original holds remain holds during later replay.

`SimulateCharacterCommand` supplies the same CPU step to explicit server hosts and replay. The
host must admit commands only for its negotiated epoch and next contiguous sequence, enforce input
rate/budgets, agree on the fixed step/controller schema and choose collision readiness itself. This stateless step checks payload validity but
does not maintain server sequencing or network admission. The current portable motor's private
external velocity is overwritten on each Tick; its replay state is the complete CharacterState and
input. Current planar intent replaces previous resolved planar velocity; walking does not
accumulate speed or drift after release. Vertical jump/gravity state is retained. Future motors
with additional private state require an explicit snapshot extension.

`Reconcile` accepts a complete authoritative state, acknowledged sequence, strictly newer nonzero
server tick and matching supplied collision revision. Old epochs/ticks, backward or future acks,
invalid states and failed replay leave state/history/identities unchanged. A newer server tick can
correct state with the same ack. It stages remaining commands in sequence order against the supplied
**current** immutable physics/controller snapshot, then publishes once. The caller must supply the
revision of that snapshot; Push rejects a changed revision until correction establishes it. Revisions
also identify controller configuration changes. World content and identifier correctness remain host
assertions. The bridge cannot inspect an external world's version automatically.

Reconciliation replays at most 1024 steps, synchronously; corrections can allocate O(pending)
storage. All output is owning, except State()/Pending() borrowed views invalidated by successful
mutation/move/destruction. Allocation exceptions occur before live publication. Objects are
caller-owned, externally synchronized and not thread-safe. No worker, transport polling, mutable
PhysicsWorld ownership, gameplay events or visual smoothing runs implicitly. Simulation positions
are bounded to ±1e9 and velocities to ±1e6; nonfinite/out-of-range input, correction or simulated
output is refused transactionally. A host whose physics reaches those limits must explicitly reset
or disconnect rather than discard pending history.

Wire v1 uses exact-length little-endian `NPC1` commands (42 bytes) and `NPR1` corrections (96 bytes):
uint32 magic, uint16 version, uint64 identities, IEEE754 binary64 axes/state, uint32 input flags,
uint8 ground/boolean and uint64 ground body as applicable. Negative zero retains its IEEE bits;
NaN/Infinity, unknown versions/flags/enums, noncanonical booleans, truncation and trailing data are
rejected. Encode returns empty and Decode nullopt on invalid data. These payloads fit existing
Connection/datagram limits and require that layer's handshake/session and chosen transport security;
the codec itself does not authenticate packets. There are no secret test fixtures or key logs.

✅ Selected Linux native acceptance passed at `b02d442f` in four cloud profiles (102 required executions). The [integration evidence](../../Tests/Runtime/character-prediction-validation.md)
use real floor/wall queries, jump/gravity, streaming holds and delayed native UDP/DTLS exchanges.
This is state correction plus CPU re-simulation. Historical/dynamic-world rollback, Jolt rigid-body
snapshots, cross-platform bitwise determinism, production hosting/key provisioning, non-Linux and
physical-device acceptance remain open.
