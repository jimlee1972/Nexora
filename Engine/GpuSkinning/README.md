# Native compute skinning contract

`Nexora::GpuSkinning` optionally composes Foundation-only Animation palettes with RHI compute.
`NEXORA_ENABLE_GPU_SKINNING=ON` enables it (default OFF); missing Animation, headless and Shipping
Minimal/Dedicated force it OFF. Shipping Full supports Monolithic. Animation retains no RHI edge;
Runtime/Renderer gain no implicit dependency or second animation authority. The module links only
Animation/RHI; it adds no stable C/plugin ABI, gameplay event or root-motion owner.

`Pack(skeleton, vertices, CharacterPoseFrame)` owns an immutable upload slab. It requires matching
nonzero skeleton identity, 1..4096 vertices, 1..256 palette matrices and an equal joint count.
Each vertex carries position, normal, four indices and four weights. Position/normal/matrix scalars
must be finite with magnitude<=1,000,000; source normal length must exceed1e-10. Weights are finite
0..1 with sum within1e-4 of unity, then normalized; positive weights require in-range bone indices.
Zero-weight indices are ignored and canonicalized to0. Source normals are normalized and signed
zero canonicalized. Sources may be released after packing; copying owns bytes, moving transfers
storage and moved-from packets cannot dispatch. Failed validation publishes no packet and leaves
older owning packets intact. Standard allocation exceptions may propagate.

Palettes are row-major affine float32 matrices with exact final row(0,0,0,1). The packer computes
3x3 inverse-transpose normal matrices using double intermediates; singular matrices or nonfinite/
magnitude>1,000,000 inverse coefficients reject. Nonuniform scale and reflected affine matrices are
admitted numerically; mesh topology/winding and material policy remain the consuming renderer's job.
CharacterPoseFrame root_motion is deliberately ignored: only the already resolved in-place palette
is consumed, so GPU deformation never applies authored displacement again.

`Nexora/RHI/SkinningABI.inc` is the shared little-endian IEEE-float32 C++/Slang ABI v1. Its8-word
header contains input magic/version, active vertex/joint counts, fixed input/output word counts and
two zero reserved words. Each of256 joint slots holds16 position-matrix words and12 padded normal-
matrix words; each of4096 vertex slots holds3 position,3 normal,4 index and4 weight words. The fixed
slab is64520 words/258080 bytes. DX12 root descriptors provide no buffer length query; all native
adapters therefore require the complete fixed allocation before dispatch. The output slab is32772
words/131088 bytes:4 header words then4096 32-byte vertices (position3,normal3,flags,reserved0).
The pass adds16 output canary words; inactive vertices/canaries remain untouched. Fixed uploads and
per-dispatch allocations are explicit bounded reference costs, not a throughput/latency claim.

The baseline LinearBlendSkinning variant appends to the existing compute enum without renumbering
older recipes or raising their shader-model requirements. Native Vulkan, DX12 and Metal select the
explicit generated SPIR-V/DXIL/MSL artifact. Slang2026.18 uses precise floating-point mode; Metal's
runtime compiler disables fast math. Source/ABI/compiler/binary hashes accompany cloud evidence.
Host-supplied artifact paths remain trusted development configuration, not a signed shader-package
or content-security boundary. The validation backend refuses to simulate this native kernel.

One compute thread per group deforms one vertex; typed Dispatch submits exactly the active count.
Native admission requires1..4096 X groups, Y/Z=1, four distinct live bindings and full input/output
sizes. Vulkan/Metal retain immutable buffer revisions through submission; DX12 uses its existing
buffer snapshots. Stale CPU writes, destroyed/recreated resources and aliases reject before native
execution. Raw shader headers/counts/reserved words are checked before indexing, and positive bone
indices are checked before palette access. Invalid layouts write output magic/zero counts/status1
only; valid layouts have status0. Invalid raw vertex/matrix data produces zero values with flags2.
A blended normal with squared length<=1e-20 produces zero normal with flags1; ordinary vertices use
flags0. Normal/material fallback policy belongs to the consumer. Raw callers must dispatch the
full active count; the typed pass guarantees it. These bounds do not sandbox a native driver.

