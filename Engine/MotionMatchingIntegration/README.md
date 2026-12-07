# Motion matching character runtime ownership

`Nexora::MotionMatchingIntegration` explicitly composes MotionMatching and Runtime through
`NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE=ON` (default OFF). MotionMatching and Gameplay
Simulation are prerequisites. Missing prerequisites, headless, Shipping Minimal/Dedicated force
the bridge OFF and strip its target/source; Shipping Full supports explicit Monolithic ON.
The declared42-module graph adds no reverse edge to Runtime, MotionMatching, Animation or PoseSearch.
Animation/PoseSearch retain their Foundation-only dependencies. No SDK or stable C ABI is added.

`MotionMatchingCharacterRuntime::Bind` owns all validated skeleton/pose/root/database/config inputs
through the existing MotionMatching asset admission limits. Nonzero generations strictly increase;
invalid generation/assets/config preserve the live owner. Successful Bind resets playback/history/
motor but preserves the last accepted tick and never changes the host actor's position. Bootstrap
with a new zero-time ready Tick after Bind/Reset. Positive-time bootstrap and holds before an
initial visible sample refuse. Reset preserves the generation and tick fence; teleport/reactivation
placement remains an explicit host/controller operation followed by Reset and zero-time bootstrap.

The host supplies the same `CharacterState`, immutable PhysicsWorld and CharacterController across
Tick calls and serializes their use. Ready ticks stage an independent playback/history clone sharing
only immutable asset data, perform the real query/selection/inertial update, rotate the separate
clip-space root delta by the supplied finite yaw radians and submit it once to StandardCharacterMotor.
The mapping is `(cos(yaw)*x + sin(yaw)*z, y, -sin(yaw)*x + cos(yaw)*z)`; world units, handedness,
visual actor orientation and source feature/curve quality remain caller assertions. Yaw is sampled
per interval and is not an integrated orientation/root-rotation curve. External velocity contributes
only this tick's world velocity times seconds. No gravity, jump, planar command or resolved-velocity
feedback adds a second movement authority. Collision, ground/step and actual movement remain with
Runtime. A shortened movement advances accepted authored time and never queues its error for replay.

Ticks strictly increase, including holds and across Reset/Bind. Seconds must be finite, nonnegative
and at most the bound MotionMatchingConfig maximum_step_seconds (default1s), including holds. Zero
ready ticks may change visual selection but leave actor/motor motion untouched. Returned frames own
their vectors and survive later ticks/rebind/teardown. Top-level tick is the accepted owner tick;
animation.tick identifies the last actual playback sample. `world_root_motion`, clip_displacement
and movement are diagnostics of movement already submitted: consumers must not apply them again.
The actual animation pose root_motion stays zero and its visual root remains locked in place.

With ground_ready=false and an existing sample, Tick ignores the query entirely, does no matching/
pose/history update, preserves clip selection/time and original sample tick/palette, clears outgoing
root deltas/search/switch flags, clears motor velocity and reports StreamingPending without moving
or querying collision. It consumes only the owner tick; it accrues no root, external velocity,
search/hold/transition time or catch-up. Resume evaluates the current query/yaw over only its supplied
accepted interval. An invalid/unavailable query during a hold cannot cause hidden matching work.
All numeric state/time/yaw/velocity guards still apply before accepting the hold.

On query/math/controller refusal, actor, playback/history/selection/time, visible snapshot, motor
and accepted tick remain unchanged. The caller may retry that tick. Allocation exceptions propagate
before publication with the same preservation. The module allocates staging playback/history/output
copies and performs synchronous matching plus Runtime collision queries; admission/pose limits bound
work, not latency. No callbacks, jobs, asynchronous I/O, actor borrowing beyond the call or internal
thread is added. Code and external physics/controller lifetimes remain host-owned.

[Cloud validation](../../Tests/MotionMatching/character-runtime-validation.md) passed ✅ at `2e42e955`
in [manual Cloud Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701),260 required executions with zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/motion-matching-character-native-acceptance-2026-12-04.json) retains four successful jobs and
independently verified artifacts/source/recipe/JUnit/SDK identities. The two actual
client link modes exercise compressed playback/selection/interrupted history, streamed holds, yaw,
actual collision, single root authority, same-tick failure recovery and independently referenced
1,000-tick replay. All four regular profiles require12 actual configured optional/prerequisite/
Shipping/headless graph proofs (260 required executions total). Devices, production graph/event/
cook/catalogs, general root warping, GPU matching/quality and full MotionMatching/V2-M8 remain open.
The opt-in selected root rotation extension below has its own scoped cloud acceptance.


