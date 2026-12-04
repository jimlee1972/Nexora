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
No file loading/cooking, feature baking, root orientation, learned matching or asset signing is inferred.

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
