# CPU motion matching playback contract

`Nexora::MotionMatching` is an optional CPU composition of Animation and PoseSearch, enabled with
`NEXORA_ENABLE_MOTION_MATCHING=ON` (default OFF). Both underlying modules retain their Foundation-only
boundaries. Runtime acquires no reverse dependency. Disabling either prerequisite, Shipping
Minimal/Dedicated or headless forces this feature OFF, removing its target/source. Shipping Full
supports explicit ON with Monolithic linkage. No new SDK, graphics, job or ML dependency is added.

`MotionMatchingRuntime::Bind(generation, skeleton, parents, inverse_bind, clips, schema, samples,
config, root_translation)` owns all input storage. It validates one nonzero skeleton with 1–512
parent-before-child joints and affine inverse-bind matrices using CharacterPoseRuntime. A strictly
newer nonzero generation identifies each complete asset replacement; failed binds preserve the live
model, playback and history. At most32 unique nonzero clip IDs and64MiB aggregate encoded pose bytes
are admitted. Each clip must own matching-joint compressed poses and a built RootTranslationTrack
whose duration defines uniform frame timing from frame0 to frameCount−1. Root translation is
independently authored, not inferred from animated pose roots.

The owned PoseDatabase retains its existing256-dimension/65,536-sample limits, canonical ordering,
weighted squared cost and exact-tie policy. Every clip must have at least one sample and every
sample must reference an admitted clip/time. Nonlooping times include the duration; looping times
must be strictly below it to avoid duplicate seam identities. Schema/features, selected joints,
axes, trajectory horizons, metadata tags, loop seam quality, skeleton/pose compatibility and curve
correspondence are trusted authoring assertions. Database fingerprints identify canonical feature
data, not pose/curve bytes or security signatures; generation scopes the full owned asset set.
No file loading/cooking, automatic query orientation, learned matching or asset signing is inferred.
Opt-in selected root orientation is specified below.

`Update(query, tick, seconds)` returns an owning MotionMatchingFrame. First Update after successful
Bind or Reset must have zero seconds to bootstrap a pose without dropping movement. Successful
ticks strictly increase, including across Bind/Reset. Invalid query/schema/constraints/time,
no eligible match, root/palette overflow or failed transition returns nullopt without consuming a
tick, replacing selection, advancing any clock or changing history. Standard allocation exceptions
may propagate before publication. Reset drops selection/correction/history but preserves the last
accepted tick and binding. Use it for teleport/seek/reactivation; the next zero-time sample may
select another pose but cannot emit a displacement.

The first query searches the canonical database. Later ticks score the authored feature sample
nearest the current playback time (cyclic distance for loops; earlier key on exact ties). This is
a discrete continuation approximation, not feature extraction from the continuously blended pose.
Search runs at the configured interval using accumulated accepted playback seconds (default1/30s).
An ineligible continuation tag forces an immediate search. Eligible playback retains its clip/time
until the minimum hold expires (default0.15s) and a candidate improves weighted squared cost by
strictly more than the configured absolute margin (default0.05 in schema cost units). A candidate
in the same clip within the cyclic continuation window (default0.1s) continues playback instead of
seeking backward every query. Forced tag switches bypass cadence/hold/improvement/window gates.
No eligible candidate rejects the whole update, allowing the host to hold and retry at the same tick.
Search/hold timers saturate at60s. Configured search/hold/window/transition durations are0–60s;
a nonzero transition must be at least1e-6s. Step bound is1e-6–60s (default1s). Seconds must be finite,
nonnegative and within the chosen step bound. A paused zero-time tick does not accrue search/hold time.

On switching, the new clip starts at the selected sample time. Only the interval from that new start
to start+seconds contributes root displacement; skipped source/target origins never become movement.
Otherwise the existing clip advances. Nonloop clocks clamp at the endpoint; looping clocks retain
bounded local phase, while RootTranslationTrack extracts all crossed loop displacement for this
interval (its1,000,000-cycle bound still applies per update). Uniform compressed TRS sampling maps
phase/duration to frameCount−1; authored seam differences remain visible unless a switch correction
is active. A switch does not synthesize events or traverse skipped clip events.

