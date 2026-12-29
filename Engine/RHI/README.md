# Nexora RHI contracts (V1-M2)

## V2-GFX capability admission foundation

`Device::Capabilities()` returns an owning construction-time snapshot without recording or
submitting work. Each feature independently records device/driver support (`Unknown`, `Unsupported`,
`Supported`), its portable numeric tier, whether it is enabled on this device and whether the
backend implements its execution path. Missing SDK queries, failed optional queries and unknown
native tier values remain `Unknown`; they must not be diagnosed as unsupported hardware.
`validation_only` distinguishes the synthetic validation model from native API execution;
`software_device` identifies the validation model and native software adapters such as WARP/CPU
Vulkan. Adapter vendor/device and the opaque backend driver identifier are diagnostic metadata.

DX12 queries available RT, VRS, mesh, sampler-feedback, Enhanced Barrier and Work Graph tiers with
SDK guards, plus the highest device Shader Model by retrying known query values through 6.10.
Feedback's native 90/100 values map to portable 0.9/1.0; they are not tiers 9.0/10.0. Vulkan reports
the selected queue's compute support and enabled indirect support. The bounded tessellation slice
now enables the queried Vulkan feature when supported and implements D3D12 hull/domain patches.
Metal retains explicit baked-mesh fallback; its native hull/domain path is not implemented.
Other unqueried advanced features stay unknown. Full parallel recording and SER remain disabled;
SER is not inferred from RT tier or Shader Model.

`PipelineDescriptor::graphics_requirements` defaults to no additional requirements, preserving
existing aggregate callers. Nonzero `minimum_tiers` require the corresponding support, sufficient
tier, implementation and enablement. `{0, 0}` is unused; `{1, 0}` represents a tierless requirement.
The DXIL-only minimum Shader Model is compared numerically, so 6.10 is newer than 6.9; Vulkan,
Metal and validation do not advertise DXIL support. This device limit does not prove compiler,
preview opt-in, artifact presence, format or reflection compatibility. Existing artifact admission
remains independently required; no shader profile or toolchain baseline is raised here.

`CheckGraphicsRequirements` returns the first failing feature/reason deterministically.
`SelectGraphicsPath` checks both caller-supplied requirement sets and reports preferred, fallback
or unavailable; it never substitutes a shader or executes a path. All built-in devices enforce
requirements before PSO allocation. Rejection throws `std::invalid_argument` and performs no
submission. PSO cache identity includes the complete requirements, so a cached baseline pipeline
cannot authorize an unsupported advanced variant. Capability queries are safe for concurrent reads
after device construction; devices and the caller's snapshot copies own no shared mutable query
state. This extends the C++ RHI interface; all modules must be rebuilt together. The stable C ABI
is unchanged.

The [V2 graphics plan](../../Roadmap/en/V2_Advanced_Graphics_Capability_Plan.md) retains the native
feature gates, parallel allocator/descriptor lifetime work and performance acceptance separately.

## Vulkan compute descriptor ownership (V2-GFX-1 slice)

Each live Vulkan command list exclusively owns its compute descriptor pools. `BindStorageBuffer` stores only
list-local handles; `Dispatch` revalidates all four canonical slots, allocates a fresh set and
copies the complete binding snapshot before recording. Sets keep immutable contents for the lifetime of their recording list, so later rebinding
(including binding without dispatch) cannot redirect earlier work.
Missing or stale bindings throw `std::logic_error` before descriptor allocation or dispatch.
Pools grow in blocks of 32 sets; recorded dispatches retain their sets until list destruction.
After retirement the explicit reuse option may reset/cache native pool storage; every subsequent
dispatch still allocates a fresh set.

A command list has one recording owner at a time. Independent compute lists may record concurrently
against pre-created immutable pipelines and disjoint buffers. The device and referenced resources
must outlive all lists; callers serialize resource creation, upload, mutation and destruction against
recording/submission. Submission remains caller-serialized and synchronous in this backend; pool
and command allocator retirement (destruction or explicitly requested reset/cache) happens after
`Submit` has waited for its native completion fence,
or when a never-submitted list is abandoned. Never destroy a list while `Submit` is using it.
This is a prerequisite for broader worker scheduling, not an asynchronous retirement implementation.

`renderer.vulkan_descriptor_isolation` compares 320 unique dispatch results against the CPU
reference in serial and four-worker recording modes, rebinds after every dispatch, crosses pool
boundaries and submits only after every worker joins. It also rejects missing/stale bindings and
checks no worker submission/readback. With no Vulkan device/artifacts it reports an explicit skip;
Slang-enabled native builds require execution. Bounded graph compute recording is described below;
general graph parallel execution, DX12/Metal worker lifetimes, GPU validation-layer evidence and
matched physical-GPU performance remain open.
`ParallelCommandRecording` remains disabled/unimplemented in the capability snapshot.

## Vulkan texture snapshots and framebuffer retirement (V2-GFX-1 slice)

Each command list captures a validated texture handle/generation, committed revision/state and
immutable native image/view/format/extent metadata on first use. Recording transitions updates
only that list's private state; rendering/pipeline binding validates against that state. Even a
same-state transition validates/captures its texture before returning. Undefined destinations and
invalid queues are rejected before native barrier emission. Rendering extents cannot exceed the
attachment. Recording after native list closure is rejected, including after submission errors.

`Submit` validates every captured texture revision before closing or queueing the native buffer.
Only an accepted `vkQueueSubmit` commits final logical states and increments revisions. Another
accepted use or texture readback makes older recorded lists stale, even if the final state is the
same; re-record them. Readback restores the committed layout but still invalidates old snapshots.
Destroy/recreate is detected through handle generations. This conservative rule does not admit
pre-recorded lists sharing a texture, including reads. Resource creation/mutation/destruction,
readback and submission stay caller-serialized against recording; device/resources outlive all
lists and their completion. No texture-upload implementation is added by this slice.

Every rendering scope owns a distinct framebuffer retained by its command list, including multiple
scopes in one list. Failed vector growth destroys only the new unused framebuffer. After native
fence completion, submission destroys every retained framebuffer; an abandoned list frees its
command buffer/pool before destroying its unsubmitted framebuffers. Failed submission still needs
draining before retirement. This replaces the previous single field that lost earlier scopes'
framebuffers. Graphics descriptors/uniforms and render passes remain immutable device-owned objects.

Independent graphics lists may record concurrently against disjoint textures and immutable
pre-created pipelines under those ownership rules. `renderer.vulkan_texture_recording` forces
four-way overlap, records six scopes per list over 24 mixed-format/extent targets, submits in reverse
order after joining, and requires 24 exact serial/parallel pixel matches with nonempty triangle
references. It also checks abandoned state/output reuse, stale submission/readback/handle rejection,
bounded render areas and failed/replayed serial graph reuse. The existing Linux Editor native
validation step includes this and descriptor isolation with synchronization/object validation and
fails on VUID/SYNC/error output. Missing native artifacts/device explicitly skips optional builds;
Slang native builds require execution and supply both required SPIR-V artifacts through CTest.

This is native ownership foundation, not general RenderGraph graphics admission. The graph's
limited parallel scheduler still admits only disjoint buffer-only Compute passes. DX12/Metal
texture recording, general graphics/shared-read scheduling, asynchronous queue transfers, reusable
retirement and matched performance remain separate gates. The full parallel feature, shader/SDK
baselines and stable C ABI remain unchanged.

## Completed

- `Shaders/Triangle.slang` is the canonical graphics and compute acceptance shader.
- With `NEXORA_ENABLE_SLANG=ON`, the CMake pipeline compiles the source to SPIR-V and Metal
  source everywhere, plus DXIL on Windows (see "DXIL scope" below), emits Slang reflection JSON
  for each target, and normalizes the results into one backend-neutral metadata document.
- The normalized metadata is checked against `TrianglePipelineLayout()` and
  `ComputeLayoutHash()` by the `build.shader_crosscompile` test. The checked-in
  `Shaders/Triangle.reflection.json` remains the reviewable canonical fixture.
- `ShaderModuleArtifact` is the compiler-independent boundary for compiled modules: DX12 consumes
  DXIL, Vulkan consumes SPIR-V, and Metal consumes Slang-generated MSL source.
  `IsArtifactCompatible` checks target format, payload presence, schema, and the existing canonical
  reflection/layout hash before an upper layer accepts an artifact for submission.
- `ShaderResourceBindingMetadata` and `ValidateShaderResourceBindings` provide the backend-neutral
  argument-buffer/device admission gate. They reject duplicate bindings, invalid stage masks,
  read/write misuse, and argument-buffer groups that exceed physical device capability; native
  backend code remains responsible for creating final descriptor/argument-buffer objects.
- `Shaders/Nexora/Common.slang` is a reusable Slang module for common color transforms, luminance,
  ACES-fitted tone mapping, safe normalization, and a single-light Cook–Torrance/GGX BRDF.
  `CommonSmoke.slang` imports it and is part of the optional cross-compile gate; it does not change
  the triangle or GPU-driven acceptance shader outputs.
- Public RHI headers expose only backend-neutral descriptors, enums, handles, and interfaces.
  Native DX12, Vulkan, and Metal types are not part of the public contract.
- `NEXORA_ENABLE_SLANG` is disabled by default so environments without `slangc` retain the
  existing contract-only build path.
- V1-M3 adds private native implementations for the platform backends: DX12 on Windows, Vulkan
  on Windows/Linux, and Metal on Apple. Each backend owns device creation, texture allocation,
  resource-state transitions, triangle PSO creation, command recording, submission fencing, and
  the offscreen `Present` contract without leaking native types into public headers.
- The native Vulkan RHI requires Vulkan 1.1 and `shaderDrawParameters` for canonical Slang
  SPIR-V 1.3 artifacts, plus `multiDrawIndirect` for GPU-driven submission. Device selection rejects unsupported candidates before shader
  creation and enables the required features on the selected graphics device.
- `renderer.contracts` uses the native backend on the host platform when Slang is enabled. Set
  `NEXORA_SLANG_SPIRV_PATH` or `NEXORA_SLANG_METAL_PATH` manually when running the executable
  outside CTest; CMake sets these paths automatically for the CI test.
- `Tools/Build/NormalizeShaderReflection.py`'s constant-buffer size lookup has now been run
  against a real `slangc` (2026.18) SPIR-V and Metal reflection JSON, not just written against
  the documented schema: the initial key-name guesses (`uniformSize`/`byteSize`/`size` directly
  on the constant-buffer node) did not match, exactly as the module's original docstring warned
  they might, and were replaced with the byte size real slangc actually reports
  (`elementType.sizes[*].value`, with the flat keys and the container's own `sizes` kept as
  fallbacks). `build.shader_crosscompile` passing is now real end-to-end validation, not just a
  script that has never seen real slangc output.

## DXIL scope

The portable Slang release does not ship `dxcompiler` for Linux or macOS, so a stock portable installation cannot run `slangc -target dxil`
without a separately supplied downstream compiler (`error[E00100]: failed to load downstream compiler 'dxc'`) -- this was confirmed
against slangc 2026.18, not assumed. The default build therefore compiles and validates DXIL only on Windows,
where `dxcompiler` is reliably available; `NEXORA_SLANG_DXIL_OUTPUT` and the crosscompile test's
`DXIL_ARTIFACT` are simply absent on other hosts rather than pointing at a path that was never
produced, and the canonical reflection's `backends` list only ever names backends actually
validated on that host (never a hardcoded `["dxil", "spirv", "msl"]` regardless of what ran).

## V1-M3 scope

- The milestone gate is the same basic offscreen workload on DX12, Vulkan, and Metal. `Present`
  validates the final resource state; it is not a window-system swapchain present.
- The RHI intentionally keeps the public API small: the native implementations currently cover
  the texture/pipeline/graphics-command subset exercised by the V1-M3 gate. Compute/copy queues,
  multi-queue timelines, descriptor indexing, persistent PSO disk caches, transient heap aliasing,
  and window-system swapchains are later expansion points rather than silently emulated here.
- The DXIL leg of `build.shader_crosscompile` is exercised by the Windows CI matrix; local builds
  can keep `NEXORA_ENABLE_SLANG=OFF` when `slangc` is not installed.

## V2-M3 command contract

Command lists expose backend-neutral compute dispatch and indirect-draw recording. Diagnostics count
compute dispatches, indirect draws, and readbacks independently, allowing the normal GPU-driven path
to assert that it never maps GPU output. Resource barriers include source and destination queues so
RenderGraph, rather than a backend or pass callback, owns queue transfers. The validation backend
executes the complete portable contract. Vulkan now also records a real `vkCmdDrawIndirect` from
host-visible indirect command storage and reports it independently in device diagnostics; the
offscreen gate exercises that path on a Vulkan-capable Linux host. Vulkan also creates compute pipelines, exposes four backend-neutral storage-buffer slots, and provides the complete deterministic culling, LOD, Hi-Z, compaction, classification, and command-generation kernel. The Linux native gate requires an exact CPU/GPU comparison before RenderGraph binds its generated Vulkan-compatible indirect buffer for drawing; compilation, dispatch, and counters alone do not satisfy the gate. Readback is available only through the explicitly test-only
`ReadBufferForTesting` API and is counted independently; production recording remains readback-free. `ReadTextureForTesting` is the equivalent test-only texture seam: it waits for device idle, copies the whole 4-byte-per-pixel texture into tightly packed host memory, restores the texture's recorded layout, and counts as a readback. Vulkan, D3D12 and Metal implement buffer readback for their native acceptance gates; custom backends throw `std::logic_error` until their own native evidence exists, and depth textures are rejected.
D3D12 now records compute dispatch and canonical-stride `ExecuteIndirect`, accounts for both in
diagnostics, and obtains its compute PSO bytecode from the Windows DXIL artifact. Its buffer
path keeps upload staging separate from default-heap UAV-capable GPU storage, binds the four
fixed shader slots (`t0`, `u1`, `u2`, `u3`), records the required copy/state transitions, and
provides test-only buffer readback. On 2026-10-02, the local Windows NVIDIA GTX 960 host passed
`renderer.v2_gpu_driven` with an SDK `dxc`-generated `sm_6_0` artifact and an exact
`CompareGPUDrivenResults()` match. Metal now loads the same full kernel from a separate Slang-generated artifact and runs it through
the same graph/CPU oracle on macOS. Native queue/timeline separation and full target-host parity
evidence remain open before V2-M3 can be accepted.

`Nexora/RHI/IndirectCommand.h` fixes the indirect-buffer ABI once for every backend. Its first four
32-bit words are the common non-indexed draw arguments used by Vulkan, D3D12, and Metal; five
classification words follow, for a 36-byte stride. `IndirectCommandABI.inc` is the shared C++/Slang
source of word offsets. Native backends consume the four-word prefix at that stride and must not
declare a backend-private command record. This is an append-only binary contract: changing an
existing word or its offset requires a new ABI version rather than an in-place reinterpretation.

## Editor draw-list command contract

The public command-list contract includes vertex/index-buffer binding, indexed draws with base
index and vertex offsets, per-command scissor rectangles, and texture-slot binding. Devices also
expose transient buffer creation and bounded uploads so UI hosts do not need backend-native buffer
types. The validation backend checks resource existence, upload bounds, sampled-texture state, and
all bindings required by an indexed draw. Phase B adds explicit, validated constant-buffer binding;
scene submission binds vertex, index, constant, sampled-texture, and scissor state. Backends that
have not implemented this expanded subset
fail explicitly through the default interface methods; they must not silently translate indexed UI
geometry into non-indexed draws.

Texture uploads use tightly packed RGBA8 bytes plus an explicit row pitch. `Submit` returns a
monotonic completion value; resources referenced by that submission remain in use until
`CompletedSubmissionValue` reaches the value or `WaitForSubmission` returns. This lets bounded UI
upload rings and replaced atlas generations retire without assuming that queue submission is
synchronous. Current native devices complete `Submit` before returning, while the contract and
validation backend preserve the completion-value boundary for asynchronous implementations.

## HDR color textures

`TextureFormat::Rgba16Float` maps to native four-channel binary16 storage on D3D12, Metal
and Vulkan. The device must support sampling and rendering in that format. Vulkan creates
the HDR render pass on first use. External Presentation imports remain owned and allocated
by their external executor. Transient heap aliases remain limited to the supported 8-bit formats.

## Whole-buffer access dependencies (V2-GFX-1 prerequisite)

`CommandList::TransitionBuffer` accepts backend-neutral `BufferBarrier` scopes: `ShaderRead`,
`StorageReadWrite` and `IndirectRead`. `Undefined` is allowed only as the conservative prior scope,
never a destination or a discard operation. Dependencies cover the entire buffer. Invalid handles,
enums, rendering-scope recording and post-submission recording fail before native barrier emission.
Access scopes describe GPU dependencies; unlike texture layouts, they are not a second global
resource-state machine. Existing device diagnostics count texture and buffer barriers together.
The default method throws for custom backends that do not implement the extension.

