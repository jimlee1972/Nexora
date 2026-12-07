# V2-M8 portable animation contract

`NexoraAnimation` is optional (`NEXORA_ENABLE_ANIMATION_V2`) and depends only on Foundation.
OFF removes its target and source; Shipping Minimal, Shipping Dedicated, and headless profiles
force OFF. Shipping Full supports Monolithic linkage. Runtime, AI, Renderer, and PoseSearch do
not link it implicitly. External gameplay integrations must use the existing stable C ABI bridge;
this C++ API is not a new plugin ABI.

`AnimationPoseStorage::Build` copies frame-major local TRS poses with a fixed joint order. It
requires 1–512 joints, 1–4096 frames, at most 1,048,576 samples, finite components, positive scale,
and nonzero quaternions. It normalizes rotation using double intermediates and chooses a stable
quaternion hemisphere; equivalent q/-q and signed zero produce identical bytes. Translation and
scale use per-joint min/max bounds with unsigned 16-bit quantization; normalized rotations use
four signed 16-bit coefficients. The per-sample payload is 20 bytes versus 40 bytes for float TRS;
bounds cost 48 bytes per joint, so short clips can cost more than uncompressed storage. Uniform
sample timing and skeleton identity belong to the caller's asset metadata. Scale cannot reflect
or collapse a joint. This is a CPU representation; no GPU upload or shader format is implied.

The serialized format is explicitly little endian, without native struct padding: a 16-byte
header (`NPS1`, uint32 format version 1, uint32 joint count, uint32 frame count), then 12 float32
bounds per joint (min XYZ translation/scale, max XYZ translation/scale), then frame-major samples
(3 uint16 translation, 4 int16 XYZW quaternion scaled by 32767, 3 uint16 scale). Bounds are
IEEE-754 binary32. `Load` validates version, budget, exact size, finite ordered bounds, positive
scale bounds, and near-unit quantized quaternion norms before publishing owned storage. This
format has no security digest; bundle verification remains an outer boundary.

`Sample(frame)` takes a finite fractional frame in `[0, FrameCount()-1]`; it does not wrap or
clamp invalid input. Translation and scale interpolate linearly with double intermediates,
and rotation uses shortest-arc slerp. Quantization error for each scalar channel is bounded by
half its range / 65535 plus float rounding; decoded rotations are normalized. Sampling returns
owned poses. Failed builds and loads preserve previous data, including when loading a borrowed
view of the object's own bytes. Moved-from storage is empty and safely reusable.

`PoseRetargeter` owns source/target local bind poses and explicit one-to-one joint mappings.
Parent arrays must be topologically ordered (`-1` root, otherwise an earlier joint); each mapped
child requires its source parent to map to its target parent, and roots map to roots. Unmapped
target joints retain their target bind pose. Mappings are sorted by target index, so input order
does not alter application. The rotation alignment is target bind rotation × inverse source
bind rotation. Apply aligns source local translation displacement into target bind axes, scales
it by an explicit positive translation ratio, applies the source rotational displacement, and
scales by the source/target bind-scale ratio. Source and target use the same units and axis
convention; this local mapping supports authored compatible hierarchies. Different topology,
IK/end-effector preservation, automatic name matching, twist distribution, and animation graph
integration require separate adapters. Invalid or overflowing poses fail without a partial result.

`SyncGroup` owns up to 256 looping clip clocks, each with up to 256 optional named markers.
`SetMembers` copies and validates the complete input before replacement: nonzero unique clip IDs,
finite positive durations, times in `[0, duration)`, finite nonnegative weights, and either zero
markers or at least two. Marker times are strictly increasing in that same interval; names are
nonempty and unique within a clip. Invalid replacement leaves the previous group unchanged.
Membership replacement resets clocks to the supplied times; weight updates preserve clocks.

`Update(seconds)` advances the highest-weight member using its own duration. Equal weights select
the lowest clip ID; zero-weight members still receive follower samples, while an all-zero group
returns `nullopt` without advancing. Ticks are finite and nonnegative. Large finite deltas are
reduced before addition to avoid overflow. Output is an owning vector sorted by clip ID. Compatible
marker layouts have the same unique names in the same cyclic order, allowing a different first
marker. Followers interpolate between the leader's bounding markers, including the wrap segment.
Missing or incompatible layouts use normalized loop phase, reported by `marker_synced=false`.
Only followers report marker synchronization. Leadership changes start from the new leader's last
synchronized clock; they do not reset its phase. No previous clip is sampled for synchronization.
Clock math uses doubles; repeatability assumes the same floating-point environment, not bitwise
replay across arbitrary CPUs. Exact marker boundaries use the outgoing segment.
Updates perform O(members × markers) matching and allocate the output plus a leader metadata copy;
callers budget this synchronous work. Validation also checks duplicate names pairwise. Marker name
byte length is caller-owned authoring policy; the limits bound counts, not total string bytes.

The group produces visual sample times only. Callers own clip metadata, group membership, weight
policy, blend evaluation, and event/root-motion authority. It never loads clips, mutates transforms,
or dispatches events. Runtime does not link Animation implicitly: a consumer explicitly links both,
selects a clip with `AnimationGraph::Play`, then passes its synchronized time to
`AnimationGraph::Synchronize` and samples with `Update(0)`. The graph uses float times; consumers
must convert into its valid interval (rounding to duration requires wrapping to zero). Non-looping
clips are outside this group contract. Marker authoring/editor tools remain future work.

`SynchronizedPoseGraph` owns compressed clips and a `SyncGroup`, returning an owning local TRS
pose plus canonical clip-clock diagnostics. All clips must share one nonzero caller-defined
skeleton ID and joint count/order; the ID is an authoring assertion, not automatic hierarchy
validation. `SetClips` validates before replacement, copies clip storage, and bounds aggregate
samples to 1,048,576 as well as the group's 256-clip limit. Source objects may then be destroyed.
Uniform frames map `[0, duration]` to `[0, FrameCount()-1]`; the last frame is the authored loop
endpoint. Seam continuity is the caller's responsibility (normally repeat the first pose at that
endpoint); a one-frame clip is constant. No implicit endpoint synthesis or temporal smoothing occurs.

After marker synchronization, positive-weight clips sample their compressed poses. Translation
and positive scale use a normalized weighted sum with double intermediates. Each joint's rotations
are aligned to the current leader's quaternion hemisphere, summed by weight, and normalized
(weighted nlerp, not multiway slerp). Clip-ID order makes accumulation independent of input order.
Changing the leader can change the hemisphere reference for widely separated rotations; this is
not inertialization. The existing local retargeter can consume the resulting complete TRS pose.
Weight changes preserve clocks; all-zero weights pause. Failed clip replacement, weight change,
or update preserves live state. Updates stage clocks and publish them only after all pose sampling
and output allocation succeeds. Work is synchronous O(clips × joints), plus marker matching;
clip decompression and metadata/output allocation occur each tick. These are visual local poses,
without transform application, hierarchy evaluation, gameplay events, or root-motion extraction.
Runtime's translation graph remains a separate consumer API; no Runtime link or C ABI is added.