CharacterPoseRuntime produces the real in-place local joints and CPU global×inverse-bind palette.
A nonzero transition uses its visible outgoing pose, including an interrupted correction, and samples
the new target backwards by the previous positive step when history exists and that interval is
representable (loop wrapping is explicit; nonloop before-zero uses zero residual velocity). Existing
principal-rotation branch/history policies apply. Zero-time visual changes invalidate history through
that consumer. Transition deadlines remove all residual correction. Disabling transitions uses the
new target directly. Visual blend corrections never alter the separate root track.

`clip_displacement` is clip-space data only. The returned pose's `root_motion` is always zero and its
root is locked to the bound reference. Gameplay owns coordinate/yaw conversion, motor/controller
application, streaming/collision readiness, packet reuse prevention and gameplay events. Frame tick
and generation allow the host to gate consumption; calling Update again at the same tick cannot
produce a second packet. Gate Update before advancing while host streaming is unavailable; a later
collision-shortened movement must not be replayed as catch-up. The module never owns or mutates an
actor. The optional native test consumer explicitly feeds output to Runtime SkinningPalette and
StandardCharacterMotor; this test linkage adds no module dependency.

All methods/getters are single-caller-thread-only, non-reentrant and externally synchronized.
Work is synchronous: each search is O(samples×dimensions), continuation lookup is O(log samples),
and pose sampling/history/matrix construction is O(joints) with allocations and staged copies.
Admission copies and validates bounded assets. Counts/cadence bound work, not wall time; no hard
latency, lock-free, GPU performance or motion-quality claim is made. Output vectors own their data
and survive later updates/rebind/destruction. Public C++ consumers must rebuild; no stable C ABI is added.

✅ [Native selection/playback/history/root/motor validation](../../Tests/MotionMatching/motion-matching-validation.md)
passed in both selected Linux client link modes at `43180c58`; all four profiles passed
the ten configured graphs (132 total required executions).
GPU matching/pose sampling, production feature cook/schema/catalogs, marker/event/state-graph and
streaming adapters, root rotation/warping, locomotion quality and complete Motion Matching/V2-M8
acceptance remain open. Existing separate CPU warp and character contracts keep their accepted scope.


## Owning playback snapshots and Runtime composition

`Clone()` returns an independent owned playback/history/cursor/tick snapshot sharing only immutable
validated assets. Reset/Update/Bind on either owner never mutate the other; snapshots keep assets
alive after original owner/rebind destruction. Allocation exceptions leave the original unchanged.
It has the same caller-thread/non-reentrant contract and copies bounded joint/history state; it
adds no actor borrowing or implicit rollback. Existing Bind/Reset tick-fence and update semantics
are unchanged. The optional higher-level [MotionMatchingIntegration](../MotionMatchingIntegration/README.md)
uses staged clones to compose actual motor/collision/streaming holds without a reverse dependency.
Its [260-execution cloud gate](../../Tests/MotionMatching/character-runtime-validation.md) passed ✅
at `2e42e955` in [manual Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701), zero selected skips/failures/errors;
production event/state/cook, GPU, quality and full Motion Matching remain open.


## Owned selected-interval event data

A MotionMatchingClip may own an optional Animation ClipEventTrack. Its built duration and looping
flag must match the authored root curve and clip exactly; absent tracks preserve event-free behavior.
Existing32-clip limits plus4,096 keys per track bound extra authored storage. Bind owns the keys,
and Clone shares them only through immutable asset data. Config maximum_events_per_update defaults
to256 and must be1–4,096. Failed asset/config admission preserves live generation/playback/history.