Vulkan emits a whole-buffer memory barrier with shader/indirect stage and access masks, including
same-access storage WAW dependencies. Unknown prior access uses all-command memory read/write
scope. Logical queues share the existing native family, so queue-family indices remain ignored.
D3D12 uses its actual tracked GPU buffer state and existing upload preparation, maps scopes to
SRV/UAV/indirect states, and emits a UAV barrier for storage destinations even without a state
change. Metal uses tracked shared-buffer hazards across encoder/command-buffer boundaries; a
buffer dependency ends an active compute encoder and requires rebinding pipeline and buffers for
subsequent dispatch. No native asynchronous multi-queue synchronization is implied.

The caller owns buffers through submission completion and serializes resource uploads, mutation,
destruction and submission against recording. D3D12 buffer recording now uses the private snapshots
described below; texture recording now uses the transactional snapshots described at the end. All C++ modules must rebuild for the extended virtual interface;
the stable C ABI and shader artifact/profile requirements are unchanged.

## Limited independent compute recording admission

`GraphicsDeviceCapabilities::independent_compute_recording` defaults false for unmodified/custom
backends. Validation advertises it as a portable model, D3D12 and Metal admit the isolated buffer
paths below, and Vulkan advertises it when its selected native queue supports compute. It admits exclusively owned buffer-only compute lists recorded
against disjoint, caller-retained buffers and immutable pre-created pipelines. Vulkan's list-local
command pools and immutable per-dispatch descriptor sets provide that isolation; handle/pipeline
lookups remain protected by the device mutex. Creation, upload, mutation, destruction and submission
stay serialized by the caller. This compute flag does not admit graphics, textures or shared-buffer reads; the separate limited
color-target flag below admits graphics.

RenderGraph consumes this limited flag for its explicit opt-in bounded scheduler. Every worker
finishes before coordinator submission, and the graph waits for each returned completion value
before list retirement. Native logical queues still alias one queue. Allocator/descriptor reuse
across asynchronous submissions and separate queue-family transfers remain unimplemented.
The broad `GraphicsFeature::ParallelCommandRecording` remains disabled/unimplemented until its
remaining backend, lifetime, toolchain and performance gates pass. Existing shader feature
admission cannot use the limited flag to bypass that feature gate.

## D3D12 buffer recording snapshots (V2-GFX-1 slice)

Each D3D12 command list owns its allocator, native list, binding addresses and buffer preparation
snapshots. First use captures the validated generation, device revision, committed native state and
pending-upload flag under the device mutex. Copies and state transitions update only that list's
snapshot. Abandoning a list does not consume staging data or modify committed GPU state. Resource
creation, upload, mutation, destruction and submission remain caller-serialized against recording;
resources and immutable pipelines must outlive all lists and their submission completion.

Before closing or executing a list, `Submit` checks every referenced buffer still exists at the
captured revision. CPU uploads, accepted potential GPU writes and nonempty readbacks invalidate
older snapshots, including readers. Compatible immutable SRV/indirect submissions now preserve
that data revision, admitting the shared reads described below. Stale lists throw `std::logic_error`
before execution and require fresh recording; no stale command repair is attempted. `Dispatch` also requires all
four canonical bindings and revalidates their handles before recording.

After `ExecuteCommandLists` accepts work, submission commits consumed uploads and advances the
revisions of buffers prepared for potential UAV writes, even if a later signal/wait fails. Buffers decay to `COMMON` at the
execution boundary on the single DIRECT queue; subsequent lists transition from that committed
entry state. Test-only readback likewise commits after native execution and leaves buffers in
`COMMON`. Never replay an already accepted list. Failure after queue acceptance still requires
draining before list/resource destruction; device-loss recovery remains separate.

The bounded graph scheduler admits disjoint buffer-only Compute passes through
`independent_compute_recording`. It joins every worker before ordered synchronous submission and
waits completion before allocator retirement. `renderer.d3d12_recording_isolation` uses the same
native workload and CPU oracle as the Vulkan test: 320 isolated dispatch comparisons, 48 graph
comparisons, forced four-way overlap, failed-batch sentinels and successful buffer reuse. Additional
D3D12 cases verify abandoned initial uploads/state changes, stale upload/submission/readback/handle
rejection and six CPU comparisons. Without native DXIL/device support it explicitly skips; Slang
Windows builds require execution. This does not enable texture/graphics concurrency, asynchronous
allocator reuse, shared reads, GPU validation-layer acceptance or the full parallel feature gate.

## Metal GPU-driven compute and worker ownership (V2-GFX-1 slice)

With Slang enabled, `GPUDriven.slang` produces a separate `GPUDriven.metal` artifact on every host.
`NEXORA_SLANG_COMPUTE_METAL_PATH` selects that artifact at device construction; the native backend
compiles its `computeMain` and retains the library/function for the device lifetime. A requested
missing/empty/non-UTF-8/invalid artifact or missing entry point throws; it never substitutes the
embedded no-op. Without that opt-in, the previous triangle/compute-smoke baseline is preserved and
cannot satisfy the full GPU-driven acceptance gate. No shader or SDK baseline is raised.

Each list owns its command buffer, compute encoder and four-slot buffer-handle snapshot. Bindings
may precede `BindPipeline`; setting a compute pipeline creates an encoder as needed and replays
all cached bindings. A whole-buffer barrier ends the active compute encoder and invalidates the
pipeline binding; callers rebind the pipeline before dispatch. The new encoder replays retained
binding identities. Canonical GPU-driven dispatch requires all four slots and revalidates handles.
Metal's tracked shared-buffer hazards order encoder boundaries and the existing single queue.

Compute recording entry points, command-buffer creation, PSO creation and idle waits use local
`@autoreleasepool` scopes; ARC strong fields retain encoders/command buffers past pool drainage.
Buffer lookups use the device mutex. Lists have one recording owner at a time and independent,
disjoint buffer-only compute lists may record concurrently. Callers pre-create immutable pipelines
and resources and serialize creation, upload, mutation, destruction, submission and device/pool
lifecycle against recording. Referenced resources/device outlive lists and completion. Submission
stays coordinator-owned and synchronous; allocator/encoder reuse across asynchronous submissions
and general texture/graphics concurrency are not admitted.

`ReadBufferForTesting` waits for the queue, validates the whole range, copies shared storage and
counts one nonempty readback. Empty in-range reads validate but do not increment the counter;
invalid ranges/stale handles throw. This seam is for test acceptance; production compute/indirect
recording remains readback-free. Managed/private buffers are outside this storage contract.

Slang-enabled macOS gates require both full `renderer.v2_gpu_driven` stage/CPU comparison and
`renderer.metal_recording_isolation`: 320 isolated dispatch comparisons, 48 serial/four-worker graph
comparisons, timed four-way overlap, aborted-batch sentinel preservation and successful buffer
reuse, plus encoder WAW-boundary replay and offset/empty/invalid/stale readback cases. Missing
native artifacts/device is an explicit skip in optional builds and a failure when native execution
is required. Linux cross-compilation proves artifact generation, not Metal runtime correctness.
The broad parallel feature, GPU validation-layer acceptance, full V2-M3 parity and measured physical
GPU performance remain open.

## Independent color-target recording and transactional textures

`independent_graphics_recording` defaults false for custom devices. Validation and the native
Vulkan, D3D12 and Metal backends admit disjoint color-target lists with immutable, pre-created
pipelines. Each list has one recording owner; the caller retains device/resources through list
retirement and completion, and serializes creation, upload, mutation, destruction, submission,
readback and lifecycle against recording. Shared textures never qualify; compatible buffer reads
also require the separate admission below. This limited flag leaves the broad parallel feature disabled.

Texture first use captures generation, revision, committed state and native metadata under the
device mutex. Transitions and render-target validation use private state; abandoned lists do not
change committed state. `Submit` validates every captured texture before native execution and
commits final state/revision only after queue acceptance. Readback invalidates prior snapshots;
Validation texture uploads do too. Stale lists throw before execution and require fresh recording.
This policy includes same-state and read-only references. Accepted work must complete/drain before
list destruction; caller mutation cannot race snapshots. It does not add asynchronous retirement.

D3D12 snapshots retain native resources; its allocator/list retire before snapshots release. RTV
slots come from a checked 256-entry heap and return on caller-authorized texture destruction;
allocation failure returns the unpublished slot. Never destroy a texture before all lists referring
to it retire, even when no work was submitted. Metal snapshots retain textures with ARC and local
autorelease pools cover graphics recording; encoders/command buffers release before snapshots.
Graphics PSO binding validates the captured target format, and render areas cannot exceed its extent.

D3D12/Metal `ReadTextureForTesting` waits for the queue and copies RGBA8/BGRA8 through a private
staging buffer, packing padded GPU rows into exactly width * height * 4 bytes. D3D12 restores the
committed native state; Metal uses tracked blit hazards. Queue acceptance advances the texture
revision even if a later wait fails. Invalid size/state/stale handles reject; successful copies
count one readback. Production graph execution performs none. This adds no native texture-upload
API, depth/float readback or separate native queues.

All native texture recording targets share one oracle: 24 mixed-format/extent targets, six scopes
per list, forced four-worker overlap, reverse submission and exact nonempty serial/parallel pixels;
abandonment/retry and stale submit/readback/handle rejection; 512 sequential retired allocations;
and eight color-target graph comparisons with failed/cancelled-batch sentinel preservation and replay.
Optional builds explicitly skip absent artifacts/devices; Slang-enabled native CI requires execution.
Linux Vulkan validation is software-device correctness evidence. Windows/Metal runtime results
require their hosted jobs. Physical-GPU performance, shared-texture reads and asynchronous reuse
remain open.


## Immutable shared buffer reads

`shared_buffer_read_recording` defaults false and is independent of compute/graphics admission.
Validation and Vulkan/D3D12/Metal implement compatible same-queue, same-access immutable buffer
reads with separate writable outputs. The graph still requires explicit callback opt-in and complete
resource declarations. Any shared write, access/queue handoff or dependency ends the cohort;
textures remain disjoint. All workers join before ordered, synchronous coordinator submission.
The caller keeps buffers, upload sources, pipelines and device alive and immutable through all
recording/submission/completion, and serializes mutation, readback and lifecycle. This flag adds
no asynchronous reuse, GPU queue concurrency or automatic protection from undeclared callback writes.

D3D12 marks a snapshot potentially writable whenever UAV preparation occurs, even without dispatch
or when shader source happens to read only. Callbacks must declare UAV bindings as writable;
shared-reader admission covers SRV/indirect access, without shader-source inference.
Accepted potential writes advance the buffer data revision; compatible SRV/indirect uses preserve
it. CPU uploads and nonempty readbacks still advance it, so older readers reject before execution.
Upload consumption and COMMON decay still commit on queue acceptance. Multiple initially recorded
readers may copy the same retained staging revision: later copies promote a buffer from COMMON to
COPY_DEST when needed, and each individual ExecuteCommandLists boundary decays buffers to COMMON.
The native backend still submits one list per synchronous Execute call. Changing queue/list
batching or staging ownership must revisit this invariant. Abandoned/cancelled copies never consume
committed upload state. Empty in-range readback validates without invalidating snapshots.

The shared compute oracle runs parallel first over an initially pending shared input, then serial,
plus failed/cancelled sentinel preservation and replay: 64 exact CPU comparisons and timed four-way
overlap. The graphics oracle shares one fresh indirect argument buffer across two overlapping
color-target passes and compares both outputs exactly with serial direct drawing. D3D12 adds reverse
pure-reader submission, upload/readback/GPU-writer invalidation, empty-read compatibility and recovery.
Portable tests keep custom admission closed and reject write/read, read/write, write/write and
access handoffs. Native Windows/Metal execution requires hosted acceptance; Linux Vulkan correctness
and validation do not establish physical-GPU performance or close the broad parallel feature gate.
All C++ modules rebuild for the appended capability; stable C ABI and shader/SDK baselines stay fixed.

## DXIL artifact stage and profile admission

Device Shader Model support and selected bytecode readiness are separate checks. The portable
`InspectDxilProgram` reads DXBC container version/size and bounded part ranges, rejects duplicate
or overlapping executable parts, validates the embedded DXIL program/bitcode range and LLVM magic,
and returns the entry stage and numeric Shader Model. It supports the implemented vertex,
fragment and compute entry stages; libraries and advanced stages remain closed. Unaligned input
is safe. Scratch storage/time are bounded by the supplied part table; allocation failure returns
no metadata. Input storage stays caller-owned for the duration of the synchronous call.

`RequireDxilArtifact` throws `std::invalid_argument` for absent/malformed metadata, a mismatched
stage or an artifact older than the requested profile. The D3D12 constructor applies this to every
explicitly requested Slang entry artifact. PSO creation first checks device requirements, then
checks every selected stage's actual artifact profile before native PSO allocation. Compute and
graphics use separate artifacts: compute's SM6.0 does not limit a graphics SM6.6 pipeline, and a
high device limit cannot authorize a newer requirement against older bytecode. With no DXIL
minimum requirement, the existing absent-artifact FXC triangle fallback remains available.

This is metadata admission, not a DXIL validator, checksum/signature verifier, compiler-provenance
check, preview opt-in or proof of executable feature support. Native PSO creation still validates
its shader/root-signature contract. `CheckGraphicsRequirements`/`SelectGraphicsPath` remain device
checks; callers separately admit the selected artifact. No shader profile, SDK or compiler baseline
is raised, and no SM6.9/6.10 Preview feature becomes implemented. The complete compiler/artifact
readiness matrix and target-host advanced execution gates remain open.

`renderer.dxil_artifact_readiness` runs portable stage/profile, numeric 6.9/6.10, truncation,
malformed/out-of-range/overlapping/duplicate-part and unordered-table checks on synthetic metadata.
Those fixtures are not executable shaders. Slang-enabled Windows native builds additionally inspect
the real generated vertex/fragment SM6.6 and compute SM6.0 artifacts, create baseline PSOs and
reject a newer artifact requirement when the device itself supports it, and reject an explicitly
requested compute artifact that contains a vertex program. The native fence event is created last
so constructor rejection cannot leak its raw handle. These checks submit no GPU work. Linux portable acceptance cannot certify D3D12 execution. The new exported C++ helpers require
module rebuild; the stable C ABI is unchanged.

## Opt-in completed submission GPU timing

`CreateDevice(backend)` keeps timing off. `CreateDeviceWithOptions(backend, {true})` requests
best-effort native timing; `gpu_timing_support` and `gpu_timing_enabled` distinguish API support
from the construction-time opt-in. Custom devices default unknown/disabled; Validation reports
unsupported and never fabricates a GPU observation. Default native lists allocate no timing query
or readback resources, record no timing commands and publish no timing completion stream.

`DeviceDiagnostics::gpu_timing` owns only source, the last observed user-list completion token and
optional milliseconds. Tokens can be sparse (private D3D12 fence operations use the same timeline).
No value means unavailable; an observed zero interval remains distinct from unavailable. Timing
measures the native command-buffer interval, including its resource work, not CPU recording,
display latency, utilization or physical-GPU provenance. Query collection occurs after existing
submission completion; it adds no GPU wait or completion callback. Disabled/private readback/idle
operations do not replace the last user-list observation. Resource readback counters continue to
count the explicit data-testing seams, separately from opt-in completed timestamp collection.

Each Vulkan list optionally owns one two-query pool. It resets/writes TOP/BOTTOM timestamps,
checks queue counter width and period, and reads value/availability pairs after the existing fence
without WAIT. D3D12 lists own query pairs and readback buffers, use the observed queue frequency,
and collect after the existing fence; device-removed fence sentinels reject completion. Query
resources retire after native list/pool cleanup or completed submission. Metal uses completed
command-buffer GPUStartTime/GPUEndTime with runtime availability and valid nonzero origin checks.
No additional Metal query allocation or callback is introduced.

Optional allocation/query failure, invalid periods/intervals and ambiguous wrap windows remain
unavailable while rendering proceeds. The counter-width/CPU-completion upper-bound conversion is
shared with Presentation through the RHI detail helper; CPU duration never substitutes for native
time. Abandoned, stale-rejected or cancelled unsubmitted lists publish nothing. An accepted
submission failure retains the existing drain-before-retirement/no-replay contract.

`renderer.submission_gpu_timing` verifies default-off and Validation-unavailable behavior, reverse
native submission, owning observations after query retirement, exact pixels and timed-cohort
cancellation/replay. The native isolation executables also run with `--gpu-timing`, preserving all
compute CPU/sentinel/revision checks while collecting completed native intervals. Missing native
artifacts/device fails native-required Slang gates; optional runs report native unavailability.
Software timestamps prove API/lifetime correctness; physical calibration and matched serial/parallel
CPU/GPU/memory budgets remain separate acceptance. C++ modules rebuild for the appended options/
capabilities/diagnostics and new factory; stable C ABI, SDK/shader baselines and module relationships
are unchanged.