`InertialPoseBlend` adds finite-duration visual TRS correction. `Begin(outgoing, incoming,
duration, velocities)` owns offsets for 1–512 joints; both spans must have the same authored joint
order. Offsets retain source/target channel anchors to avoid cancellation at the start.
Translation offset is outgoing minus incoming, scale offset is the difference of natural
logarithms, and rotation offset is the shortest principal rotation vector of outgoing rotation ×
inverse incoming rotation (radians, in the joint's parent-local axes). Quaternions are normalized;
their norm must exceed 1e-12. Nonfinite channels, nonpositive scales, invalid duration/counts, or
overflowing duration-scaled velocity or a nonzero velocity product rounding to zero reject Begin
without replacing a live transition.

Optional `JointInertialVelocity` values are derivatives of those residual coordinates per second:
translation, relative rotation vector, and log scale. Rotation-vector derivatives are not world
angular velocities. Empty velocity input means zero residual velocity. History estimation, branch
handling near the principal rotation's pi boundary, and policy for interruption belong to the
consumer; use the current visible outgoing pose when beginning another transition. The class
does not sample an outgoing clip after Begin. A synchronized compressed graph can supply its
incoming local TRS poses without adding a Runtime dependency.

For normalized time u=t/duration, correction is offset × A(u) + velocity × duration × B(u),
where A=(1-u)^3(1+3u+6u²) and B=u(1-u)^3(1+3u). This preserves initial residual position and
velocity, with zero initial residual acceleration; position, velocity, and acceleration reach
zero at the deadline. Update applies the correction to the current incoming pose, exponentiating
rotation/log-scale corrections. It is a velocity-aware quintic inertial blend, not a crossfade.
Nonzero velocity can overshoot; no monotonicity or joint-limit guarantee is made. A collapsed or
unrepresentable reconstructed scale/translation rejects the entire update without advancing time.

Ticks must be finite and nonnegative. Large ticks saturate at the deadline without overflow;
double-clock precision applies to tiny increments. Output owns its normalized, canonical local
poses. `Active()` reports the transition clock; completion passes through the current target
without residual correction. After Begin, joint count remains fixed until `Reset()`, which also
enables validated passthrough before another Begin. Updates allocate O(joints) output and stage
elapsed time until all joints succeed. No events, root motion, transforms, jobs, or callbacks are
produced. This primitive alone provides no history or gameplay policy; the explicit CPU consumer
below supplies history/interruption policy without adding a Runtime dependency.

`CharacterPoseRuntime` is an explicit CPU character consumer of local TRS poses, including
`SynchronizedPoseGraph` output. `Bind` copies one nonzero skeleton identity, 1–512 topologically
ordered parents with exactly one root at index zero, finite affine inverse-bind matrices, and a
reference root translation. Skeleton identity and authored inverse-bind correctness remain caller
assertions. It returns owned in-place joints and row-major `global_pose * inverse_bind` matrices,
compatible with Runtime's `SkinningPalette::Upload` through an explicit consumer that links both
modules. No implicit Runtime dependency, GPU upload, hierarchy mutation, or new C ABI is introduced.

`BeginTransition` always starts at the last visible corrected pose, including during an active
transition. Two positive-time visible samples enable finite-difference residual velocity in
translation, principal relative rotation-vector, and log scale. The caller supplies the new target
at those same two sample times; empty previous-target input explicitly selects zero residual
velocity. A principal rotation-vector difference exceeding pi resets that joint's rotational
velocity to zero, preserving its translation/scale history rather than inventing a full-turn spike.
Velocities are float values; invalid or overflowing estimates reject the transition without
replacing a live blend. The target's previous sample is never inferred from an unrelated state.

`Update` stages blend time, history and complete CPU matrix evaluation before publishing. Invalid
TRS, skeleton mismatch, matrix overflow or invalid tick/root displacement leaves state unchanged.
An unchanged zero-time sample preserves history; a changed zero-time pose invalidates its velocity
history. `ResetHistory` drops correction and samples for teleports, seeks and reactivation. Bind also
resets; the first subsequent sample suppresses movement, so callers normally bootstrap with a
zero-time sample before advancing. Root translation is locked to its bound reference in both
history and output. Explicit caller-authored world root displacement is forwarded once after the
initial sample; nonzero displacement at zero time is rejected. This consumer does not extract clip
root curves, unwrap loop displacement, rotate it into world axes, select states, or issue events.
Those decisions belong to the authoritative gameplay/clip-clock owner.

`RootTranslationTrack` is a separate owned authored translation curve, independent of corrected
visual pose history. `Build` copies 2–4096 finite clip-space keys, strictly increasing from exactly
zero to the declared 1e-6–86400-second duration. Failed admission preserves the previous track;
allocation failures use standard C++ exceptions. `Displacement(begin,end,looping)` linearly samples
the keys and returns an owned finite float vector. Times are nonnegative, finite, monotonic,
unwrapped doubles; nonlooping intervals must lie within the clip, while looping permits at most
1,000,000 cycles from clip start. The end-minus-start curve value supplies each complete cycle,
so a nonzero authored origin is never added again at a seam. Zero-length intervals return zero;
invalid times, an unbound/moved-from track or overflowing displacement return nullopt. Absolute
cycle positions are not accumulated; work is two binary searches, independent of crossed loops.

The caller owns the authoritative clock, seeks/reverse-play policy, and conversion from clip axes
to world axes. First bootstrap `CharacterPoseRuntime` with zero time, then supply each extracted
world displacement once to its `Update` and the character motor. Seek/teleport/reactivation starts
a new interval and resets visible history; the curve has no mutable sampling cursor. Explicit compressed extraction is described below; the ordinary Build path never infers a pose source.
Root rotation, collision feedback, clip events, serialization/cooking and GPU work remain separate. Objects are caller-owned and
externally synchronized. `animation.v2_m8_root_translation_track` passed the selected Linux
Modular/Monolithic native profiles on main `6401bd55`, including the optional translation-window
cases below; see [acceptance scope](../../Tests/Animation/root-translation-validation.md).

`RootTranslationWarp` optionally consumes a copied track, a positive-length unwrapped-clock
window, looping policy, two finite world endpoint positions and a fixed yaw around +Y in radians
(`x'=cos(yaw)*x+sin(yaw)*z`, `z'=-sin(yaw)*x+cos(yaw)*z`). At binding, it freezes the difference
between desired world endpoint displacement and rotated authored displacement. Sampling returns
rotated authored delta plus that error multiplied by the difference of clamped smoothstep weights
`u*u*(3-2*u)`. The correction is zero before the window, complete after it, and has zero added
velocity at each window edge. Sampling across edges or multiple loops preserves the cumulative
correction; splitting an interval gives the same displacement within floating-point tolerance.
Authored key velocity discontinuities are unaffected. Once the window ends, subsequent deltas
resume the rotated authored curve; there is no repeated target correction or teleport.

`Bind` copies/validates before publication; rejected input preserves the previous binding.
Allocation failure throws; invalid sampling and nonfinite/overflowing float output return nullopt.
An unbound or moved-from object cannot sample. Like the track it is caller-owned, externally
synchronized and has no advancing cursor, transform mutation, callbacks or I/O. Target and yaw
remain frozen until a successful rebind; the caller owns interruption continuity and resets.
Feed its world delta through the same bootstrapped character consumer/motor path. The ideal
uncollided trajectory reaches the target; collision-limited actual movement remains authoritative.
Rotation-track warping, moving-target tracking, collision adaptation, character root-rotation integration,
production graph/event/cook integration and complete Motion Warping acceptance remain open.

`RootTranslationWarp::Retarget(seconds, actual_world_position, new_world_target)` explicitly
replaces only the remaining translation window, retaining its original deadline and yaw. The
anchors are copied double-precision XYZ values; absolute world placement is never narrowed to
float. At the supplied time, the previous correction derivative becomes the new cubic Hermite
starting tangent. The new correction starts at zero, ends at the difference between desired and
remaining rotated authored displacement, and has zero added velocity at the deadline. Retarget emits no
instantaneous displacement; requested correction velocity remains continuous across repeated target
updates. Absolute anchor correspondence remains a host assertion; authored curve
key velocity discontinuities, actual collision velocity, acceleration and jerk remain unaffected.

Retarget is caller-driven, synchronous and externally serialized with sampling. It accepts only
finite times in the current window [start,deadline), finite anchors/coefficients and a remaining
endpoint displacement representable by the float root-motion channel. Failure preserves the old
binding, including allocation exceptions. Each accepted call copies the owned curve (up to 4096 keys);
its admission samples the remaining interval with the existing binary-search bound. Interior
displacement overflow remains a sampling refusal. Success retires earlier sampling/seek times and replaces the owning curve state; a fresh
Bind restores older intervals and zero initial tangent. The window cannot extend, reverse or reset
its deadline. Same-time updates retain the tangent and replace the target without accumulating
old errors. The host supplies actual placement for collision rebasing, target cadence and speed/
acceleration limits. Neither a target tracker nor automatic obstacle avoidance is inferred.
C++ object layout changes require a rebuild; NPS1 bytes and the stable C ABI remain unchanged.
[Retarget/actual motor validation](../../Tests/Runtime/retargeted-character-runtime-validation.md)
passed ✅ both selected Linux client link modes at `d2ed047e` in
[manual Cloud Action 47311977574](https://github.com/jimlee1972/Nexora/actions/runs/47311977574); all four profiles passed 194 required
executions with zero skips/failures/errors. See the
[source-bound receipt](../../Tests/Hardening/retargeted-warp-native-acceptance-2026-12-04.json).
Full production/rotation/GPU warping and graph/event/cook gates remain open.

`animation.v2_m8_character_pose_runtime` checks residual history, moving target velocities,
interruption, pi policy, matrix pivots, identity, overflow and reset rejection. The explicit
`animation.v2_m8_character_motor_integration` reference drives compressed marker-synchronized
Idle/Walk/Run poses into CPU skinning palettes and `StandardCharacterMotor`, with root-motion
authority, teleport/reactivation resets and repeatable fixed-input replay. See
[CPU character acceptance](../../Tests/Animation/character-runtime-acceptance.md).

The optional higher-level [AnimationIntegration owner](../AnimationIntegration/README.md) now
combines a frozen translation warp, this CPU pose consumer and the actual Runtime character
motor. It stages owning output/actor/clock state, keeps accepted tick identity across seek/reset,
freezes time and visual history on StreamingPending, and reports collision-limited movement
without replaying error. ✅ Selected Linux native validation passed in both client link modes; see
[the source-bound compressed-pose/physics evidence](../../Tests/Runtime/warped-character-runtime-validation.md).
Animation and Runtime retain their independent dependencies. Full production Motion Warping,
GPU, moving-target/collision adaptation and graph/event/cook gates remain open.


Objects are caller-owned, synchronous, externally synchronized, and have no threads, callbacks,
filesystem I/O, gameplay events, root-motion authority, or transform mutation. Allocations use
standard C++ exception behavior; validation failures return false/nullopt. `Bytes()` borrows
storage until successful replacement, move, or destruction. Builds/loads and view access must
be serialized with sampling. Copying owns a separate byte buffer.

`animation.v2_m8_pose_storage_retarget` checks 8,192 round-trip poses, interpolation, compression
size, canonical bytes, finite extremes, malformed/truncated input, transactional rejection,
move safety, parent mapping, bind-axis rotation, displacement ratios, and overflow rejection.
`animation.v2_m8_marker_sync` verifies marker/wrap interpolation, cyclic layouts, normalized
fallback, stable leadership, weight switches, transactional rejection, tick partitioning, bounded
capacity, and extreme finite clocks. `animation.v2_m8_sync_group_graph` drives two Runtime graphs
through wrap and leader switches while checking visual poses and zero seek root motion.
`animation.v2_m8_synchronized_trs_graph` checks marker-driven compressed sampling, TRS blending,
rotation hemisphere handling, input ownership/order, leadership switches, pause, failed-state
preservation, aggregate sample budgets, finite extremes, and retarget consumption.
`animation.v2_m8_inertial_pose_blend` checks initial pose/velocity, dense independent polynomial
references, short-arc and antipodal rotations, moving target and compressed-graph consumption,
pause/partition/deadline behavior, transactional rejection, numeric extremes and joint budgets.
See [inertial blend acceptance](../../Tests/Animation/inertial-blend-acceptance.md).
`build.animation_profiles` inspects all eight Animation implementation sources, the optional
AnimationIntegration source and actual dependency/stripping graphs in eight profiles. Acceptance is limited to compressed storage,
explicit local retargeting, portable marker synchronization, and synchronized compressed TRS
blending. See [TRS graph acceptance](../../Tests/Animation/pose-graph-acceptance.md).
Full production GPU skinning/pose sampling, motion
warping, production state-machine/event adapters, clip root-motion extraction, marker authoring/editor/cook integration,
and full production Motion Matching remain open;
V2-M8 and overall V2 completion are not claimed. See [marker synchronization acceptance](../../Tests/Animation/sync-group-acceptance.md).


The optional higher-level [CPU MotionMatching owner](../MotionMatching/README.md) now composes
this compressed sampling/history/palette path with PoseSearch selection, bounded playback policy
and independent root intervals. Animation retains its Foundation-only boundary and no Runtime or
PoseSearch dependency. ✅ [Native selection/playback/motor validation](../../Tests/MotionMatching/motion-matching-validation.md)
passed both selected Linux client link modes; full production Motion Matching/GPU/authoring/event gates remain open.


The optional higher-level [GpuSkinning](../GpuSkinning/README.md) now packs CharacterPoseRuntime
palettes and explicit mesh influences into a bounded native compute pass with inverse-transpose
normals and owning GPU output. Animation remains Foundation-only; authored root motion and gameplay
authority stay separate. ✅ [Native validation](../../Tests/GpuSkinning/gpu-skinning-validation.md)
passed four Vulkan/DX12 software profiles; two macOS profiles passed C++/offline Metal compilation. GPU pose sampling, general rendering/cook/authoring and full V2-M8 remain open.

The optional [compressed local GPU sampler](../GpuSkinning/README.md#compressed-local-pose-sampling)
now selects two unchanged NPS1 samples and decodes/interpolates TRS in native compute, retaining
Animation's Foundation-only boundary. Its output owns a local-pose GPU buffer; hierarchy/palette,
blending/history/graph/root-motion authority do not move implicitly. [Native CPU-oracle validation](../../Tests/GpuSkinning/pose-sampling-validation.md)
passed ✅ four Vulkan/DX12 software profiles and two macOS C++/offline Metal profiles at `81356b76`
in [manual Cloud Action 47348668579](https://github.com/jimlee1972/Nexora/actions/runs/47348668579),274 required executions with zero selected skips/failures/errors.
Physical/Metal device/performance, general GPU animation integration and full V2-M8 remain open.

The optional [GPU hierarchy/deformation chain](../GpuSkinning/README.md#gpu-sampled-hierarchy-deformation)
now consumes actual GPU sampled local TRS and authored static inverse binds, producing hierarchy,
normal palettes and skinned vertices with explicit native buffer barriers and no production CPU
readback. Its explicit root translation preserves this CPU owner's in-place policy; gameplay/root
motion, history/blend/graph authority remain separate. [Native CPU-oracle validation](../../Tests/GpuSkinning/animated-skinning-validation.md)
passed ✅ four Vulkan/DX12 software profiles and two macOS C++/offline Metal profiles at `618845e2`
in [manual Cloud Action 47353748438](https://github.com/jimlee1972/Nexora/actions/runs/47353748438),286 required executions with zero selected skips/failures/errors.
Physical/Metal-device/performance, general animation/draw/cook and full V2-M8 remain open.

The optional [masked two-pose GPU blend](../GpuSkinning/README.md#masked-two-pose-gpu-blending)
now linearly blends translation/positive scale and uses the two-way weighted nlerp rotation family
before GPU hierarchy/normal/deformation. Exact effective endpoints preserve selected GPU pose bits.
This does not port SynchronizedPoseGraph's multiway leader/marker/clocks or this layer's inertial
history/root-motion authority. [Actual native CPU/endpoint/vertex validation](../../Tests/GpuSkinning/pose-blending-validation.md)
passed ✅ four Vulkan/DX12 software and two macOS C++/offline Metal profiles at `7a88a944` in
[manual Cloud Action 47360616659](https://github.com/jimlee1972/Nexora/actions/runs/47360616659),298 required executions, zero selected skips/failures/errors.
Full graph/retarget/additive/physical/Metal-device/performance and V2-M8 remain open.


Optional [synchronized GPU playback](../GpuSkinning/README.md#synchronized-two-clip-gpu-playback)
now consumes this layer's existing SyncGroup marker/phase/leader clocks and owning compressed
PoseGraphClip inputs to drive the two-clip GPU sampling/blend/hierarchy/deformation chain. Animation
remains Foundation-only; the optional consumer owns its clips/masks/clocks and publishes time only
after successful native dispatch, without CPU pose decoding. Gameplay/history/root-motion/events
and the general SynchronizedPoseGraph remain separate. [Native playback validation](../../Tests/GpuSkinning/synchronized-skinning-validation.md)
passed ✅ at `4e4fa04b` in [manual Cloud Action 47365459774](https://github.com/jimlee1972/Nexora/actions/runs/47365459774),308 required executions,
zero selected skips/failures/errors. Four software Vulkan/DX12 and two macOS C++/offline Metal
profiles passed; full graph/retarget/additive/physical/Metal-device/performance and V2-M8 remain open.


The optional higher-level [MotionMatchingIntegration owner](../MotionMatchingIntegration/README.md)
composes existing compressed playback/history with actual Runtime root-authority motor/collision
and explicit streamed holds, without adding an Animation dependency. Its
[cloud validation](../../Tests/MotionMatching/character-runtime-validation.md) passed ✅ at `2e42e955`
in [manual Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701):260 required executions, zero selected skips/failures/errors.
Production graph/event/cook, root orientation/warping, GPU quality/devices and full V2-M8 stay open.


## Bounded authored clip events

`ClipEventTrack` owns up to4,096 keys with unique nonzero uint64 key IDs and opaque uint64 payloads.
IDs identify authored keys, not event types; multiple keys may carry the same payload. Build copies
input, canonicalizes signed zero and sorts by local seconds then key ID. Duration has the same
1e-6–86400s bounds as RootTranslationTrack. All times are finite and nonnegative; looping keys must
be strictly before duration, while nonloop keys may equal it. Invalid rebuild or allocation failure
preserves the old track. Empty built tracks are valid and differ from unbuilt duration0.

`Collect(begin,end,maximum_events=256)` returns owning records only for `(begin,end]`. Begin is a
normalized local time:0<=begin<duration for loops,0<=begin<=duration otherwise. End is finite, at
least begin, at most duration for nonloops or duration*1,000,000 for loops. Nonloops do not silently
clamp. Output cap must be1–4,096. Loop zero keys occur at the next crossed seam; no event occurs at
the starting point, bootstrap or an unchanged clock. Occurrences follow cycle, authored time then
key-ID order. Timestamp comparisons use double `fma(cycle,duration,key.seconds)`; elapsed_seconds is
that value minus begin. Boundary division is checked against those actual occurrence timestamps.
Cycle is relative to this interval's normalized begin, not a persistent playback epoch.

Collection pre-counts bounded output before allocation or iteration of full cycles; exceeding the
cap rejects the entire collection with nullopt and never truncates a prefix. At most two partial
cycles plus the output-bounded full-cycle keys are visited. Empty million-cycle intervals return
without a per-cycle loop. Results retain copied ID/payload/local time/elapsed/cycle values beyond
source mutation/destruction. The class has no clock cursor, event callback, actor mutation, jobs,
I/O or gameplay authority. Methods and borrowed inputs are caller-serialized; allocation exceptions
propagate. Copy owns its data. There is no new dependency, SDK, file format or stable C ABI.

Optional MotionMatching tracks derive events from the selected accepted pose/root interval. The
Runtime owner stages their publication with actual collision/motor and suppresses repeated hold
packets; gameplay owns dispatch and uses frame tick/generation/clip/key/cycle for consumption policy.
[Native cloud validation](../../Tests/Animation/clip-events-validation.md) passed ✅ at `19de0903`
in [manual Cloud Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981):268 required executions, zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/clip-events-native-acceptance-2026-12-04.json) retains four successful jobs and
independently verified ZIP/source/recipe/JUnit/SDK/stripping identities. Production state/graph/event dispatch/cook/catalogs, reverse events, GPU
gameplay authority, devices/quality and full V2-M8 stay open.

## Bounded masked additive CPU pose layers

`AdditivePoseMixer` binds a nonzero caller-authored skeleton identity and1..16 layers in explicit
composition order. Each layer owns a unique nonzero ID, unchanged compressed AnimationPoseStorage,
a complete same-order reference TRS pose, and an optional per-joint mask. Empty masks mean one;
otherwise exactly1..512 matching joints with finite mask values in[0,1] are required. All clips,
references and masks are copied before binding publication. Up to1,048,576 aggregate stored joint
samples are admitted. Invalid binds retain the old binding; allocation exceptions occur before
publication. Copies own independent data, copy assignment stages first, and moves leave the source
unbound. Skeleton identity, joint ordering and reference-pose correspondence remain host assertions.

Evaluate consumes a finite valid base pose plus up to16 unique layer sample records. Records give
ID, fractional frame coordinate in[0,FrameCount-1], and finite weight in[0,1]. Unknown/duplicate IDs,
wrong skeleton/counts or invalid coordinates/weights refuse even at zero weight. Unlisted layers
are inactive. Record order cannot reorder the authored layer list; local rotations need not
commute. Base/reference/sample TRS require finite values, strictly positive scales and quaternion
norm>1e-12. Results own normalized canonical poses; quaternion sign uses positive first nonzero
W,Z,Y,X component, including the principal rotation's exact pi tie.

For each joint, effective weight is layer weight times mask. Translation adds weight*(sample-ref).
A fixed five-term compensated product/sum expansion preserves small values when large anchors
cancel. Parent-local rotation left-composes the shortest principal power of sample*inverse(ref)
onto the current base. Scale multiplies by the weighted sample/reference ratio using logarithms;
identity and exact replacement scale anchors bypass avoidable endpoint rounding. Every layer's
intermediate pose must remain finite/float-representable with positive reconstructed scales; an
invalid/overflowing/collapsed result rejects the entire output rather than truncating layers. Zero
mask/weight passes base translation/scale through unchanged. Float output rounding still applies.
Principal rotation branches are explicit; no temporal angle unwrapping, joint limits or monotonic
visual path guarantee is inferred. Large rotation deltas, layer order and masks are authored policy.

The mixer has no cursor, playback clock, jobs, callbacks, root extraction, events, hierarchy or
Runtime dependency. Evaluate is const over immutable bound assets; concurrent readers require
external exclusion from Bind/assignment/destruction. Allocation and sampling are bounded by the
configured layers/joints, not a hard wall-time guarantee. Feed the resulting local pose into the
existing CharacterPoseRuntime or optional WarpedCharacterRuntime before history/inertial and
matrix evaluation. BeginTransition targets, including previous target history, must use the same
layered target policy. CharacterPoseRuntime still locks root translation to its bound anchor;
authored root displacement passes through the one existing motor independently of visual layers.

[Additive/native character validation](../../Tests/Animation/additive-pose-validation.md) passed ✅280
required executions at `504f588e` in [manual Action 47423679904](https://github.com/jimlee1972/Nexora/actions/runs/47423679904), zero selected skips/failures/
errors. The [source-bound receipt](../../Tests/Hardening/masked-additive-pose-native-acceptance-2026-12-04.json) retains four successful jobs,
eight selected source hashes and independently verified ZIP/source/recipe/JUnit/SDK/proof identities. All four profiles require actual nine-source/
eight-profile Foundation-only Animation graphs and stripped target evidence; only enabled clients
execute additive/motor code. NPS1 bytes, prior APIs and the stable C ABI are unchanged. GPU additive,
production state-machine/clock/event/cook/authoring integration, device/performance and full M8 gates
remain open. This does not extend the separate256-joint GPU blending ABI.


## Compressed root translation extraction

`RootTranslationTrack::BuildFromPoseStorage(duration, poses)` explicitly derives an owning track
from joint-zero translations in an admitted NPS1 pose storage. Uniform frames include both clip
endpoints. Two or more frames produce one key per frame; a single frame produces two identical
endpoint keys and zero displacement. The source has no frame-rate metadata: the caller supplies
the same finite 1e-6..86400-second duration used by its visual consumer. Joint-zero identity,
clip units/axes, authored seam quality and skeleton correspondence remain caller assertions.

The method decodes the actual quantized integer frames through the existing CPU sampler, then
uses the existing piecewise-linear track and unwrapped-loop displacement contract. It never
subtracts a compressed absolute origin into actor placement, changes source bytes, resamples the
source to a different rate, extracts root rotation/scale or derives displacement from corrected
visual pose history. Complete-cycle deltas remain end-minus-start and the existing one-million-
cycle/output-finiteness guards apply. The resulting track feeds existing translation warps or
an explicitly selected character root authority without another sampling cursor or movement owner.

Failed admission preserves the old track. Allocation exceptions propagate before publication.
This is allocating Bind-time CPU preparation: up to 4096 compressed frames, 512 joints and the
existing 1,048,576-sample source bound; the sampler decodes all joints for each integer frame.
Temporary sampled vectors and staged/existing key storage are additional memory. It adds no
module/SDK/dependency, serialized NPS1/curve format or stable C ABI change. Existing callers need
no behavioral opt-in; public C++ consumers rebuild for the added method/clip source field.

[Compressed extraction and real character validation](../../Tests/Animation/compressed-root-validation.md)
passed ✅ 596 required executions at `3f511c21` in
[manual Action 47505459492](https://github.com/jimlee1972/Nexora/actions/runs/47505459492), 384 regular plus 212 focused, zero selected skips/failures/errors.
Both Linux clients executed actual extraction/character replay; both headless profiles retained
Animation stripping and all four passed eight configured profile graphs. Existing GPU regressions
and macOS compilation/offline Metal passed separately. The
[source-bound receipt](../../Tests/Hardening/compressed-root-native-acceptance-2026-12-05.json) retains ten independently verified artifact identities
and 121 canonical source hashes (20 extraction inputs). Root rotation/rotational warping, reverse policy,
authoring/cook, GPU root extraction, physical/performance and full V2-M8 remain open.


`RootTranslationTrack::Fingerprint()` supplies canonical v1 little-endian FNV-1a64 identity of
owned duration/keys (signed zero normalized), or0 when unbuilt. It allocates nothing and retains no
source data; it uses the same caller serialization as the track. The optional higher-level
[feature packet](../../Tests/MotionMatching/feature-packet-validation.md) uses it for compatibility,
without changing NPS1, curve interpolation or adding authentication. Packet CPU/source/process regression passed ✅ 640 total required executions at `58960fe6`
in [manual Action 47512838567](https://github.com/jimlee1972/Nexora/actions/runs/47512838567); device/performance and full V2-M8 remain open.

## Authored and compressed root rotation tracks

RootRotationTrack owns2..4096 copied RootRotationKey entries with strictly increasing finite times
from exactly0 to duration1e-6..86400seconds. Finite quaternions with norm>1e-12 are normalized in
double precision, rounded to float, then canonicalized by first nonzero W/Z/Y/X positive with
positive zeros. Adjacent keys interpolate along the shortest arc; exact half-turn ties follow that
canonical key hemisphere. Build and copy assignment stage ownership before publication; invalid
input or allocation failure preserves the previous complete track. Move between distinct objects leaves an unbound source.
Fingerprint hashes version1/duration/count/canonical normalized time-quaternion bytes in little-
endian FNV-1a; source identity only, without new NPS1 serialization/signing/cooking/ABI promises.

BuildFromPoseStorage synchronously samples joint0 at each actual uniform compressed frame endpoint;
one frame produces stationary keys0/duration. It preserves the input NPS1 and owns its extracted
curve across source replacement/destruction. Bind-time decoding/allocation may visit up to1,048,576
samples; do not perform it on a latency-sensitive tick. Invalid source/duration or failure preserves
the previous binding. Animation keeps its existing9sources/Foundation-only dependencies; no module,
SDK, reverse dependency, stable C ABI or NPS1 change. Implementation extends RootTranslationTrack.cpp.

Delta(begin,end,looping) is an allocation-free immutable unit quaternion, expressed for local right
multiplication: next_orientation=current_orientation*delta. With S(t)=inverse(Q0)*Q(t) and
C=S(duration), its unwrapped orientation is Q0*C^cycle*S(phase). Delta removes the initial authored
orientation and composes noncommuting cycles in order: inverse(S(begin))*C^crossed_cycles*S(end).
Times must be finite/nonnegative/monotonic; nonloops end<=duration and loops end<=duration*1,000,000.
Equal admitted times yield identity. Two key searches and at most20 binary-power steps bound work
independently of crossed cycles. Output orientation does not retain spin winding/angular velocity.
Copy/move/invalid/noexcept sampling and canonical signed-zero/large quaternion policies are explicit.

Host serializes mutation/sampling and owns world-axis conversion, root-motion clocks, seeks,
teleports, character current orientation/scale and once-only application. No automatic actor mutation,
visual root-rotation stripping, translation rotation/SE3 composition, collision response, event/
state authority, target-rotation warping, IO/callbacks/jobs or GPU upload is inferred. Applying the
extracted rotation while retaining the same visible root rotation can double-apply it; the host must
explicitly choose its in-place pose/orientation policy. Existing translation-only consumers remain.

[Root rotation validation](../../Tests/Animation/root-rotation-validation.md) passed ✅1400 required executions at `a36b573d` in
[manual Action 47641863751](https://github.com/jimlee1972/Nexora/actions/runs/47641863751):1146regular+254focused, zero selected skips/failures/errors.
Both Linux client link modes passed3new native cases:2048analytic yaw intervals,2048noncommuting
split/ordered-cycle compositions, million-cycle endpoint,2048independent raw signed NPS1 quaternion
interval references/actual compressed joint0/source bytes unchanged/owning copy-move/fingerprint/
single-frame stationary curves. Limits passed4096keys/maximum1,048,576compressed samples/minmax
duration/million cycles/invalid-time-quaternion-norm bounds/noalloc refusal-sampling-fingerprint,
post-rounding canonical hemisphere/signed zeros/huge quaternion normalization, complete Build/
extraction/copy assignment allocation sweeps preserving whole source/duration/fingerprint/delta.
1024compiled-producer scenarios matched independent Python3x3rotation matrices/Rodrigues shortest-
arc interpolation/integer matrix powers/absolute orientation intervals, noncommuting axes/loop seams/
million cycles/equal-negative-reversed-overlimit clocks, unit canonical full quaternion/null refusal,
raw NPS1 magic-version-joint-frame-totalbytes/signed root coefficients and independently authored
canonical normalized float-key FNV identities. Animation9Foundation-only sources/bridge3/eight actual
target/source stripping/no-reverse graphs remain; headless native scope is graph/stripping only.
Ten ZIP metadata/digests/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact proofs/shared
actual compiler identities and404canonical hashes(23inputs)/five source controls independently
verified in the [source-bound receipt](../../Tests/Hardening/root-rotation-native-acceptance-2026-12-06.json). No new SDK/module/dependency/stable C ABI/NPS1.
No local configure/compiler/codegen/native execution. Root-rotation native scope is Linux clients;
Windows/macOS focused regressions are separate. Host owns clock/axes/current orientation/once-only
apply/in-place visible-root policy; no actor/motor/world mutation, translation-SE3/target warp,
collision/events/IO/jobs/GPU implicit. Runtime orientation/visual-root integration/rotation warping/
SE3/GPU/reverse/winding/nonLinux/physical/production/full V2-M8 and parent remain open.

## Frozen root rotation target windows

RootRotationWarp optionally owns a copied RootRotationTrack and a fixed positive-length unwrapped
window[B,E]. Both endpoints must lie in the inherited nonloop/million-cycle clock domain. The host
supplies world_start/world_target orientations for those window endpoints, finite norm>1e-12;
double normalization accepts large finite float coefficients without overflow. Bind validates all
input and samples before source copy, then publishes only no-throw moves/scalars. Invalid input or
allocation failure preserves the entire previous source/window/correction. Copy owns its source;
move between distinct objects leaves the old owner unbound. Serialize mutation/sampling externally.

Let A(t)=source.Delta(0,t), with authored initial orientation removed. Freeze the shortest canonical
left correction L=A(B)*inverse(world_start)*world_target*inverse(A(E)). Sample the orientation path
P(t)=Slerp(identity,L,w(t))*A(t), w=u*u*(3-2*u), u=clamp((t-B)/(E-B),0,1). Delta(begin,end) returns
inverse(P(begin))*P(end) as a local right-multiplied unit quaternion; the window-end orientation is
world_target when world_start truly corresponds to B. A left correction is required: wholly before/
after the window it cancels from local deltas, so these intervals delegate the exact authored delta
without replaying correction. Smoothstep adds zero correction angular velocity at the two edges;
authored key velocity discontinuities, acceleration/jerk and host speed limits are unaffected.

Sampling is immutable/noexcept/allocation-free, with two source samples/at most40 binary-power
steps independent of crossed cycles. Inherited finite nonnegative monotonic time bounds apply;
equal valid times yield identity, unbound/moved-from/invalid intervals yield nullopt. WindowBegin/
WindowEnd return0 when unbound; SourceFingerprint owns no borrowed views and identifies only the
source curve, excluding window/target, so it is not a complete binding identity or authentication.
Targets remain frozen between explicit Bind/Retarget/RetargetContinuous calls; see the rebasing
contracts below for retired clocks and the explicit C0/continuous policies.

The host owns current world orientation/anchor correspondence/clock/seek/teleport/once-only apply,
visual root-rotation stripping, scale/axis conversion and collision policy. No actor/world/motor
mutation, translation SE3 coupling, events/selection, angular speed limit, automatic retargeting,
IO/jobs/callbacks/GPU or target tracking is inferred. The standalone track remains unchanged.
Animation keeps9Foundation-only sources/bridge3/eight target-source stripping/no-reverse graphs;
implementation extends existing RootTranslationTrack.cpp, no SDK/module/C ABI/NPS1 changes.

[Rotation warp validation](../../Tests/Animation/rotation-warp-validation.md) passed ✅1406 required executions at `72651d85` in
[manual Action 47644806452](https://github.com/jimlee1972/Nexora/actions/runs/47644806452):1152regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048noncommuting interval/split compositions, world deadline
target alignment, exact authored before/after increments/no target replay, vanishing added edge
angular velocity, frozen source after caller replacement/owning copy-move/identity-halfturn/actual
compressed root rotations. Limits passed noalloc source-window-quaternion-clock refusals/metadata-
sampling, complete Bind/copy allocation sweeps preserving whole source-window-correction responses,
huge finite quaternion norms/4096keys/million-cycle window/smallest positive double window.
1024compiled-producer scenarios matched independent Python3x3matrices/Rodrigues/integer powers/
left-correction path inverse-interval oracle, full unit canonical quaternion/null results/world
endpoint target/exact outside quaternion values/binding metadata/independent canonical-key FNV/raw
NPS1 magic-version-joint-frame-length-signed root coefficients, including invalid bindings/zero
targets/equal-negative-reversed-overlimit clocks/singleframe/million-cycle halfturn. Animation9
Foundation-only sources/bridge3/eight actual stripping/no-reverse graphs retained; headless checks
graph/stripping only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact proofs/shared
compiler identities and407canonical hashes(26inputs)/five controls independently verified in the
[source-bound receipt](../../Tests/Hardening/rotation-warp-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution, no new
SDK/module/dependencies/C ABI/NPS1. Native warp scope Linux clients; Windows/macOS focused separate.
Host owns current orientation/anchor correspondence/clock/once-only apply/visible-root stripping/
SE3-collision-speed policy; no actor-world-motor mutation/automatic retarget/events/IO/jobs/GPU.
Runtime orientation/visible-root integration/SE3/dynamic retarget/GPU/nonLinux/physical/production/
full V2-M8 and parent remain open.

## Oriented character runtime with one-time root rotation

OrientedCharacterRuntime optionally composes the existing WarpedCharacterRuntime with an owned
RootRotationWarp and normalized reference local root quaternion. Bind stages copied sources,
skeleton/reference/history reset before publishing; invalid input/allocation failure preserves the
old owner. Accepted tick identity survives Bind and Seek. Curves/poses/skeleton/units/world anchors
must correspond by host assertion. Copy owns all history/curves; clone matching CharacterState and
world orientation separately. Strong copy assignment stages a complete owner. Move between distinct
objects resets source metadata to unbound(Time0/no LastTick). No actor/orientation storage is retained.

Tick takes host-owned CharacterState and finite unit world quaternion(norm within1e-5). It computes
candidate clip time/rotation interval/canonical positive-time orientation and bounded<=512 copied
pose input before the existing Tick's final fallible gate. Original raw root quaternion must be
finite/nonzero before replacing only its local rotation with the bound reference; other TRS/schema/
matrices still validate through the existing pose consumer. Incoming and previous transition targets
use that same stripping policy, so visible-root rotation/history never reapply the authored turn.
Child pose/inertial residuals/scales/palette remain ordinary CPU output. The old primitive/APIs stay.

After the existing motor/pose/actor Tick succeeds, only statically proven no-throw frame moves,
scalar orientation publication and optional return remain. Validation/allocation failure preserves
actor/orientation/pose-motor history/clock/tick; retry may reuse the same tick. This is all-or-nothing
caller-thread publication, not concurrent atomic memory: serialize all owner/actor/orientation access.
No whole owner/4096-key source copy is introduced per Tick. Successful positive ready ticks right-
multiply the root rotation exactly once; output world_rotation matches the host orientation and
root_rotation is consumed metadata, not a second application command. Translation root motion is
also already applied by the existing motor. World axes/yaw of translation are not rotated again.

Bootstrap and post-seek/rebind require a zero-second Tick. Zero-time updates preserve actor and
orientation exactly; missing collision streaming consumes a tick but freezes clip time/visible
pose/orientation, clears velocity and accumulates no catch-up turn. Seek validates both source
clock domains but never teleports or realigns world placement/orientation. Host owns anchor
correspondence after seeking/teleport. RetargetTranslation explicitly changes only the copied
translation window using actual actor position; rotation stays frozen. BeginTransition retains the
existing visible interruption/velocity history policy with a constant local root rotation.

The controller's Y-up capsule is unchanged. Collision limits translation while accepted rotation
continues on its own authored clock; no angular rigid-body collision, SE3 coupling, dynamic rotation
retargeting, gravity/events/state selection, GPU/IO/jobs or World mutation is implicit. The explicit
World SetTransforms reference publishes resolved position/orientation while preserving scale; it is
a separate host transaction, not part of Tick rollback. Existing9Foundation-only Animation sources/
3bridge sources/eight stripping/no-reverse graphs/C ABI/NPS1 remain. Implementation extends
WarpedCharacterRuntime.cpp without a new module/SDK/dependency.

[Oriented character validation](../../Tests/Runtime/oriented-character-validation.md) passed ✅1412 required executions at `ad96a66a` in
[manual Action 47649358340](https://github.com/jimlee1972/Nexora/actions/runs/47649358340):1158regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed pose/translation-rotation warp/motor-floor
ticks, independent raw NPS1 root yaw/translation references, once-applied world orientation and
visible root-in-place matrices, owning palettes/copy-move/streaming hold/no catch-up/zero-time/
transition-interruption/seek-rebind fences, actual wall and explicit World publication preserving
position/quaternion/scale. Limits passed512joints/513refusal, invalid-unit/raw-root/matrix-overflow/
actual motor-overflow rollback, complete Bind/Tick/transition/copy allocation sweeps with whole
actor/orientation/history/clock/fence rollback and same-tick retry matching pristine owner,
normalized root reference/translation-only retarget/lost positive clock increments.
1024compiled-producer scenarios4096observations matched independent Python3x3matrices/Rodrigues/
integer-power root path and raw NPS1 root coefficients/child TRS decoder: consumed interval delta/
world orientation, root-in-place/full child CPU skinning palettes, analytic actual-motor positions/
hold clocks/tick IDs/exact zero-time/deadline targets/full scaled actual World matrices.
Animation9Foundation-only sources/bridge3/eight actual stripping/no-reverse graphs retained;
headless graph/stripping only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/all retained-new exact
proofs/shared compiler identities and412canonical hashes(37inputs)/five source controls verified
in the [source-bound receipt](../../Tests/Hardening/oriented-character-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution;
no new SDK/module/dependency/stable C ABI/NPS1. Native oriented-character scope Linux clients;
Windows/macOS focused regressions are separate. Host serializes state, owns matching actor/
orientation copies, anchor/seek placement and explicit World publication as a separate transaction.
Y-up capsule unchanged; collision-limited translation and accepted rotation remain independent.
Rotation retarget/SE3/angular physics/production graph-cook/GPU/nonLinux/physical/production/full
V2-M8 and parent remain open.


## Explicit active rotation target rebasing

RootRotationWarp::Retarget(seconds, actual_world_orientation, world_target) explicitly rebases
the remaining window, retaining the owned source and original deadline. Require a bound track,
finite clock at/after the latest window start and before its deadline, and finite quaternions of
norm>1e-12; normalize safely in double. Let A(t)=source.Delta(0,t). Recompute the shortest canonical
LEFT correction L=A(seconds)*inverse(actual_world_orientation)*world_target*inverse(A(deadline)).
The new smoothstep correction starts at identity, so there is no immediate turn; future local
right-multiplied deltas reach the copied target at the original deadline when host anchor/axis/
units assertions hold. Repeated same-clock calls replace the target; no queued corrections accrue.

All validation and math precede scalar publication. Retarget is noexcept/allocation-free and never
copies the owned source keys; refusal preserves the whole binding. WindowBegin and MinimumTime
become seconds; WindowEnd and source-only fingerprint remain unchanged. Earlier Delta intervals,
including equal retired times, are refused. Bind resets MinimumTime to0 and restores the original
source domain; copies own the rebased binding and moved-from instances remain unbound. C++ consumers
must rebuild for the extended class layout; the stable C ABI/NPS1/module graph remain unchanged.

OrientedCharacterRuntime::RetargetRotation(actual_unit_world_orientation, target) applies this
policy at its current accepted Time. Current orientation must be finite/unit within1e-5; target
uses the primitive normalization contract. No actor/orientation, translation warp, tick, clock,
motor/visible pose/inertial history or World state is mutated. Retarget may replace the latest
target while StreamingPending at frozen Time; holds/zero-time updates preserve exact orientation
and resume without catch-up. Earlier Seek fails before altering history; Bind restores the source
clock domain while retaining the accepted tick fence and zero-time bootstrap requirement.

This provides C0 orientation continuity. Added angular correction starts from zero velocity after
each successful rebase; prior correction angular velocity is not preserved. Hosts own angular
velocity/acceleration/speed policy, target cadence/current-orientation correspondence/teleports and
external serialization. Translation and rotation Retarget calls are separate transactions. The
Y-up collision capsule remains unchanged, collision-limited translation is independent, and World
publication remains an explicit separate host transaction. No angular collision/SE3, automatic
tracking, graph/event/cook, GPU, IO/jobs, non-Linux/physical/production/full V2-M8 acceptance implied.

[Rotation retarget validation](../../Tests/Runtime/rotation-retarget-validation.md) passed ✅1418 required executions at `08a39758` in
[manual Action 47652071617](https://github.com/jimlee1972/Nexora/actions/runs/47652071617):1164regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed pose/warp/motor-floor/World replays,
noncommuting sources/no immediate turn/original deadline/retired clocks/exact authored post-window
increments/source identity/owning copy-move/held clock/same-clock latest target/zero-time/no catch-up/
root-in-place palettes/scale preservation. Limits passed invalid-unbound-expired-retrograde clocks/
quaternions preserving the whole binding, noalloc primitive and unit-current wrapper/4096keys/
millioncycles/huge finite norms/smallest positive remaining window, complete retargeted Tick
allocation sweeps preserving actor/orientation/pose history/clock/tick/rebased binding and same-tick
retry, retired Seek/rebind tick fence/zero bootstrap.1024compiled producer scenarios7168observations
matched independent3x3matrices/Rodrigues/integer powers/rebased LEFT path/raw NPS1 root coefficients/
child quantized TRS: consumed local deltas/world orientation/latest target/deadline/authored post
increments/hold clocks/tick IDs/exact zero-time/actual motor positions/root-in-place/full child CPU
palettes/full actual scaled World matrices. Existing Animation9Foundation-only sources/bridge3/
eight stripping graphs/old proofs remain; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/all retained-new exact proofs/shared compiler identities and414canonical hashes(39inputs)/
five source controls verified in [source-bound receipt](../../Tests/Hardening/rotation-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/
codegen/native execution; no SDK/module/dependency/stable C ABI/NPS1 change. C++ consumers rebuild
the extended warp layout. Native retarget scope Linux clients; Windows/macOS focused separate.
C0 orientation continuity only: added angular correction restarts at zero velocity, prior correction
velocity is not preserved. Host owns actual-orientation correspondence/anchors/cadence/speed and
external serialization; translation/rotation retarget and World publication are separate transactions.
Y-up capsule unchanged. Angular velocity continuity/SE3/angular physics/production graph-cook/GPU/
nonLinux/physical/production/full V2-M8 and parent remain open.


## Correction angular velocity across rotation retargets

RootRotationWarp::RetargetContinuous explicitly preserves the correction BODY angular velocity at
the accepted clip clock, retaining the source and original deadline. RootRotationWarp::Retarget
continues providing its existing C0 reset policy; Bind and C0 Retarget discard any inherited tangent.
Zero-tangent samples retain the existing frozen path. Source-only fingerprint/retired MinimumTime/
clock bounds/owning copies/moved-from refusal remain; C++ consumers rebuild the extended layout.

For normalized remaining time u, the correction log is
r(u)=axis*angle*u*u*(3-2*u)+tangent*u*(1-u)*(1-u). The endpoint log stays shortest/canonical, while
the Hermite trajectory may overshoot it. The old correction body derivative is Jr(r)*dr/du, where theta=length(r) and
Jr(r)*v=v-a*(r cross v)+b*r cross(r cross v), a=(1-cos(theta))/theta^2,
b=(theta-sin(theta))/theta^3. Stable small-angle series avoid cancellation. New tangent equals the
remaining/old duration ratio times that derivative: form the ratio first instead of manufacturing
an overflowing absolute velocity for tiny windows. The old and new correction body velocities
agree at the rebase; its deadline derivative is zero. Repeated noncommuting target changes require
the right Jacobian, rather than preserving a log-coordinate derivative.

RetargetContinuous is noexcept/allocation-free, with bounded source sampling and constant scalar
math, no owning source copy. Validate bound clock at/after latest window begin/before original
deadline and finite endpoint quaternions norm>1e-12; normalize in double. Prepare endpoint/tangent
math before scalar publication. Invalid requests retain the entire old binding, including its
interior samples/tangent/minimum clock. Copies own the tangent; Bind restores the original domain.
Authored intervals after the deadline remain exact and never replay the target correction.

OrientedCharacterRuntime::RetargetRotationContinuous applies this policy at its accepted Time,
requiring unit current orientation(norm within1e-5). It changes no actor/orientation, translation,
tick, clock, pose/motor/inertial history or World. Streaming holds freeze placement/clip time and
accept the latest target; the clip-clock derivative is retained, no wall-clock catch-up accrues.
Zero-time updates preserve exact orientation and seek/rebind tick/bootstrap fences remain.

Continuity concerns the requested correction in clip time. Full requested rotation is continuous
in velocity when the authored source and host anchor are themselves continuous at that clock;
source-key velocity jumps, pause/resume/teleport and collision policy remain host-owned. No speed,
acceleration/jerk limit or winding guarantee is added. The Y-up capsule is unchanged; translation
retarget and explicit World publication remain separate transactions. No automatic target tracker,
graph/event/cook/GPU/IO/jobs or physical/production/full V2-M8 acceptance is inferred.

[Continuous rotation validation](../../Tests/Runtime/continuous-rotation-validation.md) passed ✅1424 required executions at `0f286770` in
[manual Action 47655681968](https://github.com/jimlee1972/Nexora/actions/runs/47655681968):1170regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases: independent one-sided endpoint angular-rate extrapolation/
repeated noncommuting axes/right-Jacobian cases/C0 negative control/tiny-angle and halfturn rates;
2048actual compressed pose/warps/motor-floor/World replays, original deadline/retired clocks/source
identity/owning clones/hold/latest sameclock/zero-time/no catch-up/root-in-place palettes/scales.
Limits passed noalloc/noexcept4096keys/millioncycles/huge quaternion norms/smallest window/nonzero
inherited correction rate in subnormal duration using ratio-first preparation,4096same-clock
updates/old C0-Bind resets/invalid clock-unit-quaternion midpoint and endpoint binding rollback/
complete retargeted Tick allocation sweeps/whole actor-orientation-history-clock-tick-tangent retry/
seek-rebind-bootstrap fences.1024compiled producer scenarios7168observations matched independent
3x3Rodrigues/fourth-order numerical matrix BODY derivatives/raw NPS1 root coefficients and child
TRS: inherited tangents/full interval-world paths/deadline/authored post increments/hold clocks/
tick IDs/exact zero-time/motor positions/root-in-place/full child CPU palettes/full scaled actual
World matrices. The reference imports no production Jacobian or quaternion products.
All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs retained; headless
graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/shared compiler
identities/416canonical41domain hashes/five source controls verified in [receipt](../../Tests/Hardening/continuous-rotation-native-acceptance-2026-12-06.json).
No local configure/compiler/codegen/native execution or new SDK/module/dependency/stable C ABI/
NPS1. C++ consumers rebuild the extended layout. Native continuous-rotation scope Linux clients;
Windows/macOS focused separate. Correction body angular velocity is continuous in clip time; full
requested root rate requires authored-smooth source and continuous host anchors. Source key jumps,
pause/resume/teleports/overshoot/speed-acceleration-jerk/winding/SE3/angular physics/graph-cook/GPU/
nonLinux/physical/production/full V2-M8 and parent remain open. Host state, Y-up capsule, separate
translation retarget and explicit World publication retain their existing contracts.


## Transactional translation and rotation target updates

OrientedCharacterRuntime::RetargetTransform(actual_state, actual_world_orientation, world_position,
world_rotation) replaces both remaining targets in one caller-thread transaction. It preserves
requested translation correction velocity and rotation correction BODY angular velocity through
the existing Hermite and continuous Lie-Hermite policies. Each warp keeps its original deadline;
a shared interaction deadline/curve-pose-axis-unit/actual-state correspondence is a host binding
assertion. The new API adds no implicit SE3 coupling or second rotation of world translation.

Preflight finite actual/target positions, unit current orientation(norm within1e-5), finite target
quaternion norm>1e-12 and the active rotation clock/minimum/deadline before allocation. Copy only
the bounded owned rotation warp, prepare its continuous rebase, then call the existing strong
translation Retarget as the LAST fallible gate. After position publication, a statically no-throw
rotation move finishes the pair. Do not clone the whole pose/motor owner or add a per-Tick source
copy. This is serialized caller-thread all-or-nothing publication, not concurrent atomic memory.

RetargetTransform may allocate bounded rotation and translation source copies; it is not noexcept.
Allocation exceptions propagate before publication. Later translation-domain/finite-float endpoint
refusals may follow allocation. Every refusal/exception retains both bindings, tangents, minimum
clocks, accepted tick and pose/motor/inertial history. Retry may use the same clock/tick. Early
scalar/rotation-clock refusals do not allocate. Actual CharacterState/current orientation are
borrowed only for the call and never mutated or stored. World publication remains a separate host
transaction. Existing individual component APIs and class layouts remain unchanged.

StreamingPending freezes pose/time/placement, clears velocity and permits replacing the latest
target pair at that frozen clip clock; no wall-time catch-up or queued correction accrues. Zero
time preserves exact placement/orientation. Successful rebase retires earlier Seek clocks; Bind
restores its supplied domains while retaining accepted tick identity/zero-time bootstrap policy.
Collision still resolves translation and can prevent reaching its target; accepted rotation keeps
its own clock. Neither deadline extends, and no collision error is replayed or teleported away.
The Y-up capsule, source-key jumps, requested-vs-actual velocity policy, overshoot/speed/acceleration/
jerk/winding and external synchronization remain host-owned. No angular physics/SE3, automatic
tracking/graph/event/cook/GPU/IO/jobs or full V2-M8 acceptance is implied.

[Transform retarget validation](../../Tests/Runtime/transform-retarget-validation.md) passed ✅1430 required executions at `af189155` in
[manual Action 47659387307](https://github.com/jimlee1972/Nexora/actions/runs/47659387307):1176regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed character/motor/World replays;
whole-pair publication/no immediate movement/original deadlines/hold/latest-pair/zero-time/
no catch-up/retired seeks/owning clones/root-in-place/full palettes/scales/exact authored post.
Real wall preserves collision authority independently of orientation. Limits passed early
finite-unit-rotation-clock guards, late position overflow/expiry after rotation preparation,
independent component deadlines, complete two-source allocation sweeps/whole old binding and
tangent rollback/same-clock retry, full Tick allocation retry/history-clock-tick/bootstrap fences.
1024compiled producer scenarios7168observations matched independent double-vector Hermite and
fourth-order matrix BODY-derivative Lie-Hermite references/raw NPS1/full CPU palettes/consumed
motion/full scaled actual World matrices. All old proofs/Animation9Foundation-only sources/
bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/new-retained exact proofs/shared compiler identities/418canonical43domain hashes/five
source controls verified in [receipt](../../Tests/Hardening/transform-retarget-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native
execution or SDK/module/dependency/stable C ABI/NPS1/layout change. The setter may allocate
bounded source copies: rotation is staged, existing strong translation retarget is the last
fallible gate, then rotation publishes by no-throw move. Caller-thread transaction requires
external serialization; it is not concurrent atomic memory. Each component retains its own
deadline and requested correction velocity; a common deadline is a host binding assertion.
Actual state/orientation remain host-owned, World publication separate. SE3/angular physics/
graph-cook/GPU/nonLinux/physical/production/full V2-M8 and parent remain open.


## Authored clip rotation authority

AuthoredCharacterClip optionally selects AuthoredRootRotationSource::None (default, no track),
SeparateTrack (required exact-duration RootRotationTrack), or CompressedPoseRotation (no input
track, derive joint-zero keys during Bind). Invalid enum/source combinations, mismatched duration
or more than4096 compressed frames refuse the whole binding. Separate tracks retain the existing
2..4096-key bound. Catalog rotation sources are owned and immutable/shared by Clone; original
clips may be destroyed. Existing aggregate sample/event limits remain. Source/pose/rig/units and
trajectory correspondence remain host authoring assertions, not an inferred asset-cook format.

Explicit TickOriented borrows the actual host unit world quaternion (norm within1e-5), consumes
the selected incoming interval's local-right RootRotationTrack delta once and returns root_rotation
as already-consumed diagnostic. Switch/restart/marker entry uses the incoming accepted start;
outgoing rotations do not crossfade into gameplay authority. Loops compose complete source cycles,
nonloops clamp and apply their endpoint once. Visual root rotation is validated then locked to
identity before pose sampling/history/inertial transition targets, including previous target
samples and additive output. Child TRS and full CPU palettes retain existing visual correction.

Translation still uses the explicit caller-supplied Y-up yaw and actual StandardCharacterMotor/
controller with external velocity. The world quaternion never implicitly changes translation yaw
or rotates the translation twice. Collision can limit position while orientation progresses; no
SE3/angular physics or automatic tracking is inferred. The host publishes actual World position/
orientation separately and preserves its scale. Actor and orientation are borrowed only for Tick;
there is no stored reference, callback, job, I/O, wait, GPU or reverse module dependency.

Legacy Tick keeps its public signature and default no-rotation behavior. It refuses a selected
rotation-enabled clip so rotation authority cannot silently disappear. A ready zero-time bootstrap
fixes legacy/oriented playback style until Seek/Reset/Bind; mixing entries refuses without consuming
the tick. These operations retain accepted tick identity and require a fresh ready zero sample.
Oriented playback with None produces no gameplay rotation but still strips visual root rotation.
Zero-time and held updates preserve host quaternion bits and return identity rotation. Holds keep
old selection/pose/clock, empty root/events and clear motor velocity; requested switches are only
validated, never queued. Resume consumes its new interval with no wall-time catch-up.

Tick stages mutable owner, actor, orientation, events, palettes/layers and retained visible output
before publication. Invalid source/clock/quota/TRS/palette/motor math or allocation exceptions keep
the complete prior owner, correction/history, actor/quaternion and tick. Same-tick retry is valid.
The existing synchronous path may allocate; no realtime/noalloc claim. Caller serialization remains
required. New C++ clip/frame fields require consumers to rebuild; stable C ABI/NPS1/module graph,
Foundation-only Animation math, bridge3 sources/eight stripping graphs remain unchanged.

[Authored rotation validation](../../Tests/Runtime/authored-rotation-validation.md) passed ✅1436 required executions at `9e526538` in
[manual Action 47662719009](https://github.com/jimlee1972/Nexora/actions/runs/47662719009):1182regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048actual compressed/separate source character/motor/World
replays covering selected incoming interval/loop composition/nonloop endpoint once/interruption/
clones/hold/zero/no catch-up/root stripping/marker entry/additive/collision/scales/seek fences.
Limits passed source admission/4096frame boundary/unit preflight/style epoch/bootstrap, complete
Bind and transition Tick allocation sweeps/whole-state history-event-orientation rollback/same-tick
retry, event quota/motor overflow/reset-rebind fences/moves.1024compiled producer scenarios9216
observations matched independent matrix interpolation/integer powers with nonidentity clip origin,
raw NPS1 root-child TRS/separate noncommuting source/selected switch-restart-loop-clamp/event interval
enumeration/explicit yaw translation/actual motor/full CPU palettes/full scaled actual World.
No production quaternion products imported. All old proofs/Animation9Foundation-only sources/
bridge3/eight stripping graphs retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/
logs/SDK/new-retained exact proofs/shared compiler identities/420canonical45domain hashes/five
source controls verified in [receipt](../../Tests/Hardening/authored-rotation-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native
execution. Catalog sources are immutable/shared; Tick stages mutable owner/actor/quaternion/events/
palettes/layers before no-throw publication and may allocate. Actual world orientation is host-owned,
translation yaw remains explicit and independent, World publication separate. C++ clip/frame
consumers rebuild; stable C ABI/NPS1/Animation math/module graph unchanged. NonLinux oriented/
physical/production/automatic graph-cook/GPU/full V2-M8 and parent remain open.


## Oriented typed character state playback

AuthoredCharacterStateMachine::TickOriented explicitly borrows the actual host unit world quaternion
and routes the existing typed state decisions through AuthoredCharacterPlayer::TickOriented. Its
finite norm must be within1e-5 of one; invalid orientation refuses before allocation or edge
evaluation. State/transition/residency, cycle count, typed inputs/participating Trigger latches,
player history, actor and orientation publish only after the complete playback frame succeeds.
The player receives staged actor/quaternion values, never the host orientation directly. Invalid
clock/style/source/TRS/quota/motor work or allocation exception preserves the entire previous
graph/playback/actor/orientation/tick, and a valid retry may use that same unconsumed tick.

The deterministic typed priority/ID rules, exact Int64 comparisons, one transition per ready tick,
minimum residency/prior completion/normalized exit-cycle checks and marker entry semantics stay
unchanged. Only Trigger conditions on the successfully chosen edge consume; an eligible losing
AnyState edge leaves its latch pending. Ready zero-time transitions may commit state/triggers but
preserve host quaternion bits and consume identity root rotation. Bootstrap evaluates no edges.
Holds consume their tick, freeze state/residency/cycles/clip/pose/orientation, retain all latches,
clear motor velocity and return empty root/events; no queued transition or wall-time catch-up.

Selected incoming clips retain the player's owned None/separate/compressed rotation sources,
local-right interval authority/root stripping, loop/nonloop endpoint policy, marker synchronization,
additive clocks and visual interruption history. Gameplay rotation does not blend outgoing clips.
Translation still uses explicit caller-supplied yaw/external velocity and the actual Y-up character
motor/controller. Collision can block translation while rotation advances. No implicit quaternion-
to-yaw/SE3/angular-physics or second root application is introduced; returned playback root values
are already-consumed diagnostics. World transform publication and preserved scale remain explicit
host work, separate from the graph transaction.

Legacy Tick keeps its signature and default behavior. Player style remains fixed after readyzero
bootstrap; mixing legacy/oriented entries refuses without graph/trigger/actor mutation. The state
machine exposes style reset through Reset or newer-generation Bind, retaining accepted tick fences
and requiring a new readyzero sample. Reset restores authored defaults/initial state and clears
triggers/history. Clone owns independent mutable graph/player/latch/history snapshots while sharing
only immutable tables/catalogs; orientation is host-owned, not stored or borrowed beyond the call.

Bind/Clone/Tick remain allocating synchronous caller-thread work with external serialization, no
jobs/callbacks/I/O/waits/GPU. No new source format/module/dependency/feature option/public data layout/
stable C ABI change. Animation math, existing player implementation, bridge3 source composition and
eight stripping graphs stay unchanged; this adds no general graph compiler/serialization/cook.

[Oriented state validation](../../Tests/Runtime/state-rotation-validation.md) passed ✅1442 required executions at `7ac65e5b` in
[manual Action 47665898177](https://github.com/jimlee1972/Nexora/actions/runs/47665898177):1188regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048typed graph versus explicit-player compressed/separate
source replays with actual motor/World; exact Int64/priority/minimum residency/normalized exit/
marker entry/participating and losing triggers/AnyState reentry/completion/zero/hold/no catch-up/
interruption/clones/additive/root stripping/scales/reset fences. Real wall preserves translation
collision authority independently of orientation. Limits passed unit/unbound noalloc guards,
complete graph/player marker-transition allocation sweeps/typed-input-latch-history-quaternion-
actor-state-clock-tick rollback/same-tick retry, late quota/motor refusal/style/reset-rebind fences/
moves.1024compiled scenarios10240observations matched independent scalar graph predicates/priority/
residency/normalized exits/marker entry/trigger latches/completion and raw NPS1/matrix interpolation/
integer-cycle powers/separate noncommuting rotation/event enumeration/explicit-yaw actual motor/
full CPU palettes/full actual scaled World references. Process uses zero visual blends; native
explicit-player controls cover active interruptions/additive history. No production quaternion
products imported. All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs
retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/
shared compiler identities/422canonical47domain hashes/five source controls verified in
[receipt](../../Tests/Hardening/state-rotation-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution. Unit orientation
preflights before allocation; staged graph/player actor/quaternion publishes only with full success.
Caller serialization/allocating history copies remain; World publication separate, translation yaw
explicit. Legacy signature/public data layouts/typed decision-cycle-trigger logic/Animation math/
Runtime/existing player implementation/module graph/C ABI unchanged. NonLinux oriented-state/
physical/production/general graph-cook/GPU/full V2-M8 and parent remain open.


## Transactional character root World publication

AuthoredCharacterStateMachine::TickWorld explicitly composes oriented graph/player/actual motor
work with one World root Entity transform write. World/root ID/actual actor and unit world quaternion
are borrowed only for this call; no mapping or World vector pointer is retained. Destination must
exist, have parent0 and satisfy current World TRS validation. Invalid/unbound/zero-missing ID/parented
destination/corrupt TRS/unit quaternion refuses before allocation. Parented local-to-world or shear
decomposition is outside this entry; the host owns World/entity/actor association and serialization
with lifecycle/hierarchy mutation.

The destination transform is copied on the stack before staging. Its exact per-axis scale is
preserved, including negative/nonuniform values. Supplied actual actor position and world orientation
are authoritative for publication; prior destination position/orientation need not match them.
An accepted zero/held sample can therefore synchronize stale visual placement without moving the
actor or advancing the clip. World normalizes its double quaternion representation by its existing
policy; zero/hold host quaternion bits remain exact. Scale never implicitly rescales capsule shape,
root displacement or external velocity. Only the root transform changes; child local TRS/components,
hierarchy and siblings stay untouched, while descendant world matrices inherit exact affine motion.

TickWorld reuses the existing one graph/player mutable staging path, without another graph Clone
or any World copy. Owning pose/events/layers/output and next graph residency/cycles/trigger states
prepare first. Existing strong World::SetTransforms is the LAST fallible gate; after it succeeds,
only statically no-throw graph/actor/orientation publication and owning frame return remain. World
false/exception retains the whole previous graph, typed inputs/latches, history/clock/tick, actor,
orientation and World. Same-tick retry is valid. Scene Unloading can refuse at that final gate even
after complete playback preparation. Such refusal does not consume a hold tick, clear host velocity,
spend triggers or advance graph state; external lifecycle changes already requested by the host are
not undone. Unloaded/missing destinations refuse at preflight.

Actual collision-resolved position, including accepted external velocity, is published. Requested
root motion/error is never teleported, replayed or applied again. Translation yaw remains explicit,
orientation local-right root authority/stripping stays with the existing player. Returned root/event
packets are owning outputs of already-applied motion; event callbacks remain host-dispatched only
after accepting the returned frame. This adds no SE3/angular physics, automatic yaw/scale conversion,
callbacks/jobs/I/O/GPU, general graph compiler/cook or new source/scene wire format.

Legacy Tick/TickOriented retain their signatures and separate-publication contracts. TickWorld and
TickOriented share the existing oriented playback style; legacy/oriented style changes still need
Reset/newer Bind and a fresh readyzero bootstrap, retaining accepted tick fences. Clone shares only
immutable tables/catalogs and owns independent mutable graph/player/history; it can publish to an
independent host-supplied World. Caller serialization is required across graph/actor/quaternion and
World; this is not concurrent atomic memory. The allocating O(graph+joints+scene entities) reference
does not claim noalloc/realtime execution. Runtime/World writer/player/Animation math/public data
layouts/stable C ABI/modules/bridge3 sources/eight stripping graphs are unchanged.

[Character World validation](../../Tests/Runtime/state-world-validation.md) passed ✅1448 required executions at `9a646464` in
[manual Action 47670622378](https://github.com/jimlee1972/Nexora/actions/runs/47670622378):1194regular+254focused, zero selected skips/failures/errors.
Both Linux clients passed3new cases:2048graph versus explicit-publication actual motor/Play World
replays; root/child exact affine/sibling metadata/full scene snapshots/mirrored nonuniform scale/
stale initial visual placement/marker-layer-clone-hold-zero/interruption/AnyState/reset fences.
Real wall/external velocity publish actual resolved actor position without scaling or replaying
requested motion. Limits passed unit/ID/parent/TRS/unbound/unloaded noalloc guards, exhaustive
transition allocation sweeps/whole Scene-graph-latch-actor-quaternion-history-clock-tick rollback/
same-tick retry. Counted control TickOriented allocations witness at least3failures at the final
World gate after full graph preparation. Late Unloading retains old publication; an explicit live
destination retries that same tick. Quota/motor/style/reset-rebind/shared-oriented-style guards pass.
1024compiled scenarios10240observations match independent scalar graph/trigger/residency/raw NPS1/
matrix interpolation-cycle/event/explicit-yaw actual motor/full CPU palettes/full root World/child
local TRS/exact descendant affine including mirrored nonuniform shear/sibling TRS-components/active
lifecycle references. Producer uses TickWorld only, no separate publisher. Process zero visual
blends; native controls cover active interruption/additive history. No production quaternion
products imported. All old proofs/Animation9Foundation-only sources/bridge3/eight stripping graphs
retained; headless graph only. Ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained exact proofs/
shared compiler identities/424canonical49domain hashes/five source controls verified in
[receipt](../../Tests/Hardening/state-world-native-acceptance-2026-12-06.json). No local configure/compiler/codegen/native execution. Existing one graph/
player staging and strong World writer suffice; no extra graph Clone/World copy/stored World borrow.
Root-only caller-thread transaction needs external serialization and host identity association;
World normalizes quaternion representation while zero/hold host bits and exact scene scale survive.
Legacy signatures/public layouts/typed core/Runtime writer/player/Animation math/module graph/C ABI
unchanged. Nonroot/nonLinux adapter/physical/production/general graph-cook/GPU/full V2-M8 and parent
remain open.


## Hosted CPU animation Runtime acceptance

The existing manually initiated [focused Action](../../.github/workflows/gpu-skinning.yml)
now explicitly enables Gameplay Simulation and AnimationIntegration in its Linux/Windows/macOS
Modular/Monolithic profiles. Nine existing native producers run18model/process cases for root
rotation, rotation warp, oriented character ownership, C0/C1 rotation retarget, paired transform
retarget, authored/state oriented playback and transactional root World publication. Each process
uses independent scalar graph/raw NPS1/matrix/motor/palette/World references. Model controls cover
active interruption/additive history, streaming holds, zero transitions, actual collision and
publication ownership; process scenarios retain their documented visual-blend limits.

[CPU platform validation](../../Tests/Runtime/cpu-platform-validation.md) passed ✅1556 required
executions at `e309b5ed` in [manual Action 47676011714](https://github.com/jimlee1972/Nexora/actions/runs/47676011714):1194regular+362focused,
zero selected skips/failures/errors. All six Linux/Windows/macOS Modular/Monolithic focused profiles
passed18new CPU model/independent-process cases(108additionalexecutions), alongside every earlier
native software GPU/offline Apple Metal gate. Regular Linux limit/allocation sweeps/whole graph-
Scene rollback/same-tick retry and eight stripping graphs remain accepted. Exact18CPU proof maps,
71domain/432canonical source hashes, native registry, actual C++ compiler metadata/probe/driver
identity, nine producer identities and all ten ZIP/source/recipes/jobs/JUnit/logs/SDK/new-retained
proofs/shared compiler evidence independently verified in [receipt](../../Tests/Hardening/cpu-platform-native-acceptance-2026-12-06.json). Compiler/producer
hashes are measured runner identities, not a fully pinned or independently rebuilt toolchain.
Three diagnostic runs47673899966/47674789640/47675445744 are retained; final corrected-head
acceptance passed. Portability
prepares owning optional results before final actor/World gates, then only statically nothrow
optional moves/frame assignment; no extra graph Clone/World copy or changed public layouts/APIs.
Four unchanged state-machine constexpr limits use individual MSVC-safe declarations.
Exact existing PR988 GameplayAudio declaration split is attributed; its original claim stays open.
Two unchanged asset-key hash bodies move to always-built Runtime source, allowing the actual
Windows DLL to link with Asset Pipeline OFF; no optional asset implementation/resource I/O enabled.
No local configure/compiler/codegen/native execution. NonLinux allocation-fault interception,
physical performance, production graph/cook/catalogs, nonroot World publication, GPU authority/
full V2-M8 and broad parent remain open.


## Monolithic CPU allocation fault acceptance

The [manual CPU fault reference](../../.github/workflows/cpu-animation-faults.yml) statically links
the existing nine producers with Animation/AnimationIntegration/Runtime on Linux, Windows and
macOS. Its9existing limit cases require actual bad_alloc handling and full actor/orientation/
graph/trigger/history/World rollback plus same-tick retry. StateWorld independently counts positive
control TickOriented allocations and requires at least3final World-stage allocation failures after
full graph preparation; global-new injection must actually reach the statically linked engines.
Root ownership, size/quota/clock/unit/style/seek-rebind/late lifecycle refusals remain unchanged.

[Monolithic fault validation](../../Tests/Runtime/cpu-fault-validation.md) passed ✅1583 required
executions at `810bde0f` in [manual Action 47678759290](https://github.com/jimlee1972/Nexora/actions/runs/47678759290):1194regular+362focused+27faults,
zero selected skips/failures/errors. Three Linux/Windows/macOS Monolithic CPU profiles passed all9
existing allocation/limit suites each, preserving actor/q/graph/triggers/history/whole Scene/tick
on refusal or bad_alloc and retrying the same tick. StateWorld counts positive control allocations
and requires at least3late final-World allocation failures after full graph preparation. Root
source/bind/copy/extraction, oriented owner/motor/matrix, C0-C1 and paired transform retarget,
authored catalogs/style/quota/seek, typed graph marker/latches and late Unloading remain covered.
All previous ten jobs1556cases/stripping/CPU models-processes/actual software GPU/offline Apple
Metal/SDK/compiler/proof gates retained. Thirteen ZIP/source/recipes/jobs/JUnit/logs/new-retained
exact proofs/435canonical75domain hashes/five source controls independently verified in
[receipt](../../Tests/Hardening/cpu-fault-native-acceptance-2026-12-06.json). Actual Monolithic/cache/host/asset stripping, nine producer identities,
real C++ compiler probe/raw metadata/driver identity and no-skip registries match. Measured tool
identities are not a fully pinned or independently rebuilt toolchain. No Engine/native fixture/
API/layout/math/module/dependency/warning/oracle changes, no local configure/compiler/native
execution. Scope is ordinary C++ global-new paths in these Monolithic profiles. NonLinux Modular
DLL/dylib interception, arbitrary malloc/aligned/system allocations, physical/production/general
animation graph-cook-GPU/full V2-M8 and broad parent remain open.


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