Ready Update collects only `(selected_start,selected_start+seconds]`, clamped for nonloops. A switch
uses its new selected sample time, skipping old clip and new target prefixes. Bootstrap/reset/
zero-time selection do not synthesize events. Loop seam-zero keys emit once at each crossed seam;
nonloop duration keys emit only on first arrival. Inertial/outgoing poses and GPU visual clocks add
no second event authority. Event overflow or allocation/query/root/pose failure publishes no clock,
history, tick or partial event packet. The same tick may retry with a valid smaller interval.

Returned MotionMatchingFrame.events owns key/payload/time/cycle values, scoped by its generation,
clip and accepted tick. The host owns actual dispatch, deduplication and effects; returned data can
be copied and is not a single-use capability. Event payload schema/versioning, gameplay transition
semantics, state-graph/event dispatcher/cook/catalogs are separate work. The
[268-execution native gate](../../Tests/Animation/clip-events-validation.md) passed ✅ at `19de0903`
in [manual Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981), zero selected skips/failures/errors.


## Bounded CPU feature baking

`MotionFeatureBaker` explicitly prepares the existing PoseDatabase layout from admitted
MotionMatchingClip assets. It stays in this optional module, now two implementation sources;
Animation/PoseSearch remain Foundation-only, Runtime gains no reverse dependency, and there is no
new SDK/module/stable C ABI or file/cooked/fingerprint encoding. Existing Bind/Update behavior and
caller-supplied tables remain available. Root curves may be explicitly prepared with Animation's
BuildFromPoseStorage; neither this baker nor playback silently infers missing root authority.

Build borrows the rig/clips/tag masks only during the synchronous call. It validates a single
parent-before-child root at joint zero, 1..512 rig joints, 1..32 unique clips and at most 64 MiB encoded
pose bytes. Existing duration, root-track and optional event metadata must be valid for playback.
The owned layout selects 1..32 unique joints in a deliberate order starting with zero, 0..16 finite
strictly increasing horizons in(0,60] seconds, and a finite backward difference step in[1e-6,1].
The schema version is nonzero with exactly 6×joints+3×horizons weights (at most240), finite/nonnegative
and at least one positive. Units, axes, root orientation, semantic schema version, rig identity,
horizon/query correspondence and per-clip tags remain host/authoring assertions.

The baker samples the actual compressed local TRS and reuses CharacterPoseRuntime with identity
inverse binds and root translation locked to zero, yielding in-place global joint positions.
Authored rotation, nonuniform scale and the hierarchy affect those positions; no heading alignment,
retargeting, rotation features or physical inference is added. Backward pose time wraps for loops
and holds the first pose before a nonloop starts; the divisor remains the chosen fixed step.
Feature order is selected root-relative XYZ positions, their root-relative XYZ velocities, then
root-translation offsets at each future horizon. Future offsets unwrap loops or clamp nonloops;
existing one-million-cycle/finite-output root guards apply and may refuse an incompatible source.
Authored loop seam discontinuities are preserved rather than repaired or smoothed.

Each uniform compressed frame produces a record, excluding the last duplicate-time loop endpoint;
a single-frame pose produces one record and still uses its supplied independent root curve.
PoseSample time is float32: timestamps that round outside the permitted clip interval move down
one float ULP, and pose/root features evaluate at that **stored** time. Duplicate/nonfinite keys
refuse. This keeps the generated records admissible to the existing real playback owner even when
the double duration is not exactly float32. The existing PoseDatabase canonicalizes clip/time/data
and fingerprints the weighted table; the fingerprint does not authenticate source assets/layouts.

Limits admit 1..65536 total samples and at most 8388608 complete joint endpoint evaluations, default
2097152. A successful bake evaluates current/backward full rigs once per record, exactly
2×samples×rig-joints, checked before decoding; this is a logical work quota, not milliseconds.
Rig validation, root queries, allocations, database copying/sorting and caller storage are additional.
Temporary pose/matrix vectors and staged/new/previous tables coexist. Build is allocating caller-
thread preparation with no jobs, callbacks, I/O, waits or GPU. Failed admission/evaluation or an
allocation exception preserves the entire old owner and its borrowed views. Successful Build
replaces layout/schema/data and copied rig/source compatibility metadata; moves leave an unbound
source. No compressed pose payloads, root keys, event tracks or borrowed rig/clip buffers are retained.

