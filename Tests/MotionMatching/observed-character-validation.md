# Owned observed character runtime

Selected Linux cloud reference accepted ✅ at `9f0fcaa97c7e0b199c34ce78e3437eae18d7b1df` in
[manual Action 47518692637](https://github.com/jimlee1972/Nexora/actions/runs/47518692637): 408 regular plus 254 retained focused regressions, 662 required
executions, zero selected skips/failures/errors. Both Linux clients passed actual loaded-table
2048-frame owned observation/character/physics replay with independent scalar query/reference,
automatic whole-state refusal/retry and lifecycle/512-joint limits. All four regular profiles
retained twelve optional/one-source integration/stripping graphs. Ten downloaded artifact identities
and 143 canonical source hashes (32 owner inputs) independently verified in the
[source-bound receipt](../Hardening/observed-character-native-acceptance-2026-12-05.json).

Each link mode ran 161 client/43 headless cases, plus 254 retained focused CPU/GPU/offline Metal
regressions across six profiles. The new runtime/limits execute in two regular Linux clients. Focused Windows/macOS profiles do not compile
or exercise this Runtime owner; their retained lower-level proofs have separate scope. No local
native configure/build/test is run. Physical/device/performance, locomotion quality, navigation/action
orchestration, GPU matching and full V2-M8 acceptance remain open.

## Owning composition contract

MotionMatchingObservedCharacterRuntime stays in the existing optional one-source
MotionMatchingIntegration module. Bind requires a strictly newer nonzero generation, actual matching
rig/clip sources, a built or loaded feature table, valid inverse binds/config/root reference, and
an explicit same-rig local-TRS observation seed. It stages both ordinary BindBaked playback and the
MotionFeatureObserver. Seed validation evaluates the entire in-place hierarchy for finite output;
the copied seed is an initial query hint, not an applied pose or actor placement. Clips, feature
packets, seeds and metadata may be released after successful Bind.

Bind rejects a maximum_step_seconds above1. Tick accepts zero or1e-6..1 second within that configured
limit, including holds. Subminimum positive steps refuse rather than create a visible interval that
the next observer cannot consume. First ready Tick after Bind/Reset requires zero seconds; a hold
or positive step before any visible sample refuses without consuming tick/observation identity.

Ready Tick clones complete observation and character histories, captures from its stored seed or
previous actual corrected visible local pose, uses caller desired model-space horizon offsets/tags
to build the existing PoseQuery, then runs actual selection/inertial/event/root/motor/collision on
a copied host CharacterState. Capture time is the **previous accepted ready playback interval**,
independent of the interval now being requested. This measures the supplied visible-pose pair even
when cadence varies. A zero-time visual change becomes a zero-interval observation at the following
capture; it does not introduce an unbounded velocity. Caller horizon/axes/schema meaning and yaw
remain explicit host inputs; no orientation normalization or actor velocity inference is added.

The next visible pose is copied from the actual returned animation frame before publication. All
allocations, query admission, event quota, pose evaluation and real motor work finish before observer,
playback, motor, actor and accepted tick publish together. Any refusal or allocation exception
preserves all prior state and supports retrying that tick. Standard allocation exceptions propagate.
Only the existing root-motion motor submits movement; returned root deltas/movement are diagnostics
already consumed, and the visual pose root_motion remains zero.

Ground readiness false ignores the desired query, performs no capture/search/playback advancement,
clears motor velocity and returns an owning hold frame with no observation. Only the owner tick is
consumed; the capture tick and stored visible interval remain unchanged, with no catch-up. Numeric
actor/time/yaw/external-velocity guards still apply. Resume captures the preserved actual pose pair
and advances only the newly supplied ready interval. Accepted collision-shortened movement advances
authored time without queuing its error for later replay.

Reset(seed) validates/copies a replacement query hint and stages both history resets. It preserves
binding/generation, capture/owner tick fences and actor placement; next ready Tick again needs zero
time. Successful Bind resets capture state but retains the owner tick fence. Failed Bind/Reset keeps
the old live state. Clone returns an independent owning observer/character/motor/visible/tick snapshot
sharing only immutable source assets. MotionMatchingCharacterRuntime::Clone supplies the same raw
character snapshot for custom composition. Clones are for separate host-controlled actors/replay
branches; no global actor ownership or cross-owner deduplication is inferred.

Each output owns its MotionMatchingCharacterFrame and an optional owning MotionFeatureObservation.
The latter is absent on holds; otherwise it describes the query captured at this owner tick.
ObservationTick/HasObservation report capture state; LastTick includes holds and never rewinds.
Frames survive resets/rebind/teardown. All calls/destruction are externally serialized single-caller
work. No persistent actor/physics/controller/query borrowing, jobs, callbacks, I/O or GPU is added.
Per-step staging copies bounded rig/pose/history/event state; immutable clip/table assets stay
shared. Allocation/reclamation and collision/search cost are not latency or realtime guarantees.
No SDK, module graph, stable C ABI or existing asset/feature encoding is changed.

## Selected proofs

Replay compares 2048 real owned ticks to an independent scalar query packer and ordinary character
runtime. Both consume the same loaded NXMF1 assets after source teardown. The scalar packer uses
the separate reference character's actual visible child pose and accepted observation interval;
each returned owned query must equal it before complete frame/actor comparison. Nonzero model root
reference, alternating tags, interrupted inertia/events, yaw/external velocity, zero-time changes,
invalid-query holds and actual physics are exercised. Explicit reset/teleport, wall shortening and
the next exact displacement prove no collision error replay. Raw/owned independent clones retain
full histories after original/source destruction; old output frames remain owning.

Limits cover unbound/clone lifecycle; initial bootstrap; bad seed/root/count/global overflow;
source/generation/config/interval/tick/trajectory/yaw/no-candidate refusal; actual motor overflow;
positive-interval query failure and exact same-tick replay against an untouched snapshot; valid
reset/rebind with nonrewinding fences; a real eight-event track exceeding a one-event budget and
same-tick retry; independent clone tick fencing; and the actual512-joint observation/playback/motor
path at both positive interval endpoints. All four regular profiles retain the12 configured optional/
prerequisite/Shipping/headless stripping graphs. Lower observer/packet/bake/native GPU/offline Metal
and other existing regressions remain independently checked.
