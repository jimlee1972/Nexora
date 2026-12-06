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


## Owned authoritative character Runtime

`CharacterAuthorityRuntime` adds caller-owned server command admission above the same stateless
motor and existing NPC1/NPR1 codecs. It owns complete CharacterState, fixed step, application epoch,
last accepted sequence, host tick and collision revision. Bind validates the full candidate and
requires a strictly newer nonzero epoch, nonzero revision and fixed seconds in[1e-6,1]. Successful
Bind explicitly resets sequence/tick/publication history; failure preserves all state. The class
stores no borrowed command, controller, world, transport, job, client or connection pointers. Value
copies are independent state/fence snapshots; State() is a view only until mutation/destruction.

Apply accepts exactly the next contiguous command for that bound epoch and a nonzero host tick
strictly newer than every successful Apply or Publish. It validates the existing axes/flags/sequence
bounds, uses the actual StandardCharacterMotor/CharacterController against the supplied immutable
physics/controller snapshot, and publishes complete state/ack/tick/revision only after success.
Duplicate, gapped, old-epoch, malformed, same/old-tick or failed numeric simulation consumes nothing;
a corrected call can retry that same sequence/tick. Terminal input sequence remains refused by the
existing codec/motor contract, before wrap. Each admitted command represents exactly one fixed step;
there is no catch-up, implicit queue, missing-input simulation or packet-driven clock.

The host assigns ticks, validates peer identity/rate/budgets and chooses collision readiness and
revision. Revisions are nonzero and may stay equal or strictly increase; older values refuse.
The revision identifies the actual supplied world and controller configuration as a trusted host
assertion. This owner does not inspect external resource versions or automatically coordinate
collision/content. Unready collision is an accepted streaming hold, with ack/tick advance and no
stance/movement/gravity query or later catch-up. Root/external-force authority remains separate.

Apply returns an owning simulation frame plus matching canonical correction data. Publish(tick,
revision) explicitly creates an initial/idle/heartbeat correction without simulating or changing
state/ack; it advances the same tick/revision fences. An idle publication consumes that host tick,
so Apply cannot also consume it. Snapshot() returns a by-value last correction, absent until the
first accepted Apply/Publish of the current epoch. Resend that returned value for packet retries;
Snapshot does not advance clocks. Initial ack0 and later fresh same-ack corrections work with the
existing client prediction owner. A final UINT64_MAX tick/epoch is accepted and never wraps.

All calls are externally serialized caller-thread work. The host owns fixed scheduling and
per-client mapping, decoded packet admission, transport/session authentication, sending/retrying
corrections and epoch negotiation across process restarts. No server loop, listener, transport
polling, historical/dynamic-world rollback, mutable world ownership or new renderer-free physics
server is implied. The existing one-source optional bridge and eight source/target stripping
profiles remain; Network/Runtime have no reverse dependency. No module, SDK, NPC1/NPR1/Connection
wire format or stable C ABI change; public C++ consumers rebuild.