Samples/Schema/Layout borrow immutable output through the next successful Build/Load, move or destruction.
ExtractQueryFeatures checks layout counts and finite1e-6..1-second observation intervals, removes
**each observation's own root origin**, then uses the same feature extractor. Thus whole-actor
translation does not become joint-relative velocity. The host maps both observations into the same
orientation/units and supplies already root-relative desired offsets at the stored horizons.
Methods and destruction require external caller serialization. A matching runtime copies the
schema/samples/assets at Bind, so it may outlive this baker and the original input buffers.

[Analytic, capacity and actual character validation](../../Tests/MotionMatching/feature-bake-validation.md)
passed ✅ 614 required executions at `de4a23dd` in
[manual Action 47509464366](https://github.com/jimlee1972/Nexora/actions/runs/47509464366), 390 regular plus 224 focused, zero selected skips/failures/errors.
Pure CPU models/limits passed two regular Linux clients and six Linux/Windows/macOS focused profiles;
both regular clients executed real generated-table/2048-character/physics replay. Headless stripping,
ten two-source matching graphs and 12 character graphs passed all four regular profiles; existing
GPU regressions/offline Metal remain separate. The
[source-bound receipt](../../Tests/Hardening/motion-feature-bake-native-acceptance-2026-12-05.json) retains ten artifact identities and 139
canonical source hashes (28 feature inputs). Production feature cooking/asset formats,
orientation/rotation features, quality/training, GPU baking/search, physical/performance and full
Motion Matching/V2-M8 remain open.


## Portable feature packets and source admission

`Encode(limits)` returns owning NXMF1 bytes; `Load(bytes, limits)` stages a fully validated owned
layout/schema/table with copied rig/source descriptors. The [packet contract and validation](../../Tests/MotionMatching/feature-packet-validation.md)
define little-endian fields and whole-packet CRC32. No filesystem, SDK or automatic cook is introduced.
Limits are1..64MiB and1..65536 samples; lowering either is supported, raising hard bounds refuses.
Decode checks counts/exact size before allocation, validates hierarchy/layout/schema/source/time rules,
rebuilds the canonical PoseDatabase and checks its fingerprint. Unknown versions, trailing bytes,
malformed data and exhausted bounds refuse atomically. Allocation exceptions propagate before
publication; failed Load preserves prior views and provenance. `IsLoaded()` identifies successful
Load, whose `JointEvaluations()` is zero. No claimed bake work is serialized; a subsequent successful
Build restores actual endpoint work provenance.

Build copies parent indices and sorted source descriptors: ID, duration, looping, FNV-1a64 of complete
NPS1 bytes and RootTranslationTrack::Fingerprint() of canonical curve keys/duration. These bounded
byte/key scans are additional to the endpoint work quota. `MatchesSources` compares parent metadata
and source sets independent of input clip order, rejects duplicate IDs and bounds source pose bytes
to64MiB before hashing. It allocates nothing and shares the external caller serialization contract.
Compatibility fingerprints/CRC detect accidental mismatch/corruption without authentication or
asset signing. Load alone cannot verify actual source correspondence.

`MotionMatchingRuntime::BindBaked(..., clips, features, ...)` requires Schema and matching sources
before the existing owning Bind. The optional character owner exposes the same admission. Baked
and loaded tables are supported; failure preserves generations/ticks/playback/motor state. Existing
raw Bind retains its prior authoring assertions. Events do not contribute feature values/source
fingerprints; ordinary Bind still validates them. Inverse binds/root reference, semantic joint names,
coordinates, layout/query/schema meaning and locomotion quality remain host responsibilities.
Bind copies inputs and may outlive both packet and clips. NXMF1 is a new optional format; NPS1,
PoseDatabase encoding, module graph and stable C ABI are unchanged. passed ✅ 640 required executions at `58960fe6` in
[manual Action 47512838567](https://github.com/jimlee1972/Nexora/actions/runs/47512838567), 398 regular plus 242 focused, zero selected skips/failures/errors.
Eight CPU profiles passed independent separate-process byte/CRC/hash oracles; both regular Linux
clients passed loaded-table 2048 real character/physics replay. All four regular profiles retained
stripping/ten two-source matching/12 character graphs, and GPU regressions/offline Metal remained
separate. The [source-bound receipt](../../Tests/Hardening/motion-feature-packet-native-acceptance-2026-12-05.json) records ten artifact identities
and 141 canonical hashes (30 packet inputs).


## Live pose observations and query history

`MotionFeatureObserver` produces owning queries from actual local TRS observations plus caller
root-relative desired offsets. `Bind(generation, parents, clips, features)` source-matches a baked
or loaded packet and owns its rig/layout/schema identity without retaining table/clip payloads.
`Observe(poses, trajectory, tick, seconds)` evaluates a staged in-place global hierarchy and packs
selected relative positions, measured relative velocities and desired horizons in the existing
feature order. Rotation/nonuniform scale are evaluated; no orientation normalization is inferred.

The first capture after Bind/ResetHistory requires zero time. Later intervals are zero or1e-6..1s;
zero-time captures emit zero velocity and replace the baseline for later positive time. Strictly
increasing capture ticks survive ResetHistory and successful newer-generation Bind. Any refusal or
allocation exception preserves history/tick/layout views. Output generation/schema/tick/features
own their storage; `frame.Query(required,forbidden)` borrows the frame vector. Keep that frame alive
through query use. Layout borrows through successful Bind/destruction; frames outlive the observer.

The owner is noncopyable/nonmovable; `Clone()` explicitly snapshots independent metadata/history/tick
for staging with fallible actor work. Publish the observed clone only after the character Tick
succeeds. Holds need no new observation; the host supplies the actual interval between visible poses
and explicitly resets on teleport/seek. Model axes, schema/horizon meaning, output generation gating,
yaw/observation cadence and actor authority remain host responsibilities. All methods/destruction
are caller-thread/non-reentrant and externally serialized. Bind hashes bounded source data; Observe
copies a bound empty evaluator, evaluates at most512 joints and produces at most240 features, owning
at most32 prior points. Clone copies bounded metadata/history, not the full table. Work allocates
without jobs/waits/I/O/GPU or latency guarantees. Formats/module boundaries/stable C ABI are unchanged.
[Independent observation/history and actual visible-pose character validation](../../Tests/MotionMatching/feature-observer-validation.md)
passed ✅ 658 required executions at `7fcea7cb` in
[manual Action 47515663604](https://github.com/jimlee1972/Nexora/actions/runs/47515663604), 404 regular plus 254 focused, zero selected skips/failures/errors.
Eight CPU profiles passed observer models/limits; both regular Linux clients passed actual loaded-table
2048 visible-pose feedback/character/physics replay and staged query/motor same-tick retry. All four
regular profiles retained stripping and ten two-source matching/12 character graphs. GPU regressions/
offline Metal remain separate. The [source-bound receipt](../../Tests/Hardening/motion-feature-observer-native-acceptance-2026-12-05.json) records ten
artifact identities and 142 canonical hashes (31 observer inputs).
Quality/production/physical/GPU/full V2-M8 remain open.


The optional higher-level [owned observed character](../MotionMatchingIntegration/README.md#owned-observation-and-character-transaction)
composes this observer with actual playback/motor in one staged transaction. It owns the prior visible
pose/interval, accepts only desired horizons/tags per tick and publishes captures only after successful
movement. The standalone observer/raw query APIs retain their contracts for custom consumers.
[Owned character acceptance](../../Tests/MotionMatching/observed-character-validation.md) passed ✅ 662 required executions
at `9f0fcaa9` in [manual Action 47518692637](https://github.com/jimlee1972/Nexora/actions/runs/47518692637) (two actual Linux owner profiles);
this adds no reverse dependency or format/SDK change.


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