## Transactional authored event packets

Optional MotionMatching event tracks now return owning animation.events with the same accepted
selected root/pose interval. Their allocation/quota/query/pose work is staged before motor/actor
publication; actual motor refusal publishes no events or clock advance. A same-tick retry starts
from the unchanged interval. Accepted collision-shortened playback still reports authored events;
they are markers for host decisions, not proof of a physical hit or automatic gameplay effects.

Streaming holds explicitly clear copied prior-frame events without collection or backlog. Resume
collects only the next supplied interval. Reset/Bind/zero bootstrap do not emit skipped-prefix
events; strict owner ticks prevent method calls from consuming a tick twice. Output vectors remain
copyable owning data, so gameplay still owns dispatch/deduplication using tick/generation/clip/key/
relative cycle. There are no callbacks or side effects. The
[268-execution event gate](../../Tests/Animation/clip-events-validation.md) passed ✅ at `19de0903`
in [manual Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981), zero selected skips/failures/errors; production
state/graph/dispatcher/cook/catalogs, reverse events, GPU authority, devices/quality/full V2-M8 stay open.


## Consuming a baked CPU table

The optional MotionMatching feature baker produces the same owned schema/PoseSample inputs already
accepted by this character owner. Bind copies those values and the original clip assets; source
clips/baker/query construction buffers may be released afterward. Queries must use the same layout,
axes, units, horizon semantics and schema version. Baking never moves an actor, owns gameplay tags,
chooses yaw or adds a second root/event/clock authority. Existing streamed holds, inertial playback,
real motor/collision, incoming event packets, rollback and same-tick retry remain unchanged.