`SkinningPass` borrows a healthy implemented/enabled native compute device and owns a reusable
pipeline. Dispatch uploads a copied slab and output initialization, binds the four buffers and
submits on the default Graphics queue, or the admitted native Compute queue described below;
production code performs no readback. It returns an owning
SkinnedMesh exposing a borrowed RHI buffer, vertex offset16, stride32 and active count. This does
not issue a mesh draw or create another renderer. Results keep input/output/scratch/pipeline state
alive even after the pass is destroyed. Device and native code must outlive every pass/result.

All methods/destruction are caller-serialized, externally synchronized and non-reentrant. Current
borrowed Submit behavior is retained by default. Explicit owned deferred mode is described below.
Submission is the original compute fence; Ready checks the latest retained fence. Every later
submitted GPU consumer of Buffer must call RetainUntil with its actual same-device completion
value. Values must be positive/monotonic; the caller authenticates their device identity. Keep the
result alive while recording and through abandoned-list destruction/submission. The buffer is
borrowed: never destroy it or retain an untracked consumer. Result retirement waits when necessary
before freeing native buffers; it may block and requires a healthy device. Submission failure
attempts a device drain and propagates RHI errors. Hosts own device-loss recovery and shutdown.

✅ [Native and portable validation](../../Tests/GpuSkinning/gpu-skinning-validation.md) passed at
`211065da`:174 regular plus28 focused executions, zero selected skips/failures/errors. Four
Linux/Windows profiles executed native software compute; two macOS profiles compiled C++ and actual
offline Apple Metal shaders. The source-bound receipt preserves this bounded acceptance scope. Metal device execution, physical-GPU quality/performance, general GPU pose/palette integration,
mesh draw/RenderGraph batching, authoring/cook/plugin integration, broader animation profiles and
full V2-M8/GFX gates remain open. No Showcase, 2D or Editor work is included.

## Compressed local pose sampling

`PackPose(skeleton, AnimationPoseStorage, frame)` selects the two adjacent compressed NPS1 frames
and copies their exact20-byte samples plus per-joint48-byte bounds. It never calls the CPU sampler,
decodes TRS or interpolates a pose. Nonzero skeleton identity,1..256 joints, existing1..4096 frames
and a finite nonlooping frame coordinate in[0,frames-1] are required. The last frame repeats its
endpoint. The full source bounds must be finite with magnitude≤1,000,000, and scale lower bounds
must be≥1e-6. This is a numerically bounded subset of the existing CPU storage contract. Failure
returns nullopt without modifying older owning packets; normal allocation exceptions may propagate.
Copies own bytes; moved-from packets cannot dispatch. Sources may be released immediately.
NPS1 bytes, existing enum identities, module dependencies and stable ABI remain unchanged.

`PoseSamplingPass` uses the appended `CompressedPoseSampling` baseline compute recipe. Each native
thread decodes quantized translation/scale and signed quaternion words for one joint, normalizes
and canonicalizes endpoints, then uses linear TRS channels and shortest-arc quaternion Slerp with
the existing0.9995 near-rotation branch. Frame fraction/native arithmetic are float32; CPU sampling
uses double channel interpolation, so numerical comparison uses absolute2e-4 + relative2e-5 for
the measured reference corpus, not bitwise equality or an error guarantee over all input magnitudes.
This computes local TRS only; it does not evaluate hierarchy/inverse binds, blend clips/history,
retarget, build a skinning palette, extract root motion, run a graph or mutate gameplay actors.
Standalone sampling requires explicit downstream consumers. The AnimatedSkinningPass below provides
a bounded GPU palette/deformation chain; no implicit renderer draw is claimed.