[Owned authority validation](../../Tests/Runtime/character-authority-validation.md) passed ✅672 required
executions at `e2cc8667` in [manual Action 47525400456](https://github.com/jimlee1972/Nexora/actions/runs/47525400456) (418 regular+254 retained focused),
zero selected skips/failures/errors. Ten artifact identities and186 canonical source hashes
(26 authority inputs) independently verified in the [source-bound receipt](../../Tests/Hardening/character-authority-native-acceptance-2026-12-05.json). Both Linux clients passed2048-frame delayed prediction/raw motor replay,
transactional admission/numeric failure/epoch/tick/revision limits, and actual UDP/DTLS application
replay/gap refusal. All four regular profiles passed eight configured graph/stripping proofs.
Focused Windows/macOS regressions have separate scope and do not execute this Runtime owner.
Non-Linux/device, physical/production/Jolt/historical rollback and full V2-M6 remain separate.

## Owned replicated transform World

ReplicatedTransformWorld owns one dedicated active persistent Play scene and at most64 transform-
only root entities, with the existing EntityViewLimits and generation high-water receiver. It has no
mutable World escape, authored-scene pointer, resource binding, callback or worker. Network and
Runtime keep their separate dependency directions; this optional bridge now has two sources. Like
the character bridge, it is stripped for headless/Dedicated or disabled Network/Simulation, retaining
the prior renderer-free server closure rather than adding a server physics/scene backend.

ReplicatedTransformSchema is exact ID0x3152544e/version1 with required Bytes field1 named transform.
That value contains exactly80 little-endian IEEE754 binary64 bytes: position x/y/z, quaternion
x/y/z/w and scale x/y/z. Positions must be finite within+/-1e9; quaternion components are finite
within+/-1e6 and have a usable nonzero length; scale absolute values lie in[1e-6,1e6], so mirrored and
nonuniform scales are supported. Encode/Decode validate and normalize rotation through Runtime.
Negative zero is preserved where normalization does not change it. Malformed size, NaN/Infinity,
singular scale/quaternion or range failure refuses with no output mutation. Unknown NEV1 fields
remain owning in Current() and do not become arbitrary Runtime components. This is a scoped typed
schema, not reflected field generation or a cross-platform bitwise simulation claim.

Apply first decodes and fences the complete view, validates every typed transform, clones its bounded
owned World, prepares complete local binding/change vectors, destroys departing roots, creates new
roots and applies Runtime::World::SetTransforms on that private staged copy. Only then does the
EntityViewReceiver admit the original bytes. Any typed refusal, World failure, stale generation,
history exhaustion or allocation exception discards staged state, preserving the live World, current
view/history/fences, bindings and local ID watermark. After receiver admission, static assertions
prove World/vector publication and returned changes move without throwing. All calls/destruction
are externally serialized; no observer or callback runs between these publication steps. Source
bytes may alias a retained opaque Current() field because all reads finish before its replacement.

The same exact network generation retains its local entity ID across field updates. Replacement or
interest departure removes the old local entity; same-generation re-entry creates a fresh monotonic
Runtime ID. Network and peer-local IDs are independent namespaces. Resolve works both ways and never
revives departed local IDs. Owning changes outlive publication/reset/destruction; World(), Bindings()
and Current() are borrowed only until the next successful mutation or destruction. Scene() is a
copied stable scene ID. World::SceneWorldPoses supplies owning actual Runtime poses for consumers.
Any accepted publication replaces the owned World and expires all its old storage borrows.

ResetEpoch stages complete root removal, then resets the receiver and publishes with nonthrowing
moves. It accepts only a strictly newer nonzero host-negotiated epoch, clears entities/bindings/view/
history and preserves the active scene and local World ID watermark. Allocation failure preserves
all prior state. Epoch/frame terminal values never wrap; Runtime identity exhaustion propagates
before publication and requires a fresh owner/local-handle namespace. The host still authenticates,
schedules and routes complete messages and coordinates other owners' epochs explicitly. No hidden
transport polling, visual interpolation, gameplay events, component resources, physics/audio bindings
or mutation of a separate GameWorld occurs. World copies, typed vectors, duplicate decode and
receiver/history/change staging are bounded additional memory; no hard RSS/no-allocation guarantee.

[Replicated World validation](../../Tests/Runtime/replicated-world-validation.md) passed ✅888 required
executions at `37739bec` in [manual Action 47567597476](https://github.com/jimlee1972/Nexora/actions/runs/47567597476) (634 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World poses/matrices/local-ID/generation/re-entry/
typed retry/opaque/epoch/watermark/alias/owning references, strict transform bounds, allocation rollback
and independent IEEE754/FNV process bytes, plus real UDP/DTLS/two-process World publication with
loss/retry/backpressure/old epoch/MTU assertions. All four regular profiles passed eight configured
2-bridge-source/14-Network-source/stripping/no-reverse graphs. Ten ZIP identities and278 canonical
hashes(76 owner inputs), plus five controls and selected OpenSSL identities, independently checked
in the [source-bound receipt](../../Tests/Hardening/replicated-world-native-acceptance-2026-12-05.json). Headless and focused Windows/macOS scopes remain separate. Production/platform/physical/full replication and renderer-free World
hosting remain open.

## Replicated pose presentation interpolation

ReplicatedTransformInterpolation borrows one nonmovable ReplicatedTransformWorld for its lifetime.
Destroy the buffer before its source and serialize all buffer operations/destruction with source
mutation. Capture copies actual owning World poses and the exact network+local binding lifetime;
no movable World storage pointer, opaque field bytes, resource or callback is retained. The fixed
ring holds2..32 frames, each with at most64 TRS/binding values. Invalid options throw invalid_argument.
One capture stages the complete source observation and pose vector before nonthrowing optional-frame
move assignment/oldest eviction. Allocation refusal leaves history untouched and retryable.

The host explicitly supplies timestamps in one agreed sample-time unit/namespace. The first may
be0; later captures require both a newer accepted source frame ID and a strictly newer timestamp.
Frame IDs are freshness values, not inferred clock units. No clock query, arrival-time assumption,
worker, sleep or implicit capture occurs. Same/stale frames, repeated/backward timestamps and wrong
epoch refuse without changing history. A changed source frame must be captured before Sample can
return current presentation data. This prevents uncaptured departures/replacements from rendering
old local lifetimes. After the host resets the source, ResetEpoch accepts only that same strictly
newer epoch and clears the ring; timestamps may then start at0 again. Exhausted terminal timestamps
need that fresh namespace; subtraction precedes floating-point interval conversion, without unsigned
addition/overflow. Interpolation fractions use double precision.

Sample returns an owning latest-membership pose set with epoch/frame fences and requested/bracket
timestamps. It clamps outside retained history and never extrapolates. Position and same-sign scale
use linear interpolation; rotation uses normalized shortest-arc quaternion SLERP, with hemisphere
correction and a normalized-linear near-angle path. Missing bracket entity, generation replacement
or different local handle (including same-generation re-entry) snaps the latest pose. Opposite scale
signs across a bracket also snap latest rather than crossing singular zero. Departed entities never
reappear from older frames. Empty latest membership yields an empty sample. These are presentation
policies rather than historical world replay. No authoritative World/receiver/binding writes occur.

Sampling allocation exceptions change no source/history state. Returned poses outlive source or
buffer mutation/destruction but retain their historical epoch/frame/local-ID identity; consumers
validate those fences when using delayed observations. Source and buffers remain caller-thread
serialized. Ring metadata, at most32*64 copied TRS/bindings, source World snapshot temporaries and
owning outputs add bounded memory; there is no hard RSS/no-allocation or physical render-rate claim.
No new source/module/SDK/wire/Runtime/C ABI dependency is added; the bridge remains two sources,
client-only, with unchanged headless/Dedicated stripping and Network/Runtime dependency directions.

[Interpolation validation](../../Tests/Runtime/replicated-interpolation-validation.md) passed ✅902 required executions at `95a452bb` in
[manual Action 47571040079](https://github.com/jimlee1972/Nexora/actions/runs/47571040079) (648 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World capture, analytic lerp/shortest-arc SLERP,
latest generation/local lifetime, re-entry/mirror snap, clamp/no extrapolation, epoch/time/MAX and
owning/allocation rollback cases; independent Python math process and real UDP/DTLS/two-process
World/capture/midpoint references retained authority/generation/typed retry/opaque/loss/backpressure/
old epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and284 canonical hashes(82 interpolation
inputs), plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-interpolation-native-acceptance-2026-12-05.json). Headless and focused Windows/macOS scopes remain separate. Extrapolation/prediction, historical rollback, resources/render submission,
production/platform/physical and full replication acceptance remain open.

## Authoritative transform view capture

CaptureReplicatedTransformView borrows one active Play World scene, ServerEntityMap, explicit local
candidate IDs and a stable IInterestProvider for one synchronous caller-thread call. Serialize the
whole call with source/map/provider mutation and output access. No input is retained. The host owns
mapping allocation/retirement, source lifecycle, viewer/epoch/frame identities, complete interest
metadata/rules and timing. Interest positions are host-supplied integer coordinates, not inferred
from floating-point World poses. A capture is an observation; it advances no source or frame fence.
The host can retry or repeat identical identities; receiving owners retain their freshness checks.

Both the source scene and explicit candidate list are bounded to4096 entities. Candidates must be
unique nonzero local IDs, present in this scene and bidirectionally bound by the actual server map.
Missing/inactive/unloading/unloaded scenes, Editor Worlds, unmapped/foreign/duplicate candidates or
invalid hierarchy observations reject. Map entries/entities outside the candidate list are not
implicitly included. Whole-scene owning SceneWorldPoses validates/resolves the hierarchy before
any publication; all explicit candidate TRS values must fit the existing typed80-byte codec even
when interest would hide them. This stricter capture policy is separate from the generic view
builder's selected-field-only copying policy.

The capture resolves composed world origins/rotation/scale, encodes required Bytes field1 for every
candidate, then reuses BuildEntityViewFrame's exact bounded provider scan, schema/byte/entity/field
limits and canonical complete output. No global fallback, silent truncation or automatic opaque
extension is added. At most64 selected entities and65536 output bytes are admitted. A complete empty
selection is valid. Unknown fields can be explicitly added later by the host under the generic
schema/wire bounds. Epoch/frame/viewer0 and invalid limits reject before source allocations.

World origins use exact affine composition; rotation/component-wise scale retain Runtime's documented
lossy TRS approximation under shear. The receiving transform owner creates roots: parenting, exact
shear matrices, components/resources, physics, authored UUIDs, animation and gameplay authority are
not replicated by this capture. No geometry, renderer, job, socket, clock or C ABI dependency changes.
The optional bridge remains two sources over independent Network/Runtime owners and is still stripped
from headless/Dedicated; this does not create renderer-free authoritative Runtime hosting.

Source snapshots, bounded records/codecs and final interest/NEV1 encode/decode stage allocating work
before a statically proven nonthrowing output move. Validation/provider/capacity refusal and allocation
exceptions preserve prior output, World and server mapping. Output owns its canonical fields and
survives source/map/provider destruction. Standard allocation exceptions propagate. Logical bounded
buffers do not imply hard RSS or realtime/no-allocation guarantees; the host's larger World/map/
provider storage and provider behavior remain outside capture ownership. A custom provider must obey
the existing serialized stable-scan contract and avoid reentrant source/output mutation.

[Authoritative capture validation](../../Tests/Runtime/replicated-capture-validation.md) passed ✅916 required executions at `5549a8b7` in
[manual Action 47573948211](https://github.com/jimlee1972/Nexora/actions/runs/47573948211) (662 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World/server map/hierarchy/scoped capture, canonical/
owning/generation/re-entry/empty and remote World/presentation references, source/mapping/scene/
candidate/selected/typed/byte/provider/MAX bounds and complete allocation rollback. Independent
Python affine/rotation/mirror IEEE754 process references and real UDP/DTLS/two-process source World
capture to remote World/midpoint retained typed/opaque/generation/stale/retry/loss/backpressure/
epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and290 canonical hashes(88 capture inputs),
plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-capture-native-acceptance-2026-12-05.json). Headless/focused Windows/macOS scopes remain separate. Physical/platform/production/full replication and hosted server gates remain open.

The generic Network [entity-view Snapshot adapter](../Network/README.md#complete-entity-views-over-acknowledged-snapshot-deltas)
can convert an explicit captured transform view into per-record acknowledged Snapshot stream data;
the host still converts decoded complete views before applying this World owner. Inner schema/Epoch
and application admission remain explicit, and a stream ACK is not a successful World publication.
[Validation](../../Tests/Network/entity-view-snapshot-validation.md) passed ✅944 required executions at `9a56f2a2` in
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

The generic Network [owned entity-view stream](../Network/README.md#owned-entity-view-stream-application-lifecycle)
can retain decoded view/application-event lifetimes above EVS1. Consume/ACK and PumpViews admission
stay explicit; returned owning events can be retained while this transform World retries publication.
The Network owner does not commit this World or acquire a Runtime dependency.
[Validation](../../Tests/Network/entity-view-stream-validation.md) passed ✅972 required executions at `1cbce9e3` in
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
[source-bound receipt](../../Tests/Hardening/entity-view-stream-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate.

## Explicit per-peer entity field policies

The optional generic Network [field policy builder](../Network/README.md#explicit-per-peer-entity-field-policies)
filters a captured complete view using explicit known-field/ownership rules and the exact actually
ACKed per-viewer cache. OwnerOnly requires optional fields; InitialOnly freezes value or absence
for confirmed membership/generation, and newly granted owner access reseeds private initial fields.
Host owns authentication, bounded accepted-candidate cache and policy/epoch coordination. Only the
filtered frame goes on wire; owning cache metadata/fingerprint is host-only and is not authentication.
The builder is synchronous and stateless; aliased output/baseline and allocation refusal preserve
prior publication. It neither commits Runtime World nor changes this module's dependencies.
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
[source-bound receipt](../../Tests/Hardening/entity-view-policy-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate. Generic reflection/codegen and physical/production/full replication remain open.

## Explicit integer quantized replication fields

The optional generic Network [quantized scalar codec](../Network/README.md#explicit-integer-quantized-replication-fields)
executes known Signed/Unsigned integer metadata with explicit int64 bounds and1..63-bit little-endian
codes. Nearest rounding chooses greater values on ties; invalid range/field/type/padding refuses.
Full signed intervals avoid floating point/wide compiler intrinsics. The host explicitly encodes
before policy/stream submission and decodes accepted fields; owning encoder output and scalar decode
publish only on success, with allocation rollback and allocation-free decode. No World mutation,
automatic typed field adapter, wire or module dependency change is introduced.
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
checked in the [source-bound receipt](../../Tests/Hardening/quantized-fields-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Float/vector/codegen and physical/production/full replication remain open.

Adopting this codec for an existing raw payload field requires an explicit schema ID/version
migration and agreement at both endpoints. Metadata hashes alone cannot distinguish a raw payload
from a quantized code with the same length; this helper cannot negotiate that selection.

## Owned per-peer policy view stream

The optional generic Network [per-peer policy stream owner](../Network/README.md#owned-per-peer-policy-view-stream)
retains copied schema/policies, fixed host-authenticated viewer and bounded accepted-candidate metadata
above the owned view stream. Submit internally binds the actual ACK; policy/filter/charge staging
precedes backend admission and reserved nonthrowing cache publication. ACK pruning, slot/byte
backpressure, full recovery/Abandon and coordinated Reset keep cache/backend/channel fences aligned.
Borrowed confirmed metadata and owning application events have separate lifetimes; decoder ACK/data
admission/World commit remain separate. Host owns IO/clocks/authentication/migration, without a new
Runtime dependency or automatic World mutation.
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
[source-bound receipt](../../Tests/Hardening/peer-view-stream-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Multi-client scheduling/codegen and physical/production/full replication remain open.

## Bounded fair entity view fanout

The optional generic Network [fanout scheduler](../Network/README.md#bounded-fair-entity-view-fanout)
copies bounded already-scoped source/ownership offers and borrows distinct per-peer policy owners.
Each caller-driven Pump attempts one recipient; backpressure rotates, completed peers are skipped,
and finite retries/exhaustion/one held owning event/cancellation are explicit. Source copies freeze
retries, and per-peer ACKs/epochs still govern real admission. All allocating staging precedes
nonthrowing cursor/event/accounting publication; accepted peers remain committed across later
exceptions/cancellation. Host owns Interest/authentication/IO/clocks and World publication. This
adds no Runtime dependency or implicit global tick, source capture, World mutation or router hosting.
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
[source-bound receipt](../../Tests/Hardening/entity-view-fanout-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Global scheduling/World hosting/physical/production/full replication remain open.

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

The optional generic Network [typed event owner](../Network/README.md#reliable-entity-events-with-explicit-application-commit)
uses one exclusively borrowed RMC application channel and copied bounded schema. Host supplies
explicit epoch/strict source IDs/generational target/canonical snapshot payload and owns scope,
authentication/target validity/World effects/IO/clocks. NRE1 data and exact NRC1 application commit
ACKs are separate from existing state wires. Submit stages serialization before nonthrowing reserved
metadata admission; exact ACKs release only their admitted source. One owning RX event transfers
via allocation-free Take; taking never ACKs. Host applies once then retries Commit(epoch,id) on
ACK queue pressure/exception without reapplying. Old taken events cannot commit a new session's
same ID. Strict channel-first epoch Reset is the only explicit obligation invalidation. No auto
World publication, persistence/durable exactly-once claim, workers or dependency/C ABI changes.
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
no-reverse graphs remain required. Focused Windows/macOS scopes separate. Codegen/event authorization/durable recovery/World hosting/production/
physical/full replication remain open.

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