## Optional bounded Vulkan command allocator reuse

`DeviceCreationOptions::enable_recording_resource_reuse` is default off. Vulkan explicitly enables
its `recording_resource_reuse_enabled` snapshot when requested; Null, D3D12 and Metal leave it false.
The old device factory and default options keep allocating/freeing list command pools as before.
All C++ modules rebuild for appended options/capabilities/diagnostics; stable C ABI is unchanged.

With this option, the device owns at most eight idle command pool/primary-buffer pairs. Each live
list exclusively owns its pair, including after its submission completes, until list destruction.
Never-submitted lists can retire immediately; submitted lists become reusable only after Submit's
existing native fence succeeds and records that list's completion token. Acceptance followed by a
submission/wait failure leaves it ineligible for reuse. No extra GPU wait is added. Query pools,
upload resources and framebuffers retain their existing list/completion ownership and are not cached.
Native descriptor pool storage can follow the bounded allocation after exclusive retirement, as below.

Retirement resets an eligible command pool before releasing any remaining descriptor, query or
framebuffer references. Reset failure, ineligible retirement and cache overflow destroy the pair.
A fixed device array makes retirement allocation-free; a device mutex protects cache pop/push and
counters. The newly owning list begins the reset primary buffer and records independently. Device
shutdown performs its existing drain then destroys every cached pool before other native objects.
The caller must still retain submitted lists/resources until completion and destroy lists before
the device; device/resource mutation and queue submission retain their existing synchronization.

Diagnostics report successful newly allocated pairs, cache acquisitions and current idle count.
These are native command-pool events, not descriptor reuse, GPU memory, actual worker concurrency
or asynchronous allocator/timeline support. Eight limits the count, not a byte budget. The complete
ParallelCommandRecording feature remains disabled/unimplemented and Submit remains synchronous.
Native compute and color-target oracles run with timing enabled, test held completed/abandoned
lists, exclusive reuse and overflow, then compare every real GPU output across repeated cohorts,
failures, cancellation, stale snapshots and 512 target allocation/recycling cycles.

### Retired descriptor pool storage

The same opt-in Vulkan cache retains at most two native descriptor pools per idle allocation:
eight command allocations and sixteen idle descriptor pools total. Live lists may grow beyond two
pools for larger workloads; the limit applies to retained idle storage, not active work or bytes.
Retirement first resets the completed/unsubmitted command pool, dropping recorded references,
then resets candidate descriptor pools. Successful resets transfer at most two pools into fixed
cache storage. Reset failure, extra pools and cache overflow destroy storage after command-buffer
cleanup. Acquisition removes the whole package exclusively; constructor allocation/begin failures
destroy all acquired native storage. Shutdown destroys the cached pools after its existing drain.

A new list consumes every prewarmed pool in order before allocating more 32-set blocks. Allocation
failure does not advance the pool cursor. `vkAllocateDescriptorSets` and full snapshot writes still
run for each dispatch; live sets are never shared or rewritten. Native reset frees the previous
sets only after their list retires. Per-list timestamp/query resources remain independent and new.
Diagnostics add native descriptor pool creation, cache acquisition and current idle counts, all
Vulkan-specific. Acquisition counts storage transfers, not reused logical sets or GPU memory.

The native reuse oracle records96 unique workloads across three pools, abandons them, retains only
two pools, re-records using both before creating the third, holds completed lists without returning
storage, and verifies192 CPU results across execution and another abandoned replay. Existing
serial/four-worker, 320 dispatch,48 graph,64 shared-input, failed/cancelled and graphics/query oracles
also run. Benchmark JSON reports matched descriptor storage creation/acquisition counters; smoke
checks verify fresh default pools and exclusively warmed opt-in storage. This is synchronous
retirement reuse; asynchronous timelines, full feature admission and physical budgets remain open.

## Opt-in D3D12 Enhanced Barriers

`DeviceCreationOptions::enable_enhanced_barriers` defaults to false. D3D12 marks the bounded
implementation present only when the build SDK exposes `ID3D12GraphicsCommandList7`; enablement
also requires the separately queried hardware support and a successful native list7 probe. An
unavailable optional request retains legacy barriers. Other backends ignore this D3D12 request;
no feature support is inferred. Existing factories, SDK/shader baselines and stable C ABI remain
unchanged; all C++ modules rebuild for the appended option and diagnostic fields.

The private adapter projects each admitted whole-resource transition into separate synchronization,
memory-access and texture-layout fields. Copy, shader, render-target and indirect usage have
explicit scopes. Shader synchronization includes graphics DRAW finalization for static descriptors.
Undefined/common layout-only points use ALL with NO_ACCESS, avoiding NONE's prohibition on later
resource access in the same execution scope. Undefined texture contents are discarded. UAV/WAW
buffer dependencies emit same-access buffer barriers; buffers have no texture layout. Unknown or
unadmitted projections reject before native emission. Existing revision validation and transactional
list-local snapshots still control submission; failed/cancelled recordings commit no resource state.

An enabled device uses enhanced texture barriers for both user lists and private texture readback,
which restores the committed layout. It does not mix legacy/enhanced texture transitions without a
COMMON bridge. Buffer readback starts a separate ExecuteCommandLists scope, where buffers implicitly
return to legacy COMMON. The legacy path remains the default and provides the same output oracle.
Accepted user-list diagnostics count enhanced buffer/texture barrier emission; rejected/abandoned
lists and private readback do not increment those counters.

`renderer.enhanced_barrier_projection` verifies portable usage policy and explicit Null unavailability.
The Windows compute/graphics recording oracles also accept `--enhanced-barriers`, retaining CPU/pixel,
shared-reader, stale/replay, cancellation and timing checks. They report actual enabled status and
require nonzero native counters when enabled; an unavailable device explicitly tests legacy fallback.
Portable projection, SDK-header syntax checks or enabled=0 output do not prove enhanced native
execution. Aliasing, subresource ranges, multiple native queues and asynchronous handoffs remain
outside this slice; full V2-GFX-2 GPU-validation/target acceptance stays open.

## Bounded native tessellation and baked mesh fallback

`PipelineDescriptor` appends backend-neutral `topology`, `patch_control_points` and
`graphics_shader`. Defaults retain the existing triangle path. PatchList requires exactly three
control points and the Triangle bootstrap shader variant; TriangleList requires zero patch points.
PreTessellatedPatch selects a baked 16-triangle/48-vertex mesh shader. Compute rejects graphics
variants/topology, and invalid enum/combinations reject before native allocation. The public
`EffectivePipelineRequirements` adds tessellation1.0 for a patch without weakening explicit tiers;
`RequirePipelineCapabilities` applies it on every backend. No implicit fallback occurs on creation.

Vulkan enables core tessellation only when queried supported, then builds a four-stage patch PSO
with explicit tessellation state. D3D12 assembles VS/HS/DS/PS with PATCH topology and records a
three-control-point IA draw. Their tessellation implementation flag describes this bounded route;
it does not close V2-GFX-2. Metal rejects native patches through admission and compiles the explicit
PreTessellatedPatch MSL fallback. The caller selects preferred/fallback requirements explicitly.
Requested missing, malformed or wrong-stage artifacts throw; there is no silent shader replacement.

The bootstrap curved patch has fixed factor4 and a nontrivial bowed boundary. Native draws require
exactly3 vertices, baked fallback draws48; indexed/indirect paths for these bounded variants are
not admitted. Ordinary triangle draws retain their existing behavior. All modules rebuild for
appended C++ descriptors/cache keys; stable C ABI and existing SDK/profile baselines stay unchanged.
Arbitrary patch counts, fully general shader assembly and Enhanced Barriers remain separate work.

Pipeline creation loads immutable stage artifacts; referenced temporary Vulkan modules retire
after native PSO creation. Registry publication failures release the unregistered Vulkan PSO.
Pipelines remain caller-owned until DestroyPipeline, outlive all recorded lists and are created
before worker recording. Resource/recording/submission ownership, transactional texture state,
failed/cancelled cohort retirement and default serial execution retain their existing contracts.

`ShaderStage` adds TessellationControl/Evaluation bits8/16; binding validation, layout hashes and
cooked binding metadata preserve them. PipelineCache identity includes topology, patch count and
shader variant, so native, baked and ordinary paths cannot alias even with the same shader hash.
Cooked format1 retains the same encoding; older readers reject unfamiliar stage bits. Entry names
remain part of cooked payload identity. This is metadata/cook coverage, not general Runtime native
hull/domain program assembly. `HasSpirvEntryPoint` reads bounded SPIR-V1.0-1.3 entry metadata for the
Vulkan1.1 baseline; it does not validate shader semantics, provenance or interfaces. Selected DXIL
hull/domain and fallback vertex artifacts undergo the same stage/explicit-minimum checks as other
entries. Hardware/model query success never substitutes for the selected artifact's profile.

The Slang build emits native TCS/TES SPIR-V, baked VS SPIR-V and VS/PS MSL; Windows additionally
emits HS/DS/baked VS DXIL SM6.0. Existing graphics SM6.6 and compute SM6.0 baselines are unchanged.
The generated Tessellation.reflection.json records real entry stages,64-byte fallback frame layout,
source/include/artifact hashes, topology and profile/variant identity. Baked SPIR-V must omit the
Tessellation capability. Configure the explicit environment paths through CTest or the shader
outputs documented in Shaders/README.md; an absent optional compiler does not install itself.

`renderer.tessellation` always checks portable admission, bounded entry parsing, new stage bits,
cache identity and draw bounds. Slang/native tests require real RGBA/BGRA images, nonempty curved
output different from the ordinary triangle, native/baked parity within one channel step and two
worker failure/cancellation/successful replay. Missing/wrong requested stages reject before native
PSO creation; Windows also checks selected HS/DS/fallback profiles. Metal runs real baked output
while reporting native tessellation unavailable. These tests do not certify physical performance,
all tessellation authoring, asynchronous scheduling or complete Enhanced Barrier acceptance.

## Bounded per-draw variable rate shading

`PipelineDescriptor::shading_rate` defaults to `Full` (1x1). `Coarse2x2` adds VRS tier1 admission
without weakening explicit requirements; invalid rates and compute-pipeline VRS reject before PSO
allocation. The rate participates in complete pipeline/cache identity even though native D3D12
stores it as dynamic command-list state. Other backends retain full rate and reject coarse requests;
callers select the full-rate fallback explicitly. No SDK/shader baseline or stable C ABI changes.

When list5 declarations exist, D3D12 records a tier1 implementation and probes the native interface
separately from hardware support before enabling it. Coarse graphics binds query a list-owned list5
reference and call RSSetShadingRate(2x2) with passthrough combiners. Every subsequent graphics bind
on that list restores its requested rate, including full-rate pipelines and later rendering scopes.
Live native references remain list-owned until the existing submission completion/abandonment
retirement. Accepted user-list diagnostics count coarse direct/indirect API draw calls; rejected or
cancelled lists publish no count. No per-primitive rate, rate image, tier2 combiner or queue change
is added. Full-rate-only lists make no shading-rate native calls.

`GraphicsFeatureCapability::implemented_tier` independently caps admitted backend implementations.
Zero preserves the previous four-field report semantics (all reported hardware tiers); a nonzero
ceiling rejects newer requirements with InsufficientImplementedTier. Hardware `tier` remains the
actual query result. D3D12 VRS advertises a tier1 implementation even on tier2 hardware, so tier2
requests cannot pass merely because the device supports them. All C++ modules rebuild together.

`renderer.shading_rate` checks admission/cache identity/implementation ceilings, and uses native
RGBA/BGRA gradients for the selected coarse or full-rate fallback. The oracle requires identical
triangle coverage, at most32/255 channel error at64x64, full-rate restoration after a coarse scope,
forced two-worker recording, abandonment/cancellation sentinels and replay. This fixed fixture's
quality bound is not a content-wide quality guarantee or performance budget. Tests report actual
native enablement/counts; a full-rate fallback does not certify VRS execution. Broader VRS/Ultimate,
physical performance and complete V2-GFX-4 acceptance remain open.

## Bounded D3D12 mesh shader and GPU-produced visibility

`GraphicsShaderVariant::MeshTriangle` selects a separate native MS/PS pipeline, with implicit
MeshShader1.0 and DXIL SM6.5 requirements and distinct cache identity. Patch/compute combinations
reject. The DXIL metadata reader admits Mesh stage bit32 only at SM6.5 or newer. D3D12 requires the
actual selected mesh artifact and DXIL fragment stage, checks explicit minimum profiles for both,
and creates an aligned native pipeline-state stream through Device2. It attaches no VS/HS/DS/GS,
input layout or stream output. The shared frame CBV is visible to graphics stages, including MS.
Missing/wrong/old requested artifacts fail before PSO allocation; no silent shader substitution.

SDK list6/Device2 availability, hardware tier and successful interface probes remain separate.
The implemented tier is capped at1.0. Native interfaces/PSOs remain privately owned; publication
failure returns the new handle and releases unregistered native state. Other backends reject the
mesh request and callers select their existing compute/indirect raster fallback explicitly.

A bound MeshTriangle pipeline admits `BindStorageBuffer(0, statistics)` inside its rendering scope.
This is a read-only, at-least-five-word uint buffer; other graphics storage slots/variants reject.
BindPipeline resets this private input, so it must be rebound explicitly. Preparation captures the
same handle generation/revision and immutable SRV address as existing buffer reads. CPU mutation,
nonempty readback or potential GPU writes invalidate stale recorded input. Compatible shared
readers preserve revisions. Device/resources must outlive all lists and completion as before.

`DispatchMesh(1,1,1)` is the only admitted built-in mesh dispatch. It requires rendering, the mesh
pipeline, a valid explicit input and list6. Ordinary/indirect IA draws reject on mesh pipelines.
GPUDriven.slang writes its visible count at statistics word4; the mesh shader reads that GPU value
and calls SetMeshOutputCounts for zero or three vertices/one triangle. The coordinator always
submits one mesh group; it performs no CPU count decision. Accepted-list diagnostics count mesh
API dispatches, including zero-output groups. Abandoned/stale/cancelled work publishes no count.

Mesh stage bit32 survives reflection/layout and cooked metadata; unknown bit64 still rejects.
The optional existing Windows Slang target emits MS6.5 DXIL plus real input/entry reflection and a
source/artifact identity manifest. Baseline VS/PS6.6, CS6.0 and SDK options remain unchanged.
Vulkan's bounded1.1/SPIR-V1.3 entry reader explicitly does not admit a Mesh execution model.
All C++ modules rebuild for appended types/diagnostics and the new virtual method; stable C ABI
and existing cooked format1 encoding remain unchanged. This does not add Runtime MS/PS assembly.

The native oracle compares GPU-computed inside/outside-frustum counts with the CPU reference,
then compares actual mesh output with GPU-generated native indirect draws in RGBA/BGRA. It also
checks bounded dispatch/input rejection, abandoned/stale work, shared-input two-worker recording,
failed/cancelled cohorts and successful replay. A fallback-only run is not mesh execution proof.
General meshlets, amplification shaders, indirect mesh dispatch, cross-backend mesh support,
physical performance and the full Ultimate/V2-GFX-4 gates remain open.

The mesh and shading-rate Windows oracles also accept `--enhanced-barriers`, running the same
output/lifetime/reset checks on the requested enhanced device and reporting actual accepted-list
barrier counts. Graph ShaderRead buffers may use pixel, non-pixel or combined native SRV states;
all three project to shader-read memory access. Mixed SRV/UAV states remain unadmitted. The SDK
adapter regression covers this boundary explicitly. Neither unavailable enhanced requests nor
Linux pure-policy checks certify native D3D12 execution.

## Optional bounded native Work Graphs

`NEXORA_ENABLE_D3D12_WORK_GRAPHS` defaults off. Opt-in requires Windows native D3D12, SDK list10
interfaces, a discovered SDK dxc.exe (or explicit NEXORA_DXC_EXECUTABLE), and the existing Slang
compute fallback. It independently compiles lib_6_8 HLSL nodes; baseline Slang/profiles stay unchanged.
Runtime device queries still separate hardware tier, compiled implementation and successful native
list10/Device5 admission. The implementation tier is capped at1.0. New C++ virtual methods/types
require module rebuild; stable C ABI and cooked ShaderModuleArtifact encoding remain unchanged.

CreateWorkGraph admits a bounded visible-record expansion recipe, implicitly requiring WG1.0 and
SM6.8 without weakening explicit requirements. It loads the requested bounded DXIL library, checks
actual profile against requested minimum and device maximum, then validates real native program/
node properties: one named program, producer/consumer nodes, one producer entry with eight-byte
CPU input, and no local root arguments. Missing/wrong library kinds reject before native state
creation; entry ABI mismatches release temporary native state before handle publication. A dedicated
root signature exposes only the output UAV. No arbitrary shader resources are implicitly inherited.