The shared PoseSamplingABI v1 input is5640 uint32 words/22560 bytes:8 header words (magic, version,
active joints, fixed input/output word counts, float fraction, two reserved zeros), then256 fixed
22-word joint slots (12 bound words and two unchanged5-word NPS1 samples). Output is3076 words/
12304 bytes:4 header words (magic, active joints, version, status), then25612-word joints (translation3,
quaternion XYZW4, scale3, flags, reserved0). Raw headers/counts/fraction/reserved words are validated
before joint indexing. Malformed finite/range/scale/bounds/quaternion data produces zero TRS and
flags2 for that joint; invalid global headers produce zero joints/status1. Valid flags/status are0.
Inactive joints and16 additional output canary words remain untouched. Native adapters require four
distinct live bindings, full fixed input/output slabs and1..256 X groups with Y/Z1 before recording.
Raw callers must dispatch every active joint; the typed owner guarantees it. These checks do not
sandbox native drivers or make trusted shader artifacts an authenticated content boundary.

`SampledPose` owns upload/output/scratch/pipeline state after pass destruction. Its borrowed output
has JointOffset16 and JointStride48 bytes. Device/code outlive every owner/result. Dispatch performs
no production readback. All caller-thread serialization, healthy-device teardown, actual same-device
consumer RetainUntil fencing, recording lifetime and possibly blocking retirement rules above apply.
There is no new queue/timeline/async retirement or fixed-time guarantee.