[Generated-feature character validation](../../Tests/MotionMatching/feature-bake-validation.md) passed ✅ 614 required executions at `de4a23dd` in
[manual Action 47509464366](https://github.com/jimlee1972/Nexora/actions/runs/47509464366), 390 regular plus 224 focused, zero selected skips/failures/errors.
Pure CPU models/limits passed two regular Linux clients and six Linux/Windows/macOS focused profiles;
both regular clients executed real generated-table/2048-character/physics replay. Headless stripping,
ten two-source matching graphs and 12 character graphs passed all four regular profiles; existing
GPU regressions/offline Metal remain separate. The
[source-bound receipt](../../Tests/Hardening/motion-feature-bake-native-acceptance-2026-12-05.json) retains ten artifact identities and 139
canonical source hashes (28 feature inputs). The test compares the complete table with an independent
NPS1-byte-derived analytic reference and drives actual matching/physics over 2048 ticks, plus wall
blocking/no error replay and query/motor refusal. Production cook/quality, physical performance,
GPU/root-rotation profiles and full MotionMatching/V2-M8 remain open.


## Source-matched baked packet admission

`BindBaked(..., clips, features, ...)` first requires the optional
[MotionFeatureBaker source metadata](../MotionMatching/README.md#portable-feature-packets-and-source-admission)
to match rig parents and actual pose/root/duration/loop assets, then calls the existing owning Bind.
It accepts baked and loaded NXMF1 tables. Failed compatibility/admission preserves generation,
last accepted tick, playback/history and motor state. Successful binding retains the same single
root-motion authority and copies all inputs; clips/packet owners can be destroyed. Events remain
validated by ordinary Bind and are intentionally independent of feature source stamps. All methods
remain allocating caller-thread work, externally serialized, with no implicit file I/O or jobs.
[Loaded-table character/physics validation](../../Tests/MotionMatching/feature-packet-validation.md)
passed ✅ 640 required executions at `58960fe6` in
[manual Action 47512838567](https://github.com/jimlee1972/Nexora/actions/runs/47512838567), 398 regular plus 242 focused, zero selected skips/failures/errors.
Eight CPU profiles passed independent separate-process byte/CRC/hash oracles; both regular Linux
clients passed loaded-table 2048 real character/physics replay. All four regular profiles retained
stripping/ten two-source matching/12 character graphs, and GPU regressions/offline Metal remained
separate. The [source-bound receipt](../../Tests/Hardening/motion-feature-packet-native-acceptance-2026-12-05.json) records ten artifact identities
and 141 canonical hashes (30 packet inputs).
Full Motion Matching and physical acceptance remain open.


## Observed visible-pose queries

The optional [MotionFeatureObserver](../MotionMatching/README.md#live-pose-observations-and-query-history)
can pack actual corrected visible local poses before the existing Tick. The host clones the observer,
captures a query on that clone, calls atomic character Tick, then publishes the clone only on success.
A rejected motor/pose/query step therefore consumes neither actor nor observation tick/history.
Streaming holds skip capture; explicit reset/teleport resets both owners and bootstraps zero time.
Observation time describes the supplied pose pair, independently of the next playback interval.
The host supplies model-space desired horizons, matching schema/generation and gameplay tags/yaw.
No second actor/motor authority or automatic navigation/action handoff is added. Owning observation
frames and the usual character frame survive producer/source teardown. Two-client actual loaded-table
[2048-step feedback/physics validation](../../Tests/MotionMatching/feature-observer-validation.md)
passed ✅ 658 required executions at `7fcea7cb` in
[manual Action 47515663604](https://github.com/jimlee1972/Nexora/actions/runs/47515663604), 404 regular plus 254 focused, zero selected skips/failures/errors.
Eight CPU profiles passed observer models/limits; both regular Linux clients passed actual loaded-table
2048 visible-pose feedback/character/physics replay and staged query/motor same-tick retry. All four
regular profiles retained stripping and ten two-source matching/12 character graphs. GPU regressions/
offline Metal remain separate. The [source-bound receipt](../../Tests/Hardening/motion-feature-observer-native-acceptance-2026-12-05.json) records ten
artifact identities and 142 canonical hashes (31 observer inputs).
Quality/production/physical/GPU/full V2-M8 remain open.


## Owned observation and character transaction

`MotionMatchingObservedCharacterRuntime::Bind(..., features, observation_seed, ...)` composes the
existing source-matched character and live observer into one owning runtime. The explicit seed is
validated local TRS and an initial query hint, not an applied pose or actor placement. Bind copies
all metadata/assets; source packets/clips/seed buffers may be released. Generation must increase.
Config maximum_step_seconds is at most1; Tick accepts0 or1e-6..1s within that bound, so an accepted
playback interval can always be consumed by the following observation. Bootstrap after Bind/Reset
requires a ready zero-time Tick. Tick borrows actor/physics/controller only for the call.

`Tick(state, trajectory_query, tick, seconds, yaw, ...)` stages independent observer and character
snapshots, captures from the prior actual corrected visible pose (or seed) with the prior accepted
ready interval, then runs the existing root-motion character/motor/collision. The new visible pose
is copied before any publication. Query/history/playback/event/motor/actor/tick changes commit
jointly only on success; refusal/allocation exceptions preserve everything for same-tick retry.
The caller supplies model-space horizon offsets and required/forbidden tags; the runtime owns the
observation history and its time interval. No second motor or transform authority is introduced.

Holds ignore trajectory/tags, skip capture and freeze playback/visible interval, returning no
observation; only the owner tick advances and motor velocity clears. Resume uses the preserved pose
pair, without catch-up. Reset(seed) validates/stages both histories and requires zero bootstrap,
retaining binding and tick fences. Successful Bind resets capture state but retains owner tick.
Clone explicitly owns independent observation/playback/motor/visible/tick state, sharing immutable
assets only. `MotionMatchingCharacterRuntime::Clone()` offers the raw character snapshot as well.
Returned optional observation and character frames own data through later reset/rebind/teardown.

[Owned transaction and actual character validation](../../Tests/MotionMatching/observed-character-validation.md)
passed ✅ 662 required executions at `9f0fcaa9` in
[manual Action 47518692637](https://github.com/jimlee1972/Nexora/actions/runs/47518692637), 408 regular plus 254 retained focused regressions,
zero selected skips/failures/errors. Both Linux clients passed actual loaded-table 2048-frame owned
observation/character/physics replay, independent scalar queries, whole-state rollback/same-tick
recovery and lifecycle/512-joint limits. Four regular profiles retained twelve configured one-source
integration/stripping graphs. Ten artifact identities and 143 canonical source hashes (32 owner
inputs) independently verified in the [source-bound receipt](../../Tests/Hardening/observed-character-native-acceptance-2026-12-05.json).
Focused CPU/GPU/offline Metal has separate scope and does not execute this Runtime owner.

All methods/destruction are caller-thread/non-reentrant and
externally serialized. Staging allocates/copies bounded rig/history/event data and performs existing
search/collision work; no realtime latency, jobs, I/O, GPU or navigation/action orchestration claim.
Formats, SDK/module graph and stable C ABI remain unchanged. Quality/physical/full V2-M8 remain open.


## Opt-in selected Motion Matching root rotation

The [selected-rotation contract and validation](../../Tests/MotionMatching/matched-rotation-validation.md)
adds default-false `MotionMatchingConfig::extract_root_rotation`. Bind copies compressed root rotations
into immutable bounded RootRotationTracks; `UpdateOriented` returns only the selected incoming local-right
interval and strips visual root rotation before transition/history/palette evaluation. The character
`TickOriented` applies it once to a finite unit host quaternion, with explicit yaw and actual collision
retaining independent translation authority. Zero, streaming hold and repeated clamped endpoints preserve
host quaternion bits. All fallible owning output preparation precedes actor/q/playback/motor/tick publication;
query/quota/math/allocation refusal supports same-tick retry. Reset/Bind keep tick fences and zero bootstrap.
Legacy signatures/default config retain visual-root behavior and reject mixed styles. The observed consumer
rejects this config until an explicit oriented observation contract exists. Query feature semantics remain
caller-authored; no automatic heading conversion is inferred.

Public C++ config/frame and nested frame/owner sizes change; rebuild C++ consumers together. Stable C ABI,
NPS1/NXMF1 formats/source stamps, Animation/math, module edges and root CMake remain unchanged. Existing
source stamps include compressed root quaternion bytes. The new mode inherits RootRotationTrack limits;
all inputs are owned, clones share only immutable bound data, and all calls remain synchronous, externally
serialized caller-thread work. No jobs, I/O, callbacks or GPU authority is added.

Native cloud validation passed ✅ at `0cb5e90c` in [manual Action 47683816580](https://github.com/jimlee1972/Nexora/actions/runs/47683816580): 1,604 required executions (1,200 regular + 374 focused + 30 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proof maps, recipes, JUnit/registries/logs, SDK/compiler identities and 437 canonical hashes (91 selected-rotation inputs) were independently verified. See the [source-bound receipt](../../Tests/Hardening/matched-rotation-native-acceptance-2026-12-06.json). Physical/Metal device/quality/performance,
observed oriented feedback, transactional MotionMatching World publication and full Motion Matching/M8
remain open; explicit host World publication in the process fixture is only a consumer witness.


## Transactional Motion Matching World publication

The [MotionMatching World integration](../../Tests/MotionMatching/matched-world-validation.md)
adds `MotionMatchingCharacterRuntime::TickWorld` to the existing optional Runtime bridge. It uses
oriented playback and an explicitly supplied World/root entity, actor, unit host quaternion and query.
The destination must exist, be parentless and have valid TRS. Preflight copies its transform without
retaining any entity/vector borrow. Actor position after actual collision and the accepted host
orientation replace only root position/rotation; destination scale, hierarchy, child local TRS,
sibling components and scene lifecycle are preserved. World keeps its existing normalized quaternion
representation; zero/hold/clamped-endpoint host quaternion bits remain untouched.

The same one playback clone, output/visible snapshots and motor staging are reused. Both ready and
streaming-hold paths prepare all fallible output work before existing `World::SetTransforms`, the last
fallible gate. Only no-throw owner/actor/q/tick publication and prepared optional return follow. World
lifecycle refusal or allocation failure preserves World plus owner/actor/q/history/clock/tick, allowing
the same tick to retry against an explicitly supplied live destination. Holds ignore the query and
freeze playback; a failed held World write must also preserve the old actor velocity/tick.

The host serializes owner/actor/World/physics access and owns their association and lifetimes. This is
a synchronous caller-thread transaction, not memory-atomic publication, physical angular collision,
SE(3) coupling or automatic yaw/navigation. Only parentless roots are supported; children use the
existing exact World affine resolution, including shear. No World clone, second root authority,
callback, job, persistent World pointer or GPU work is introduced. Public layouts, stable C ABI,
NPS1/NXMF1/source stamps, pure selection/math, module dependencies and root CMake remain unchanged.
The additive C++ entry point requires linking a matching rebuilt bridge.

Native cloud validation passed ✅ at `666e602a` in [manual Action 47687285152](https://github.com/jimlee1972/Nexora/actions/runs/47687285152): 1,625 required executions (1,206 regular + 386 focused + 33 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proofs, recipes, JUnit/registries/logs, SDK/compiler identities and 439 canonical hashes (93 World-publication inputs) were independently verified. See the [source-bound receipt](../../Tests/Hardening/matched-world-native-acceptance-2026-12-06.json). Existing selected-rotation acceptance
at `0cb5e90c` remains scoped to that source; its manual World fixture was not this transactional method.
Observed oriented feedback, non-root publication, physical/quality/performance/GPU matching and full
M8/GFX/parent remain open. Physical acceptance continues to be skipped by user instruction.


## Root-neutral observed Motion Matching

The [oriented observation contract and validation](../../Tests/MotionMatching/oriented-observation-validation.md)
adds default-false `MotionFeatureLayout::strip_root_rotation`. The baker and observer evaluate the
same hierarchical joint positions/velocities with only a validated root quaternion replaced by
identity. Root translation/scale, other joints, selected-joint ordering, finite differences and
caller-supplied model-space trajectory horizons retain their existing validation/meaning. Raw root
quaternions must be finite with norm above1e-12 before neutralization; invalid input is never hidden.
The existing two full rig endpoint evaluations per baked record and work quotas remain.

Default authored-root tables still encode exact legacy NXMF v1/flags0 bytes. Neutral tables explicitly
encode NXMF v2/flags1 using the same64-byte header and bounded payload equation. Load requires exactly
one of those pairs; unknown versions/flags, legacy reserved1, mutated v2/flags0, CRC/size/layout/source
errors refuse transactionally. Old readers safely refuse v2. Numeric PoseDatabase FNV/schema/sample
identity remains unchanged and does not authenticate the mode; packet bytes/variant identify layout
semantics and outer content verification remains responsible for authenticity. NPS1/source-stamp
algorithms and stable C ABI remain unchanged. The new C++ layout descriptor field requires rebuilding
C++ consumers even where padding happens to preserve its size.

Observed Bind requires root extraction to equal the baked/loaded layout mode before allocation.
`TickOriented` and `TickWorld` compose observation of the preceding visible pose over its retained
interval with actual selected playback/root rotation/motor work. Supplied unit host orientation and
explicit translation yaw retain independent authority; desired trajectories already use the bound
neutral model axes. No world-to-query heading conversion, rotation feature column or SE(3) physics
is inferred. Legacy Tick remains available with authored-root mode; cross-style calls refuse.

The existing two-level observer/character staging is retained. Visible pose/interval and the owning
optional result finish before the last fallible World.SetTransforms; inner TickWorld is deliberately
not used because it would publish before outer preparation. Ready or held World/allocation/query/
quota/motor failure preserves scene/observer/character/actor/q/history/clock/both fences. Holds ignore
invalid query, freeze observation/visible interval and clear root/events without catch-up. Seed reset,
newer bind, zero bootstrap, strict ticks, independent Clone and owning output survive source teardown.
All calls remain synchronous, externally serialized, without callbacks/jobs/I/O/GPU or persistent
World/entity borrows. Pure selector/Animation math/Runtime writer/module graph/root CMake remain.

Native cloud validation passed ✅ at `fd75c391` in [manual Action 47693449727](https://github.com/jimlee1972/Nexora/actions/runs/47693449727): 1,646 required executions (1,212 regular + 398 focused + 36 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proofs, recipes, JUnit/registries/logs, SDK/compiler identities and 441 canonical hashes (95 oriented-observation inputs) independently verified. See the [source-bound receipt](../../Tests/Hardening/oriented-observation-native-acceptance-2026-12-06.json). Previous source123 World acceptance
and earlier legacy feature acceptance stay scoped to their receipts. Non-root/general production,
GPU/quality/performance/physical/full M8/GFX and parent remain open; physical acceptance stays skipped.