WorkGraphInput is two uint32 words, count/first_object_slot. Count is0..8 and slot ranges cannot
overflow or produce the invalid UINT32_MAX slot. The GPU producer fans out child records, whose
consumer writes five-word visible instances (slot,generation1,mesh11,material13,LOD0). This is a
fixed bootstrap recipe, not general graph authoring, GPUScene integration or frustum culling.
The existing GPUDriven compute/indirect path is the explicit fallback/reference for equivalent
known-visible candidates. Library kind/profile metadata never implies Node/RT exports: the
single-entry DXIL inspector still rejects libraries, and actual exports/ABI require native checks.

BindWorkGraph selects an immutable program and resets its explicit output binding. BindStorageBuffer
slot1 supplies at least160 bytes; DispatchWorkGraph validates it and records one CPU input record.
D3D12 copies that record during recording. Each list retains at most four program snapshots and
four dispatch contexts, each with a fresh private backing resource and INITIALIZE. Exact native
MinSizeInBytes is used, capped at64MiB/context; native-valid zero uses no fabricated allocation.
Command-list interfaces retire before private backing, state objects, roots and query resources.
No backing memory is shared between live contexts, cached or asynchronously reused.

Output buffers use existing potential-UAV-write revisions and caller/graph-owned dependencies.
CPU mutation/readback invalidates stale lists. Program destroy/recreate invalidates recorded handles;
Submit validates all snapshots before closing/executing. Private references preserve safe cleanup
for abandoned/rejected lists, and all submitted objects still outlive completion. Ordered submission
remains synchronous on the existing native queue. Accepted diagnostics count graph API dispatches,
including zero-child fanout; they do not count GPU child invocations. Graph/ordinary-compute binding
switches restore their respective private root signatures and program state.

renderer.work_graph checks input/profile/tier admission, real GPU compute/CPU visible records with
untouched sentinels, fanout0/1/8 and high uint slots, forced two-worker failure/cancellation/replay,
missing/wrong libraries and actual compiled wrong entry ABI. Native runs also test stale output/
program generations, abandonment, four distinct copied CPU records/private contexts and mixed
Graph/Compute/Graph execution. Generated manifests record requested profile, actual compiler version
and source/binary hashes, with native execution explicitly pending. Fallback-only/compilation output
is not native Work Graph proof. General graphs, graphics nodes, async queues, physical budgets and
SM6.9/6.10/full V2-GFX-5 acceptance remain open.

The Windows node oracle also runs `--enhanced-barriers`, preserving the same CPU/compute,
revision and cancellation checks and requiring nonzero accepted enhanced buffer barriers when
the feature is enabled. A legacy/unavailable route must leave these counters zero.

## Bounded native triangle rays and compute reference

`RayTracing.h` adds C++ scene/program handles and fixed record layouts; the stable C ABI is
unchanged. A scene contains one to eight finite, nondegenerate, non-indexed triangles. Native
D3D12 privately owns upload vertices/instances and immutable BLAS/TLAS. Construction records
BLAS build, a UAV dependency, TLAS build and a second UAV dependency on the existing direct
queue, and waits for completion before publishing the handle. Build scratch retires after that
wait. This explicit resource creation does not count as an application ray dispatch or hide a
production readback. Resource creation/destruction, mutation and submit remain caller-serialized
against recording; independent lists may read the same immutable scene/program.

`CreateRayProgram` selects `Pipeline` (tier1.0, library SM6.3) or `InlineQuery` (tier1.1, compute
SM6.5). Explicit requirements can raise these minimums. Hardware, SDK, compiled artifacts and
implemented tier remain separate; the implementation ceiling is1.1 and never admits DXR1.2/SER.
With native Windows and the existing Slang option, real reflection validates `t0` acceleration
structure, `t1` 32-byte ray inputs and `u1` 16-byte hits, including member offsets. Generated
private arrays pin exact compiled recipe bytes, and the manifest records compiler/source/artifact
identity. Runtime validates actual library/entry metadata and profile, then exact recipe identity
before native creation. Library kind alone does not infer ray exports. The state object validates
three required exports, a triangle hit group, 16-byte payload, eight-byte attributes and recursion1;
private shader tables use 64-byte-aligned records and validated native shader identifiers. Missing,
wrong-kind, low-profile and same-profile changed-recipe artifacts fail before dispatch. General
custom ray program/cooked-library assembly is outside this bounded recipe.

`TraceRays(program, scene, input, output, count)` accepts1–64 rays, distinct input/output buffers
and at most eight immutable per-list snapshots. It privately binds the dedicated root and either
`DispatchRays` or an inline-RayQuery compute PSO; no CPU hit result chooses GPU work. Scene/program
state, shader tables, AS and captured buffer resources outlive every native command-list interface,
including abandonment. Submit revalidates program/scene generations and ordinary input/output
revisions before Close/Execute; rejected or cancelled lists publish no ray counters. Selecting rays
invalidates the ordinary bound pipeline; an explicit `BindPipeline` restores compute/graphics state.
`ray_dispatch_calls` and `inline_ray_dispatch_calls` count accepted API dispatches, including misses,
rather than GPU invocations or speedups.

Ray inputs store origin/minimum/direction/maximum. Invalid non-finite/zero direction or invalid
finite distance ranges produce primitive `0xfffffffe`, distance0 and zero barycentrics without
issuing hardware rays. Misses use primitive `0xffffffff`, the input maximum and zero barycentrics.
Hits report primitive index, ray-parameter distance and two triangle barycentrics. Fixtures avoid
ambiguous coincident/edge intersections; floating output comparisons allow1e-4, not a general
cross-device precision guarantee.

`ComputeShaderVariant::RayReference` explicitly selects a separate lower-SM float Moller–Trumbore
compute shader on Vulkan/D3D12/Metal and has a distinct complete pipeline-cache identity. It uses
packed counts/triangles/rays at slot0, four-word hits at slot1 and the existing compute binding
snapshot contract; default GPUDriven pipelines remain unchanged. Validation rejects this native
kernel rather than simulating a ray result. The double-precision CPU oracle compares real compute
and selected native ray results for1/2/8 triangles and1/64 rays, canaries, misses/nearest hits,
non-unit/invalid rays, forced two-worker failure/cancellation/replay and mixed Ray/Compute/Ray
roots. Native tests also cover stale/destroyed handles, CPU mutation, abandoned lists and snapshot
capacity, under both legacy and requested Enhanced Barriers. Fallback-only/compilation results do
not certify DXR execution. Native Vulkan/Metal RT, AS updates/compaction, broader lighting, DXR1.2,
SER, physical performance and the complete V2-GFX-3 gate remain open.

When both native programs are admitted, the ray oracle records Node/Ray/Node in one list and
compares both visible-record outputs and the ray result. Ray selection clears the logical bound
Work Graph; a later node dispatch requires explicit rebind. Each path retains its own roots, state,
backing/table/AS resources and native command-list interfaces until list destruction/completion.

## Bounded native triangle-scene refits

`UpdateRayScene(handle, triangles)` requires `Capabilities().ray_scene_refit_enabled`. This defaults
closed and is admitted only on the explicitly selected independent pinned runtime with native ray
support. Hosted system-runtime execution at0a4acdad segfaults in both ray fixtures, while both
isolated preview suites pass36 updates per barrier mode; the exact crashing native call is not yet
established. Preserve ordinary system-runtime immutable scene construction without ALLOW_UPDATE
and reject updates before GPU work. Raw DXR support alone does not authorize this bounded recipe.
The admitted D3D12 ordinary1–8-triangle recipe keeps the
same triangle count, one triangle geometry, vertex format/stride and the existing TLAS instance
count. Empty,
nonfinite/degenerate geometry, changed counts, stale handles and OMM scenes reject before native
execution or publication. Other backends and builds without pinned ray artifacts explicitly throw
unsupported. General topology/material/heterogeneous-instance edits and OMM updates/compaction
remain open.
The C++ virtual surface/diagnostics require consumer rebuilds; the new diagnostic is appended to
preserve existing aggregate field order. The stable C ABI is unchanged.

`RebuildRayScene(handle, triangles)` is the explicit full-native-build alternative on admitted native
ray backends, including the ordinary system route. It accepts bounded count changes, replaces the
scene only after completion, preserves previously recorded snapshots, rejects OMM/stale/invalid
requests and increments only `ray_scene_rebuilds`. It does not imply update/performance support.

Only admitted updatable BLAS/TLAS builds request ALLOW_UPDATE. Each update allocates private replacement
vertex/instance/result storage and uses actual PERFORM_UPDATE with the previous BLAS/TLAS GPU
addresses as sources. Queried update scratch is separately bounded to64MiB per resource; zero
scratch remains valid. BLAS UAV dependency precedes TLAS update and a final TLAS dependency precedes
publication. The same direct queue completes a fence before replacing the handle's scene snapshot.
No CPU traversal result drives production geometry or GPU work. `ray_scene_refits` counts successful
published scene updates; initial builds and rejected/failed updates do not increment it.

Mutation stays caller-serialized against recording/submit. Lists recorded before publication retain
the old complete scene; later lists capture the new scene under the same live handle. Destroying the
handle still rejects submission of recorded lists. Source AS, upload/result/scratch resources,
allocator and list remain device-owned after native execution is accepted until completion. A late
Signal/wait failure retains one bounded pending build, leaves the published scene unchanged and
rejects further AS construction/refits until device recreation. Device shutdown attempts queue idle
before releasing retained resources. Native completion-failure injection and physical device-loss
acceptance remain separate from ordinary hosted output/lifetime coverage.

Native fixtures perform four updates for each1/2/8-triangle pipeline/inline recipe, compare512 old/
new outputs to the double-precision CPU oracle, keep earlier lists through later publication and
check invalid/topology/OMM/stale rejection and canaries. The same fixtures run with legacy/enhanced
barriers and the existing preview/SER suite. Physical performance and full V2-GFX-3 remain open.

## Bounded shared-BLAS instance sets

`CreateInstancedRayScene(triangles, transforms, options)` copies one to eight absolute row-major
transforms into an ordinary scene sharing one BLAS. Local triangles times instance count must not
exceed eight. Every matrix and transformed geometry extent validates before GPU allocation.
Default scene creation still selects one identity instance. Ordinary system runtime creation and
full rebuild retain their immutable build flags; compaction opt-in and transform/geometry refit
still require the separately admitted private runtime. Vulkan/Metal/Validation creation explicitly
rejects; callers may select the existing compute reference with baked world-space triangles.

Hits use the flattened instance-major index `instance * localTriangleCount + primitive`, bounded
to0..7, without changing the16-byte hit ABI. Native instance IDs encode this base; pipeline,
inline-query and SER shaders add it to the local primitive. Single-instance/OMM indices stay
unchanged. The existing lower-profile reference sees the same instance-major world geometry and
returns matching indices/distances/barycentrics; it does not claim native instancing.

`SetRaySceneTransforms` replaces every absolute matrix with the same instance count and retains
the shared BLAS/vertices. The singular setter admits only a one-instance scene. Geometry refit,
compaction relinking and full rebuild preserve all matrices; rebuild recalculates primitive bases
if local triangle count changes, subject to the total bound. Changing instance count requires a
new scene handle. All operations are caller-serialized; old lists retain their complete prior AS,
instance upload and primitive mapping. Existing construction-fence publication and accepted-failure
quarantine apply. The transform diagnostic counts scene publications, not individual instances.
C++ consumers rebuild; stable C ABI, shader profiles and module dependencies are unchanged.

Fixtures pair1/2/8 local triangles with8/4/1 instances, compare every instance's primitive base and
exercise two overlapping workers, failure/cancellation/replay, retained old/new lists and
refit/compaction/rebuild mapping. Private fixtures compare704 CPU results each; system and baked
compute fixtures compare320 each. Private acceptance requires63 refits/27 rebuilds/36 compactions/
45 transform publications per barrier mode. System modes require12 rebuilds with all three update
counters0. General heterogeneous meshes, instance masks/materials, lighting, asynchronous retirement
and physical/full V2-GFX acceptance remain open.

## Bounded TLAS instance transforms

`SetRaySceneTransform(handle, RayInstanceTransform)` replaces the ordinary scene's absolute
object-to-world3x4 row-major matrix; identity restores object space. It requires the admitted
private `ray_scene_refit_enabled` profile and rejects OMM/stale/unadmitted requests before GPU work.
The bounded recipe accepts finite translation components up to1e8 in magnitude and basis-row
lengths from1e-4 to1e4. A determinant magnitude greater than1e-6 times the product of row lengths
rejects singular/nearly dependent bases. CPU geometry bounds conservatively reject transforms
whose absolute intermediate world extents exceed finite float storage. Reflection is admitted;
this is not a general unbounded numerical-transform contract.

A transform operation retains the existing BLAS/object-space vertices, allocates private instance/
TLAS/update-scratch storage and records only actual out-of-place TLAS PERFORM_UPDATE with the
matching original build flags. A TLAS UAV dependency and queue completion precede publication.
Previous lists retain their complete old snapshot; new recording captures the replacement under
the live handle. The appended `ray_scene_transform_updates` counts successful publication only,
separately from geometry refits, full rebuilds and compactions. These operations preserve the
current matrix, including TLAS relinking after BLAS compaction. The shared pending-context policy
retains all accepted sources/results/scratch/allocator/list resources after Signal/wait failure;
subsequent AS construction/mutation rejects until device recreation. Mutation remains caller-
serialized against recording/submit. Stable C ABI, shader profiles and module dependencies stay
unchanged; C++ consumers rebuild.

Fixtures compare translation, rotation/nonuniform scale and reflection with CPU-transformed
geometry, retained old/new lists and identity reset, then verify geometry-refit/compaction/rebuild
preservation, invalid/stale/OMM rejection and canaries. Each native fixture compares704 outputs;
private legacy/enhanced acceptance before the additional instance-set fixtures requires36 transform updates,54 explicit geometry refits,
18 full rebuilds and27 compactions per mode. Unsupported native recipes exercise the existing
world-space GPU compute reference with192 comparisons per size/mode without claiming TLAS work.
General heterogeneous instance assembly, general edits/lighting, completion-failure injection and
physical acceptance remain open.

## Explicit bounded BLAS/TLAS compaction