[Actual CPU/native oracle, raw guard, lifecycle and profile validation](../../Tests/GpuSkinning/pose-sampling-validation.md)
passed ✅ at `81356b76` in [manual Cloud Action 47348668579](https://github.com/jimlee1972/Nexora/actions/runs/47348668579):236 regular plus38 focused
executions,274 total, zero selected skips/failures/errors. Four profiles executed actual Vulkan/DX12
software sampling/skinning and two macOS profiles compiled both shaders offline with Apple SDK.
The [source-bound receipt](../../Tests/Hardening/gpu-pose-sampling-native-acceptance-2026-12-04.json) preserves all ten jobs and artifact/
SDK/shader/CPU-oracle identities. Physical GPU/performance, Metal device execution, general pose/palette/graph/draw/cook
integration and full V2-M8/GFX gates remain open.

## GPU sampled hierarchy deformation

`PackAnimatedMesh` owns a static skeleton/mesh packet: nonzero skeleton identity,1..256 joints,
1..4096 vertices, parent0=-1 and one topologically ordered rooted tree (other parents in[0,index)).
Depth includes the root and is at most64. The caller supplies same-order finite affine inverse-bind
matrices with nonsingular3×3 parts, exact final row(0,0,0,1), and coefficient magnitude≤1,000,000.
Root translation is an explicit finite anchor with that same magnitude limit. Vertex validation,
normal/weight normalization and zero-weight index canonicalization share the existing Pack contract.
Failures return nullopt without replacing old owning packets; normal allocation exceptions may
propagate. Copies own bytes and moved-from packets refuse dispatch. No dynamic pose/palette or
vertex deformation is computed by this packer; inverse-bind matrices are caller-authored inputs.

`AnimatedSkinningPass::Dispatch(mesh, pose)` requires matching skeleton IDs/joint counts and owns
seven buffers plus three retained native pipelines. One graphics-queue command list runs the
existing compressed sampler, a new `PoseHierarchyPalette` pass, then the existing linear skinning
kernel. Explicit storage-write→storage-read/write and storage-write→shader-read buffer barriers
order each dependency. No CPU pose, palette, vertex readback or dynamic matrix calculation is used
in production. The same native queue/submission behavior is retained; this is not queue separation,
parallel recording, asynchronous retirement, renderer draw/RenderGraph batching or a performance claim.

Each palette thread walks a bounded parent chain into64 local indices, composes matrices root to
leaf, multiplies the authored inverse bind, and computes the3×3 inverse-transpose normal matrix.
The sampled root translation is replaced by the explicit static root anchor, matching the in-place
CharacterPoseRuntime policy; sampled root rotation/scale are retained. Root-motion extraction,
world transform/motor authority, blend/history/retarget/graph/event policy do not move to this pass.
IDs, bone ordering and mesh/bind correspondence are host assertions. Arithmetic is float32;
intermediate affine/normal coefficients outside±1,000,000, nonfinite products or singular matrices
refuse numerically on GPU. Typed static admission cannot predict every sampled hierarchy overflow.

PosePaletteABI v1 uses62476 words/249904 bytes:12 header words (magic,version,joints,vertices,fixed
input/prepared-skin/local-pose word counts,reserved0,root translation3,reserved0), then25620-word
joint slots (signed parent bits,three reserved zeros,16 inverse-bind words) and409614-word vertices.
Bindings are t0 static input, u1 prepared SkinningABI input, u2 existing GPU-local-pose output and
an unused distinct fourth buffer. Native admission requires full sizes for the first three buffers,
four distinct live bindings and1..4096 X groups, Y/Z1. The typed dispatch covers max(joints,vertices).
The shader checks both input and local-pose headers/counts/status/reserved words before indexing.
Raw invalid global layouts produce an invalid prepared header; the final skinning output has zero
vertices/status1 and untouched vertex slots. Invalid parents/depth, pose flags/data, inverse binds
or arithmetic produce a NaN sentinel matrix for the affected joint; the unchanged skinning kernel
publishes zero position/normal with flags2 for referencing vertices. Valid unrelated vertices can
remain valid. Flags1 still indicate a degenerate blended normal. Consumers must honor output status/
vertex flags; successful submission is not proof that arbitrary raw/overflowed inputs were valid.
Inactive palette/vertex regions and16 extra canary words are untouched at each output stage.

`AnimatedMesh` owns all resources/pipelines after input packet/pass destruction. Buffer exposes the
same16-byte vertex offset/32-byte stride as SkinnedMesh; PoseBuffer exposes PoseSamplingABI output,
and PaletteBuffer exposes the prepared SkinningABI input. All are borrowed same-device handles:
never destroy/mutate them or record untracked consumers. Keep the owner alive while recording and
through abandoned-list destruction/submission; every later consumer of **any** exposed buffer must
RetainUntil its actual monotonic same-device fence. Device/native code outlive owners, and healthy-
device retirement can wait. Caller-thread serialization, native errors/device-loss policy and
allocation behavior follow the existing pass contracts. There is no implicit renderer or actor.

[Three-stage native/CPU hierarchy/normal/ownership validation](../../Tests/GpuSkinning/animated-skinning-validation.md)
passed ✅ at `618845e2` in [manual Cloud Action 47353748438](https://github.com/jimlee1972/Nexora/actions/runs/47353748438):238 regular plus48 focused cases,
286 total, zero selected skips/failures/errors. Four profiles executed actual Vulkan/DX12 software
compute and two macOS profiles compiled three shaders offline with the Apple SDK. The
[source-bound receipt](../../Tests/Hardening/gpu-animated-skinning-native-acceptance-2026-12-04.json) retains all ten successful jobs,
verified artifact/SDK/shader identities and actual CPU/GPU/consumer proof markers.
Full blend/history/graph/retarget/root-motion/cook/draw integration, physical/Metal-device
quality/performance, asynchronous RHI ownership and full V2-M8/GFX gates remain open.

## Masked two-pose GPU blending

`PackPoseBlend(skeleton, masks, factor)` owns1..256 per-joint float masks and a global float factor,
all finite in[0,1], with nonzero skeleton identity. It canonicalizes signed zero and clears inactive
slots. Effective secondary weight is `mask[joint]*factor`; primary weight is its complement.
This always selects a pose, including an all-zero mask (primary only); it is not the CPU graph's
all-clips-zero pause operation. Source masks may be released after packing; copies own bytes and
moved-from packets refuse dispatch. Invalid admission returns nullopt without modifying older
packets; ordinary allocation exceptions may propagate. No clip sampling/clock/actor work occurs here.

`AnimatedSkinningPass::DispatchBlended(mesh, primary, secondary, blend)` requires all four owning
packets to match skeleton identity and joint count. It runs five actual compute stages in one
existing graphics-queue command list: sample both compressed clips, masked blend, hierarchy/palette,
then skinning. Four explicit buffer dependencies order the two sampled sources, blended pose and
palette. Eleven buffers and four pipelines are retained by the result. The new pipeline is created
lazily on the first valid blended request; ordinary single-clip Dispatch retains its existing three
stages/two barriers/seven buffers and does not request the new artifact. Shared pass state can also
retain that lazy pipeline after a previous blended request. No production CPU pose,
matrix or vertex readback is added. This remains caller-serialized native submission with possibly
blocking healthy-device retirement; no new queue separation, async ownership or realtime claim.

Translation and positive scale use linear interpolation; rotations use shortest-hemisphere weighted
**nlerp**, the two-way rotation family used by SynchronizedPoseGraph. This is not temporal Slerp or a
port of that graph's multiway leader/marker/clock policy. Interior quaternions align secondary to
primary by native float dot<0, sum by effective weight and normalize. Quaternion sign is an orientation
equivalence; near half-turn hemisphere decisions use float32, not cross-platform bitwise guarantees.
Exactly0/1 effective weights copy all ten scalar **bits** from the selected endpoint after validating
that endpoint; inactive per-joint faults cannot poison it. Both global source layouts remain mandatory,
even at zero factor. Float32 arithmetic/error limits are measured in the validation corpus, not a
universal precision or continuity guarantee. Pose sampling's temporal Slerp is unchanged.

The shared PoseBlendABI v1 config is264 words/1056 bytes:8 header words (magic,version,active joints,
fixed config/pose-output word counts,float factor,two reserved zeros), followed by256 masks. Bindings
are t0 primary PoseSamplingABI output, u1 blended output in that same ABI, u2 secondary output and
u3 config. Native Vulkan/DX12/Metal require four distinct live full-size bindings and1..256 X groups,
Y/Z1. Raw headers/status/counts/control ranges are checked before indexing; malformed global records
produce zero joints/status1 and no joint writes. Invalid masks or contributing pose flags/TRS/
quaternions produce zero TRS/flags2 for that joint. Raw callers must dispatch every active joint.
Typed dispatch guarantees it. Inactive output/canaries remain untouched; the existing palette and
skinning stages retain their downstream failure policy. These bounds do not sandbox native drivers.

For blended results PoseBuffer exposes the actual blended pose; Frame remains the primary frame
coordinate and Blend returns an owning secondary-frame/factor snapshot (nullopt for single-clip
results). PaletteBuffer/Buffer keep their existing formats. All exposed handles share the same result
owner and actual-consumer RetainUntil contract, including a later consumer of the blended pose.
The mesh's explicit in-place root anchor still replaces the blended root translation; sampled root
rotation/scale remain visual. Gameplay/world movement, root-motion extraction, sync clocks, graph
selection, inertia/history/interruption, retarget and events remain with their existing owners.

[Actual masked nlerp/endpoint/pose-to-vertex/lifetime validation](../../Tests/GpuSkinning/pose-blending-validation.md)
passed ✅ at `7a88a944` in [manual Cloud Action 47360616659](https://github.com/jimlee1972/Nexora/actions/runs/47360616659):240 regular plus58 focused cases,
298 total, zero selected skips/failures/errors. Four profiles executed actual Vulkan/DX12 software
compute; two macOS profiles compiled all four shaders offline with the Apple SDK. The
[source-bound receipt](../../Tests/Hardening/gpu-pose-blending-native-acceptance-2026-12-04.json) retains all ten successful jobs,
independently verified artifact/SDK/shader identities and actual endpoint/CPU/GPU/consumer proofs.
Multiway/additive/inertial/graph/retarget/root-motion/rendering/cook integration,
physical/Metal-device/performance, asynchronous RHI ownership and full V2-M8/GFX gates remain open.


## Synchronized two-clip GPU playback

`SynchronizedSkinningPlayer` owns exactly two `PoseGraphClip` compressed storages, their marker
metadata, visual clocks and1..256 masks. Both clips share one nonzero skeleton/joint order; their
aggregate compressed sample count is at most AnimationPoseStorage::MaximumSamples (1048576).
GPU packet numeric admission applies even when a clip currently has zero weight. Bind stages all
validation/copies before replacing the complete state. Failed admission returns false; allocation
errors propagate without replacing prior state. Reset unbinds; already returned packets/results own
all their bytes/resources. No new module dependency, shader variant, NPS1 format or stable C ABI is
introduced; optional-module stripping remains unchanged (six source files with the additive packet extension).

The existing Animation `SyncGroup` owns leader choice, cyclic marker matching and phase fallback.
Larger weight leads; ties pick the lower clip ID. The player always orders primary/secondary by
ascending clip ID, independently of leadership. Finite nonnegative weights are normalized in double
before converting the secondary fraction to float; this avoids finite-float sum overflow. Tiny
fractions can round to exact GPU endpoints. Per-joint masks apply to the stable secondary clip,
including after leader switches. SetWeight preserves clocks; SetMask copies and validates a complete
same-sized replacement. All-zero weights make Preview/Update return nullopt without advancing or
submitting; changing weights can resume. Zero delta still resynchronizes followers under SyncGroup
policy. Invalid/nonfinite/negative deltas and unbound state return nullopt.

`Preview(seconds)` copies/stages the next clocks and returns owning primary/secondary compressed
upload packets, blend packet and two ordered clocks without mutating the player. Frame coordinates
are `(synced_time / duration) * (frame_count - 1)` over uniform samples including the loop endpoint.
No CPU Sample/TRS interpolation, hierarchy/palette evaluation or GPU readback is used in production.
`Update(pass, mesh, seconds)` prepares the same candidate and calls existing DispatchBlended; it
publishes clocks only after native submission returns its owning AnimatedMesh. Native/precondition
errors propagate with clocks unchanged. All allocations occur before successful dispatch returns;
clock publication uses a no-allocation move. A successful return confirms submission, not GPU pose
status: downstream consumers still honor existing GPU header/joint/vertex flags. Retry uses the same
unconsumed delta; caller-provided inputs, mesh/pass/device and serialized access retain their existing
contracts. Player does not own the pass; results survive player/reset/source/pass release under the
existing device/code and actual later-consumer fence contract. Native cleanup may wait on failure.

This is a visual two-clip playback bridge. Root translation still uses the explicit mesh in-place
anchor; gameplay movement, root-motion extraction, events, interruptions/history/inertia and retarget
remain with existing owners. Two-way GPU nlerp matches the CPU graph rotation family within numeric
tolerance, but does not promise identical quaternion signs, CPU double hemisphere choices at
near-zero dot products, float accumulation or multiway graph semantics. Arbitrary additive/multiway
state machines, graph authoring/cooking, renderer draws and asynchronous queues remain open.

[Playback validation](../../Tests/GpuSkinning/synchronized-skinning-validation.md) passed ✅ at `4e4fa04b` in [manual Cloud Action 47365459774](https://github.com/jimlee1972/Nexora/actions/runs/47365459774):240 regular and68 focused executions,
308 total, zero selected skips/failures/errors. Four software Vulkan/DX12 profiles each executed36
successful frames/180 dispatches; two macOS profiles compiled C++ and four actual offline Apple
Metal shaders. The [source-bound receipt](../../Tests/Hardening/gpu-synchronized-playback-native-acceptance-2026-12-04.json) retains ten successful
jobs and independently verified artifacts, source/header/test, SDK/shader and CPU/GPU proofs. Physical/Metal-device/performance and full V2-M8/GFX gates
remain open.

## Opt-in owned deferred RHI submission

When the borrowed native device explicitly enables `owned_deferred_submission_enabled`, all
SkinningPass, PoseSamplingPass and AnimatedSkinningPass dispatch variants transfer their recorded
command to `SubmitOwned`. This includes the synchronized five-stage player: its five kernels share
one command list and one completion value per frame. The ordinary default stays synchronous.
A returned result can still be pending; use Ready or an explicit wait and retain every later
same-device consumer fence through RetainUntil. A result never grants gameplay event/root authority.

The result continues owning input/output/scratch buffers and pipelines after pass teardown. Before
freeing those assets, destruction waits its latest retained value if needed and collects completed
RHI commands, so descriptors/recording allocations retire first. After these waits, skinning
and pose sampling transfer buffer ownership through `RetireBuffer`. A managed device keeps
a moving buffer alive through its copy and releases it on a later memory pump or idle drain.
Destruction and RHI uploads may
block. Device, results and all submission/collection/mutation remain caller-serialized and require
a healthy device. Rejected admission/dispatch attempts still drain before cleanup and propagate the
RHI error; synchronized player clock publication remains transactional. Capacity64 is a command
count, not a result-memory budget. The public RHI contract is in
[owned deferred submission](../RHI/README.md#explicit-owned-deferred-submission).

The [selected cloud tests](../../Tests/Renderer/owned-submission-validation.md) reuse actual native
CPU-oracle/guard/clock/failure checks. This bounded path supersedes earlier asynchronous-ownership
limitations only for these explicit dispatches. General renderer/graph batching, native queue-family
separation, aliasing, physical/Metal-device execution and full V2-M8/GFX gates remain open.

✅ Selected owned-submission cloud reference accepted at `93fdb93c` in
[manual Action 47409071444](https://github.com/jimlee1972/Nexora/actions/runs/47409071444):270 regular plus90 focused cases,360 total, zero selected skips/
failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two actual macOS C++/
offline Metal profiles passed. The [source-bound receipt](../../Tests/Hardening/owned-deferred-submission-native-acceptance-2026-12-04.json)
records ten independently verified artifact identities and original successful jobs. Physical,
Metal-device, general graph/queue-family/timeline/aliasing and full graphics gates stay open.

The Animation layer separately offers a bounded
[CPU additive mixer](../Animation/README.md#bounded-masked-additive-cpu-pose-layers) over local TRS.
It can feed the existing CPU CharacterPoseRuntime palette/skin-packet path through explicit host
composition. It does not implement GPU additive sampling/blending or change the256-joint GPU ABI;
current native GPU results remain scoped to their original sampling/nlerp/synchronized contracts.

## Bounded single-layer GPU additive composition

`PackAdditivePose(skeleton, reference, masks, factor)` owns one reference local TRS pose and
1..256 joint masks; an empty mask means all ones. Nonzero skeleton identity, matching authored
joint order and finite factor/masks in[0,1] are required. Reference translations remain within
±1e6 and positive scales within[1e-6,1e6], matching the existing GPU pose envelope. Quaternion norms
must exceed1e-12; double normalization and deterministic W/Z/Y/X hemisphere selection canonicalize
q/-q and signed zero. Every reference is validated even at zero weight. Invalid admission returns
nullopt; allocation exceptions propagate. Source references/masks may be destroyed; copies own
bytes and moved-from packets refuse dispatch. No CPU compressed pose sampling occurs here.

`AnimatedSkinningPass::DispatchAdditive(mesh, base, overlay, config)` validates skeleton/counts
before recording, then samples both compressed clips, composes one additive layer, builds the
hierarchy/inverse-bind palette and deforms vertices: five compute stages, four explicit buffer
dependencies and eleven owned buffers. It lazily creates a separate PoseMaskedAdditive pipeline using the same
four binding layout; legacy nlerp keeps its own fourth pipeline. Single-clip and nlerp dispatch remain independent; Additive returns separate owning
overlay-frame/factor metadata while Blend is empty. PoseBuffer exposes the actual composed pose.
No production CPU pose/matrix/vertex evaluation or readback is introduced. Existing result/pass/
device, later-consumer RetainUntil and opt-in owned submission/collection contracts apply unchanged.

For effective weight w=factor*mask, translation is base+w*(sample-reference). Rotation normalizes
and canonicalizes sample*inverse(reference), raises its shortest principal rotation to w, and
**left-composes** onto the base in parent-local axes. Exact pi ties use W/Z/Y/X ordering. Positive
scale is exp(log(base)+w*(log(sample)-log(reference))). This matches the CPU additive family within
native float error; it does not provide the CPU mixer's compensated large-anchor arithmetic,
512-joint capacity or sixteen-layer ordering. The GPU envelope also bounds each resulting pose.
A zero effective weight copies all ten base scalar bits and ignores inactive per-joint overlay/
reference faults; both global sampled headers remain mandatory. Invalid contributing TRS/reference,
mask or resulting channels write zero joint TRS with flags2; invalid global headers write count0/
status1 without touching joints. Inactive output and canaries remain untouched. Native float
hemisphere choices near pi are not a bitwise cross-platform or continuity guarantee.

The separate [PoseAdditiveABI v1](../RHI/include/Nexora/RHI/PoseAdditiveABI.inc) config has2824 words:
eight header words in the existing order, then256 records of mask,reference translation XYZ,
quaternion XYZW and scale XYZ. Its magic differs from unchanged PoseBlendABI v1. The shared shader source builds separate nlerp and additive artifacts with a compile-time define.
All three native backends require the full additive config before recording any additive dispatch;
an old-size buffer is rejected before shader execution. Each shader accepts only its own config
magic, preventing an additive header from enabling reference indexing in the legacy program.
Immutable handle/revision validation still applies. Mesh in-place root translation replaces the composed visual root;
gameplay movement, events, clocks, history and transitions retain their existing authorities.

[Validation scope](../../Tests/GpuSkinning/additive-pose-validation.md) passed ✅412 required executions
at `b1230c0a` in [manual Action 47430757783](https://github.com/jimlee1972/Nexora/actions/runs/47430757783),282 regular plus130 focused, zero selected skips/
failures/errors. Four actual software Vulkan/DX12 and two macOS C++/offline Apple Metal profiles
passed; all five shader artifacts and ten source/recipe/JUnit/SDK/ZIP identities were independently
verified. The [source-bound receipt](../../Tests/Hardening/gpu-additive-pose-native-acceptance-2026-12-04.json) retains the exact source. Multiple additive layers, synchronized additive clocks, automatic
state selection, retarget/history/event/cook/draw integration, physical/Metal-device/performance
and full V2-M8/GFX gates remain open.


## Native Compute queue routing

When the borrowed device explicitly enables `native_queue_handoffs_enabled`, SkinningPass,
PoseSamplingPass and the complete AnimatedSkinningPass chain create actual Compute command lists.
The chain keeps sampling, optional nlerp/additive composition, hierarchy/palette and deformation
in one list with its existing buffer dependencies. Otherwise all three retain default Graphics
routing. The device's strict native timeline/queue admission owns support decisions; this module
adds no independent opt-in, fallback, capability, shader, SDK, module or stable ABI change.

Uploads and eventual explicit test/host readback retain their existing RHI behavior. Production
Dispatch adds no readback or CPU completion wait. Existing Submit versus SubmitOwned selection,
source validation, transactional player clocks and result RetainUntil/retirement remain unchanged;
borrowed Submit and final result retirement can still block. Graphics consumers use the same
ordered device completion stream and actual native GPU handoff. Keep results and borrowed device
alive through every recorded/submitted consumer and collect owning submissions before device
teardown. All operations remain externally caller-serialized and non-reentrant.

[Queue routing validation](../../Tests/GpuSkinning/native-compute-queue-validation.md) passed ✅ 592 required executions at `13b1fe78` in
[manual Action 47503122898](https://github.com/jimlee1972/Nexora/actions/runs/47503122898), 380 regular plus 212 focused, zero selected skips/failures/errors.
Both D3D12/WARP link modes executed four actual native Compute suites; 2 Vulkan profiles explicitly
refused unavailable queues, and two macOS compile/offline profiles passed. The
[source-bound receipt](../../Tests/Hardening/animation-compute-queue-native-acceptance-2026-12-05.json) retains ten independently verified artifact identities
and 111 canonical source hashes (19 animation queue inputs). Unordered overlap, distinct-family ownership,
copy queues, texture Compute, physical/Metal GPU/performance and full V2-M8/GFX remain open.