`CreateRaySceneWithOptions(triangles, {true})` explicitly admits compaction metadata for the ordinary
1–8-triangle/one-instance recipe. Default `CreateRayScene` and false options retain their previous
runtime-specific immutable/updatable build behavior. Compaction additionally requires the admitted
private refit runtime because TLAS relocation performs an update; unadmitted requests reject before
GPU work. Compactable BLAS/TLAS additionally request ALLOW_COMPACTION;
refits preserve that choice. The [official flag contract](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html#d3d12_raytracing_acceleration_structure_build_flags)
permits both flags together but warns of increased initial storage/build cost. Other backends reject
explicit compaction admission; the stable C ABI is unchanged and C++ consumers rebuild.

`CompactRayScene(handle)` rejects stale, unopted and OMM scenes before execution. It synchronously
runs three bounded resource-construction phases on the existing direct queue: GPU postbuild query
of BLAS compacted size and explicit eight-byte metadata readback; actual BLAS COMPACT copy and TLAS
out-of-place refit linking the new BLAS, followed by TLAS compacted-size query/readback; then actual
TLAS COMPACT copy. UAV dependencies order writes, queries and copies. Queried sizes must be
positive and fit both64MiB and the original per-AS buffer width. Allocate the exact queried extent and separately validate
256-byte destination GPU-address alignment; DXR does not require256-byte-aligned buffer lengths.
Each AS owns a committed resource, so adjacent suballocation strides do not need padding.
A relinked TLAS that cannot fit the original buffer bound rejects without replacing the scene. No strict shrinkage is
required. This is an explicit allocation operation with three completion waits and two metadata
readbacks, not an implicit frame/render or CPU-hit-result path.

Publication occurs only after final completion. Older command lists keep the old scene; new lists
capture the compacted scene. Compacted scenes retain update/compaction permission, tested with a
compaction/refit/compaction round trip. Full rebuilds preserve the original opt-in choice. Source/results/instances/query/readback/scratch/allocator/
list resources stay in the device-owned pending context throughout each accepted phase, including
late Signal/wait failure. The existing one-pending-build failure policy applies. Metadata validation
failure after a completed phase leaves the original scene unchanged; it publishes no counters.

Appended diagnostics count successful scene compactions and sum before/after native AS **buffer
widths**, not physical heap bytes, RSS, performance or guaranteed memory savings. Tests cover1/2/8
triangles across pipeline/inline/SER, old/new CPU output/canary checks and rejected admission/lifetime
cases. Private preview acceptance requires45 explicit refits (the original36 plus nine round trips)
and18 scene compactions per barrier mode before the additional transform fixtures above. OMM relocation, general scene compaction, native failure
injection, physical memory/performance and full V2-GFX-3 acceptance remain open.

## Bounded min-mip sampler feedback footprint

`SamplerFeedback.h` exposes an explicit metadata-footprint bootstrap program and16-byte GPU
requests (`float u/v`, `uint mip/enabled`). This recipe privately pairs a64x64 RGBA texture with
seven mips and16x16 mip regions; it does not attach to application textures or sample color data.
The paired texture supplies sampling metadata, so color upload is unnecessary. General material
feedback, virtual pages and residency integration remain separate work.

Native D3D12 requires independently queried feedback tier0.9/SM6.5, compiled Device8/list1 and the
existing Slang option. Its implementation ceiling is0.9 even on tier1.0 hardware. A full-mip/base0/
plane0/minLOD0 SRV and static point/clamp sampler satisfy tier0.9 restrictions. Actual reflection
validates the MIN_MIP feedback mode, root bindings,16-byte request offsets/types and16-byte root
constants; exact generated recipe bytes pin the write/pack programs before native PSO creation.
Shader provenance is retained without inferring native execution. Missing/wrong-stage/low-profile
or changed-recipe artifacts reject; builds without pinned artifacts inherit explicit unsupported
factories. Stable C ABI and baseline shader/SDK profiles are unchanged.

`DispatchSamplerFeedback(program, input, output, count)` accepts0–64 requests, distinct buffers,
input storage for at least one request and at least64 output bytes. Enabled1 requests with finite
UV in[0,1) and integer mip0–2 write feedback; other requests are ignored on the GPU. These mip
levels avoid small-tail ambiguity for this fixed footprint. Every call owns a fresh opaque
feedback texture, decoded4x4 R8_UINT texture and immutable shader-visible/CPU-clear descriptor
heaps. Clearing ignores the provided values and decodes to255. After write/UAV dependency,
ResolveSubresourceRegion(DECODE_SAMPLER_FEEDBACK) and a shader-read transition, a GPU kernel widens
16 decoded bytes to16 row-major uint32 outputs. Duplicate requests take the minimum mip; untouched
regions remain255. There is no production CPU result readback.

A live list retains at most four private contexts and immutable program/paired/root/PSO ownership,
all beyond native command-list interface lifetime. Submit checks program generations and ordinary
input/output revisions before Close/Execute. Abandoned/cancelled/stale lists publish no accepted
feedback calls. Resource creation/mutation/destruction/submit remain caller-serialized against
recording; disjoint workers share only immutable program/paired metadata. The diagnostic counter
counts accepted API calls, including clear-only count0, rather than sampler instructions or speedup.
Feedback selection invalidates the ordinary pipeline and Work Graph selection; explicit rebind
restores the chosen program. Private feedback textures use their own legacy transitions while
user buffers retain their requested legacy/enhanced route.

`ComputeShaderVariant::SamplerFeedbackReference` has a distinct complete pipeline-cache identity
and executes lower-profile compute on Vulkan/D3D12/Metal. Slot0 packs count plus four words/request;
slot1 returns the16 uint map, using existing four-slot compute snapshots. Validation refuses to
simulate this native kernel. Native tests compare real compute and CPU maps for0/1/16/64 requests,
invalid-only inputs, clear255, duplicate minima, untouched cells and output canaries. They also test
forced two-worker failure/cancellation/replay, wrong artifacts, stale/destroyed/abandoned resources,
four-context bounds, Feedback/Compute/Feedback and Node/Feedback/Node roots/heaps under both legacy
and requested Enhanced Barriers. Compilation and fallback-only enabled0 runs are not native feedback
proof. Arrayed/other feedback formats, application texture sampling/streaming/residency, physical
budgets and full V2-GFX-4/Ultimate acceptance remain open.

MIN_MIP decode explicitly uses source subresource UINT_MAX (the complete flattened opaque mip
chain) and destination slice0. Per-mip source0 is not valid for this recipe. Windows execution
remains required independently from the compute oracle; mismatch diagnostics retain all map words.

## Explicit D3D12 adapter selection

`DeviceCreationOptions::d3d12_adapter_policy` applies to the ordinary and isolated preview factories.
`Default` preserves ordinary high-performance hardware preference with WARP fallback and preview
WARP selection. `Software` explicitly selects WARP; `PreferHardware` tries nonsoftware DXGI adapters
in high-performance order before WARP; `RequireHardware` never selects WARP. Explicit hardware
policies also exclude known Microsoft Basic Render Driver/WARP identity1414:008c, even when DXGI
omits its software flag. The ordinary `Default` retains its existing flag-based enumeration for
compatibility. Exhausted compatible hardware discovery throws `D3D12HardwareUnavailableError`.
DXGI enumeration/description failures,
resource exhaustion, device removal and other runtime failures propagate as ordinary runtime errors;
only unsupported feature-level/interface results allow the next candidate. Enumeration is bounded
to64 adapters and exceeding the bound fails. Invalid enum values and explicit policies on other
backends fail with `invalid_argument` before backend creation. Existing aggregate boolean fields keep
their order; all C++ consumers rebuild for the appended field. The stable C ABI is unchanged.

Both routes select the adapter through the same helper while retaining their own device creation
entry points. The independent preview factory still outlives its resources and never publishes global
state. Selection does not enable additional features or relax actual Shader Model, private-runtime,
artifact or per-pipeline admission. `software_device` conservatively reports DXGI software flags or
known WARP identity1414:008c, not physical-host acceptance. This corrects the hosted flag omission
without changing the ordinary Default adapter choice.
Windows tests exercise all four policies, submission/buffer witnesses, retained-device lifetime and
hardware-required success or its specific exhaustion error. The preview test has its own executable,
WARP/Agility deployment directory and working directory. Physical modern-feature correctness and
performance require separate target-GPU evidence.

## Isolated modern compute opt-in

`NEXORA_ENABLE_D3D12_PREVIEW` is default off and Windows-only. Stage the hash-pinned packages with
`Tools/Build/PrepareD3D12Preview.py --destination <external-directory>` and configure
`NEXORA_D3D12_PREVIEW_ROOT`. Only dedicated preview tests receive local WARP/Agility DLLs. The explicit
`DeviceCreationOptions::enable_d3d12_preview_runtime` uses an independent SDK721 factory; it never
changes global D3D12 configuration or OS settings. Experimental shaders require host Developer Mode.
The factory remains alive beyond the native device and resources. Other backends reject this option.

The fixed `LongVector69`, `LinearAlgebra610` and `GroupShared610` compute recipes require SM6.9 or
SM6.10;6.10 additionally requires per-pipeline `allow_preview_shader_models`, the private runtime
and independently queried F32 matrix/vector support or at least65536 shared bytes. Unknown queries
fail closed. Pipeline cache identity includes the permission. Actual DXIL stage/profile and exact
build-generated recipe bytes are checked before PSO creation. Dispatch accepts one group only,
distinct input/output buffers at slots0/1 with at least128/32 bytes, and the existing four bindings.
Existing recording snapshots/revisions handle abandonment and stale resources. Outputs are integer
weighted sums, four F32 matrix/vector results or a16384-element shared-memory reduction. The declared
shared ceiling is static, not a runtime allocation API. Baseline SDK, Slang profiles, stable C ABI and
cooked wire formats stay unchanged; all C++ modules require a coordinated rebuild. No Vulkan/Metal
execution is implied. Both PR635 Windows preview jobs verify all three native recipes on pinned
app-local WARP, including generic SM6.10 permission admission. Broader modern shader/cooking
integration and physical GPU performance remain open. Variable group-shared limits retain static
array sizes as required by the published specification; runtime dynamic allocation is not required.
execution is implied. Both PR635 native Windows preview jobs accept these three fixed recipes
on pinned app-local WARP. The published variable group-shared feature changes the device limit and
compile-time ceiling; static array sizes remain required. General shader/cooking and physical GPU
acceptance remain open.

Actual attached DXIL models are checked independently from omitted caller minimums. SM6.9+ stages
must satisfy the queried device limit; actual6.10 bytecode additionally requires explicit pipeline
preview permission and the private runtime, including the generic GPUDriven entry. Only trusted
in-process FXC5.0 fallback stages bypass DXIL metadata parsing. Lower-profile default behavior is
preserved. The native test includes undeclared-minimum6.10 rejection and opted PSO creation.

Sampler feedback separates queried support from runtime enablement. Hosted system-runtime
execution returns mip0 for an explicit mip2 request despite correct GPU inputs; the identical
strict fixture passes on the isolated pinned preview runtime. The failing adapter does not
report the software flag, so adapter classification cannot establish runtime readiness. Native
feedback is therefore admitted only with explicit independent preview-runtime creation and the
tested SM6.10 profile, independently of the adapter flag. Raw support/tier and implementation
metadata remain available. Other devices use the real lower-profile compute variant. This gate
is intentionally conservative until other runtime routes pass equivalent native acceptance.
Whole-map MIN_MIP decode uses UINT_MAX source/destination indices. Preview acceptance requires
native execution and exact output/canary equality; no runtime component or physical GPU is
inferred to be faulty from this comparison. Resource ownership/default device selection stay
unchanged. Physical-adapter acceptance remains separate.

## Bounded SER recipe

Default-off `NEXORA_ENABLE_D3D12_SER` requires the preview build and Slang baseline rays/reference.
`RayTracingMode::ReorderedPipeline` adds implicit SM6.9 and independent SER requirements. The
published HLSL Device Support rule requires both SM6.9 and raytracing; guarded OPTIONS22 separately
records `actual_shader_reordering_support`. False means no actual reordering, not invalid HitObject
or SER semantics. Missing queries remain unknown. Compiled recipe, support and enablement remain
separate. The RT implementation ceiling stays1.1 until OMM is implemented.

Actual DXC reflection checks t0/t1/u1 and32/16-byte ray/hit layout, exact pinned library bytes and
native shader identifiers before creation. HitObject TraceRay/Reorder/Invoke reuses the existing
root/state/table and per-list ownership/revision contract. `ser_ray_dispatch_calls` counts accepted
SER API calls only after submission, included in ordinary ray counts; rejection/cancellation does
not publish calls. Lower-profile ordinary rays/compute remain explicit alternatives. WARP validates
outputs without actual thread reordering; hardware coherence/performance and full SER acceptance
remain separate. Native preview Windows evidence is pending.

## Bounded opacity micromaps

`NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS` is default off and requires the pinned preview SER recipe.
`CreateOpacityMicromapScene` pairs1–8 triangles with low-four-bit OC1 two-state subdivision1 masks
(A corner, center, B corner, C corner). Set bits are opaque. Native construction builds an actual
OMM array, UAV dependency, linked BLAS, UAV dependency and TLAS, then waits its private creation
fence. Mask/description/index/result resources are retained with the immutable scene; OMM owners
outlive linked BLAS/TLAS. Every native allocation remains bounded64 MiB; scratch retires after
construction completion. Creation/mutation/destruction/submit remain caller-serialized.

`ReorderedOpacityPipeline` adds actual RT1.2 to SM6.9/SER admission and config1 OMM permission.
Only the OMM build option raises the bounded implementation ceiling to1.2; SER alone stays1.1.
Scene/program opacity mismatches reject before dispatch. The existing pinned SER library,16-byte
payload, three shader-table records, dedicated roots and generation/revision/snapshot contract
apply. `opacity_ray_dispatch_calls` counts successful submitted OMM calls as a subset of SER/ray
calls. Vulkan/Metal run the real explicit-microgeometry compute oracle without native OMM.
All16 masks and nearest transparent-front occlusion are checked independently; native proof is
pending Windows CI. Four-state/any-hit, higher subdivisions, updates and general material/cook/
lighting/physical acceptance remain open. Stable C ABI and cooked formats remain unchanged.

## Immutable VRS Tier2 images

`ShadingRateImage.h` adds a separate typed immutable source, without adding public texture formats.
The capability snapshot records the independently queried tile size; only valid tier2 tile queries
raise the bounded VRS implementation ceiling to2.0. `ShadingRate::Image` implies tier2 in complete
pipeline admission/cache identity. Factories accept raster extents1–4096 and exact tile-grid bytes
with baseline1x1/1x2/2x1/2x2 encodings. Private R8_UINT upload/transition waits its creation fence;
caller storage may change immediately after creation. Construction/mutation/submit stay serialized.

A graphics list explicitly binds a matching source after selecting its image pipeline. Draw,
indirect and mesh paths reject missing sources. Each pipeline rebind resets native image/base/
combiners and requires explicit image rebind. Up to16 unique snapshots retain sources beyond all
native command-list interfaces; repeated binding consumes no new snapshot. Submit checks generations
before Close/Execute. Disjoint workers may share immutable sources; stale/abandoned/cancelled work
publishes no accepted image calls. `shading_rate_image_draw_calls` is distinct from per-draw coarse
counts and does not count shaded pixels or speedups. Full-rate native comparison remains available
on other backends; Validation does not emulate rate images.

Preview tests additionally compile a DXC6.4 hardware SV_ShadingRate witness with the separately
pinned compiler. This does not raise ordinary Slang/SDK profiles. Tier2 native execution/quality,
caller-memory independence, reset, bounds and lifetime proof remain pending Windows CI. Mutable
GPU-authored images, additional rates, primitive controls and full physical/Ultimate gates remain
open. Stable C ABI and cooked wire formats are unchanged; C++ modules rebuild together.

Ray build preflight requires a nonzero result within the64MiB bound and bounds scratch separately.
A zero scratch requirement retains no scratch resource and passes a null scratch GPU address;
positive scratch retains the existing creation-fence lifetime. Zero result sizes remain errors with
operation/result/scratch diagnostics. Native preview acceptance must confirm these build paths.

## Explicit lower-profile modern compute equivalents

`LongVectorReference`, `LinearAlgebraReference` and `GroupSharedReference` provide baseline
Slang SM6.0/SPIR-V/Metal implementations of the fixed modern recipes. No modern feature bit or
preview runtime is implied. All variants preserve the t0 input/u1 output and four-root binding ABI,
one group, distinct input/output resources of at least128/32 bytes, unchanged output canaries,
and the existing per-list snapshots/generation validation. Variant identity participates in PSO
cache identity. Append-only enum identities preserve all existing modern and feedback recipes;
all C++ modules require a coordinated rebuild, with no stable C ABI or cooked-format change.

The scalar group reduction computes the same unsigned result without64KiB shared storage. Every
entry uses one thread per group, matching the existing Metal dispatch contract. Artifact selection
is explicit and validates entry/stage through existing backend admission. Absent artifacts fail
before pipeline creation; no reference is silently substituted for a selected modern recipe.
Preferred/fallback choice remains the caller's responsibility. General shader authoring and physical
performance are outside this bounded equivalent; native and hosted acceptance remains pending.

For these reference variants, Vulkan and Metal capture all four buffer generations/data revisions
at each dispatch under the device mutex. CPU writes advance revisions; Submit rejects a changed or
recreated resource before native Close/queue acceptance. Accepted GPU writes publish revisions;
immutable shared inputs preserve theirs. This reference bookkeeping is per command list. Callers
still retain resources until completion under the existing synchronous ownership contract.

Successful `CreateDeviceWithOptions` records the latest created backend/vendor/device/driver in
the active Core diagnostic session's bounded `context.txt`. This is a last-creation observation
(including probes), not proof that the device is currently presenting. Diagnostic I/O cannot
propagate an exception or change device ownership, lifetime or admission behavior.


## Optional linear blend skinning compute

The appended LinearBlendSkinning recipe uses the shared [SkinningABI](include/Nexora/RHI/SkinningABI.inc)
fixed input/output slabs. Vulkan/DX12/Metal admit four distinct live bindings, fixed sizes and bounded
X-only groups; Vulkan/Metal add this recipe to immutable revision snapshots, while DX12 retains its
existing buffer tracking. Native artifact routes preserve baseline compute profiles; validation
refuses GPU simulation. The optional [GpuSkinning owner](../GpuSkinning/README.md) supplies copied
palettes/inverse-transpose normals, submission/lifetime ownership and an explicit borrowed output
buffer without production readback. [Native acceptance](../../Tests/GpuSkinning/gpu-skinning-validation.md)
passed ✅ four Vulkan/DX12 software profiles; two macOS profiles passed C++/offline Metal compilation.
Native queue separation/async retirement, full parallel graphics/GFX and physical/Metal
execution gates remain open.

The appended `CompressedPoseSampling` baseline recipe similarly uses the shared
[PoseSamplingABI](include/Nexora/RHI/PoseSamplingABI.inc), requiring four distinct full-size live
buffers and1..256 X groups, Y/Z1. Vulkan/Metal immutable revision snapshots and DX12's existing
buffer tracking protect this recipe. The optional GpuSkinning owner submits without production
readback and owns local TRS output with explicit consumer fencing. [Native validation](../../Tests/GpuSkinning/pose-sampling-validation.md)
passed ✅ four Vulkan/DX12 software profiles and two macOS C++/offline Metal profiles at `81356b76`
in [manual Cloud Action 47348668579](https://github.com/jimlee1972/Nexora/actions/runs/47348668579). Hierarchy/palette/draw integration, async queue retirement
and full GFX gates remain open.

The appended `PoseHierarchyPalette` baseline recipe consumes fixed
[PosePaletteABI](include/Nexora/RHI/PosePaletteABI.inc) static skeleton/vertex input and the existing
GPU PoseSamplingABI output to produce prepared SkinningABI input. Native Vulkan/DX12/Metal require
four distinct live buffers, full sizes for slots0/1/2 and bounded1..4096 X groups, Y/Z1; immutable
revision/handle validation remains active. The optional GpuSkinning owner explicitly orders all
three compute stages with buffer barriers and retains all resources/consumer fences, without
production CPU readback. [Native validation](../../Tests/GpuSkinning/animated-skinning-validation.md)
passed ✅ four Vulkan/DX12 software profiles and two macOS C++/offline Metal profiles at `618845e2`
in [manual Cloud Action 47353748438](https://github.com/jimlee1972/Nexora/actions/runs/47353748438). Native queue separation/async retirement, full GFX and
physical/Metal-device gates remain open.

The appended baseline `PoseMaskedBlend` recipe uses shared
[PoseBlendABI](include/Nexora/RHI/PoseBlendABI.inc) controls and two fixed PoseSamplingABI outputs.
All four distinct live bindings require complete sizes; native X-only dispatch is bounded1..256.
Immutable revision/handle snapshots remain active. The optional GpuSkinning blended chain adds four
explicit buffer dependencies, lazily creates the fourth pipeline and retains all source/config/
output resources and consumer fences, without production CPU readbacks. [Native validation](../../Tests/GpuSkinning/pose-blending-validation.md)
passed ✅ four Vulkan/DX12 software and two macOS C++/offline Metal profiles at `7a88a944` in
[manual Cloud Action 47360616659](https://github.com/jimlee1972/Nexora/actions/runs/47360616659). Async/parallel RHI, full GFX and physical/Metal-device gates remain open.

## Explicit owned deferred submission

`DeviceCreationOptions::enable_owned_deferred_submission` defaults off. Implemented Vulkan,
D3D12 and Metal devices expose `owned_deferred_submission_enabled` only when explicitly requested.
Validation and the base device refuse `SubmitOwned`. Existing `Submit(CommandList&)` keeps its
synchronous behavior, including when the new option is enabled. Earlier synchronous ownership
sections describe that borrowed submission path; the separate owning path follows this contract.
All C++ modules rebuild together; no stable C ABI is changed.

`SubmitOwned(unique_ptr<CommandList>)` consumes the command list even when admission rejects it.
It verifies native device identity, closed rendering scope, non-submitted state and the existing
resource-generation/revision snapshots before execution. It reserves one of64 fixed owning slots
before native acceptance and returns a positive monotonic completion value without requesting a
GPU completion wait. Capacity, disabled mode, null/foreign lists and stale snapshots throw rather
than waiting for capacity or falling back to synchronous submission. This bounds retained command
list count, not bytes or commands per list. Resource uploads and other API methods can still wait.

Vulkan retains an actual fence per accepted command; Metal retains a strong command-buffer
reference. Their fixed65 completion slots accommodate64 owned lists and one legacy synchronous
list. Polling advances only through a contiguous completed prefix. D3D12 uses its actual native
queue fence. `CollectCompletedSubmissions()` polls without waiting, finalizes completed timing and
releases command allocations/descriptors/framebuffers outside the native device mutex. Retirement
is ordered by completion value even after low slots are reused. `CompletedSubmissionValue()` only
queries; it does not destroy owning entries. `WaitForSubmission(value)` validates the value,
explicitly waits and collects. Successful `WaitIdle()` and healthy device teardown drain ownership.
The existing optional Vulkan eight-entry allocator/descriptor cache admits only completed lists.

Commands own their recording allocations, not caller buffers, textures, pipelines or the device.
Keep every referenced asset immutable and alive through the completion/collection boundary; keep
the device alive through all caller-owned lists and result owners. The coordinator must externally
serialize submissions, polls, waits, resource mutation and destruction. Independent recording
retains its existing restrictions. These methods are non-reentrant; this adds no worker callback.

Pre-accept failures destroy the refused command immediately. An accepted but unpublished/uncertain
failure pins its command with no successful completion token, poisons further owned admission and
requires a successful explicit native idle drain before release. Completion errors throw and retain
in-flight ownership. Hosts still own device-loss recovery; a failed native command is not a timing
or reuse success. The diagnostics distinguish owned submissions/retirements/pending entries from
legacy synchronous submission wait requests. Counters are diagnostics, not GPU overlap proof.

The bounded tests and accepted manual cloud reference are described in
[owned submission validation](../../Tests/Renderer/owned-submission-validation.md). This does not
close full ParallelCommandRecording, general RenderGraph deferred ownership, separate native
queue-family/timeline/aliasing synchronization, physical performance or V2-GFX acceptance.

✅ Selected owned-submission cloud reference accepted at `93fdb93c` in
[manual Action 47409071444](https://github.com/jimlee1972/Nexora/actions/runs/47409071444):270 regular plus90 focused cases,360 total, zero selected skips/
failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two actual macOS C++/
offline Metal profiles passed. The [source-bound receipt](../../Tests/Hardening/owned-deferred-submission-native-acceptance-2026-12-04.json)
records ten independently verified artifact identities and original successful jobs. Physical,
Metal-device, general graph/queue-family/timeline/aliasing and full graphics gates stay open.

### RenderGraph completion owner

RenderGraph now has an explicit ExecuteDeferred consumer of the admitted owned submission path.
The final cohort's commands remain device-owned while a move-only result retains graph-created
textures. It collects commands before image release; borrowed assets and pipelines stay caller-
owned. Previous cohorts wait once before successor callbacks. Ordinary Execute remains synchronous.
The [graph contract](../Renderer/README.md#explicit-owned-deferred-graph-completion) and
[accepted392-execution cloud reference](../../Tests/Renderer/deferred-graph-validation.md) distinguish
this bounded existing-native-queue path from full parallel/native multi-queue/aliasing acceptance.

✅ The bounded graph owner passed392 required executions at `0669544a` in
[manual Action 47415352226](https://github.com/jimlee1972/Nexora/actions/runs/47415352226), zero selected skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/deferred-rendergraph-native-acceptance-2026-12-04.json) preserves actual native graphics/compute/
indirect/lifetime proofs separately from macOS compilation and physical/full gates.

## Separate additive variant in the baseline pose-combination program

The appended baseline PoseMaskedAdditive variant accepts the distinct
[PoseAdditiveABI v1](include/Nexora/RHI/PoseAdditiveABI.inc) config, while PoseMaskedBlend retains
PoseBlendABI v1 bytes and nlerp behavior. Both compile from one source with a compile-time define
and use four distinct bindings: base,output,overlay,config. Vulkan,DX12 and Metal require the full
additive config extent before recording a dispatch; an old-size buffer throws before GPU execution.
Each shader accepts only its own magic/size, so a forged additive header cannot enable reference
indexing in the legacy program. Immutable resource snapshots, X-only1..256 dispatch and ownership
contracts remain active. Separate lazy pipelines have distinct shader/layout identities. The
optional GpuSkinning owner retains its five stages/four dependencies and later-consumer fences.
No capability tier, backend, queue or stable C ABI is added. See the
[composition contract](../GpuSkinning/README.md#bounded-single-layer-gpu-additive-composition) and
[accepted412-execution cloud reference](../../Tests/GpuSkinning/additive-pose-validation.md). Full graphics and physical
acceptance remain open.


## Opt-in native submission completion timelines

`DeviceCreationOptions::enable_native_submission_timeline` defaults OFF and independently selects
native completion for ordinary synchronous Submit and explicitly admitted SubmitOwned. Requesting
an unavailable mode throws; validation/Null refuses before creating work. No native/emulated or
legacy fallback is silently selected. Capability support/enabled plus `NativeSubmissionTimeline`
source distinguish None, VulkanSemaphore, D3D12Fence and MetalSharedEvent. Existing broad parallel
feature admission remains unchanged. Default routing stays single-queue; explicit native queue
handoffs preserve this same completion authority.
All C++ modules rebuild together; no gameplay C/Zig or shader ABI is changed.

Vulkan preserves default Vulkan1.1/fences. Requested mode negotiates loader/core1.2 when available,
or Vulkan1.1 plus KHR_timeline_semaphore; supported feature discovery prefers compatible devices
and explicitly enables that feature before creation. One device-owned timeline semaphore begins
at0 and signals the accepted monotonic submission value through actual QueueSubmit. Counter polling
uses GetSemaphoreCounterValue and explicit positive WaitForSubmission uses WaitSemaphores, including
already completed values. No CPU completion wait is added to SubmitOwned. Immediate upload/readback
fences remain separate. Unsupported initialization and semaphore/function failure unwind a guarded
completed backend owner. Feature-selection/core-object creation failures release their instance/
created core handles. No extra Vulkan SDK or mandatory baseline API bump is introduced.

D3D12 already uses its actual direct-queue fence; the option explicitly exposes that same authority,
not another fence/model. Values may be sparse due to private upload/idle operations. Requested mode
queries the native fence and preserves the last good value on device-removal sentinel while retaining
pending ownership and refusing further collection; the host must recreate a removed device. Metal
requested mode owns an actual MTLSharedEvent, encoded after all list encoders before commit. Counter
polling additionally requires retained command-buffer successful completion, so an event observation
alone never authorizes early native allocation release. Explicit waits retain native command-buffer
wait/error handling; no listener thread/notification callback is introduced. Metal GPU behavior remains
unaccepted without actual device evidence; macOS C++/ObjC++/offline shader compilation is separate.

Existing65 completion records/64 owned entries, pre-accept snapshot/identity/closed-list checks,
ordered retirement, native timing, optional allocator reuse, accepted-uncertain pinning, explicit
healthy idle drain and device-loss host responsibility remain. Timeline lifetime covers native drain
and all submitted lists; callers continue to own referenced assets/device through completion. The
existing coordinator must serialize submission/poll/wait/resource mutation/destruction; independent
recording retains its prior restrictions. There are no new public semaphore handles or worker callbacks.

Diagnostics identify the selected native source plus signal, query and explicit wait **requests**.
A request can complete immediately and counters do not measure blocking, overlap, GPU performance
or cross-queue synchronization. D3D12 query/wait counters are atomic for existing independent record
queries. RenderGraph ExecuteDeferred consumes these same values and collects commands before transient
image release, without a second graph timeline or changed borrowed-asset policy.

[Native timeline/model/graph validation](../../Tests/Renderer/native-timeline-validation.md) passed ✅520
required executions at `a827acae` in [manual Action 47488982421](https://github.com/jimlee1972/Nexora/actions/runs/47488982421),372 regular plus148 focused,
zero selected skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/native-submission-timeline-native-acceptance-2026-12-05.json) retains
ten verified ZIP/source/recipes/JUnit/SDK/shader/proof identities and106 canonical selected hashes,
including17 shared timeline inputs. Four actual Vulkan/lavapipe and DX12/WARP profiles passed;
two macOS C++/ObjC++/offline Metal profiles passed. Automatic Vulkan selection was tested; KHR
compatibility was not independently forced. Separate queues/families, GPU-to-GPU wait graphs, aliasing,
full ParallelCommandRecording, Metal-device parity, physical performance and V2-GFX gates remain open.

## Ordered owned dependency admission

The appended `GraphicsDeviceCapabilities::gpu_ordered_owned_dependencies` is a narrow promise:
Graphics/Compute SubmitOwned calls, serialized by their coordinator, preserve one ordered GPU
stream; after acceptance, the next list records against accepted logical resource revisions. Default
routing uses one native queue; explicit admitted native queue handoffs use GPU waits to preserve
that prefix across distinct queues.
Vulkan/D3D12/Metal enable this only with owned submission. Ordinary devices and the Validation
backend do not advertise it. Copy is excluded. No broad GraphicsFeature gate is enabled. RenderGraph
can opt in to GPU ordered dependencies without intermediate CPU completion waits, bounded by the
shared64 pending slots; capacity refusal retains normal error/drain ownership. Imported assets,
pipelines and device lifetime remain caller obligations until final completion/collection. Separate
native queue/family transfers, timeline GPU waits and aliasing are not implied. See the
[Renderer contract](../Renderer/README.md#gpu-ordered-deferred-dependencies) and
[accepted cloud reference](../../Tests/Renderer/gpu-ordered-graph-validation.md): ✅536 required
executions at `353a296d` in [manual Action 47491653160](https://github.com/jimlee1972/Nexora/actions/runs/47491653160),374 regular plus162 focused,
zero selected skips/failures/errors; four actual native Vulkan/DX12 software profiles and two macOS
compilation/offline profiles. The [receipt](../../Tests/Hardening/gpu-ordered-graph-native-acceptance-2026-12-05.json) retains original evidence.

## Strict ordered native queue handoffs

`enable_native_queue_handoffs` defaults OFF and requires explicit `enable_native_submission_timeline`.
Factory/Validation refuse invalid/non-native requests; support and enabled are separate capability
fields. No unavailable request silently aliases queues or falls back to emulation. Submission,
completion polling/waits, native mutation and destruction remain coordinator-serialized. Referenced
assets/device stay borrowed through completion/collection, with64 owned slots and65 completion
records. GPU-ordered dependencies now promise an ordered native stream rather than a single queue.
This feature deliberately waits across queue switches and makes no GPU overlap/performance claim.

D3D12 owns separate Direct and Compute queues and uses the same native fence authority. GPU
`ID3D12CommandQueue::Wait` orders every switch, including private graphics uploads/readbacks/builds;
successful signals publish the last ordered value. The last executed queue receives idle signals,
so compute-last work and accepted work with an unpublished signal cannot be retired by an unrelated
graphics signal. Typed COMPUTE allocators/lists use NON_PIXEL shader-read state, support buffer
compute only and keep legacy barriers (graphics may retain Enhanced Barriers). Buffers still decay
to COMMON at execution boundaries. Native timing uses each queue's actual frequency and preserves
best-effort unavailable observations. Default devices keep Direct routing and existing counters.

Vulkan admits two distinct queue indices only inside one family supporting Graphics+Compute with
at least two queues and native timeline support; strict unavailable discovery refuses before work.
Both queue types use the same family command-pool cache. Queue switches wait on the previous
submission's timeline value with ALL_COMMANDS scope, then signal the next value, preserving a
monotonic completion prefix. Existing `vkDeviceWaitIdle` drains both queues. Private immediate
upload/readback fences remain separate from the user submission timeline. This does not implement
ownership transfers between distinct queue families.

Metal owns two command queues. Each handoff list reserves an empty dependency buffer during
recording allocation, alongside its work buffer; each opted-in queue allows130 command buffers for
the bounded64 owning/one legacy cohort and gates. On a switch, Submit encodes a wait on the prior
shared-event value into the empty gate, commits it first, then commits the recorded work with its
new event signal. A wait appended after recorded encoders would be too late. The completion record
retains both buffers and requires successful gate/work completion plus event observation before
retirement. Unused gates release without commit. Idle waits retain all outstanding work references;
failed gate/work status remains an error and cannot authorize reuse as successful execution.

Diagnostics count actual admitted Graphics/Compute user submissions and enqueued GPU waits, not
stalls or overlap; CPU timeline wait requests stay distinct. Existing preaccept snapshot checks,
uncertain-owner pinning, healthy idle drain, query failure retention and host-owned device recovery
remain. [Validation](../../Tests/Renderer/native-queue-validation.md) passed ✅ 576 required executions at
`44e8b597` in [manual Action 47501306686](https://github.com/jimlee1972/Nexora/actions/runs/47501306686), 380 regular plus 196 focused, zero selected
skips/failures/errors. Both D3D12/WARP link modes executed native queues; 2 Vulkan
profiles explicitly refused unavailable queues, and macOS compilation/offline profiles passed.
The [receipt](../../Tests/Hardening/native-queue-native-acceptance-2026-12-05.json) retains original source-bound evidence. The
accepted cloud reference includes actual D3D12 software execution; Vulkan executes only when admitted,
otherwise strict refusal is evidence of availability only; macOS C++/ObjC++/offline Metal is separate
from GPU device acceptance. No broad GraphicsFeature gate, different-family/copy/unordered queue,
heap aliasing, physical/performance/full GFX or recovery completion is claimed.


## Independent queues and GPU memory reuse

All options default off. Rebuild consumers of the changed RHI C++ interfaces and structures
together. Unsupported explicit requests fail at device creation.

- Set `enable_owned_deferred_submission`, `enable_native_submission_timeline`,
  `enable_native_queue_handoffs` and `enable_independent_queues` together. `SubmitOwned`
  admits disjoint Graphics and Compute work without a CPU wait or an unconditional GPU wait
  on queue switches. Textures stay on Graphics.
- Add `enable_native_copy_queue` for a separate buffer and texture upload queue.
  `CopyBuffer(source, sourceOffset, destination, destinationOffset, bytes)` requires an
  open Copy list, distinct buffers and valid nonempty ranges. Copy lists reject rendering
  and pipelines. Use the device upload tickets for textures.
- Vulkan can also request `enable_cross_family_queues`. Inspect `cross_family_queue_support`
  for two lanes or `cross_family_copy_support` for three with a timeline-enabled probe.
  Strict admission requires at least two families. The device prefers compute-only and
  transfer-only families, creates distinct indices within shared families and uses command
  pools matching each queue. Buffers use concurrent sharing across selected families.
  Timeline waits carry visibility without exclusive ownership transfers. Graphics images
  remain exclusive. Unequal timestamp widths disable GPU timing. Only pools from the
  graphics family enter the command pool cache.

Each producer signals a separate completion object. Storage bindings, indirect reads, buffer
barriers and copies track whole buffers. A consumer waits for the latest use on each relevant
producer queue, including shared reads. Public completion remains a contiguous submission prefix.
Vulkan polls per-queue timelines and joins the required counters on a CPU wait. D3D12 uses
Direct, Compute and optional Copy lists with per-queue fences. A separate queue joins signals
in submission order and publishes the public fence. Idle issues fresh markers to every lane.
Metal commits a shared-event wait gate before the work buffer and checks both command status
and the producer event before advancing the prefix. Copy uses a blit encoder.

### Retired allocations and transient heaps

With the device budget disabled, `enable_gpu_memory_reuse` allows up to 32 entries totaling 64 MiB per device.
Vulkan matches allocation size, type and image/buffer class. D3D12 and Metal retain compatible
native resources. Buffers match byte length. Textures match dimensions, format and final state
against the next initial state. D3D12 creates fresh upload storage and preserves GPU buffer state.
Recreated objects have fresh handles. Initialize their contents before use. Keep borrowed objects
alive through recording and completion. The cache excludes live heap aliases.

`CreateHeapTexture` places an undefined-initial RGBA8/BGRA8 graphics target on a new heap
when passed an invalid owner, or at the same offset as a matching heap target. Each handle
retains the allocation independently. Use a single nonoverlapping interval per target, start
with a full render-target write, and keep the group alive until all uses retire. Prefer the
[RenderGraph lifetime planner](../Renderer/README.md#native-transient-heap-aliasing).
D3D12 activates placed resources with aliasing barriers. Vulkan binds alias-enabled images to
one allocation and orders prior accesses before initial layout transitions. Metal requires
placement heaps or managed linear texture pages, plus native handoffs. Its event gate orders heap use after prior graphics
work, including same-queue switches between distinct textures.

### Pending native acceptance

Static checks cover the portable C++ and Vulkan paths, plus cross-target syntax for D3D12
and Objective-C++ syntax with temporary Metal declarations. The Apple SDK, Windows SDK,
native execution and hardware overlap remain unverified. `renderer.native_queue_native`
exercises independent draw/dispatch, supported transfers, allocation reuse and readback.
`NexoraOwnedSubmissionTests --cross-family-vulkan` requires three queues spanning families.
`--independent-vulkan` requires three queues within one family. Compare GPU traces on physical
hardware. Submission, wait and allocation counters alone cannot establish overlap or speedup.

The separate `NexoraOwnedSubmissionTests --queue-overlap` mode requires a
non-software device, independent queues and comparable timestamps. It submits
eight pairs of independent draw and dispatch lists in alternating order,
checks pixel and compute readback and prints `RHI_QUEUE_OVERLAP`. It explicitly
waits between pairs for resource reuse. Gaps include those waits. The ordinary
queue fixture also requests timing but accepts `measured=0` when unavailable.
A measured zero intersection is a valid serialized result. This workload does
not set a minimum percentage or imply a speedup. Hardware acceptance is pending.

## GPU memory budgets and compaction

Enable managed allocation on Vulkan, D3D12 or Metal with a positive
`DeviceCreationOptions::gpu_memory_budget_bytes` or `auto_gpu_memory_budget = true`.
Leaving both at their defaults preserves the original allocation path.
`gpu_buffer_page_bytes` sets the target capacity for separate texture and buffer pages.
It defaults to 4 MiB and must be a positive multiple of 64 KiB.
Rebuild consumers after the Device interface change.

### Automatic budget detection

Automatic mode samples the selected device at creation and before each new
`PumpGpuMemory()` scan. Call `RefreshGpuMemoryBudget()` to resample without moving resources.
`GpuMemoryUsage()` exposes the source, reported budget, reported usage and effective limit.

| Backend | Sample | Fallback |
| --- | --- | --- |
| Vulkan | Per-heap samples with `VK_EXT_memory_budget` | Per-heap capacity |
| D3D12 | DXGI local segment budget and process usage | Dedicated video or shared system capacity |
| Metal | Recommended working set and current allocation size | One quarter of physical memory as a system estimate |

The automatic limit reserves 20% headroom and subtracts estimated external usage
(`max(reported usage - managed reservations, 0)`). Capacity fallback has no usage sample.
A positive creation limit also caps automatic mode. `SetGpuMemoryBudget` updates that ceiling,
including zero to freeze admission. Multiple heaps and unified memory can make the estimate
differ from OS residency. Sampling and maintenance belong on the device coordinator.

Vulkan uses the largest device-local heap for the overall ceiling and independently enforces
each native heap limit. Only reservations on the sampled heap offset its reported usage.
Separate host-visible heaps cannot inflate the device-local allowance. Under pressure empty
pages on the constrained heap are released first. Existing live ranges survive a budget cut.
`heap_over_budget_bytes` sums individual heap excesses. `over_budget_bytes` measures aggregate
excess. These values can overlap. Check both before declaring recovery. A local shortage
alone leaves unrelated heap allocations and texture cache hits available within the global cap.

### Allocation and recovery

Buffers share aligned ranges of host-coherent Vulkan allocations grouped by memory type,
D3D12 default heaps with placed resources, or shared Metal buffers. Allocation uses best fit
within compatible pages. A request larger than a page or the remaining page allowance can
use an exact-sized block if it fits the budget. Releasing a range joins adjacent holes.
Initialize data before use. In managed mode `enable_gpu_memory_reuse` retains empty pages
within budget and replaces the exact-match resource cache.

`GpuMemoryUsage()` reports reserved pages and dedicated charges. Live bytes include native
padding. A shared texture range counts once through its last alias. Fragmented bytes sum
the free space outside each page's largest hole. Peak, reclaimed bytes, refusals and
relocation counters are cumulative.

`auxiliary_bytes` is included in live and reserved totals. It covers device constants,
readback and backend staging allocations, including Vulkan indirect buffers and D3D12
uploads, timestamp readback, Work Graph backing storage, shading rate images, sampler
feedback surfaces, ray tracing structures, scratch and shader tables. Shared charges last
through the final owner. Leave room for these allocations when sizing a budget. A readback
can fail under pressure even when its source already fits. Metal uses requested buffer capacity and texture heap or linear requirements.

### Driver and pipeline storage

Managed devices accept two policy estimates for private storage. Set
`gpu_driver_reserve_bytes` for the device lifetime, including command and driver bookkeeping.
Its default is zero. `gpu_pipeline_reserve_bytes` defaults to 64 KiB per public pipeline.
Set it to zero to disable that estimate. Admission precedes native pipeline creation and
failed creation returns the reservation. Destroy pipelines after their last submitted use.
The driver reserve and all live pipeline reserves occupy the primary heap and count toward
live and reserved totals. Inspect `driver_reserve_bytes` and `pipeline_reserve_bytes` separately.

The native APIs do not consistently expose private allocation sizes or ownership.
Automatic devices with `calibrate_gpu_reserves` enabled replace the two default values once
at startup. The driver estimate uses 1/512 of the sampled allowance (up to 16 MiB).
The initial per-pipeline charge uses 1/32768 (up to 512 KiB). Each measured adapter
refresh adjusts the estimate for future pipelines by one eighth of the difference to
the startup value plus 1/1024 of residual usage, capped at twice the startup value.
Inspect `next_pipeline_reserve_bytes`. Live leases keep their original charges.
Nondefault overrides survive calibration.
Disable calibration to request the exact defaults. These are capacity heuristics.
Measure private costs on target hardware before selecting production overrides. Automatic sampling reports
`unassigned_usage_bytes` for usage beyond the reservations credited to the sampled heap.
It can include driver caches, other devices and presentation. This residual already reduces
the automatic limit. Capacity-only samples cannot identify extra usage. A manual ceiling
alone covers explicit charges and estimates. Sampling can lag asynchronous driver work.

### Independent device recovery

[DeviceSession](include/Nexora/RHI/DeviceSession.h) owns one independent RHI device and its
dependent resources on the coordinator thread. Pass the backend, creation options and a
copyable builder that returns a unique resource owner. Keep captured sources alive through
the session. The builder must recreate caches and bindings and finish any worker jobs before
returning or throwing. Destructors must tolerate a lost device without throwing.

Use `Execute` only for replayable rendering. Keep gameplay, input and external side effects
outside the callback. Retire command lists and execution owners within that scope. The
session polls `RequiresRecreation()` at callback boundaries. A failed completion or
`DeviceLostError` triggers teardown, replacement with the stored options and at most one
replay. A healthy device propagates ordinary failures including `GpuBudgetExceeded`.
The old device releases its quota before replacement. Construction and explicit `Rebuild()`
each make one attempt. A failed replacement or second loss leaves the session offline.
Repair the source or budget and call `Rebuild()` before the next operation.

A successful idle check publishes the complete resource set and advances `Epoch()`.
Discard all old handles, sync values and references even when integer IDs repeat.
The default `ResourcePlan` copies CPU inputs and keeps vector indices stable. It restores
buffer prefixes, graphics or compute pipeline descriptors supported by the device, and
ordinary textures. For a transient heap group, set the root's heap index to its own index
and refer to that earlier root from each matching alias. All members start undefined with
no payload. Use `ResourcePlan::regenerate` to record deterministic graphics commands after
all replacement handles and pipelines exist. The plan submits the list before session publication.
A failure discards the candidate. GPU-only data needs a replayable producer or an external snapshot.
Changes made after creation are lost unless the builder incorporates them.

D3D12, Vulkan and Metal support synchronous `WriteTextureRgba8` initialization on a fresh
ordinary ShaderRead RGBA8 or BGRA8 texture. Supply tightly packed RGBA8 rows.
BGRA8 staging swaps red and blue during the copy. Native readback returns storage order.
`WriteTextureRgba16Float` accepts tightly packed four-channel binary16 rows. Resource plans
retain raw data or BC1/BC3 blocks. Block sources expand on the CPU into RGBA8 before staging.
The synchronous writes wait for idle and account for staging under managed budgets.
`BeginColorUpload` and `BeginSampledUpload` share eight pending slots on the owner thread.
Each transfer retains its own native staging resources, budget lease and completion marker.
A full device returns zero. The input can expire on return. Poll each nonzero ticket in any order
with `PollColorUpload` on the same device until a valid handle is returned. Stale tickets
are rejected. Drain the ticket even when demand changes, or destroy the device.
With `enable_native_copy_queue`, both deferred upload APIs transfer on the independent
Copy queue. D3D12 uses COMMON promotion and decay followed by a graphics transition
behind the copy fence. Vulkan uses concurrent sharing across distinct queue families
and joins the transfer semaphore on graphics before signaling completion. Metal polls
the blit command buffer directly. The graphics queue handles uploads when Copy is off.
Synchronous writes and readback retain their idle contract. The normal asynchronous
path avoids CPU completion waits and reports copies in `native_copy_queue_submissions`.
Compaction skips pending uploads and can continue moving other resources.
Validation checks payload shape and format and publishes on first poll. The owned submission tests inject a loss
and compare restored buffer bytes and native texture rows. Real driver removal and
sustained pressure still require native acceptance.

### Resource residency

[GpuResidency](include/Nexora/RHI/GpuResidency.h) manages reconstructible assets on
one coordinator thread. Use `DeviceSession<GpuResidency>` with
`GpuResidency::Builder(std::move(plan))` or retain the returned owner for the
entire device lifetime. A `ResidencyPlan` index identifies a complete immutable
buffer, an ordinary ShaderRead color texture or a texture regeneration callback.
A callback returns a fresh device-owned handle and must clean up partial work on failure.
The builder retains CPU sources across device loss. Each replacement starts empty.
The device owns the remaining native allocations at teardown.

Call `Prefetch(index)` each frame for a CPU-backed texture. A false result means busy or
pending. `Maintain` also polls completion. Direct access to an upload in progress throws.
`ResidencyPlan::AddMips` takes a complete sequence from base through 1x1, halving each
dimension with a floor of one. Keep its range and call `Stream(range, level)` before recording.
The first request starts the smallest level and may return an invalid handle. Subsequent
requests pin the nearest ready coarser level during promotion and on budget refusal.
Levels are separately evictable single-level textures. The caller selects LOD explicitly.
This explicit LOD path expands blocks on the CPU.

### Hardware-filtered textures

Use `ResidencyPlan::Filtered{descriptor, encoding, levels}` as one asset. Supply all levels
from base through 1x1. Call `Prefetch(index)` until it returns true before acquiring the handle
with `Texture(index)`. Pass a zero-based first level to `Prefetch(index, base)` to request
only the suffix from that level through 1x1. `ResidentBase(index)` reports the published
level. Keep using the current generation while replacement uploads. A change uploads the selected suffix into a new generation.
For a nonzero base, the device can reserve the original virtual extent, back only the
requested levels plus required packed tails and metadata, and expose a view starting
at that base. D3D12 uses Tier 2 tiled resources and a tile heap. Vulkan requires sparse
2D residency and a sparse binding queue. It can request a separate family
just for binding, outside the image sharing list. A semaphore orders bindings
before transfer. Metal uses Apple family 6 or later, a sparse heap and a resource state
encoder on supported OS versions. Unsupported configurations and layouts without
skippable pages use a conventional smaller texture. Budget refusal remains subject to
the existing recovery policy. Device diagnostics count native reduced uploads as
`sparse_mip_uploads` or `dense_mip_fallbacks`. The subset recorded on the
independent Copy queue is `sparse_copy_queue_uploads`. Each upload can include
many tiles. On D3D12, in-place updates use a private graphics fence after
mapping, alias barriers and the transition to COMMON. Copy waits on that
value. The graphics queue consumes the copy completion before publishing
the shader-visible state and final ticket.

For tile residency use `Prefetch(index, base, SampledRegion{x, y, width, height})`.
The rectangle uses texels in the finest exposed mip, including when base is zero.
The default empty rectangle requests the whole mip. Validation rejects partial
empty extents and rectangles outside that level. Native sparse adapters expand
by a one-texel filtering border, round outward to hardware tile edges, and keep
all coarser levels, packed tails and metadata. Vulkan checks every rectangle
against the transfer family's granularity in texels or BC blocks. Partial
edges at the mip boundary are valid. One ineligible tile moves the complete
batch to graphics. Unsupported layouts
retain a dense generation. Both paths expose the same logical sampling contract.

Poll until publication, check `ResidentRegion(index)` and `ResidentBase(index)`
and constrain sampling to the published rectangle with clamped bilinear filtering.
Wider footprints and wrapping require the caller to request more coverage. The
region is one rectangle per asset generation. Moving it publishes a replacement
under the same fence and recording rules as a base change. The CPU retains the
full chain.

For additive requests use `PrefetchRegions(index, base, areas)` from the first
request, with one to 64 rectangles. Poll until true before acquiring the texture.
Use this result to validate the requested union. `ResidentRegion` describes the
initial rectangle only. On sparse D3D12, Metal and Vulkan layouts the first
allocation reserves up to `ResidencyPlan::Asset::initialSparsePages` additional
pages (default 8, valid range 1–256). On a budget refusal the initial request
can retry with just one spare page before evicting other assets. A fixed-heap
window replacement retries with the full minimum demand. Size the budget for
the requested reserve when handle stability matters.
Each poll can submit up to 32 missing
tiles after the last use completes. A bounded union includes the complete
filtering footprint before choosing reusable pages. One ticket covers all
mapping changes and staged copies in a batch. The handle and views remain
stable. Acquisition and coverage queries stay unavailable until the whole
batch completes. Overlapping requests reuse mapped tiles. A packed level or
dense fallback covers the level.
Changing base or evicting the asset discards the accumulated region set.

Use `StreamRegions(index, base, areas)` for a moving sampling window. Each call
supplies the entire desired footprint. Once spare pages fill, an unpinned
texture can reuse previously added tiles outside every requested rectangle
including filtering borders. The first rectangle and coarser levels remain
mapped. `PatchBatches()`, `UploadedTiles()` and `RecycledTiles()` count completed
batches, transferred tiles and the reused subset for this cache.
`AdditionalTiles(index)` returns a copy of the extra mapped tile extents.
Use the original request to decide which texels can be filtered safely.
Never sample old windows after requesting a new one. Poll until true
before recording.

For up to 256 additional tiles, D3D12 and Vulkan can extend the backing of
an idle sparse image in place. The allocator counts distinct tiles, retaining
previous additions for additive and pinned requests. New heaps or memory blocks
are charged to the texture's budget and retained through its retirement.
Existing mappings, texture handles and views survive growth. On budget refusal
the cache retries with just the required pages before attempting eviction of
another eligible asset. A refused extension leaves the old mappings intact.

Metal sparse heaps have fixed capacity. Set the initial reserve to fit known
windows when handle stability matters. A larger moving window can replace the
texture. Additive or pinned requests on fixed heaps and requests beyond the
page limit can fall back to a bounding rectangle or full mip. Replacement can
change the handle. Do not mix moving windows with additive requests that depend on prior
windows. Staging quota refusals shrink the batch before trying eviction.
The native adapters can decode unsupported BC storage one tile at a time.
D3D12 groups tile mappings by backing heap and aligns each placed footprint.
Vulkan binds the batch before the semaphore-ordered transfer. Metal records
unmaps, maps and blits in the same command buffer. A failed post-bind submit
on Vulkan or failed Metal transfer requires device recreation. External
adapters default to one patch per ticket unless they override
`SampledPatchLimit()` and consume every entry of the borrowed patch span.
Rebuild C++ callers. Native sparse mapping, compressed upload and pressure
validation remain pending.

`GpuResidency::Seal` also offers completed unpinned textures and buffers to
automatic GPU memory maintenance under a 200 microsecond soft scheduling budget
and 20 percent fragmentation threshold. Pending relocation can outlive the
frame. Even after an eviction, Seal polls submitted pool moves with an empty
candidate set and zero scheduling budget. This lets completed copies and
retirements finish under sustained pressure without starting a new move.
Retain fallback assets until the moving handle becomes available.
Alias groups remain under device-wide maintenance.

With independent queues and GPU timing enabled, `DeviceDiagnostics::queue_overlap`
integrates the most recent 32 valid graphics and compute submission intervals.
`concurrent_compute_percent` divides their intersection by compute coverage
after merging each lane. Missing lanes leave the percentage unavailable.
`window_ms` spans the earliest start to the latest end. Graphics, compute
and parallel coverage percentages use this full duration. `uncovered_ms`
sums gaps in both sampled lanes. Other queues and unmeasured work can still
be active. Rebuild C++ clients for the appended diagnostic fields.
D3D12 calibrates queue clocks against QPC. Vulkan requires valid counters on
both lanes and an enabled KHR or EXT calibrated timestamps extension. The
shared clock uses the narrower counter width and masks both values before
subtraction. An ambiguous wrap or discontinuity clears the overlap window.
Submission and completion bounds only reject impossible offsets. Without
a shared clock, supported queues still report durations independently. A transfer family
without timestamps no longer disables graphics timing. Metal uses command buffer
GPU time. Queue intervals may include waits.
This diagnostic describes submission overlap and cannot measure shader occupancy.
The standalone Presentation surface continues to report its own queue intervals.

Publication waits for recording to end. The old generation remains charged until its last
submission completes. If both generations cannot fit, promotion can be deferred and a safe
unpinned demotion can first release the old allocation. Check `Resident` before fallback use.

`ResidencyPlan::Filtered::FromContainer(bytes)` copies a checked DDS or KTX2 chain.
`BlockTexture::Parse` returns borrowed views for callers that keep the file alive.
Supported inputs are single 2D UNORM DDS DXT1/DXT5 or DX10 BC1/BC3 and KTX2
VK_FORMAT_BC1_RGBA_UNORM_BLOCK or VK_FORMAT_BC3_UNORM_BLOCK without supercompression.
Only complete chains are accepted. Layers, cubemaps, sRGB and transcoding are excluded.
The CPU recipe survives device replacement. For direct ownership use `BeginSampledUpload`
with tightly packed spans and retire the published handle after its last submission.

Use ShaderRead with RGBA8 destinations for BC1 RGBA or BC3 UNORM blocks. Each level
has ceil(width/4) by ceil(height/4) blocks of 8 or 16 bytes, including the 1x1 tail.
Raw chains accept RGBA8, BGRA8 or RGBA16F destinations. Maximum base extent is 16384
per dimension subject to device limits. `SupportsSampled` checks encoding support.
Vulkan enables BC only when available. Metal checks BC support at runtime. D3D12
requires block-aligned compressed base dimensions. Direct submissions reject unsupported
inputs. The residency recipe expands unsupported BC chains to RGBA8 and keeps hardware
filtering. Each native chain uses dedicated storage charged to the managed budget.

For the built-in triangle pipeline use `SampledTrianglePipelineLayout()`, set
`PipelineDescriptor::sample_mips`, bind the pipeline inside rendering, then call
`BindTexture(0, handle)` before drawing. Rebind after every pipeline change. This path
uses a repeat sampler, implicit UV derivatives, linear texel filtering and linear mip
interpolation. Sampled chains are immutable. Render targets, aliasing, transitions and
direct readback require ordinary textures. See [shader artifacts](../../Shaders/README.md).
The owned submission tests cover saturation, reverse polling and minified BC1/BC3
sampling. Shader compilation and native acceptance remain pending.

Call `Buffer(index)` or `Texture(index)` before recording. Fetch handles again each batch.
Call `Seal(lastSubmission)` after submitting every list in the batch. Use zero only if
the batch was discarded or had no GPU work. The maximum outstanding submission protects
reuse across batches. Never keep a recording or cached binding across eviction. A pending
relocation must finish before reacquisition.

Seal considers one eviction at 90% local or adapter pressure or on overage. On admission
failure the cache releases eligible assets of equal or lower priority until the request
succeeds or candidates run out. Lower numeric priority goes first, then least recent use.
`Prioritize` updates priority and persistent pins. Recording, in-flight, pinned and moving
resources are excluded. `EvictOne` polls completions and trims released storage. A shared
page can remain charged. `Evictions()` and `Reloads()` count logical transitions per
device. Aliased and GPU-mutated contents need an explicit owner. Native color initialization
still waits for idle. This API does not asynchronously snapshot arbitrary GPU resources.

### Native page residency

With automatic budgeting and `enable_gpu_memory_reuse`, an owner refresh at 80% of
the effective local ceiling can lower residency of one completely empty native page.
D3D12 evicts the heap and calls MakeResident before reuse. Restoration can block.
Metal marks eligible heap or buffer storage volatile and restores it to nonvolatile before
allocating new contents. Vulkan enables both EXT memory priority and pageable device-local
memory when the device exposes both extensions and features. Device-local page priority
drops to 0 and returns to 0.5 before reuse. The Vulkan driver chooses physical placement.
Other pages and unavailable paths fall back to releasing empty storage. A failed D3D12
restore drops cached backing and refuses new demand on the affected allocation. Relocation skips deprioritized destinations.

Inspect `residency_mode`, `deprioritized_bytes`, `residency_drops`, `residency_restores`
and `residency_failures`. These are policy observations. Reserved bytes stay charged
until destruction. Under actual overage the allocator can still trim whole empty pages.
Live ranges, pending copies and alias groups retain their backing. Initialize each new
allocation before use. Hardware behavior and latency remain pending native acceptance.

### Allocation profiles and frame maintenance

On the device owner thread, save `device.ProfileGpuMemory().checkpoint` before loading
content. After unloading, draining and trimming, pass the checkpoint to
`ProfileGpuMemory(checkpoint)` on the same device. Inspect outstanding counts and bytes
for surviving new allocations. The page snapshot includes all occupied offsets, allocation
IDs, categories, source filenames and lines, heap, free bytes and largest gap. A pending
destination shares its source ID and does not inflate the outstanding count. Retained caches
can survive intentionally. Repeated growth at equivalent idle points warrants investigation.

Use one `GpuMemoryHistory` from `Nexora/RHI/GpuMemoryHistory.h` per device.
Call `Record(device.ProfileGpuMemory())` at comparable boundaries. `Recent(age)` gives
up to 60 samples of reserved, live, fragmented, newly allocated and released bytes.
Changes compare IDs in successive full snapshots. Temporary move destinations consume
page space but do not count as new logical resources. `Sites()` groups by source file
and line. A site is suspect after three consecutive increases in both bytes and count
with the same oldest surviving ID. The flag clears on a plateau or release. Cache
growth can trigger it and constant-size leaks can escape it. A separate retention count
tracks IDs surviving at least four consecutive samples even on a plateau. Per-site
`retained_bytes` and `oldest_samples` help distinguish long-lived allocations from churn.
Intentional caches also appear in these counts. The tracker keeps only
the latest live ID and site tables in addition to the fixed sample ring.

Call `MaintainGpuMemory({250, 20})` once per frame to allow one nonblocking step under
pressure or when fragmented bytes reach 20% of unused capacity. Two pages
can each have a single free range and still be candidates for consolidation.
At the same threshold, a newer page with at least 20% free space can drain
into a compatible earlier page. An earlier nonempty resident page on the
same heap and memory class must have one aligned gap large enough for the
remaining live bytes. Each step rechecks placement and transfers at most one
allocation or alias group. Time, last-use fences and the caller's idle lists
still apply. No new page is allocated. The source lease stays live until GPU completion.
Per-page `fragmented_bytes` keeps its original meaning.
A zero threshold forces consideration. The CPU time allowance in microseconds
accounts for sampling and the previous
step cost. It cannot preempt a driver call. Zero time still polls pending work on direct calls.
Observe moving handles before reuse and keep pumping through retirement. Inspect
`maintenance_us`, `maintenance_steps` and `maintenance_skips` with `GpuMemoryUsage()`.

### Shared adapter admission

Automatic RHI devices and [automatic surfaces](../Presentation/README.md#surface-gpu-memory-budgets)
use one in-process budget per adapter in the RHI library. DXGI and Vulkan share a Windows
LUID where available. Vulkan otherwise uses the device UUID, with one conservative group
for unidentified Vulkan devices. Metal groups the selected default devices by registry
ID where available. Older systems and missing IDs share the default Metal group.
Manual-only and unmanaged
clients remain outside shared admission. A positive local cap still limits its owner.

The shared ceiling accounts for headroom, current residual usage and driver fluctuations.
A measured residual peak decays by one eighth per measured sample. Only its excess over
current residual usage is held back, capped at 16 MiB. The initial cap of 1/32 of the
remaining allowance grows by up to another 1/32 after four measured samples, based on
the adapter's exponentially smoothed absolute changes in residual usage. Stable samples
decay the extra margin. Private driver and pipeline storage remain estimates.
Capacity-only observations do not train the peak. Inspect `feedback_reserve_bytes`.
For two seconds after a measurement, a capacity-only observation uses the
smaller of its allowance and that measured budget, and preserves the residual
calculated at observation time. Repeated estimates cannot extend the interval.
The next valid measurement replaces the estimate immediately. A fallback
after expiry releases the residual while retaining bounded peak feedback.
`adapter_usage_retained` identifies this use of a recent measurement.
`unassigned_usage_bytes` reflects the shared residual. Per-device reported
usage still comes solely from that device's query.
Only reservations on the sampled heap offset reported usage. Every new page, dedicated
charge and surface allocation reserves capacity under the same mutex before native creation.
A failed allocation returns its reservation. Suballocations and aliases share their page
charge. No backend callbacks run under this mutex. Each coordinator trims its own idle
pages on refresh after pressure or a peer refusal. Continue polling `PumpGpuMemory()`
for managed RHI devices. A surface performs its own maintenance at acquire.

Compare `adapter_reserved_bytes` with `adapter_budget_bytes`. `adapter_refusals` counts
shared admission failures. Other processes and opaque allocations appear only to the
extent the native sample exposes them. Sampling is asynchronous and cannot guarantee
physical residency. Static checks cover the shared accounting model and Player paths.
Native multi-window and mixed-backend pressure acceptance remains pending.

At a coordinator maintenance point, use the following operations.

- `SetGpuMemoryBudget(bytes)` immediately releases empty pages as needed. Zero after creation
  freezes admission. Live allocations survive a reduction and any excess is reported.
- New allocations trim empty pages before growing. A request that still cannot fit throws
  `GpuBudgetExceeded`. Release completed resources or trim idle pools before retrying.
- `TrimGpuMemory()` releases all empty pages and returns the number of bytes released.
- `DefragmentGpuMemory(max_moves)` drains queued work and packs resources synchronously.
  It rejects outstanding recording lists. A prior move finishes during the idle drain.
  Compatible gaps can run out before the device returns below budget.

### Nonblocking relocation

Call `PumpGpuMemory()` at a frame boundary after joining recording workers. The call schedules
at most one copy or polls an earlier copy. It never waits for GPU completion or device idle.
Native allocation, driver submission and the allocator scan still consume CPU time.

| Result | Coordinator action |
| --- | --- |
| `Idle` | No compatible earlier gap is available. |
| `Busy` | Retry after recording or GPU use retires. |
| `Pending` | Avoid `pending_buffer` and all handles for which `IsTextureMoving(handle)` returns true. Poll again on a later frame. |
| `Moved` | Use the same public handle. The old range has been released. |
| `Retired` | The device released one or more surrendered handles. Surviving aliases keep the destination. |

Both ranges count toward live bytes during the copy. `pending_move_bytes` identifies the
temporary duplicate. The destination always fits an existing page. Unrelated resources stay
usable. Accessing or destroying the moving resource is rejected until completion. `WaitIdle()`
also finishes a pending move. A failure before submission releases the destination. Uncertain
completion keeps the source and target pinned for device teardown.

### Releasing resources during a move

Once all ordinary submissions using a resource have completed, its owner may call
`RetireTexture(handle)` or `RetireBuffer(handle)` on the coordinator. A successful call
transfers ownership to the device. Discard the handle immediately. For a matching relocation
the device keeps both ranges until GPU completion. Continue calling `PumpGpuMemory()` or use
`WaitIdle()` during shutdown. An unrelated resource follows its ordinary destruction path.

The device checks resource type, index and generation. Duplicate retirement requests fail.
If destruction fails after relocation, the next maintenance call retries release before
scheduling another copy. Direct `DestroyTexture` and `DestroyBuffer` still reject moving
resources. These operations require a healthy device and serialized coordinator access.

### Texture placement

Ordinary textures use device-local Vulkan image pages, D3D12 render-target heaps or Metal
placement heaps. Vulkan restores the image layout after copying and D3D12 restores the resource
state and refreshes the RTV. Metal blits on a private maintenance queue. Undefined contents
can be discarded. Dirty D3D12 uploads retain their authoritative staging data. D3D12 placed
color targets with a defined initial state activate and clear on their first recorded use. Only an accepted submission or readback commits that
initialization. Moving an untouched target preserves its pending initialization.

On macOS 10.13 or iOS 11 and later, managed Metal devices without placement heaps use
private buffer pages with aligned texture offsets and row pitches. Set
`metal_linear_texture_pages` on a managed Metal device to exercise this path on newer
systems. Forced mode rejects missing alignment support. Older devices or missing alignment
support in automatic selection use dedicated textures charged by estimated padded rows.
These dedicated textures cannot move or alias. Metal aliasing requires a native timeline
and queue handoffs.

### Moving a texture alias group

A group becomes eligible when all recording and submitted uses retire. Each group consumes
one move. Maintenance recreates all views and preserves only the last active member's
defined contents. If that member was destroyed, the remaining members start undefined.
Activate each inactive member with a full write. The coordinator publishes replacements
together. Handles stay stable.

`pending_texture` identifies the representative. Use `IsTextureMoving(handle)` to check
any sibling. `pending_alias_count` includes the representative and `alias_group_moves`
counts completed group relocations. Owners may surrender individual handles during the
copy. The old range stays charged until completion, even if the whole group retires.

Native acceptance is pending. Run the queue and graph pool models plus the native queue probes
on each platform. Check pipeline admission, rollback and release against native memory counters.
Verify budget changes, pending handle protection, unrelated work, copied
pixels and buffer data, alias lifetime, idle drains and page release with API validation enabled.
