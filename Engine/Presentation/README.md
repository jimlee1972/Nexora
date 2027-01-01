# Nexora Presentation contract (WP-M4)

## Paused windows

`RenderSurface::PumpEvents()` refreshes the event batch, input state, close flag
and pending resize on the window owner thread between acquisitions. It does not
acquire a frame or perform streaming maintenance. A paused Player can call it
without a matching presentation. `BeginFrame()` pumps a fresh batch before
normal acquisition. Consume a prior batch before either call.

## Presented frame readback

Set `enableFrameCapture` on the surface descriptor before creating a capture
surface. On the render thread call `PresentRgba8()` once in place of normal
presentation after recording the complete frame. The synchronous call waits
for the submitted copy and returns tightly packed top-down RGBA8. Empty output
is terminal for that acquisition. Drain the surface without presenting again.
Ordinary presentation performs no readback. Rebuild C++ clients together with
the updated descriptors and `SurfaceDiagnostics::backend`.

Vulkan requests transfer-source usage only on opted-in, compatible 8-bit
swapchains. The graphics queue copies the final image to host-coherent storage
before transitioning to present. A failed submission retains staging in its
frame slot until safe retirement. Metal copies the drawable into an aligned
shared buffer before scheduling presentation. Both normalize BGRA if needed.
D3D12 uses a readback heap and the submitted frame fence. Staging participates
in surface admission. A capture interval includes the copy. The
[Player](../../Apps/ProjectPlayer/README.md#gpu-inspection) samples usage before
drain and the last completed timing afterward. Native acceptance remains pending.

## Sprite Atlas mip uploads

An immutable `UiTextureUpload` with `blockBytes` set to 8 (BC1 RGBA) or 16 (BC3)
carries a contiguous UNORM mip tail to 1x1. The row pitch is the first block row size.
`ValidLevels()` validates all byte ranges and returns zero on error. Sprite packet
validation rejects inconsistent duplicate generations. Retire the old ID before resizing.
D3D12 and Vulkan batch texture uploads in a separate frame copy command list when
available. D3D12 waits on a copy fence before graphics transitions. Vulkan uses a transfer
family with concurrent image sharing or a second graphics-family queue. Its frame fence
covers the upload semaphore wait and staging retirement. Metal stages private Atlases
on a second command queue with shared events. A failed copy releases its waiting frame
and reports device loss on acquisition. Without the required queue or synchronization
support, uploads stay on graphics. Presentation owns these queues independently of RHI
devices. Ordinary textures remain the default for each selected mip suffix.

D3D12 uses BC formats for block-aligned bases. Vulkan and Metal check device BC support.
Unsupported cases expand the resident levels to RGBA8 before transfer. Native reservations
account for the actual storage. Nearest and linear samplers preserve the authored filtering
choice. The ordinary UI and scene RGBA paths retain their existing contracts.

## Sparse Sprite atlases

Set `gpuMemory.sparseAtlases` to let the surface keep selected regions of a
Sprite atlas resident. This is opt-in and independent of RHI device ownership.
ProjectPlayer and TwoDPlayer enable it. Rebuild C++ surface clients for the
new options, diagnostics and trailing `UiDrawData::atlasPrefetch` and
`prefetchStyles` fields.

The candidate must be immutable, identify an atlas, fit 4096×4096 and carry
at least 512 KiB of validated RGBA8 or natively supported BC1/BC3 data.
Each render-thread cache owns up to 64 copies of selected mip chains with
a total CPU payload limit of 64 MiB. Only sparse residents need this extra
copy. A new generation requires a fresh ID or retirement of the previous
one. Texture removal also releases the CPU copy. Native backing remains
charged until its last use retires.

Coverage comes from individual indexed triangles and instanced quads across
world and overlay, clamped to each draw's sample bounds with a one-texel
filter border. Each Sprite mask adds its inset Atlas rectangle. For each
world command the planner transforms the clamped base UV range by the
emission scale and bias, including flipped coordinates. The union covers
shared and separate atlases without filling gaps between regions.

During warmup, a borrowed `atlasPrefetch` packet can supply hidden world
geometry. Its optional `prefetchStyles` span has one entry per hidden command,
including any emission Atlas ID and transform. Only this span and the vertex,
index, command and instance spans are read, only for otherwise unused
candidates. The surface neither records these commands nor follows nested
prefetch pointers. All data must remain valid until the draw returns.
The planner tiles up to three levels starting at the finest selected mip.
It stops before the hardware tail or the first level with fewer than four
tiles. All remaining levels stay mapped. Each tiled level uses its own
extent and filter border. A moving window fills free pages, then recycles
pages outside the full requested footprint across all levels.

Two equal single-tile steps predict one further tile per moving level.
Predictions use spare or cold pages within current capacity. A failed
speculative transfer retries with visible coverage alone.

A sparse image must save physical bytes against the selected source. It
starts with room for twice its first tile demand or four pages, limited to
256 pages and the combined dynamic tile count minus one quarter rounded down.
If creation or growth fails before committing a mapping, the cache retries
once with exactly the filtered footprint when that reduces capacity. It
reselects evictions from the still-published pages. The same rule applies
to Metal replacements. No earlier read or needed tile is dropped.
The surface falls back to the regular full upload for unsupported layouts,
excessive coverage or an unavailable sparse allocation. It uses the retained
source when replacing a live image. If neither path fits, the frame fails through normal budget or device recovery
before recording an incomplete draw.

- D3D12 requires tiled resources tier 2. Graphics orders mappings and
  reuse barriers after earlier reads. A private fence value gates the
  independent Copy list. Graphics then waits for Copy before sampling.
  Graphics can also record the entire update. Extra heaps stay with the
  reserved resource through frame completion.
- Vulkan enables sparse binding and 2D residency where supported. A sparse
  queue may use another family. A semaphore orders all binds after earlier
  graphics reads. When any sparse batch uses Copy, only Copy consumes the
  bind signal and graphics waits on its completion. Otherwise graphics
  consumes the bind signal directly. Each batch must satisfy the selected
  transfer granularity. Only content queues share the image. Dedicated
  blocks cover packed tails, metadata and growth.
- Metal requires the sparse APIs, Apple family 6 or later and shared events.
  A separate command buffer encodes mapping changes and blits before commit.
  After the fixed heap fills, a larger sparse parent and view can replace it
  at the same logical ID. Blits copy retained tiles and fixed mips directly
  from the old parent after prior reads. Only missing pages use staging.
  With tile access counters the surface samples one atlas level per frame
  in rotation, up to 4096 counters. Completed samples guide eviction.
  Replaced parents and rebound pages discard stale results. Older Metal
  devices stay dense.

D3D12 and Vulkan record optional occlusion queries around up to 16 draws
with a sparse base, mask or emission texture per frame in the UI and
linear world paths. The cache rotates among available sources after a
sweep of the tracked draws. It treats layers sharing an atlas separately.
A nonzero sample count warms the conservative filtered footprint of that
draw across tiled mips. This includes all instances of a visible batch,
even if only one instance contributes.

With GPU timing off and the tile pipeline available, one draw per frame can be
replayed with color writes disabled. Selection rotates over tracked draws
and candidate pages. The fragment shader queries the sampler's LOD at
the clamped base UV or the scaled and translated emission UV. Each mask
uses its screen transform, inset bounds and fixed level zero. The residency
planner also limits mask-only demand to level zero. D3D12 uses the mask
layer's nearest flag and a linear emission sampler. Vulkan uses each
texture's sampler.

On D3D12 and Vulkan with fragment storage atomics, the replay marks a
bit for each tile touched by the filtered footprint, including adjacent
tiles and mip levels. Each map holds three 4096-bit planes in native
tile order. A fenced frame slot owns its storage. D3D12 clears the UAV
from an upload buffer and copies it into a readback buffer. Vulkan resets
a coherent storage buffer before submission and makes shader writes
visible to the host before signaling the frame fence. The CPU consumes
only candidate pages that still have the original binding.

With GPU timing enabled, both backends attempt a replay for every sparse
source in each UI and linear world draw, including draws beyond the
occlusion query limit. Replays for the same atlas generation and role
share a bitmap. Atomic OR combines repeated draws and mask layers.
Each frame slot can hold 192 maps (288 KiB per bitmap buffer). Normal
playback uses one map (1.5 KiB). When sources are skipped, the cache
keeps conservative draw visibility alongside positive map results.
A complete frame covers the eligible replay inputs. The shader estimates
filtered footprints and cannot report actual hardware memory accesses.

If the base grid exceeds 4096 tiles, storage allocation fails or the
map pipeline is unavailable, the single-tile query still works. A failed
map read retains draw-level visibility. D3D12 caches both pixel shader
variants per surface. Vulkan builds the variants when glslangValidator
is available at configuration time.
Without a probe pipeline the ordinary visibility path still runs.
Replay work contributes to GPU timing and invocation counts. The cache merges
overlapping draws for the same frame. It checks the original atlas
generation and page binding before using any result. GPU feedback expires
after eight frames without a new observation. The surface consumes results
after the existing fence, independently of profiling. If query storage is
unavailable, geometry and motion still drive residency.

`SparseAtlasDiagnostics` reports active backing and source bytes separately
from lifetime recorded transfers. See [CLI counters](../../Tools/CLI/README.md#gpu-intervals-and-mesh-pages).
The planning tests cover BC edge blocks, mip tails, filtering, refusal and
retry. The native pixel fixtures cover moving windows, growth and dense
fallback. Only static checks have run. Hardware acceptance is pending.

## Surface GPU memory budgets

Set `SurfaceDescriptor::gpuMemory` or `RenderSurfaceDescriptor::gpuMemory` before creation.
The default keeps existing unbounded admission. Each surface can impose a local limit.
A positive `budgetBytes` sets a ceiling. With `automatic`, creation and each acquire sample
the Vulkan device-local heap, DXGI local segment or Metal recommended working set.
Fallback uses heap or adapter capacity, or a quarter of physical memory on Metal.
Automatic admission keeps 20% headroom and deducts reported usage beyond local charges.
The smaller of the automatic allowance and a positive ceiling applies. Automatic surfaces
and [RHI devices](../RHI/README.md#shared-adapter-admission) share reservations per adapter.
`adapterBudgetBytes`, `adapterReservedBytes` and `adapterRefusals` cover all participants.
`adapterFeedbackBytes` reports additional shared headroom for recent native usage spikes.
`HeadroomBytes()` reports the smaller remaining allowance, including zero on
a saturated adapter. An empty optional means there is no budget.
`adapterBudgetActive` distinguishes an active zero limit. When an estimate
arrives within two seconds of measured usage, `adapterUsageRetained` marks
that the shared residual and measured ceiling still apply. No fresh local
observation is implied. See [shared admission](../RHI/README.md#shared-adapter-admission).
Manual-only surfaces retain independent limits.

After an admission refusal or a newly observed overage, automatic acquire polls submitted
frames before dropping transient targets, reusable uploads and retained mesh geometry.
While work remains, it returns `BudgetExceeded` without acquiring an image or consuming
the refusal. Pump events and retry on a later tick. Only a completed trim increments
the recovery counters. Named texture caches remain owner-managed.
`recoveryPasses` and `recoveredBytes` report local passes and returned reservations.
If pressure persists, acquire can still suspend. Resizing or releasing cold assets can
make room. Device loss ends that native device's lifetime.

For direct Player draws, `RestartBudgetFrame()` completes the current image and acquires
again without pumping window events. The overload taking Sprite texture IDs releases
those immutable textures between presentation and reacquisition. Only pass IDs owned by
the caller. Retirement keeps backing alive until completion. Treat failure as terminal for this packet because
release can succeed before reacquisition fails. For suspended or out-of-date restarts,
Players invalidate the affected cache entries and retire uncertain immutable IDs again
between frames before reloading. Missing IDs are safe to release. If reacquisition
succeeded and drawing was refused again, finish that image exactly once before resuming
the event loop. A recovery image can show a partial draw or a clear.
Only replay a complete draw packet with valid borrowed data. Never replay simulation or
publication side effects. Offscreen work requiring an explicit composite must finish it
before presentation.

On the render thread, capture `ProfileGpuMemory().checkpoint` before a load cycle.
After draining, `ProfileGpuMemory(checkpoint)` lists remaining newer resource leases
with allocation ID, size, native allocation source line and locality. Shared ownership
counts until final release. Compare equivalent idle points to identify leak candidates.
Fixed reserves and swapchain images appear separately in usage.
`allocatedBytes` counts admitted resource bytes since device creation, including
leases already released. Like `checkpoint`, it ignores the profile filter. Subtract
the baseline counter and then the filtered outstanding bytes to measure allocations
both created and released within the interval. Compare within one device generation.
The C++ profile layout changed. Rebuild native consumers with matching headers.

For manual native acceptance on a desktop with a display, the Actions build with native
backends can run `NexoraGpuMemorySoak 3600` (duration in seconds, 1 through 86400).
This opt-in target repeatedly opens and closes a second surface, uploads and releases
textures on both and forces a 16 MiB Atlas refusal under 12 MiB caps. It retries with
the same ID at 4 MiB through the Player streaming policy and checks reservation balances.
It sums `transient_count` and `transient_bytes` for leases created and released
within each 60-frame window on either surface, before device replacement.
It also recreates a healthy secondary device, checks for a fresh UI domain and records
a new frame. It is outside default CTest. Vulkan swapchain tests separately inject device loss during
acquire. The retirement check compares with each device's warm background
texture count. Real driver loss and long native runs remain pending.

### Streaming memory soak

The same manual target accepts `NexoraGpuMemorySoak --streaming 3600 vulkan`.
Select `dx12`, `vulkan` or `metal` on a compatible desktop, or omit the
backend for automatic selection. The duration is in seconds, from 1 to
86400. Each of two windows uses automatic budgeting with a 64 MiB cap.
The test retires ten of twelve textures, checks a surviving image during
compaction, then verifies moving and expanding Sprite windows against native
pixel readback. On the secondary surface it replaces the device after an
ordinary queued present, checks that the old residency and timing state is
gone and repeats the image checks using identical IDs.

The summary separates transfers, recycled tiles, extensions, replacements,
dense fallbacks, moves and observed copy windows. Zero sparse creations
cannot establish sparse hardware coverage. At the end of each cycle, four
synchronous primary captures recycle all slots. The test checks live texture
placements against the remaining texture count, checks shared reservation
balances and reports first, peak and final idle resource bytes. The last
`surviving_since_first_bytes` includes all live leases newer than the first
idle snapshot. Investigate growth at equivalent idle points. Replacing a
resident lease can also increase this counter. Native runs remain pending.

Read `Diagnostics().gpuMemory` on the render thread. The byte counts include the following.

- `driverReserveBytes` and `pipelineReserveBytes` each default to 1 MiB for the entire
  surface. On automatic surfaces, the first positive sample replaces these defaults
  with 1/512 and 1/1024 of the capped allowance after headroom, up to 16 and 8 MiB
  respectively. Set `calibrateReserves=false` to preserve the exact defaults.
  Automatic surfaces sample usage around native queue/device setup and initial pipeline
  creation. Comparable samples with a stable budget yield `driverGrowthBytes` and
  `pipelineGrowthBytes` after subtracting tracked resource growth. Positive observations
  may raise default estimates within the existing 16/8 MiB limits, 1/32 of allowance
  and available quota. Explicit overrides stay fixed. Setup deltas can include timing
  noise and activity from other surfaces. Missing measurements stay null.
  Reserves cover estimated private storage including lazy pipeline creation.
  Tune them for the target driver. The API cannot attribute arbitrary private allocations.
- `swapchainBytes` estimates four bytes per pixel per image. Vulkan reconciles the request
  with the returned image count. Metal uses the configured drawable capacity.
- `resourceBytes` tracks Vulkan memory allocation sizes, D3D12 committed resource
  requirements, Metal buffer lengths and Metal texture heap requirements. Charges follow
  native releases, including staged replacements, cached textures and in-flight uploads.
- `usageAvailable` identifies a usage sample. `unassignedUsageBytes` can include driver
  overhead and other clients. It already reduces automatic headroom. Sampling can lag
  residency changes. Estimates and the peak describe budget reservations.

A creation refusal returns `BudgetExceeded` from `CreateRenderSurface` or the adapter's
first `Acquire()`. An acquire refusal leaves no active frame. Lower the requested extent,
release unused cached textures or retry after pressure falls. A refusal during recording
does not cancel the acquired frame. Finish or drain it before another acquire. Optional
cache misses may fall back to a successful draw. Check `refusals` and `overBudgetBytes`
when diagnosing pressure. Public C++ descriptor and diagnostics changes require a rebuild.

Static checks only. Native acceptance remains pending for pressure, failed growth, resize
recovery, mixed scene/UI uploads, retained resource release and driver counter calibration.

## Surface creation under pressure

`RenderSurfaceDescriptor::budgetRecovery` defaults to `Disabled`. The opt-in policy
applies to initial creation and `RecreateDevice` on the same window. Only a backend
reporting `creationRefused` starts recovery. Each refused candidate releases its
reservations before the next attempt. Unsupported backends and driver errors do not
trigger budget retries. Direct `CreateSurface` callers retain their existing policy.

`Retry` keeps the window size. `Resize` also requests 75% and 50% of the original
client width and height before retries two and four on resizable windowed surfaces.
The smaller client size persists until another resize. Fixed and borderless windows
skip these requests. Retry delays are 16, 32, 64, 128 and 256 ms on the owner thread.
The 496 ms of scheduled delay excludes backend and OS work. Recovery reads actual
window metrics without pumping input. Missing or zero extents consume retry slots.
A change to dimensions or DPI during replacement with acquisition returns `OutOfDate`
without acquiring. Prepare a fresh packet on the next frame.

Exhaustion at startup returns `BudgetExceeded`. Exhaustion during replacement closes
the unusable window and returns `DeviceLost`. A replacement returning `BudgetExceeded`
from its subsequent acquire still owns a valid backend. The lifetime diagnostics
`creationBudgetRetries` and `creationBudgetResizes` count retry slots and observed
extent reductions across device replacements.

The opt-in native check `NexoraGpuMemorySoak --creation` needs a desktop that grants
a 1280×720 client area. It caps the surface at 8 MiB, checks startup fallback, requests
the large size again and explicitly replaces the device after a refusal. It checks
the new UI domain and renders with a fresh viewport. This exercises replacement on a
healthy driver. Native validation and actual driver loss remain pending.

## Deferred texture retirement

Between images, `RetireSpriteTextures` and the backend `RetireSceneTextures` validate
the entire request and remove the IDs from future lookup. The native presentation
queue orders the last submission after all earlier texture uses. D3D12 holds resources
and descriptor slots through the latest fence, Vulkan retains views, images, memory and
descriptor sets in the last submitted frame, and Metal retains textures in the submitted
command buffer slot. Frame reuse, pressure recovery or shutdown reclaim backing after
completion. Reservations can remain charged after logical eviction.

Players use this path for ordinary Atlas and UI retirement and urgent draw retries.
Explicit release can still drain the queue. If a streamed scene already presented and its
replacement image was refused, the next EndFrame acknowledges the earlier presentation
without submitting it again. The manual memory
soak exercises duplicate retirement and checks logical visibility. Native synchronization
and memory-pressure acceptance remain pending.

## Streamed PBR scene textures

Opt in with `RenderSurfaceDescriptor::streamSceneTextures` on a dedicated, single
scene packet per image surface. Supply all immutable source generations with each
`DrawScene` (up to 16 unique, tightly packed RGBA8 uploads, dimensions 1 through 1024).
Keep IDs stable for the same pixels and semantic. Assign fresh IDs to changed assets.
The stream owns only residency metadata. Native caches retain accepted generations.
An inactive ID ages out after 30 frames or one missed frame in reduced mode. If more
than 32 remain, older packets retire to leave space for a complete replacement.
Explicit release also invalidates the stream. Linear environment maps stay caller-managed.

At 90% local or shared pressure or a new refusal, eligible textures start at mip one.
The existing filters preserve linear-light color, supported cutout coverage, normal
direction and linear ORM values. Unlit and ambiguous maps stay at source resolution.
At 96.875% or overage, the stream selects mip two where available. Each refusal can
advance one level with at most one retry per draw. The first image can be incomplete.
Normal transitions retire old entries before changing dimensions. After each 120 cool
acquisition cycles at or below 75%, one level reloads from CPU sources. CPU filtering remains synchronous. A busy GPU can defer urgent recovery to a later frame.
Native quality and pressure acceptance remain pending.

## Device replacement

On the owning thread after `DeviceLost`, `RenderSurface::RecreateDevice(acquire)`
tears down the backend and creates a new one on the same window with the saved surface
options and current extent, subject to the opted-in creation policy. It rotates `UiResourceDomain()`, invalidates all native
generations, clears streaming metadata and optionally acquires without pumping events.
CPU owners must republish every required asset. On device loss during between-frame
texture retirement, Players finish the cache operation and use `RecreateDevice(false)`.
Replacement discards the old texture domain. Do not retry old releases on the new device.
Raw surface counters restart with the backend. Player session reports accumulate selected
counters before replacement and keep live reservations local to the current device.
A failed replacement can leave the
surface unusable. Check the return status. Independent RHI devices have their own
[device recovery contract](../RHI/README.md#independent-device-recovery).

## Scene images in one UI submission

The explicit [offscreen Scene/UI contract](SceneUiComposition.md) adds `sampledByUi` for LDR
offscreen producers and a current-frame `SceneTextureReference` for indexed UI consumers. The
surface validates typed references before UI uploads, samples fenced Scene attachments in its one
UI submission, and preserves subsequent disjoint direct-view admission through conservative UI
clip bounds. Legacy integer texture IDs and C/Gameplay/Zig wires are unchanged; C++ consumers
rebuild. This native boundary does not enable the guarded packaged Editor source workflow by itself.

## Shared 2D Sprite submission

Metal's indexed UI packet admits at most 65 texture uploads per pass, allowing the Editor's
64 registered images plus its font to upload together after a DPI or surface domain change.
Larger packets reject before uploading; existing frame completion owns replaced native resources.
The native Metal adapter regression checks 65 accepted/66 rejected, and the Editor native image
test exercises full-cache font rebuild and surface replacement. Linux cloud acceptance covers
Vulkan; Metal runtime acceptance requires its applicable hosted/native gate.

`RenderSurface::DrawSprites` validates projected Sprite and optional HUD triangles into one
native RenderUi pass with a background. Its default `instanceQuads=false` preserves arbitrary
indexed triangle callers. `SpriteFrame::Draw` opts into `instanceQuads=true`: verified affine
Quads become a 44-byte `SpriteGpuInstance` (screen origin, two axes, UV endpoints and RGBA8 tint),
with six corners generated by vertex ID. Vulkan uses instance-rate vertex attributes and
`vkCmdDraw(6, count, 0, firstInstance)`; DX12 uses per-instance input elements and
`DrawInstanced`; Metal uses a per-instance descriptor and `drawPrimitives` with instance count.
The GPU upload contains one compact record per Sprite, without expanded Sprite vertices/indices;
background and HUD keep their original indexed path, in the same pass and original command order.
This shares the native texture cache, sampling, blending, target and synchronization infrastructure.

`PrepareSpriteDraws` owns geometry/instance/command bytes but borrows texture pixel spans until
submission returns. It checks finite coordinates, extents, triangle ranges, clips, texture aliases
and aggregate budgets before dispatch. In instanced mode, world commands explicitly
marked `indexedMesh` keep their indexed geometry. Preparation copies only the referenced
vertices, bounds the expanded packet and consumes the flag. Commands stay in order with
one lighting style per world batch. Unmarked world commands still require six-index
affine quads with uniform tint and rectangular UVs. Malformed input rejects the packet.
C++ consumers must rebuild for the appended command field. The gameplay ABI is unchanged. Up to 100,000 Sprite records are accepted per packet. `ValidateSpriteInstances` checks
bounded finite records and overflow-safe command ranges before native uploads/recording. Instance
commands require six generated vertices and zero legacy offsets; legacy commands require zero
firstInstance. There are no new native handles in public headers. C++ consumers must rebuild;
the stable C/Gameplay and Zig V1 table layouts are unchanged.

Calls run on the existing surface/render owner thread after Acquire and before Present. The
surface copies borrowed records to its owning in-flight upload slot; fence/command-buffer waits
protect writes, resizing and teardown. Instance buffers grow using the existing backend upload
allocation policy and retire with that slot/surface. Script reload never owns GPU pointers.
`SurfaceDiagnostics::spriteInstancedDrawCalls`, `spriteGpuInstances`, and
`spriteInstanceUploadBytes` count actual recorded Sprite draws, submitted instances and copied
instance payload bytes, respectively. Upload bytes can include an upload before a later draw failure;
these cumulative counters are not GPU timing, VRAM usage or a 60 FPS guarantee. Missing texture
commands retain the existing rejected-texture diagnostic and do not increment recorded draws.
Empty Sprite packets still draw the background. See [TwoD contracts](../TwoD/README.md).

UiTextureUpload adds default-false nearest and immutable fields. Default callers retain mutable
linear behavior. Immutable texture IDs name unique pixel generations: repeated compatible uploads
reuse the native image; changed bytes require a new ID. Width/height/sampling alias failures reject
before rendering. Call ReleaseSpriteTextures on the render owner thread between frames; it drains
submitted work and releases only immutable UI/Sprite textures, never scene-material textures.
Missing retired IDs are harmless; mutable IDs and acquired-frame retirement reject. The caller
retires old generations and refreshes all uploads after surface recreation. Vulkan/DX12/Metal
implement sampling/residency/retirement; the dedicated 2D native capture gate currently proves
Linux Vulkan only. Public C++ consumers require rebuilds; C/Gameplay ABI is unchanged.
DX12 and Vulkan record texture copies into the current frame and retain staging resources until
frame retirement. Metal records a blit from row-aligned shared staging to private RGBA8 storage
for immutable GameplayContent generations in the range [2^62, 2^63). The frame command buffer
retains the resources and orders the copy before sampling. This adds no CPU completion wait on
upload. Explicit retirement still drains submitted frames. Native Metal validation is pending.
See [TwoD contracts](../TwoD/README.md) for ordering, color and ownership details.


DX12 surface diagnostics report the selected presentation mode used by `Present`: VSync uses
sync interval 1; Immediate uses 0 and requests tearing when the DXGI factory supports it.
This observation does not guarantee a display refresh rate or exclude compositor pacing.

`RenderSurfaceDescriptor::initiallyVisible` defaults true and forwards the existing Window option.
`RenderSurface::Show(bool)` forwards owner-thread visibility without exposing native handles.
A Windows Editor can prepare its complete first UI while hidden. For the first never-shown DX12
frame only, Acquire skips the compositor admission wait (there is no visible presentation yet),
and Present waits for the actual submitted GPU fence before returning. DXGI `Occluded` is still
reported as `Occluded`; it is not globally converted to success. The application may reveal after
that one completed hidden draw; subsequent frames/occlusion use normal admission and recovery.
Failure leaves the hidden HWND owned by normal RenderSurface teardown. Other callers retain
initially-visible behavior, and there is no new Window contract, timer or minimum startup time.

DX12 VSync owns one DXGI frame-latency waitable handle per swapchain. `Acquire` waits for
presentation capacity before admitting CPU frame work, including the first visible frame; the maximum
queued frames are `framesInFlight`, retaining the descriptor's two/three buffers and upload
slots. The separate GPU fence still protects each slot's allocator, uploads, timestamps and
retired resources. Immediate keeps its asynchronous admission without this handle or wait.
Successful presentation-admission waits increment `fenceWaits` alongside upload-slot waits;
this counter measures wait calls rather than blocked time.
Resize preserves the creation flags and handle, zero extent returns before waiting, and final
GPU drain closes the handle exactly once, including partial initialization. Creation failure
rejects the surface; a failed admission wait returns `SurfaceLost` before acquiring/resetting
a slot. This bounds run-ahead around resource drains and can reduce CPU/GPU overlap; it does
not guarantee arbitrary GPU-heavy throughput, input-to-display latency or immunity to host stalls.
See Microsoft's [DXGI waitable handle contract](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_3/nf-dxgi1_3-idxgiswapchain2-getframelatencywaitableobject).

`SurfaceDiagnostics::device` copies the selected native device's UTF-8 name and observed IDs/driver
version into bounded value storage. It allocates no memory, owns no native handle, follows the
existing diagnostics render-thread contract, and survives resize and drain. Vulkan supplies
`VkPhysicalDeviceProperties` vendor/device IDs and the raw vendor-specific 32-bit driver value;
DX12 supplies DXGI adapter IDs and a 64-bit UMD version only if `CheckInterfaceSupport` succeeds.
Metal supplies its selected `MTLDevice` name; IDs and driver version remain unavailable. Empty names,
`deviceIdsAvailable=false` and `DriverVersionFormat::Unavailable` explicitly denote missing data.
This extends the rebuild-required C++ diagnostics value type without changing the stable C/Gameplay
ABI or module dependencies. Device identity does not establish GPU timing or physical acceptance.

`RenderSurface` is the application-facing owner shared by Showcase and Editor Scene/Game views. It
owns one window system, window, and `ISurface`, forwards normalized events and resize state, and always
destroys the GPU surface before its window. Runtime remains independent of Presentation and Editor.
The borrowed `Events()` span and `FrameInfo()` snapshot remain valid until the next `BeginFrame()`;
`FrameInfo()` tracks the latest client extent and DPI scale so UI hosts do not duplicate window state.
`UiResourceDomain()` identifies the owner's native UI texture cache with a process-local, nonzero
opaque token. A new owner always receives a distinct token, including address reuse; resize and
move preserve it, and successful teardown or move-out returns zero. It exposes no image/native
handle, retains no owner, and must not be serialized. Calls follow the surface's owner-thread
contract. Clients must refresh uploads when changing domains; font/texture generations are local
to a domain. Identity exhaustion fails creation explicitly instead of reusing a live/retired ID.
After a successful `BeginFrame`, `RenderUi` borrows backend-neutral textured/indexed geometry,
scissors, offsets, and generation-checked texture uploads and records native GPU draws directly into
the acquired image. Vulkan, DX12, and Metal keep their pipeline, sampler, texture descriptors, and
bounded per-frame upload buffers below this boundary; resources replaced by a later atlas generation
are released only after the protecting frame fence/command buffer completes. No native image or
device handle escapes. DX12 returns replaced UNORM/sRGB descriptor indices to a free list only
after the protecting frame fence completes, alongside retired texture resources; reserved per-frame
HDR indices are never recycled. Replacement therefore does not consume the 4096-entry heap
permanently. Vulkan's bounded 512-set UI pool accommodates 64 mutable Editor image slots, the atlas,
and in-flight replacement generations. Vulkan swapchain recreation preserves sampled images,
descriptor pool/layout and samplers after waiting for the device; only swapchain-dependent
pipelines, render passes and frame storage are rebuilt. This preserves the UI resource-domain
contract through resize/recovery. Final surface drain destroys the retained cache.
`DrawScene` similarly borrows indexed `SceneDrawData` geometry, transform,
light, and base color for the duration of the call and records a depth-tested native scene draw on
the render thread. DX12, Vulkan and Metal own their depth buffers, pipelines, and bounded per-frame upload storage;
`SceneDrawData::viewport` optionally bounds that draw to a physical-pixel rectangle of the acquired
surface (all zero means full surface). Invalid or out-of-bounds rectangles are rejected. Offscreen
scene copies require the full surface. A direct scene draw may precede one UI submission, or an
explicit bounded direct draw may follow UI to replace only the selected viewport pixels. Vulkan
loads the UI color target for that later draw; DX12 preserves the existing render target.
Backends without a native geometry path return `Unsupported` rather than silently compositing a
fallback. `SurfaceDiagnostics::sceneDrawCalls` counts accepted native scene draws. `CompositeRgba8`
remains a legacy full-frame upload for non-Editor clients; the production Editor does not call it.

DX12 uses a DXGI flip-discard swapchain, Vulkan uses the host WSI swapchain (Xlib on Linux and Win32 on
Windows), and Metal uses `CAMetalLayer`. Their native devices, queues, images, synchronization objects,
and handles stay private. `Automatic` selects the host backend; explicit unsupported selections fail
with a visible reason. HDR10 and immediate presentation are negotiated rather than assumed, with the
actual color space and present mode recorded in `SurfaceDiagnostics`.

`Acquire`, `Present`, fullscreen transitions, and teardown are serialized on their owner/render thread.
Resize publication may come from the window owner and atomically replaces older pending extents. Zero
extent suspends work. Swapchain replacement drains work before releasing images, and a generation is
committed only after replacement resources succeed. `OutOfDate`, `SurfaceLost`, `DeviceLost`,
`Occluded`, and `Unsupported` distinguish recovery scopes; recovery and resize generations are
observable diagnostics. `RecoveryAction()` is the application policy boundary: zero extent/occlusion suspend, out-of-date or surface loss recreate the surface, and device loss requires device recreation rather than an unsafe surface-only retry.

`Present` may report `OutOfDate` (including Vulkan `SUBOPTIMAL`) for a frame that was already submitted; the surface schedules swapchain replacement for the next `Acquire`, and callers drop that frame rather than treating it as fatal.

Vulkan owns one presentation-wait semaphore per swapchain image. A submission waits on the
current frame slot's acquire semaphore before signaling the acquired image's presentation semaphore;
only reacquiring that image permits this reuse. A submit fence protects command buffers, timestamps
and upload slots, but does not establish completion of a presentation wait. Frame storage follows
the descriptor's two/three `framesInFlight`, capped by the actual image count, independently of image
semaphore storage. Resize/recovery and final teardown drain the device before releasing both sets;
partial semaphore allocation also unwinds. Pending extent starts with the descriptor's dimensions,
so a first `SUBOPTIMAL` recovery preserves the current extent before any resize notification.
FIFO VSync additionally owns one reusable image-readiness fence. `Acquire` resets it, acquires
and waits for WSI image availability before admitting CPU frame work; submission still waits on
the acquire semaphore for the GPU dependency. This prevents future image waits from clustering
queued CPU frames after a resource drain. Immediate mode retains asynchronous acquisition without
this host wait. The fence is reused without per-frame allocation, drained with the swapchain,
and counted in `fenceWaits` alongside upload-slot waits. Image count, resolution and VSync mode
are unchanged for default two-slot consumers. This pacing boundary can reduce CPU run-ahead;
it does not measure input-to-display latency or promise throughput for arbitrary GPU-heavy content.
The private adapter regression exercises resource drains, image/slot reuse, acquire failure,
submitted recovery, suspension/resume, abandoned recording and allocation failure on Windows/Linux.
This follows the [Vulkan presentation semaphore reuse rule](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html).
No public C++ layout or C/Zig ABI changes are introduced.

`DrainAndDestroy()` is idempotent, waits for submitted GPU work, and releases all backend objects before
the source window. Portable tests cover multi-surface lifetime, 2,048 resize cycles, zero extent,
failure injection, ordering, and idempotent teardown. Real acquire/render/present acceptance remains
separate target-host evidence for Windows/DX12, Linux and Windows/Vulkan, and macOS/Metal.

Application owners may request a client resize through `RenderSurface::Resize`; the call follows the
window owner-thread rule and the resulting event publishes the new extent on a later `BeginFrame`.
This keeps resize requests above the native window abstraction while swapchain recreation remains
private to Presentation.

## Vulkan Showcase scene/UI ownership

Vulkan accepts one indexed scene batch per acquired frame (up to 65,535 vertices and 1,048,576
indices), rejects invalid indices/non-finite input and repeated scene batches, and keeps vertex/index
uploads plus D32 depth/framebuffer resources in the owning fence-protected frame slot. Resize drains
GPU work before destroying the scene/UI resources and releasing their command buffers. Native GLSL
scene/UI sources and embedded SPIR-V are under `shaders/` and `src/*VulkanShaders.h`;
`shaders/GenerateShaders.py --check` verifies deterministic regeneration with glslangValidator.
Neither UI nor scene rendering requires the graphical Editor or a runtime shader compiler.

Vulkan retains a geometrically grown Scene vertex/index/instance upload allocation in each
fence-protected frame slot. Acquire waits that slot before any write or replacement; smaller and
Scene-free frames retain capacity. Growth stages a new bound buffer/memory pair before releasing the
old pair, so allocation failure preserves the old upload for a corrected smaller draw. Descriptor
budgets cap each retained buffer at 8 MiB (up to three slots); temporary replacement may hold both
old and new allocations. Each slot also retains an exact owning vertex/index byte key (at most
5 MiB per slot, up to three slots). Matching geometry skips its GPU prefix write only when the
same upload allocation is still large enough. Instances, material parameters and tone vertices
remain fresh per draw. No hashes, borrowed geometry or asset IDs determine this reuse.
Changed geometry stages a new CPU key before GPU replacement and publishes it only after a successful
mapped write. A failed grow preserves the previous key/allocation; growth driven solely by more
instances still copies geometry into the replacement. One staged key can temporarily coexist with
the retained keys, adding at most5 MiB. CPU payload keys are released with their GPU allocation.
Resize/recovery drains GPU work and releases all slot uploads; teardown is idempotent, including an
abandoned recording. Scene color/depth targets follow the existing offscreen reuse rules. This reuses upload capacity
and does not provide persistent per-asset GPU geometry caching. Public descriptors, shaders and
submission order are unchanged. `window_presentation.vulkan_scene_upload_reuse` compiles the actual
private adapter with test-only Vulkan call tracing. It verifies 100 steady draws without new buffer
allocations, maximum descriptor capacity, changed pixels, failed growth, slot fencing, resize and
leak-free teardown.
`SurfaceDiagnostics::sceneGeometryUploadCache` exposes copied availability, actual geometry
prefix-write/reuse counts and retained CPU payload bytes. Availability becomes true after Vulkan,
DX12 or Metal first writes a Scene upload; unused/unsupported paths leave it false. Counts include writes/reuse preceding a
later draw failure and remain cumulative through resize; retained CPU bytes return to zero at
teardown. These bytes are not GPU-memory measurements. This public C++ diagnostics layout requires
consumers to rebuild; the stable C ABI is unchanged. No tracing or native handles are exported.

DX12 Scene/UI upload growth stages a new committed resource and its geometric capacity before
replacing either retained value. A failed or empty candidate leaves the live resource/capacity
unchanged, so a smaller corrected draw can reuse it. Empty resources always allocate, regardless of
stale capacity; geometric size overflow rejects before allocation. Successful replacement releases
the old resource only after the caller's existing owning-slot fence wait. UI reallocation counters
advance only for committed replacements. The shared private helper's portable owning-resource tests
exercise partial failure, smaller retry, empty success, overflow and lifetime conservation; actual
DX12 runtime validation is recorded separately. No public layout, C ABI or submission ordering changes.

All three native adapters use the same private exact owning geometry key. Vertex bytes, index bytes,
their boundary and the GPU destination offset must match. DX12 keys include the palette/shadow-derived
geometry offset, so changing constant layout cannot reuse bytes from the wrong region. Each adapter
also checks a live sufficiently large allocation and clears its key on successful replacement;
failed growth preserves the old key. Resize drains GPU work and clears keys, while DX12/Metal can
retain upload capacity. Instance/material/tone data still refresh per draw. Keys stay within the
existing5 MiB CPU payload limit per slot, with one staged candidate; teardown frees them. Public
descriptors, diagnostics layouts and stable C ABI are unchanged by this cross-backend extension.

An application with unsaved work may call `CancelCloseRequest()` after `BeginFrame()` reports a user
close and before the next frame, then render its confirmation dialog. The call fails when the native
window was destroyed externally, or the surface has been drained. Existing consumers that do not
cancel keep the stop-before-Acquire close behavior.

UI loads a prior scene color target rather than erasing it; a UI-only frame explicitly clears its
background. Atlas uploads must be resubmitted after swapchain recreation. RenderSurface stops before
Acquire when a close request is pumped, leaving no newly acquired frame without presentation during
normal shutdown. Xvfb/lavapipe acceptance covers native scene/UI, interaction and resize; it is not
physical-GPU, Windows or Metal acceptance.

`DrawScene` uses the row-major MVP, Vulkan clip-space Y conversion and padded 112-byte
light/material push constants. The public scene format remains separate from Renderer Slang
shaders. Full-frame composition cannot be combined with a scene or UI submission. A full-surface
or offscreen scene must precede its optional single UI submission; a bounded direct scene may
follow UI. Duplicate submissions return InvalidDescriptor.
Destroying an abandoned acquired frame clears acquisition/validity before releasing resources.
The retained `window_presentation.vulkan_scene` target-host gate reads X11 pixels in the test,
checking near/far depth-order invariance, lighting, matrix translation, two resizes, rejected
inputs, clipped viewport pixels, and idempotent teardown; it executes separately from the Showcase
room/input gates.

Linux ASan CI orders the complete discovered ICD set with lavapipe first, exercising the
process-retained Mesa configuration. Default-order driver-unload memory cleanup remains a
separate follow-up. An opt-in, separate native scene executable must complete the same scene
assertions and expose its deliberate17-byte leak to LSan. See the
[sanitizer host contract](../../Tools/Build/README.md#reproducible-linux-vulkan-sanitizer-environment).

Linux ASan CI 保留完整 ICD 集合並固定 lavapipe 優先，驗證 process-retained Mesa 環境；
一般順序的驅動卸載記憶體清理仍獨立追蹤。另有 opt-in 原生場景正向對照，完成相同場景
斷言後，必須由 LSan 偵測其故意配置的17-byte 洩漏。

## Native scene instances

`SceneDrawData::instances` borrows up to 4,096 translation/axis-scale/color/unit-quaternion
records; an empty span selects one identity instance for existing callers. Vulkan and DX12 copy
records into the acquired frame's fence-protected upload and submit one indexed hardware instance
draw. Scale components must
be finite and have magnitude at least 0.00001; translation/color must also be finite, and the
rotation quaternion must have finite components and squared length within 0.01 of one. The shader
rotates scaled positions and inverse-scaled normals before normalization. Instance bytes begin at
a four-byte aligned offset after indices, including odd triangle counts. No instance span survives
the call. `sceneInstances` counts
accepted instances cumulatively, while `sceneDrawCalls` counts submissions. The retained Vulkan pixel
gate verifies two independent instance positions/tints, a rotated instance's changed lighting,
rejected malformed inputs and identity
compatibility with depth, resize and lighting. DX12 target-host execution is a separate acceptance gate.

## Exact affine scene instances

`SceneInstance::model_transform` optionally supplies a row-major 4x4 affine model matrix with
last row `[0, 0, 0, 1]`. It overrides translation/scale/rotation (unused TRS values are ignored),
while tint is always checked. `ValidateSceneInstance` is a pure CPU validator shared with native
packing. Reject nonfinite, nonaffine or singular matrices, and inverse-transpose coefficients
outside the finite float range. Error-free binary64 product/sum expansions classify the determinant
of binary32 inputs exactly, rejecting dependent rows despite large-term cancellation and retaining
invertible cancellation cases. Legacy TRS retains the existing nonzero scale and quaternion
validation. Empty instances still select one identity. See [ADR-0003](../../Roadmap/en/ADR-0003-Presentation-Affine-Instances.md).

Vulkan/DX12/Metal convert descriptors into private 112-byte model/normal/tint records. Geometry
uses exact affine rows; normals use the inverse-transpose linear part. Normal rows may share a positive rescale, preserving direction while bounding GPU arithmetic.
Shaders normalize finite input/output normals and light vectors with magnitude scaling, including
zero normals (ambient only), to avoid overflow or underflow during length calculation.
The public optional C++
descriptor is never uploaded directly. DrawScene borrows source spans for the call and copies packed
bytes into fence-owned frame storage before returning; no CPU descriptor or backend handle escapes.
Malformed instances return InvalidDescriptor before recording, leaving the scene submission available
for a later valid draw. Existing instance/batch budgets and frame ordering remain unchanged.

`window_presentation.scene_instance_contract` checks exact points, normal/tangent orthogonality,
mirrors, singular/nonaffine/nonfinite rejection, unused TRS override, identity and bounded uploads.
The native Vulkan pixel gate compares sheared/mirrored instances against independently baked
geometry/normals, including invalid-then-valid submission. Windows/DX12 and macOS/Metal runtime
evidence depends on their CI/target hosts. Source consumers rebuild for the appended C++ field;
stable C/Zig wires and serialized scene formats are unchanged. The Editor's Scene/Game authored
meshes now consume exact matrices through the CPU validator; persistent GPU mesh caching and full
graphical acceptance remain open.

## Native sampled scene material

`SceneVertex::uv` and `SceneDrawData::textureId/textureUploads` provide one RGBA8 sampled material
per indexed batch, multiplied by directional lighting, base color and instance tint. Texture ID zero
uses a private white fallback. Nonzero IDs belong to a scene-only table, separate from UI IDs;
UINT64_MAX is reserved for the fallback. Each ID denotes immutable content: use a new generation ID
for changed pixels. Resubmitting an existing ID does not upload it again. Applications may submit
up to 16 tightly packed uploads per call, each at most 1,024 by 1,024; the cache accepts at most 64
IDs including the fallback, then returns Unsupported. Unknown IDs, invalid pitch/size, duplicate IDs
and nonfinite UVs return InvalidDescriptor. Upload spans last only for the call. Native textures stay
owned by the surface; staging survives the protecting frame fence, and teardown waits for GPU work.
Vulkan swapchain recreation clears the table, so the caller resubmits source uploads (DX12 retains
its device-owned table). Linear clamp sampling uses the surface's native descriptor/sampler machinery,
with separate scene upload diagnostics. No software image composite or native handle crosses the API.
Linux pixel acceptance verifies UV-selected red/green texels, cached reuse and reupload after resize;
DX12 implements matching UV/SRV/sampler bindings but requires its target-host execution evidence.

The CI TSan gate disables native backends because the system Mesa library is not instrumented and
reports driver-internal mutex races at teardown (run 37045590037). Portable engine concurrency remains
instrumented. Development and ASan/UBSan retain native Vulkan gates and their lifecycle checks.

## Native offscreen scene composition

`SceneDrawData::offscreen` selects a private backbuffer-compatible color attachment instead of the
acquired image; false preserves direct-draw compatibility. Vulkan/DX12 retain color/depth/upload
resources in the acquired frame slot protected by its fence. `CompositeScene` performs a native GPU
copy to the acquired image, transitions the source to CopySource and restores the destination to
RenderTarget for UI. It exports no pixels or native handles. A pending offscreen scene must be copied
exactly once before UI/Present; repeated scene/UI/copy or incompatible full-frame composite calls
return InvalidDescriptor. Resize drains prior work; destroying an abandoned acquired frame remains
safe and idempotent. `sceneOffscreenDrawCalls` and `sceneComposites` count accepted operations, separate
from legacy CPU RGBA8 composition. The Vulkan pixel gate checks the actual copied texture pixels,
resize, rejected out-of-order/duplicate composition and teardown. Application graph lifetime does
not determine GPU resource lifetime: the surface/fence owns submitted storage after callbacks return.
`softwareRasterizer` reports DX12 WARP and Vulkan CPU-device selection explicitly, including in the
Showcase profiler/report. Software-driver acceptance does not certify physical-GPU output.
The Windows package verifier optionally checks `-ExpectedVulkanDriverLibrary` against the running
process module paths and records that DLL's SHA-256. The hosted Vulkan gate selects a checksum-verified
Mesa lavapipe ICD outside the package and requires software-driver diagnostics, preserving distinct
physical-display/clean-host attestations.

## Bounded concurrent scene views

`SupportsBoundedSceneViews()` is default-false on ISurface and forwarded by RenderSurface. Native
Vulkan/DX12/Metal adapters support at most two explicit, disjoint direct LDR/non-shadow viewports
after the single UI submission. Touching edges are allowed. Implicit full-surface, offscreen, HDR,
shadow and ordinary before-UI workflows remain exclusive. Explicit `sampledByUi` LDR/non-shadow
requests can instead prepare two offscreen views before one UI submission; see
[typed Scene composition](SceneUiComposition.md). All original descriptor/budget validation runs;
failed geometry, overlap and a third view return InvalidDescriptor without consuming admission.
Admission commits only after successful recording and resets on successful Acquire. Unsupported
adapters keep their capability false. This rebuild-required C++ capability changes no stable C wire,
asset identity, shader or module dependency.

Each protecting-frame/view slot owns its mutable scene upload and geometry-prefix key. The second
slot grows lazily and retains existing per-view limits. Vulkan separately owns each view's scene
targets, bindings and PBR descriptors, with two bounded 64-material descriptor groups per frame;
creating the next direct target cannot release the first recorded view. DX12/Metal retain serial
shared depth ownership while using distinct mutable uploads and per-frame secondary LDR color
targets for sampled UI views. Ordinary offscreen/HDR/shadow targets stay exclusive. Existing mesh-residency leases cover both unsubmitted views until the next frame.
Resize/recovery/drain account for both slots, and abandoned recordings never submit freed resources.
Vulkan clear/load scene render passes share identical subpass dependencies, including color reads,
so their shared pipelines remain render-pass compatible while preserving load synchronization.
GPU timing remains the existing whole-command-buffer interval. These are scoped frame/cache bounds,
not total native memory or physical GPU measurements.

Editor publishes paired native rectangles only when disjoint. Overlap suppresses both native draws
and shows UI fallback so a scene cannot overwrite its companion window. Game retains its isolated
Play World, frozen assets and frame-owned geometry. HDR multi-view, arbitrary counts and general
floating-window occlusion remain open. See [ADR-0009](../../Roadmap/en/ADR-0009-Editor-Concurrent-Canvases.md)
and [Linux evidence](../../Tools/Build/evidence/EditorEDM3-ConcurrentCanvases-Linux-2026-10-14.md).

## Native mesh batches

`SceneDrawData::batches` optionally selects up to 4,096 `SceneMeshBatch` index/instance ranges.
Each range starts on a triangle boundary and contains complete triangles and at least one instance.
Indices address the complete shared vertex upload; ranges may overlap for submeshes or repeated
geometry. Vulkan and DX12 validate every range, including arithmetic overflow, before GPU allocation
or recording. Invalid descriptors leave the frame available for a corrected submission.
Empty batches retain the existing whole-mesh/all-instances draw; empty instances still select one
identity transform. Upload limits per scene view remain 65,535 vertices, 1,048,576 indices, and 4,096 instances.
The MVP, lighting, texture, and base material remain common, with per-instance transform/tint.
Within a submission, draws share one depth attachment; legacy geometry uses fence-owned uploads.
Optional immutable mesh residency is described below. Clipping, offscreen copy,
UI order and resize/recovery retain their rules. The bounded concurrent-view exception below
extends direct after-UI submissions; other scene modes retain one submission per frame.
`sceneDrawCalls` counts submissions, and `sceneInstances` counts uploaded records even when a range
is referenced more than once. The descriptor is a C++ boundary requiring consumer rebuild; no
serialized asset format or stable C ABI changed. See [ADR-0002](../../Roadmap/en/ADR-0002-Editor-Scene-Mesh-Batches.md).
Portable range tests and Vulkan X11 pixels verify distinct geometry/instance offsets and rejection
followed by a successful draw. DX12 execution acceptance and authored-mesh Editor residency remain open.

## Scene vertex skinning

On the surface owner thread, `PrepareSceneSkinning()` lazily prepares a
compute pipeline. A false result lets callers deform vertices on the CPU.
For a GPU draw, supply borrowed `skinPalette` and `skinWeights` spans through
`DrawScene`. The palette holds up to 4,096 column-major mesh-local transforms
and inverses. Each vertex has four joint indices and normalized weights.
All-zero weights preserve the vertex. Invalid packets and requests to retain
skinned geometry as immutable meshes are rejected.

Each view copies the inputs into its budgeted frame slot before returning.
D3D12 writes to a separate UAV and transitions it for vertex fetch. Metal and
Vulkan modify the vertex region in place and clear the upload cache key.
A separate compute queue can deform a new frame while graphics finishes the
previous one. Each view uses disjoint storage. One GPU dependency orders the
whole skin batch before shadow and color consumers. Frame fences protect the
buffers, descriptors and auxiliary recorders. D3D12 releases the UAV to COMMON
before the graphics fence wait and vertex promotion. Vulkan builds generate
the compute shader header from `shaders/scene_skin.comp` when glslangValidator
is available. An auxiliary compute family can supply the capability even if
graphics lacks it. Only per-view uploads use concurrent sharing across these
families. A transfer-only queue is preferred for uploads, with a spare queue
or the auxiliary compute queue as alternatives. Metal uses shared events
on macOS 10.14 or later, and signals failed dependencies to unblock teardown.
If a separate batch is unavailable the surface dispatches inline where
supported, or declines GPU preparation so the caller can deform on the CPU.
Metal and D3D12 compile their kernels on first use. Native shader and pixel
acceptance remains pending, including the D3D12 and Metal slot reuse
fixtures and Vulkan resize coverage.

## Optional immutable mesh geometry residency

`SceneDrawData::retainMeshGeometry` requests exact-content geometry retention. Query
`SupportsSceneGeometryResidency()` on the surface or `RenderSurface` first; the default is false,
Vulkan, DX12 and Metal implement the optional adapter. Other surfaces keep the default capability
and report Unsupported when requested. Editor Scene/Game use the capability. Public C++ consumers rebuild;
stable C/Zig, serialized assets and shader inputs do not change.

Current vertex/index spans remain required, borrowed only for the call and fully validated before
admission. Each batch's referenced contiguous vertices and locally rebased indices form an owning
immutable key. A hash only rejects candidates; exact bytes authorize reuse across combined-layout
changes, repeated instances and identical asset content. Changed reimport/frozen Play payloads can
coexist, and missing assets cannot recover geometry by identity alone. Materials and instances
continue to update every draw. Main/shadow/reflection select the same retained geometry.

The native adapters handle all 4,096 batches per draw with 64 entries and a 32 MiB resident native allocation
budget plus at most 8 MiB of staged native allocation. Keys own separate CPU payloads bounded by
their native allocations. A fixed 64-range memo bounds native admissions and key construction;
duplicate success/failure ranges reuse their result anywhere in the 4,096 bindings. Additional
distinct ranges, exhausted current-draw leases and failed candidate
allocation/mapping/completion fall back to the validated combined upload. These limits exclude
the existing independently bounded frame uploads, targets and textures. Host-visible coherent
buffers and copied `sceneGeometryResidency` observations are not device-local VRAM measurements.
DX12 counts `GetResourceAllocationInfo` requirements; Metal preflights heap buffer requirements
and counts the admitted buffer's `allocatedSize`. Every adapter shares duplicate-range admission
and legacy fallback. DX12 retains fresh palette/shadow constants before the instance region;
Metal waits only submitted command buffers, preserving retirements used by the current UI recording.

With surface budgeting enabled, immutable meshes share host-visible pages starting
at 64 KiB. An aligned slice holds the vertex and local index payload. Main, shadow
and reflection bindings apply its offset. The final retired slice releases the native
page charge. `ProfileGpuMemory().meshPages` lists these pages separately from
allocation sites. Usable buffer size can differ from native allocation bytes.

At acquire, a page qualifies when free space outside its largest gap reaches 20%
of capacity. The owner checks prior GPU completion without waiting. At most one
slice up to 64 KiB moves per frame from the immutable CPU copy. A 200 µs scheduling
deadline gates the start of the write. A native map or copy may finish later.
Busy frames skip maintenance. Ordinary eviction still requires completion proof.
Sampled textures share the remaining scheduling time. Attachments use separate
allocations.

### Automatic sampled texture compaction

Budgeted surfaces pack compatible immutable Sprite Atlases and sampled scene
textures up to 16 MiB per native allocation. Small pages remain 256 KiB or 1 MiB.
Larger images use separate power-of-two page classes up to 32 MiB with room
for two equal placements. Successful large moves are spaced by one acquisition
per 512 KiB rounded up. Smaller moves remain eligible between them. This
paces whole-image copies without implying a GPU execution-time guarantee. Each
surface tracks up to 64 pages and 128 placements per page. Growing the pool
requires 10% headroom after admission on the local and shared budgets.
An exhausted allowance, including an active zero limit, still permits use of
an already reserved gap. It prevents optional page growth. Larger
images, mutable uploads and unsupported or declined placements retain the
dedicated path. D3D12 uses non-attachment texture heaps. Vulkan groups optimal
images by memory type and honors dedicated allocation requirements. Metal uses
tracked private placement heaps on macOS 10.15 or later. The older shared or
managed scene path and dedicated Atlas path remain available.

On acquire, the surface can record one graphics copy to an earlier compatible
page when the source has at least 20% free space. It can also fill an earlier
hole on a page with at least 20% fragmentation. The destination must fit without
overlapping any live range, including pending retirements. The 200 µs soft
deadline covers mesh and texture scheduling together. It gates the start of
each move and excludes ordinary frame waits. No new heap or CPU fence wait
is required to compact textures. New views and all mip levels are prepared
before drawing. A failed placement or descriptor allocation leaves the old
texture current. Older GPU work retains the source, views and placement until
completion. A device failure still requires surface recovery.

`ProfileGpuMemory().texturePages` uses the native page lease ID. Statistics
include both placements until the old one retires. Move counters describe
recorded copies and native placement bytes. Native pixel validation after
fragmentation, slot reuse and release is pending on all three backends.

Eviction favors retaining recently reused geometry. Hit priority expires after 30 frames, with last use breaking ties. Planning preserves old ownership until allocation/copy succeeds and prior GPU users complete.
Current unsubmitted draw leases exclude victims. Resize retains the immutable cache after draining
frame resources; shutdown releases every CPU key/native buffer. A wholly resident draw writes only
fresh frame parameters/instances and clears the old geometry-prefix key before any later legacy
reuse. Portable ownership/budget tests and native tracing/pixels cover layout independence, changed
geometry, fresh materials/instances, allocation and mapping failures, completion failure,
legacy switching, eviction, resize and teardown. See
[ADR-0008](../../Roadmap/en/ADR-0008-Editor-Mesh-Geometry-Residency.md).
Native DX12 PBR and Metal Scene/UI/shadow/reflection pixel fixtures request supported residency;
portable tests also cover duplicate success/failure admissions, legacy clearing, the 64-range work
limit and all 4,096 binding slots. The private slot array uses 4 KiB; each batch scans at most 64
memo records without heap allocation. Extra ranges fall back individually while prior ranges stay cached.
Driver-internal allocation overhead and real hardware OOM are outside these cache observations.
Broader residency policy and full target-host ED-M2 acceptance remain open.

## Metal Showcase scene and frame ownership

Metal now implements the same indexed/lit/depth-tested scene, hardware instance, sampled material,
mesh-batch and offscreen-copy source contracts. It uses a BGRA8 private color attachment and D32
texture in each command-buffer-protected slot; `CompositeScene` blits on the GPU into a
non-framebuffer-only CAMetalLayer drawable. UI loads existing scene color. Row-major MVPs use explicit
row dot products, preserving the DX12/Metal clip-space Y convention. Scene and UI texture tables
remain separate; scene IDs are immutable and cached through resize, with shared/managed texture
storage selected for unified/discrete Macs. Upload bounds and submission-order errors are rejected
before encoding. Zero extent remains suspended until a nonzero resize; submitted work is drained
before resize and teardown, and command-buffer failures return DeviceLost. Per-call autorelease pools
bound temporary Objective-C objects in applications without an outer Cocoa run loop.

`window_presentation.metal_scene` compiles the actual private adapter into a test-only translation
unit to read GPU pixels without adding native handles to the public API. It exercises depth-order
invariance, sampled texels, instance/batch offsets, UI/copy ordering, rejected descriptors, resize,
zero extent and abandoned recording teardown; a PPM capture is retained. Cocoa synthetic key/pointer
translation is checked separately from human input acceptance. A missing Metal device or WindowServer
screen returns UNSUPPORTED (77), never PASS. ✅ The hosted macOS gate passes Development (73/73) and mimalloc (63/63) CTest, including native pixels,
Cocoa input, depth and lifecycle. Shipping/Full isolated packages also pass eight-room Metal graph
smoke (96 frames); see [the record](../../Apps/Showcase/evidence/V1-Metal-Hosted-CI-2026-10-04/acceptance.md).
These commands ran on GitHub macOS runners; physical Mac visuals and full interactive parity remain open.

## Per-batch opaque materials

`SceneDrawData::materials` borrows at most 64 `SceneMaterial` slots. Each batch's `materialIndex`
selects its base color and immutable texture generation; empty batches use slot zero. An empty
palette preserves the global `base_color` and `textureId` shading path. All colors must be finite
in [0,1], alpha must equal one, and texture zero selects an internal white texture. The reserved
`UINT64_MAX` ID is rejected. Every referenced nonzero texture must already be resident or supplied
in this submission's bounded RGBA8 uploads. Existing descriptor fields still undergo validation.
Material slots are ephemeral and have no Runtime asset identity. Texture changes require new IDs.

Validation precedes scene commands; rejected descriptors leave the acquired frame available for a
corrected draw. Vulkan push constants/descriptors, DX12 aligned per-slot CBVs/descriptors and Metal
copied constants/textures change per batch within the shared depth pass. Existing frame fences own
uploads and texture lifetimes, including offscreen composition and resize. Consumers must rebuild
for the appended C++ fields; stable C/Zig and persisted schemas are unchanged. This Lambert slice
establishes binding only; shared PBR, cooked IBL and opt-in floating-point HDR are described below.
See [ADR-0004](../../Roadmap/en/ADR-0004-Showcase-Materials-HDR.md).

## Shared direct-light PBR

`SceneDrawData::pbr` explicitly selects the shared Slang native entry; legacy Lambert remains the
comparison path. Camera position, vertex tangent XYZ/handedness W and opaque material factors are
borrowed for the call. Tangents must be finite, nonzero and orthogonal to the finite nonzero normal;
W is +1 or -1. Empty palettes also validate the selected global opaque color. PBR light radiance
is finite in [0,65504]. The private normal-row padding carries an exact CPU determinant sign,
avoiding rounded GPU determinant cancellation; geometry directions normalize after positive scaling. Base and emission RGBA8 maps decode sRGB exactly once; +Y normal and ORM
(R=AO, G=perceptual roughness, B=metallic) stay linear. Optional map IDs select immutable native
resources; missing base/ORM/emission select white (emission is multiplied by its zero default),
and a missing normal selects a flat texture with normal scale zero. `UINT64_MAX` and
`UINT64_MAX-1` are internal reserved texture IDs and are rejected in caller descriptors.

The private material packing contract (currently 240 bytes) is shared across adapters. Vulkan allocates aligned
UBOs and descriptor sets per protecting frame; DX12 uses aligned paired CBVs; Metal copies constants
and binds four material maps plus three environment resources/samplers. Rejected missing maps/invalid factors do not consume scene submissions.
Colors are evaluated in linear space and tone-mapped with shared ACES, followed by a single manual
sRGB transfer for UNORM targets (hardware transfer for sRGB attachments). The legacy RGBA8 path
retains this behavior; opt-in HDR defers these operations to Main composition as described below. Public C++ consumers rebuild; Runtime
mesh wire formats and stable C/Zig ABI remain unchanged.

PBR base/emission maps use hardware sRGB views, decoding texels before linear filtering. Each
immutable scene texture owns a paired UNORM/sRGB view: Vulkan uses mutable-format images, DX12
uses typeless resources with two SRVs, and Metal uses pixel-format views. Normal/ORM and legacy
Lambert bindings retain UNORM views. Both views share the texture generation and protecting-fence
lifetime; UI textures retain their existing UNORM contract. Shared shaders consume sampled colors
as linear values and do not decode them again. Midpoint black/white pixel tests compare base and
emission against linear 0.5 factors, and separately verify linear ORM and legacy filtering.
Color filtering is also used by the opt-in floating HDR path; it never adds another display transfer.

## Bounded linear environment textures

`SceneLinearTextureUpload` borrows a tightly packed little-endian RGBA16F mip chain for one draw.
Dimensions are nonzero powers of two, at most 256 per axis; levels span no more than the complete
chain (at most nine). Half values must be finite and nonnegative. Up to 16 uploads and 16 resident
linear generations, including an internal black fallback, are allowed. IDs are immutable, nonzero,
and cannot alias RGBA8 scene generations; reserved IDs are rejected. A failed descriptor does not
consume the frame. Native resource allocation or upload failure reports an error before publication.
Vulkan/DX12 check float texture sampling support and report Unsupported when unavailable.

An optional `SceneEnvironment` names diffuse irradiance, roughness-prefiltered specular and BRDF LUT
resources. Diffuse/LUT have one level; the named specular count must match resident or same-draw
upload metadata. Intensity is finite in [0,32], +Y rotation in [-2pi,2pi]. Latlong U wraps and V clamps;
the LUT clamps both axes. The shared shader samples roughness across the prefiltered mip range,
rotates reflection/normal coordinates consistently, and passes actual linear radiance to shared PBR.
A missing environment explicitly contributes zero, including on retained Lambert comparison draws.

Vulkan uses one eight-binding descriptor set per protecting frame; paired material constants grow
from 64 to 80 bytes. DX12 uses seven SRV tables/static samplers and paired CBVs; Metal uses seven
textures/samplers and copied constants. Linear textures share the existing protecting-fence/drain
boundary, with all mip subresources uploaded and transitioned before sampling. Vulkan candidates
allocate fully before recording copy commands. Public C++ consumers rebuild; stable C/Zig and NXAB
schemas are unchanged. RGBA16F environment resources do not yet mean floating HDR scene targets or
HDR10 monitor output. Native tests exercise HDR radiance, diffuse/metal separation, roughness levels,
rotation, view-dependent reflections, U-seam filtering, IBL disable and resize/re-upload.

## Linear HDR scene composition

`SceneDrawData::hdr` defaults false and requires PBR plus a full-surface offscreen draw. Exposure is
finite in [0,32], defaults 1, and is validated before recording on either path. Invalid combinations
return InvalidDescriptor; unsupported float rendering reports Unsupported. The private material
packet uses its reserved properties.w for linear HDR output within the original 80-byte layout; directional shadows extend it to 208 bytes, and vegetation to 240 bytes.
HDR fragments preserve nonnegative finite radiance up to RGBA16F's 65504 range; they perform no
ACES or display transfer. Each protecting frame owns a RGBA16F color target, depth target and
composite bindings. Main samples that target, applies exposure and the shared ACES implementation,
then performs exactly one manual sRGB transfer for UNORM presentation or hardware transfer for
sRGB attachments. UI follows Main and retains its existing color/blending behavior.

Vulkan records ColorAttachment → ShaderRead with a frame descriptor and framebuffer; DX12 records
RenderTarget → PixelShaderResource with reserved frame SRVs and root constants; Metal ends the scene
encoder and samples its private texture in a drawable encoder. No production CPU pixel readback is
involved. Format changes, frame reuse, resize and shutdown preserve protecting-fence ownership and
drain before release. Legacy offscreen RGBA8 still uses the GPU copy path; direct/Lambert draws remain
available. Public C++ consumers rebuild; stable C/Zig and persistent asset schemas are unchanged.
HDR storage precision does not negotiate an HDR10 display or swapchain.

The tone pass uses one explicit 48-byte fullscreen triangle (float2 position plus float2 UV),
shared by all adapters. Vulkan/DX12 append it to their protecting-frame scene upload; Metal
copies it into the encoder. This avoids compiler-dependent SV_VertexID builtin declaration
ordering while keeping the generated shader artifact checks exact.

## Directional shadows and lighting style

`SceneDrawData::shadow` is optional and requires PBR plus offscreen rendering. Its row-major
light view/projection is finite; resolution is one of 256/512/1024/2048 and normal/slope bias
are finite in [0,0.05]. Each protecting frame owns an R32Float shadow color map and D32Float
visibility depth target. The prepass renders the same indexed instance batches, storing normalized
light-space depth into R32Float after depth testing. Main samples it with four point taps and
shared PCF/bias functions; out-of-frustum receivers remain lit. Vulkan transitions the map
ColorAttachment → ShaderRead; DX12 uses RenderTarget → PixelShaderResource; Metal ends the
shadow encoder before main. Fences, resize and shutdown protect map ownership and release.
Unsupported map formats report Unsupported rather than inventing a shadow.

The shadow portion extends the private material packet to 208 bytes (368 with vegetation, planar mirrors, transparency, world mapping and atmosphere), with light matrix, bias/texel settings, tint and
ramp fields. Vulkan's material binding range/stride follows this size; DX12 uses 768-byte
paired constant slots (112-byte scene plus material at offset 256); Metal copies the same packet.
Main adds one shadow map binding (eight sampled maps total). No persistent asset or stable
C/Zig ABI changes. `SceneLightingStyle` optionally supplies bounded shadow/light tint and ramp
controls using shared Common shader functions. Direct light receives PCF visibility; emission
remains independent. Shadow diagnostics count actual successfully recorded passes/instances.

## Bounded HDR bloom and color grade

Optional `SceneBloom` requires HDR; intensity is finite [0,1], linear threshold [0,32],
and radius [1,32] pixels. Optional `SceneColorGrade` also requires HDR with finite saturation
and contrast in [0,2]. Defaults preserve the prior HDR output. Tone constants use four
float4s (64 bytes), packed identically by all adapters and copied into the recording frame;
the first two carry exposure/color/bloom, the third carries optional depth-aware focus, and
the fourth carries physical texel size and the optional spatial anti-aliasing flag.
After optional focus filtering, the tone entry uses twelve bounded neighboring bloom taps,
extracts thresholded radiance with shared math, adds shared bloom before exposure/ACES, then
applies shared color grade and exactly one display transfer. This is a compact two-scale
neighborhood filter, not a separable Gaussian or temporal bloom implementation. UI still follows
Main. No extra target, descriptor, CPU readback or temporal resource ownership is introduced.

Vulkan `recoverablePresentFrames` counts actual submitted frames whose native present reports
OutOfDate/Suboptimal and schedules swapchain replacement. `presentedFrames` still counts Ready
presents only. Resize acceptance accounts for these separate counters rather than assuming every
acquire must present successfully; neither recovery counter proves visual acceptance. Public C++
consumers rebuild, while stable C/Zig and persistent asset schemas remain unchanged.

## PBR vegetation and cutout submissions

`SceneMaterial::alphaCutoff` is finite [0,1]; zero preserves opaque behavior. A positive cutoff
samples the base map alpha in both main and directional shadow fragments and discards rejected
pixels before depth/color writes. Surviving pixels are opaque; this is not sorted alpha blending.
`windAmplitude` is finite [0,0.5] world units. Shared vertex wind bends world positions using
UV.y as root-to-tip weight, preserving UV.y=0 roots; main and shadow use the same caller-owned
`vegetationTime` ([0,3600]) and private material packet. Authored normals remain an approximation
for the bounded bend. `transmissionThickness` and RGB factors are finite [0,1]; shared thin-leaf
back lighting contributes linear radiance with shadow visibility, without making geometry blended.
Lambert submissions reject these PBR-only material effects. Defaults preserve existing clients.

The private PBR packet is 368 bytes / twenty-three float4s. Vulkan exposes its UBO to vertex/fragment
stages and binds the PBR layout during shadows; DX12 uses matching CBVs/root signatures, and Metal
copies the packet to both stage bindings. The protecting frame owns copies and sampled texture
generations. No production readback or native handles escape. Public C++ clients rebuild; stable
C/Zig/NXAB formats remain unchanged. Native fixtures distinguish alpha-zero opaque/cutout behavior,
shadow agreement, two wind times, exact GPU replay and green back-light transmission.

## Emission-only materials and shadow work

PBR `SceneMaterial::unlit` samples emission and alpha cutout, then uses the same linear HDR or
tone/transfer output as lit PBR. It bypasses normal/ORM/BRDF/IBL/shadow sampling. Lambert rejects
unlit. `castsShadow` defaults true; false excludes a batch from the current frame shadow draw
while leaving depth-map clearing and all main-pass rendering intact. `sceneShadowInstances`
counts instances actually submitted per shadow batch, including repeated geometry batches.
The private packet is 368 bytes; float 59 carries unlit before the appended mirror fields. Public C++
consumers rebuild; stable C/Zig and NXAB contracts remain unchanged. Native GPU fixtures check an
emissive non-caster remains visible while the receiver becomes lit.

## Depth-aware HDR focus

Optional `SceneDepthOfField` requires offscreen HDR PBR. Focus distance is finite (0,10000]
world units measured from `cameraPosition`; strength is [0,4] and radius [1,32] physical pixels.
Absence or zero strength preserves sharp composition. The existing RGBA16F scene target stores
linear radiance in RGB and bounded camera distance in alpha; untouched pixels use 65504 as a
far-distance sentinel. Alpha is internal distance data, not blended transparency. Non-HDR scene
output and the final composite still have alpha 1. Cutout discard remains before depth/color writes.

The private tone packet is now five float4s / 80 bytes, copied into the protecting frame by
DX12, Vulkan and Metal. A bounded twelve-tap depth-aware neighborhood filter rejects samples
from different depth layers and filters linear radiance before bloom/exposure/ACES. This is an
approximate spatial focus filter, with no temporal history, additional target, depth descriptor or
production readback. UI is drawn after composition and remains sharp. Clients of the public C++
header rebuild; stable C/Zig and persistent asset schemas remain unchanged. Native fixtures verify
an out-of-focus emissive edge changes pixels while UI stays unchanged; input acceptance requires
exact focus off/on restoration. The depth-aware filter also keeps camera-centred skybox radiance
in the same HDR composition as foreground objects.


## Bounded horizontal planar mirrors

Optional `ScenePlanarReflection` requires offscreen HDR PBR and a camera above its horizontal
plane. The finite plane height is bounded to ±10000 world units; Fresnel reflectance is [0,1].
One or two elliptical XZ regions have finite positive radii and bounded centers/radii. Materials
opt into `Receiver` or `ReflectedGeometry`; reflected materials cannot cast directional shadows.
The caller supplies a mirrored affine instance for each reflected batch: Y scale -1 and Y
translation twice the plane height. Existing clients default to no reflection.

The shared Slang shader evaluates vegetation wind in original world space, mirrors the deformed
position, and clips reflected fragments to the camera-ray/plane intersection inside either
region. Reflected opaque and transparent batches first render into a separate frame-owned
RGBA16F color target. They retain original source positions, normals and shadow visibility with
the mirrored eye. Refractive mirror batches sample a copy of their own opaque pass.

The main pass clears and reuses scene depth after the mirror completes. Receiver geometry
remains intact: its existing HDR radiance mixes with the reflection through Schlick Fresnel,
while its real camera distance remains the HDR alpha used by focus filtering. Empty reflection
pixels preserve the receiver. Foreground geometry uses ordinary depth testing to occlude the
water. Main translucent batches sample a fresh copy of main opaque color. Vulkan explicitly
synchronizes both copies and the shared depth; Metal and DX12 use the same pass order.

The private material packet remains 400 bytes (25 float4s). Receivers reuse the existing opaque
background sampler binding for reflection color; refractive materials use the opaque snapshot.
DX12 reserves one additional fence-owned SRV/RTV slot per frame. Mirror instances reuse original
geometry and uploads; the extra color target has no temporal history or production readback.
Stable C/Zig/NXAB contracts and the public reflection API stay unchanged. Six native fixtures
verify retained solid floor color, visible reflection, source-driven movement, foreground
occlusion and exact restoration. Showcase V comparison and quality controls exercise native
pixels with paused animation. This remains a bounded non-recursive horizontal water
approximation, without rough reflection filtering or arbitrary planes.


## Tinted linear HDR transparency

`SceneMaterial::opacity` defaults to 1; finite values in [0,1) require offscreen HDR PBR and
`castsShadow=false`. `transparencyTint` is finite linear RGB attenuation in [0,1], default white.
Opaque batches draw first. Transparent batches follow in caller-supplied back-to-front order;
this is ordered surface blending, not automatic triangle sorting or volumetric refraction.
Zero-coverage batches are skipped entirely. Alpha cutout remains an independent texture mask.

Shared Slang premultiplies linear fragment radiance by coverage. Each native adapter uses
RGB source One and destination ConstantColor, with constant `(1-opacity)*transparencyTint`.
Blending precedes focus/bloom/exposure/ACES. Transparent pipelines depth-test against opaque
geometry without writing visibility depth. HDR alpha uses Min to retain the nearest nonzero
transparent/opaque camera distance for focus; it never blends distance using color coverage.
UI composition is unchanged. Vulkan rejects requested blending when RGBA16F attachment blending
is unsupported while retaining the old opaque HDR path.

The PBR packet appends one float4 (coverage/tint) to its existing prefix; world mapping and atmosphere extend it to twenty-three float4s,
368 bytes, still within DX12's aligned 768-byte scene/material pair. Pipeline variants and
read-only depth states are adapter-owned and released during teardown. No target, texture,
descriptor, history or native handle escapes; C/Zig and persistent asset contracts stay unchanged.
Six native fixtures check opaque/half/zero coverage, exact restoration, focus distance and
colored transmission against linear-radiance expectations. Showcase U compares crystal
transparency with paused pixel changes and exact restoration. Bounded opaque-background screen-space refraction is described below; volumetric ray tracing,
absorption by travel distance and order-independent transparency remain deferred.


## World-projected surface maps and bounded shorelines

`SceneMaterial::worldTextureScale` defaults to zero (mesh UVs). Finite positive values up to
16 require PBR and project base-color RGBA, normal slopes and ORM from source-world XY/XZ/ZY planes with
absolute geometric-normal weights. Reflections use original source coordinates. The same
base sampling helper drives visible and shadow alpha cutout; emission maps retain mesh
UVs. Callers using world-projected stone can disable the UV normal map with `normalScale=0`.
The private packet is 368 bytes (23 float4s); offsets 76/77 store scale/shoreline variation and
78/79 remain reserved. Existing native frame ownership and C/Zig contracts are unchanged.

`ScenePlanarReflection::shorelineVariation` defaults to zero (exact ellipse). Finite values
in [0,0.2] vary the radial boundary with bounded harmonics, always inside each supplied ellipse.
Receiver mixing and reflected geometry use the same contour. Four native world-map fixtures
verify mesh UV preservation, world-position movement and exact restoration (59 PBR frames).
This provides surface mapping and water contours, not geometric erosion or refraction.


## Linear HDR distance atmosphere

Optional `SceneAtmosphere` requires offscreen HDR PBR. Linear RGB radiance is finite in [0,32],
strength in [0,1], and finite distances satisfy 0 <= start < end <= 10000. Defaults preserve
existing scenes because the option is absent. Shared Slang smoothsteps camera distance and
mixes scene radiance with atmosphere before coverage blending, focus, bloom and ACES. Unlit
sky, solar discs and emissive sprites retain their authored radiance. Reflections use virtual
rendered distance, keeping the bounded mirror path coherent. No additional pass or texture is
allocated. The private packet is 368 bytes (23 float4s); offsets 80–85 hold color/strength and
start/end, with 86/87 reserved. DX12's 768-byte aligned pair remains sufficient; native UBO
sizes follow the common type. Stable C/Zig/NXAB and frame ownership are unchanged.

Six native cases verify disabled/half/full haze, exact restoration, unlit exclusion and clear
near-field range against linear HDR radiance (65 total PBR frames). Showcase F7 compares haze;
Basic omits it. This is distance haze, not volumetric scattering or height-dependent fog.


World normal projection samples the existing normal map on each source-world plane. Decoded
XY slopes use a bounded Z denominator and clamp to ±8; their weighted gradient is projected
onto the geometric tangent plane before applying `normalScale` and safe normalization. Zero
strength retains geometry normals. Default `worldTextureScale=0` preserves legacy mesh-UV
normal mapping. Reflection shading uses original positions/normals and the same projection.
Four additional native cases verify flat/projected normals, zero-strength geometry restoration
and exact projected-normal replay (69 PBR frames). No packet, resource, pass or ABI expansion
is needed. This supplies bounded surface detail without geometric displacement.


## Bounded opaque-HDR screen-space refraction

`SceneMaterial::refractionIndex` defaults to 1, with finite range [1,2.5];
`refractionThickness` defaults to zero, with finite world-unit range [0,1]. Non-default values
require translucent, non-casting, lit HDR PBR. A scene containing visible glass with index > 1
and positive thickness requests one private RGBA16F opaque-background snapshot per protecting
frame. Defaults require no snapshot/copy. No native texture/descriptor handle escapes.

Each adapter renders opaque batches first, copies their linear RGB/camera-distance result,
then renders caller-ordered transparent batches against preserved opaque depth. Vulkan resumes
a compatible load render pass after explicit color/copy/sample and depth dependencies; DX12
uses fence-owned copy transitions/reserved SRVs; Metal ends the encoder, blits and resumes color
and depth loads. Resize/destruction and the frame fence own snapshot lifetime. There is no
same-image sampling feedback or host readback in production. Swapchain acquisition and HDR
copy-to-color transitions permit attachment-load reads. HDR clear/load passes use identical
color/depth read dependencies to preserve framebuffer/pipeline compatibility; Khronos core and
synchronization validation verify the native refraction cases.

Shared Slang refracts a camera ray through an authored slab, projects bent/straight endpoints,
and bounds the sample displacement to 24 pixels per axis and the viewport. A sample in front
of the glass falls back to the original pixel. The premultiplied lit surface plus tinted
refracted opaque radiance replaces ordinary destination transmission; alpha retains nearest
visible distance for focus. HDR focus/bloom/ACES and post-composite UI run afterward. Mirrored
glass uses virtual camera directions and rendered projection positions. The private material
packet is now 400 bytes / 25 float4s including the optional point source below; offsets
88–91 carry index/thickness/inverse dimensions. DX12's
768-byte aligned pair and stable C/Zig ABI remain unchanged.

`refractionFrontSurfaceOnly` defaults to false. Closed glass may opt in when index > 1 and
positive thickness are active. Shared Slang discards rear geometric normals relative to the
real/virtual camera before lighting, retaining the front slab result without changing general
two-sided panes. Reserved packet offset 78 carries the flag; packet size is unchanged.

Six native cases verify neutral/positive/reversed bending, exact replay, zero thickness and
foreground rejection against linear-radiance expectations. Two more cases compare front-only
rear rejection and unchanged two-sided refraction (79 PBR frames including mip filtering). This bounded
screen-space slab model excludes offscreen/multiple transparent layers, full-volume tracing,
dispersion and travel-distance absorption.


## Scene RGBA8 mip generation

New lit scene texture generations receive one bounded CPU mip chain before native upload when
their material usage selects an unambiguous semantic. Base/emission colors average in linear
light before sRGB encoding; ORM data averages linearly; decoded normal vectors average and
renormalize. Odd dimensions retain every source texel. Mixed color/data roles, unsupported cutout thresholds,
unlit atlases, unreferenced uploads and Lambert/UI paths retain their original single level.
The original upload bytes/IDs and public texture descriptors remain unchanged.

Vulkan/DX12 upload every level into the existing private image/staging path; Metal replaces
all mip regions before creating its sRGB view. Scene samplers select filtered levels while UI
atlases remain single-level. The first immutable generation determines its mip policy; later
views reuse that published generation. CPU chain storage ends after the native staging copy,
and existing backend cache/frame-fence/resize ownership protects GPU resources. There is no
new pass, public resource handle, constant packet or C/Zig ABI field.

CPU checks distinguish linear color (sRGB midpoint 188) from data midpoint 128, verify normal
renormalization and preserve unlit/ambiguous roles. Two native minification cases compare a
high-frequency 64² checker with its linear-light gray reference (77 PBR frames).

## Bounded HDR point source

`SceneDrawData::pointLight` owns an optional copied `ScenePointLight`. It requires HDR PBR,
finite world position bounded to ±10,000, radiance RGB in [0,32] and radius in [0.1,64]. Absence
packs zeros and preserves existing directional/IBL lighting. Native Vulkan/DX12/Metal share
Slang BRDF evaluation with attenuation `saturate(1-distanceSquared/radiusSquared)^2 /
max(0.25,distanceSquared)`. The source has no point-shadow map; it adds independently of the
existing directional shadow/stylized response. Lit opaque/translucent surfaces and virtual-camera
planar reflections receive the same source-world light; unlit sky/emission paths bypass it.
Linear illumination precedes atmosphere, focus, bloom, ACES and sharp UI composition.

Offsets 92–95 carry position/radius and 96–99 carry radiance/reserved zero. The 400-byte private
packet fits the existing aligned 512-byte DX12 material region (768-byte scene/material pair),
with no new native descriptors, texture allocations or stable C/Zig ABI fields. Six native
cases verify colored distance response, source movement, exact replay, disable and unlit
exclusion; CPU checks cover bounds and default-zero packing (85 PBR frames). The Showcase F9
comparison requires paused pixel changes and exact restoration on the active crystal.


Optional `SceneMaterial::twoSidedLighting` makes lit PBR sheets face the viewer before tangent
normal mapping and BRDF/IBL evaluation. Leaves and pennants opt in; defaults preserve existing
surface lighting. Source-world shadow masks and mirrored virtual cameras remain coherent,
while closed-crystal front-facet filtering still precedes the flip. Unlit and Lambert use
reject this flag. Private material float 79 uses the reserved slot; the 400-byte packet,
backend bindings and stable C/Zig ABI are unchanged. Back faces no longer lose diffuse IBL
through a negative view cosine. This is sheet lighting, not a thick-material volume model.

✅ Linux Development configure/build and all 97 tests pass (106.20 seconds), including 89 native PBR frames with Khronos core/synchronization validation. Four sheet fixtures retain default rear-face behavior and reproduce the front-facing colors exactly when enabled; CPU rejects unlit/Lambert use and verifies slot 79. All native geometry budgets and wind/pause/replay interactions pass. Shipping/Full isolated native acceptance and an actual 100.33-second movie (100.79-second wall time) pass; final reference/target acceptance remains open.

Evidence: [VIS-Two-Sided-Linux-2026-10-05](../../Apps/Showcase/evidence/VIS-Two-Sided-Linux-2026-10-05). Production freeze `248791c4b51a`; exact source and package hashes are retained.


Lit RGBA8 masks whose every color/emission reference uses alpha cutoff 0.5 now receive
alpha-weighted linear-color mips. Each derived level scales alpha to the closest available
coverage at that cutoff, measured against the authored level. Transparent RGB does not bias
averaged visible leaf colors. Discrete tiny levels may have unavoidable coverage error. Other
cutoffs, unlit atlases and mixed opaque/cutout or color/data uses keep one level. This private
upload policy changes neither public material fields nor native bindings. Visible and shadow
passes consume the same immutable mip chain; existing IDs retain their first upload policy.

## Optional spatial HDR anti-aliasing

`SceneDrawData::postProcessAntiAliasing` defaults to false and requires offscreen HDR PBR.
Adapters copy the flag into the protecting frame; invalid direct, Lambert or non-HDR requests
report InvalidDescriptor. The shared tone shader estimates edge contrast using exposed ACES
luminance, then filters linear HDR radiance with four diagonal and up to four directional taps.
The furthest tap is bounded to four physical pixels. Flat regions bypass the filter. Camera
distance remains the original center alpha for subsequent focus filtering; bloom, exposure,
ACES, color grade and display transfer follow. UI is rendered after composition and stays sharp.

This spatial filter adds no target, descriptor, history or production readback. It cannot recover
subpixel geometry or remove temporal shimmer as temporal accumulation would. The private tone
packet is 64 bytes; the fullscreen triangle stays 48 bytes and PBR material packet stays 400 bytes.
Public C++ clients rebuild for the new boolean; stable C/Zig ABI and persistent asset schemas are
unchanged. Native fixtures check a diagonal emissive edge, unchanged constant interiors and
exact restoration after disabling; packet and invalid-mode checks run on the CPU.

## Thin dielectric refraction

`SceneMaterial::dielectricRefraction` defaults false and requires non-casting translucent
lit HDR PBR, index above 1, positive refraction thickness, and zero metallic factor. It
uses the existing bounded opaque-HDR snapshot and foreground rejection; no extra target,
texture binding or ownership changes are introduced. The copied boolean uses previously
reserved material scalar 99 (point-radiance w); the private material packet stays 400 bytes.
Public C++ clients rebuild; stable C/Zig ABI and persistent asset schemas are unchanged.

The opt-in layer suppresses diffuse surface albedo and thin-leaf transmission, retaining
PBR specular/emission. Covered transmitted radiance is multiplied by one minus the
IOR-based Schlick Fresnel term; uncovered pixels retain the unshifted, untinted background.
Opacity denotes interface coverage in this mode. Reflection retains the shared approximate
dielectric BRDF (normal-incidence F0=0.04); this is a bounded single-interface approximation,
without volume transport, absorption distance, internal reflections or recursive tracing.
Default legacy tint/coverage composition is unchanged. Native cases compare normal and
grazing transmission against a constant HDR background and restore the default pixels exactly.

## Screen-space contact occlusion

Optional `SceneScreenSpaceOcclusion` requires an offscreen HDR PBR perspective draw. Its copied
scalars are finite: strength [0,1], radius [0.01,2] world units, bias [0,radius] and vertical field
of view [0.1,3] radians. The FOV must match the draw projection. Absence or zero strength bypasses
sampling and preserves the existing composite. Orthographic projections are outside this contract.

The shared Slang tone pass reconstructs view positions from the existing radial camera-distance
channel. Four adjacent samples reconstruct a normal using the smaller depth discontinuity on each
axis; twelve bounded taps estimate nearby occlusion with world-distance rejection and bias.
The footprint is capped at 32 physical pixels per axis. Occlusion fades between 32 and 64 world
units, preserving distant sky and avoiding false contacts from RGBA16F distance quantization. Out-of-bounds, empty and degenerate samples
are rejected. No extra texture, descriptor, pass, temporal history or production readback is added.
The fifth float4 extends the private tone packet to 80 bytes on Vulkan, DX12 and Metal; protecting
frame ownership, resize and teardown remain unchanged. Public C++ clients rebuild; stable C/Zig and
persistent asset schemas remain unchanged.

Contact shading modulates composed linear color before thresholded bloom, exposure, ACES and output
transfer. Radiance above 1 progressively bypasses the modulation and radiance at or above 2 is
preserved; bloom samples the original HDR target. This is a composition approximation, rather than
per-material ambient-only occlusion or ray tracing. Hidden/offscreen geometry cannot contribute.
Transparent surfaces retain the existing nearest-geometry distance approximation. UI follows the
composite. Shared native fixtures verify contact darkening, planar stability, preserved HDR pixels,
and exact absent/zero-strength restoration; descriptor tests reject invalid scalar combinations.

## PBR validation cost

The shared PBR validator classifies vertex components by their binary32 exponent bits. This
retains finite signed zero/subnormal values and rejects every infinity and NaN payload without
performing arithmetic on those values. Geometry bounds, tangent handedness/orthogonality and
material/range checks are retained. DX12 and Vulkan use that complete scan for PBR submissions;
their Lambert paths retain the existing independent finite checks. This removes duplicate vertex
scans while keeping descriptor rejection before native recording. No caller may bypass validation
or declare unverified geometry resident merely to improve a benchmark.

PBR 頂點以 binary32 exponent 位元分類有限值，保留正負零與 subnormal，拒絕所有 Infinity／
NaN payload；不以浮點運算改變待驗值。幾何界限、切線方向／正交性及材質／範圍驗證皆保留。
DX12／Vulkan 的 PBR 提交共用完整掃描，Lambert 維持原有獨立檢查；消除重複掃描後仍在原生
命令錄製前拒絕無效描述資料。驗證成本改善不代表最終目標主機效能已驗收。

## Optional completed GPU timing

With GPU timing enabled, optional pipeline queries report raw vertex and
fragment invocations for the newest completed frame. D3D12 and Vulkan
include inline compute and add independent dispatches after the graphics
fence signals. A missing secondary result suppresses the compute count.
Vulkan requires the pipeline statistics feature for invocation counts.
Graphics queries also report primitives entering and leaving clipping.
Vulkan resolves vertex, clip input, clip output, fragment and optional
compute counts in ascending flag order. The separate compute query still
returns one count. Metal samples clipping across the vertex stage and
fragments passing tests across the fragment stage of one render pass.
A failed or decreasing Metal counter leaves its individual delta absent.
Independently, when GPU timing is enabled, the Vulkan surface probes
`VK_KHR_performance_query` and `VK_EXT_host_query_reset`. It accepts
recognized occupancy percentages and DRAM byte rates on the graphics
family, keeping only counters that fit one pass. Occupancy takes priority
if both counters together would require replay. The device requests a
profiling lock with zero timeout and releases it after command pool
destruction. A busy lock, unsupported units or failed optional setup
leave those readings absent. Each frame slot resets its pool after fence
completion and reads the result without an extra wait.
On Windows x64, enable `NEXORA_ENABLE_AMD_GPA` and point
`NEXORA_GPA_INCLUDE_DIR` at the AMD GPUPerfAPI SDK include directory
with the function table and `GpaAbortSession`. Deploy a compatible
`GPUPerfAPIDX12-x64.dll` beside the executable. The optional adapter
uses the application and system directories only and requests no clock
change. No SDK or runtime is bundled. One timed AMD surface owns GPA
at a time. Each frame slot has a discrete session covering the main
graphics list. Sampling ends before query resolution. The surface reads
results after the graphics fence, without waiting for another pass.
Missing libraries, busy sessions and unsupported devices leave the
ordinary timestamp and pipeline queries independent.

Only single-pass Float64 counters with matching units are accepted,
preferring `WaveOccupancyPct` over `LocalVidMemBytes` when they conflict.
The latter can include Infinity Cache accesses. Only the exact SDK
description for local video memory alone enables conversion to decimal
GB/s using the same submission's positive graphics GPU duration. This
is average local memory traffic over that interval. It excludes separate
compute and copy lists. No estimate of peak bandwidth is made.

On Windows x64, `NEXORA_ENABLE_NVPERF` enables NVIDIA Nsight Perf SDK
queue ranges. The default is off. Set `NEXORA_NVPERF_REDIST` to the
SDK `redist` directory containing `NvPerfUtility/include` and the
Windows x64 loader under `include/windows-desktop-x64`. Supply the
matching `nvperf_grfx_host.dll` beside the executable under the SDK
license. This repository does not bundle the SDK. The driver must
allow performance counter access.

One timed surface owns the range profiler. The SDK service thread
runs until surface teardown. A named queue range brackets the main
graphics `ExecuteCommandLists` call only. The configuration requests
`sm__warps_active.avg.pct_of_peak_sustained_active` and
`dram__bytes.sum.per_second` in one pass. If that fails it tries
occupancy alone, then bandwidth alone. The surface never replays a
draw to obtain the second metric. While one result is pending, later
submissions proceed without new ranges. After fence completion the
surface polls for a single decoded range and checks its name against
the submission ID. A delayed result retains its ID and may be absent
in a short capture. Only a matching result populates the current
submission's metrics. Independent queues have no range markers.
Other overlapping activity may affect physical memory traffic.

If a range session cannot start and NVML GPM support is compiled in,
the surface tries adapter-wide sampling instead. It never substitutes
a device percentage for a range byte rate.

Two optional x64 D3D12 integrations expose adapter-wide samples in
`SurfaceGpuTiming::deviceCounters`. Both options default to off. Use a
compatible driver and the SDK headers below. The timed surface loads
only the matching vendor library from the Windows system directory.
It starts a baseline during timing setup, checks for a new interval at
graphics completion and releases vendor handles on teardown. Sampling
adds synchronous driver calls without waiting for another frame.
Other queues, surfaces and processes can contribute to these readings.

- `NEXORA_ENABLE_INTEL_IGCL` uses `NEXORA_IGCL_INCLUDE_DIR` with
  `igcl_api.h` and the driver’s `ControlLib.dll`. It matches the DXGI
  adapter LUID and requires one local memory module with v1 read and
  write counters. Polls are at least 10 ms apart. Each rate divides
  the byte delta by the IGCL microsecond delta and 1,000. Regressing
  counters reset the baseline. System memory and multiple independent
  module clocks are excluded.
- `NEXORA_ENABLE_NVIDIA_GPM` uses `NEXORA_NVML_INCLUDE_DIR` with a
  GPM-capable `nvml.h` and the driver’s `nvml.dll`. DXGI and NVML must
  each have a unique matching PCI vendor and device ID. The device must
  advertise GPM support. Two reusable samples track SM occupancy and
  DRAM utilization with more than 100 ms between host observations.
  No streaming settings or clocks are changed.

Missing or ambiguous devices and short captures can leave the sample
absent. Supported driver and device combinations need native verification.

With the PIX GPU capturer loaded, timed D3D12 surfaces use `NX-P-`
markers on all vendors and skip optional vendor profiling sessions.
Ordinary D3D12 timestamps and pipeline statistics remain available.
The [PIX launcher](../../Tools/CLI/README.md#capture-a-d3d12-frame-in-pix)
loads the capturer before device creation. On Windows, verify that PIX
can open the document and that the last graphics marker matches the
reported submission. Validate native replay and counter availability
separately from file creation.

When GPU timing is enabled, Intel D3D12 records an ANSI event around
the main graphics list workload and Metal labels the graphics command
buffer. The labels encode the backend, surface instance and submission.
Completion publishes the same label in `SurfaceGpuTiming::captureLabel`.
The surface identifier changes on device recreation and survives resize.
It is a correlation key, with no authenticity guarantee. Independent
compute and copy commands are outside this scope. Outside PIX, other adapters leave
the field empty. External counters remain separate from native samples.
Native acceptance must check marker visibility in the selected capture
tool, an out-of-order completion and recreation with a restarted sequence.
Intel IGCL and Metal common counters do not supply both metrics per
submission. The marker path requires external measurements.

**Optional submission counter provider**

The repository supplies the submission lifecycle and raw counter validation.
It does not ship a hardware reader for Intel D3D12 or Metal. Without a
vendor adapter these paths produce no occupancy or DRAM measurements.
Both readers are blocked on vendor SDK access. Resume each independently
when a documented query and result layout cover one graphics submission.

- **Intel D3D12** (`nexora-ali.1`). [Metrics Discovery](https://github.com/intel/metrics-discovery/blob/7bf50d499e465b568555e3518d915111eb916dec/inc/common/instrumentation/api/metrics_discovery_api.h#L314)
  identifies DX12, but the reviewed [D3D extensions](https://github.com/GameTechDev/d3dext-sdk/blob/b63d3fcb8c98f77ad4d32d243da50b2132aca44c/sdk/include/igdext.h)
  lack a command-list query for these metrics. IGCL snapshots include
  unrelated work.
- **Metal** (`nexora-ali.2`). The [common counter sets](https://github.com/apple/metal-cpp/blob/8cdde68ae36a636c84cbb48ebcbc8f3b60251ea0/Metal/MTLCounters.hpp#L62-L90)
  omit resident slot cycles and physical DRAM traffic. The reviewed
  [Metal 4 counter heap](https://github.com/apple/metal-cpp/blob/8cdde68ae36a636c84cbb48ebcbc8f3b60251ea0/Metal/MTL4Counters.hpp#L34-L37)
  supports timestamps only.

`NEXORA_SUBMISSION_COUNTER_PROVIDER` is an optional build-time source path
on Windows and macOS. A trusted adapter includes `NativeSubmissionCounters.h`
and implements `OpenSubmissionCounterProvider` in the presentation detail
namespace. Return an empty pointer if the device or counter scope is
unsupported. The caller lends an `ID3D12Device`, `ID3D12CommandQueue` and
`ID3D12GraphicsCommandList` on Windows or bridged Metal device, queue and
command buffer pointers on macOS. No provider path is accepted from MCP.

- The render thread calls `Begin` and `End` on the same graphics recording.
  Encode a single range without submitting, replaying or blocking. A failed
  begin must leave no resources outstanding. Keep each slot independent.
  PIX sessions skip provider initialization. Player Metal trace frames skip
  range recording.
- `Read` consumes the slot after fence or command buffer completion. Return
  the original submission ID and optional integrated resident and available
  slot cycles, physical DRAM reads and writes in bytes and their measured
  range duration in ns. Reject wraps and error sentinels in the adapter.
  Unavailable data stays absent. Device intervals and cache traffic are
  ineligible. Independent compute and copy queues are outside the range.
- `Discard` releases an abandoned slot without relying on a live command
  buffer. Surface teardown releases remaining slots before the device.
  The latest timing still follows monotonically increasing completion IDs.

Native acceptance requires a real vendor reader, comparison against a
same-range vendor capture, overlapped frames, slot reuse, device recreation
and unsupported hardware. All remain pending.

On macOS 10.15 or later, `RenderSurface::StartMetalTrace` requests
a GPU trace document from `MTLCaptureManager` on the surface device.
Call it on the owner thread between timed frames with an absolute UTF-8
path ending in `.gputrace`. The destination must be absent. The surface
rejects concurrent capture and stops its own recording during drain,
including error cleanup. Other backends return `Unsupported`. Device
capture includes compute, copy and other work on the same device.
The [Player launcher](../../Tools/CLI/README.md#capture-a-metal-gpu-trace)
limits capture to the final frame attempt and verifies output after drain.
Native acceptance must open the document in Xcode, locate the reported
graphics label and verify an existing recording is left alone.

Metal on macOS 11 or later
can sample the common statistics set at stage boundaries for the first scene,
Sprite or UI render pass. It marks the narrower scope and omits compute.
The independent stage utilization counter set supplies vertex, fragment
and render target cycle deltas for that pass. Invalid or decreasing values
suppress the entire cycle sample. Missing queries leave the statistics absent. No additional CPU fence wait
is introduced. Native counter validation is pending.

`SurfaceDescriptor::enableGpuTiming` and the corresponding `RenderSurfaceDescriptor` option default
to false. Default surfaces allocate no timestamp query/readback resources and record no timing
commands or completion stream. The Editor opts in; native Showcase/player consumers retain their
existing defaults. `SurfaceDiagnostics::gpuTiming` copies a source enum, monotonically increasing
completed submission ID and optional milliseconds on the existing render thread. It owns no native
handle and remains readable after drain. Values measure native command-buffer intervals, not CPU
wall time, display latency, per-pass cost or GPU utilization. `softwareRasterizer` identifies a
software device. Software timestamps do not establish physical GPU performance.

With timing enabled, `SurfaceGpuTiming::completedFrames` counts reclaimed
graphics frames and frames that carried skin work, independent compute or
independent copy on this device. A frame can contribute to several counters.
Each lane counts the frame once, even with several Metal copy batches.
A timed frame has a valid duration for that lane, including a measured zero.
Collecting an older slot increments totals without replacing the latest sample.

On D3D12 and Metal, `RenderSurface::CompletedGpuSlots()` exposes the last
completed timing and counters for each frame slot, including after drain.
Read the borrowed span on the render thread before the next surface operation.
Entries follow slot order. Ignore zero submission IDs and deduplicate by
submission within the same surface generation. A new completion replaces
the previous entry for its slot. Other backends return an empty span.
Use `Diagnostics().gpuTiming` for the latest totals and rolling windows.
Rebuild C++ surface implementations and consumers together for this API.

A repeat collection of the same slot has no effect. Counters survive swapchain
resize and drain. A new device starts at zero. Rebuild C++ consumers for the
appended diagnostics. Native completion and clock validation remain pending.

Vulkan allocates an optional query pool with eight timestamps (twelve with independent compute) per fence-owned frame slot. It records TOP /
BOTTOM_OF_PIPE around the native buffer, checks the selected queue's valid counter bits and native
period, and reads value/availability pairs only after the existing fence or device drain completes.
No query WAIT flag or additional GPU wait is added. Counter-width masking permits a single wrap;
CPU completion elapsed time is only an upper-bound guard against ambiguous wrap windows or invalid
native intervals, never a substitute measurement. Failed pool allocation, unavailable/error query
results, invalid period/range or ambiguous reduced-width counters publish unavailable while rendering
continues. Reuse resets only a completed slot; resize/teardown collect before destroying pools.
Out-of-order drained slots cannot replace a newer result, and abandoned recordings create no completed
submission.

DX12 uses optional per-slot timestamp query pairs, a bounded shared readback buffer and the queue's
observed frequency. It reads only fence-completed slots, rejects the device-removed fence sentinel,
and collects before resize/drain releases resources. Every submitted command list is now fenced even
when DXGI reports occlusion/presentation failure, so its query/readback and existing upload resources
remain protected. Metal reads GPUStartTime / GPUEndTime only from completed command buffers during
existing slot waits/drain, guarded by runtime API availability. Zero/unavailable native origins,
errors and invalid intervals remain unavailable. Sampling uses the existing completion checks.

### Queue and compute intervals

The first mesh skin dispatch has its own timestamp pair on DX12 and Vulkan
and optional compute counters on Metal. Independent compute submissions also
have a whole-batch interval. An inline dispatch contributes to graphics only.
`computeOverlap` merges the last 32 comparable completed graphics and compute
intervals per surface, including slots completed out of order. Graphics coverage
starts no earlier than the end of its own skin dependency. D3D12 maps both
queue clocks to QPC. Vulkan uses the common valid counter bits with an enabled
KHR or EXT calibrated timestamps extension. Native ticks unwrap relative to
the last completion, including earlier results arriving late. A long pause
or uncertain wrap clears the overlap window. No CPU offset enters the result. Metal uses completed command-buffer GPU times
and excludes the dependent graphics interval if its wait cannot be separated.
The percentage is the intersection divided by compute coverage. Either missing
lane leaves the window unavailable. This measures queue intervals, which may
include other waits. Native overlap, fallback, resize and readback checks remain pending.

The separate `copyOverlap` window covers the latest 32 comparable completed
graphics and independent transfer intervals. Its percentage divides intersection
time by total transfer coverage. Both windows use a union per lane. Gaps
between command buffers stay empty. The windows can include earlier graphics
work during a later frame's upload or deformation.

Both windows report the span from the first measured start to the last
measured end in `windowMilliseconds`. `uncoveredMilliseconds` sums periods
outside both measured lanes. Per-lane coverage and `parallelPercent` divide
the corresponding union or intersection by the full span. The denominator
therefore includes gaps even across frames. Rebuild C++ consumers for these
additional fields.

Same-frame copy timing uses the copy queue frequency on supported DX12 devices. Vulkan uses the transfer
family timestamp width. Graphics resets alternating copy pairs for the next fenced
slot use, so its first use has no copy measurement. Both paths order graphics after
the copy fence or semaphore. Metal combines up to 64 completed copy command buffers
per frame and intersects their GPU intervals with the graphics buffer. Incomplete
sets and unavailable counters return null. Command-buffer overlap includes
possible GPU waits. In the rolling windows Metal keeps only the graphics suffix
after measured shared-event dependencies. For updates awaiting a prior sparse
reader it also trims the transfer to start after that buffer's GPU completion.
An unavailable dependency removes the dependent interval from comparison.
Vulkan tracks counter wrap separately for graphics/compute and graphics/copy.
With an independent transfer queue, copy profiling also works without GPU
skinning. Native counter accuracy and concurrency traces remain unverified.

These extend rebuild-required C++ descriptors/diagnostics; the stable C/Gameplay ABI and module
relationships are unchanged. Linux virtual-display/query failure/lifetime tests provide cloud evidence;
Windows/macOS hosted compilation and physical GPU timing calibration are separate gates.

## Adjacent native material bindings

DX12 and Vulkan retain the last emitted material slot only within one scene phase or shadow
pass. Adjacent batches with the same slot reuse pipeline, blend, constant and texture bindings;
every indexed draw remains in its original order with its original ranges. Each scene phase,
mirror pass, shadow pass and DrawScene call starts with an empty cache. The cache borrows no
caller storage and cannot survive a command list or descriptor generation. Validation and
native capability rejection still complete before recording. The shared native image fixture
splits a receiver into adjacent same-material draws followed by different materials while
retaining its existing pixel checks.

DX12／Vulkan 僅在單一場景 phase 或陰影 pass 記住上一筆已提交的材質槽，相鄰同材質 batch
共用 pipeline、blend、常數及貼圖綁定；每筆 indexed draw 的順序與範圍皆保留。每個 phase、
鏡像、陰影 pass 及 DrawScene 呼叫都清空快取；不保留呼叫者資料或跨 command list／貼圖世代
共用狀態。原有描述驗證與原生能力拒絕仍先於命令錄製。原生影像 fixture 將接收面拆成相鄰
同材質繪製後再切換材質，維持既有像素驗收。


## Completed-slot Vulkan offscreen target reuse

After the existing protecting frame-slot fence has completed, Vulkan can reuse that slot's complete
scene/depth/shadow/reflection/refraction images, views and scene framebuffers for an offscreen draw
with matching dimensions, HDR format, shadow resolution and reflection/refraction requirements.
A mismatch, direct draw, resize or teardown releases the targets through the existing completed-slot
or device-drain path. Storage remains bounded to the existing maximum three slots; no resource is
shared across in-flight slots and no extra wait is introduced. Reuse still discards and clears scene
contents, renders every requested pass/batch and copies fresh opaque color for refraction.

Material descriptors and tone-composite bindings remain transient. They are released after completion
and rebuilt from this submission's textures, material ranges, uniform buffer offsets and acquired
swapchain image. Upload resizing and all descriptor/geometry validation retain their existing rules.
The shared native PBR pixel fixture also runs on Windows Vulkan when that backend is enabled, covering
changing materials, offscreen/direct frames, HDR, shadow, refraction/reflection and resize/restoration.

既有 frame-slot fence 完成後，Vulkan 才能重用該槽完整的 offscreen 場景／深度／陰影／鏡面／
折射 image、view 與場景 framebuffer；尺寸、HDR 格式、陰影解析度及鏡面／折射需求必須相同。
需求改變、直接繪製、resize 或 teardown 仍沿用既有完成槽或 device drain 釋放路徑。最多維持
原有三個槽，不跨 in-flight 槽共用、不新增等待；每幀仍清除內容、提交所有 pass／batch 並複製
新鮮 opaque 色彩。材質 descriptor 與 tone 綁定每幀重建，維持目前 uniform offset、紋理與
acquired swapchain image 的對應。Windows 啟用 Vulkan 時也執行共用 PBR 原生像素測試。

Reused-image discard transitions still synchronize previous fragment sampling, transfer reads and
attachment writes before the next color write. Reused refraction snapshots retain shader-readable
layout until `CaptureRefraction` synchronizes the copy. The external scene/HDR/shadow render-pass
dependency includes both early and late depth attachment writes/reads before an implicit depth
layout transition or clear. Fence completion protects CPU resource lifetime; these device execution
and memory dependencies protect repeated image accesses even when contents are discarded.
[The Vulkan synchronization examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html)
describe this separate dependency for discarded depth attachments.

重用影像即使丟棄舊內容，也必須同步先前的 fragment 取樣、transfer 讀取與 attachment 寫入，
再開始新的色彩寫入。折射快照維持 shader-readable layout，到 `CaptureRefraction` 才同步複製。
場景／HDR／陰影的 external render-pass 相依性涵蓋 early 與 late 深度附件讀寫，保護隱式
layout transition 與 clear；fence 保護 CPU 資源生命週期，device 相依性保護重複影像存取。

## Completed-slot DX12 offscreen target reuse

After `Acquire` waits the existing swapchain-slot fence, a complete offscreen scene target set can
be reused only when dimensions, HDR format, shadow resolution and reflection/refraction requirements
match. The set includes scene/reflection/refraction colors and shadow color/depth; main depth and
upload capacity retain their existing storage. Private per-slot state records color COPY_SOURCE or
PIXEL_SHADER_RESOURCE after composite, and shadow/reflection shader-readable states after their
passes. Reuse records the required transitions back to RENDER_TARGET before clears. Refraction
remains shader-readable until the existing synchronized opaque-copy transitions.

RTV/DSV/SRV views and material bindings refresh from the current submission; no public handle or
borrowed descriptor lifetime changes. Invalid input retains validation behavior, partial recording
never publishes a reusable set, incompatible/direct draws reset the completed slot, and resize
resets all sets after the existing drain. Teardown also releases every set after its drain. Storage
remains bounded to the existing maximum three slots, with no extra wait and every draw/effect/clear
retained. Both unchanged native pixel fixtures pass full Windows 125/125 validation; exact-source `7c4534b8`
passes all 18 hosted CI jobs. GTX 960 unpaused Standard/UI reaches 133.43 FPS DX12 and 126.30 FPS
Vulkan; requested vsync on reaches approximately 60 FPS, with p99 18.04 / 18.24 ms retained. Overall
hardware-budget and final art acceptance remain open. Evidence: `Apps/Showcase/evidence/Windows-DX12-Target-Reuse-Local-2026-10-10/acceptance.md`.

既有 `Acquire` 等待 swapchain 槽 fence 完成後，才可重用完整且尺寸、HDR 格式、陰影解析度、
鏡面／折射需求一致的 offscreen 場景目標。每槽追蹤 composite 後的 COPY_SOURCE／
PIXEL_SHADER_RESOURCE，以及陰影／鏡面完成後的 shader-readable 狀態；再次 clear 前記錄
回到 RENDER_TARGET 的 transition，折射仍沿用既有 opaque copy 同步。view 與材質綁定
使用本次提交資料，部分失敗不發布可重用集合；需求改變／直接繪製釋放完成槽，resize／
teardown 在既有 drain 後釋放。最多三槽、不新增等待、保留所有繪製與效果。Windows
完整 125/125 與同來源 `7c4534b8` hosted CI 全部 18 項通過；GTX 960 未暫停 Standard／UI
為 DX12 133.43 FPS、Vulkan 126.30 FPS，requested vsync on 均約 60 FPS，保留 p99
18.04／18.24 ms。整體硬體預算與最終美術仍未完成；證據見上述路徑。

The pure counter-width/period/completion-bound normalization now lives in
`Nexora/RHI/GpuTiming.h` and the private Presentation helper imports it. Presentation retains its
existing surface timing records, publication order, default/Editor opt-ins and fence-owned slots;
RHI independently observes completed user command lists for recording benchmarks. Existing
Presentation timing tests exercise the shared conversion. The two tests that directly compile
native surface implementations now declare the existing RHI header dependency. No new module or
external package is introduced.

## Gameplay display integration

RenderSurface exposes window configuration and initialized real framebuffer/DPI observations on supported Window hosts. Its published frame remains stable through rendering; subsequent BeginFrame consumes native changes. The Sprite compositor accepts an optional background color without changing previous callers, allowing black safe-frame bars. The Player performs world viewport offsets and converts owning UI geometry/clips from logical coordinates once before native submission. See [GameplayDisplay](../TwoD/GameplayDisplay.md) for lifetime, errors and platform limits.

## Explicit sRGB UI/Sprite output

`SurfaceDescriptor::srgbUiOutput` and `RenderSurfaceDescriptor::srgbUiOutput` default false,
preserving existing mixed scene consumers. The native 2D Player opts in: linear UI/Sprite RGB
and straight alpha blend in an sRGB attachment, with one hardware output encode. DX12 uses
an sRGB RTV/PSO over the UNORM swapchain resource; Metal uses an sRGB drawable/UI pipeline;
Vulkan selects an sRGB format with SRGB_NONLINEAR color space and fails creation if unavailable.
The requested mode survives resize/recreation. It requires `ColorSpace::Srgb`. No silent UNORM
fallback, software gamma in the blend shader or double decode is introduced.

This mode admits only UI/Sprites: `DrawScene` returns `Unsupported`, and scene geometry residency
and bounded scene-view queries return false. `CompositeRgba8` remains a byte copy of already
output-encoded input, not a linear draw. Render-thread, acquire/present, destruction, ownership
and borrowed span rules are unchanged. Native C++ consumers must rebuild for descriptor layout;
C/Zig gameplay services and Atlas schema remain unchanged. See the
[2D authoring contract](../TwoD/ColorAndFallback.md) for source conversion and precision limits.

`SurfaceDiagnostics::uiTargetEncodesSrgb` reports the actual RenderUi attachment transfer,
independently of requested presentation color space. DX12/Metal report their configured view;
Vulkan reports the selected format, refreshed on swapchain recreation. Read on the surface owner
thread after successful creation/BeginFrame. This adds an observation, not a rendering-mode
change: existing mixed Scene/UI draws, UI-only restrictions, shaders, asset colors and descriptors
are unchanged. C++ clients rebuild for the appended diagnostics field; C/Zig wires are unchanged.

## Optional linear 2D pipeline (HD2D-02)

`RenderSurface::DrawSpritesLinear` prepares the existing Sprite packet and submits
`TwoDLinearDrawData` through `ISurface::DrawTwoDLinear`. This explicit opt-in leaves
`DrawSprites`, `RenderUi`, the 44-byte Sprite instance layout and the stable Gameplay ABI
unchanged. It does not call `DrawScene` or register the Gameplay effects service yet.
`SupportsTwoDLinear` reports the native baseline capability; unsupported output/FP16 combinations
return `Unsupported`. A pipeline creation failure is also reported, never replaced with a
successful legacy draw. Call only on the surface owner thread after Acquire, before Present;
one linear world submission owns that frame, followed by its optional overlay.

World geometry renders in its original command order into two separate RGBA16F targets.
Both use straight-alpha coverage blending. The emission target currently receives zero RGB
with world coverage so ordinary foregrounds can occlude emission added by HD2D-05.
Scene radiance is clamped to finite half range and mapped by the shared fixed ACES approximation;
the sRGB backbuffer performs the single output encoding. The overlay uses the existing UI path
after composition and bypasses world tone mapping. Inputs retain the existing UI texture/tint
sampling contract; callers supply linear color values. No light, shadow or bloom is advertised
by this foundation alone.

An all-zero viewport uses the complete framebuffer. Otherwise the rectangle must fit inside it;
world and composition scissors share that rectangle, outside pixels clear black, and overlay
scissors remain independent. Invalid geometry, indices, clips, conflicting uploads or missing
texture IDs reject before rendering. Borrowed geometry and texture spans need remain valid only
until the call returns; native uploads are copied into the current completion-protected slot.
Repeated immutable IDs retain their pixel-generation contract. World and overlay may share an
identical upload; conflicting bytes/metadata within the submitted packet reject.

Each backend owns scene/emission textures and world upload storage per in-flight slot. Existing
frame fences or command completion protect reuse; resize drains before releasing old targets.
Zero extent suspends Acquire. Final drain releases targets and resets accounted bytes.
Vulkan uses the explicit native `SV_VulkanVertexID` semantic for generated Quad corners
(all instance draws start at vertex zero), avoiding an unused BaseVertex/DrawParameters dependency;
it checks FP16 render/blend/filter support. DX12 checks the FP16 format support; Metal reports allocation
or pipeline failures explicitly. There are no new module dependencies or exposed native handles.

`twoDLinearFrames` counts successfully recorded world/composite/overlay submissions;
`twoDLinearTargetAllocations` counts target-pair allocations, and `twoDLinearTargetBytes` sums
current native allocation sizes. These are allocation diagnostics, not measured VRAM residency,
GPU duration or product performance. The engine native fixture compares 42 changing frames
against an independent CPU tone/alpha/sRGB oracle (maximum two 8-bit channel values error),
including instanced/indexed Sprite paths, HUD isolation, safe bars, five sizes, resize, zero
extent/restore, a world-only frame and final teardown. It is not the interactive Zig diagnostic
or physical product acceptance. See [HD2D plan](../../Roadmap/en/HD2D_Lighting_Plan.md).

HD2D-03 adds an optional copied `TwoDLighting` packet with one style per prepared world command
(including an unlit background). Its uniform uses only explicit 16-byte float4/uint4 blocks on all
three backends; point lights occupy 64 bytes and the 32-light frame 2,160 bytes (including shadow mappings and bloom). No native pointers
or 44-byte Sprite instance fields change. Vulkan owns an additional uniform descriptor per frame
slot and negotiates its separate push-constant/layout contract; DX12 owns separate linear/nearest
root signatures with a frame CBV; Metal binds the same constants separately for vertex/fragment
stages. Fence/completion protects copied uniforms exactly like geometry. Default null lighting
keeps HD2D-02 behavior. HUD remains in the original pipeline, outside all lighting and tone mapping.


### Planar angular shadows (HD2D-04)

`SupportsTwoDShadows` independently reports compute support. `TwoDLighting` appends borrowed
world-space edges, copied before return into the completion-protected frame upload. The uniform
maps at most eight shadow slots to visible light indices; each slot writes 1,024 centered angular
nearest-distance samples with one 64-thread compute kernel (16 groups per light). The graphics
pass reads this private 32 KiB buffer. Vulkan uses explicit compute-write/fragment-read barriers,
DX12 transitions UAV to pixel SRV, and Metal uses tracked resources in the same command buffer.
No CPU-generated shadow texture substitutes for native compute output.

Casters intersect the light group mask. A receiver's flag bypasses shadowing independently of
lighting. Bias is a finite world distance, used both to reject source-contact intersections and
offset receiver comparison. Angular wrapping, linear visibility interpolation and a nine-tap
tent (at most 18 buffer reads) provide bounded softness; this is planar filtered occlusion, not
physical area-light penumbra. Empty-edge submissions overwrite every active sample with radius,
so removing casters cannot leave old shadow data. Lights/contours are validated before culling.

`twoDShadowDispatches`, `twoDShadowSamples` and `twoDShadowBufferBytes` record submitted compute
work and native allocations, not GPU timing or resident VRAM. Resize/drain release frame-owned
buffers only after completion. The native fixture now covers 52 frames: 40 lit, 30 shadowed,
max 32 lights/eight shadow casters, moving contours, group rejection, soft edges, angle seams,
source contact, HDR values and explicit empty-edge removal. Its independent double-precision
CPU oracle retains the fixed two-channel-value SDR tolerance. Native Windows/Metal acceptance
is required separately; [stage evidence](../TwoD/evidence/HD2D-04-Linux-2026-10-31.md).


### Explicit emission masks and bloom (HD2D-05)

`TwoDLightingStyle` adds a native mask generation ID, linear RGB/intensity and UV scale/bias;
the 44-byte Sprite instance and public C/Zig wires stay unchanged. World commands bind a second
linear-data texture. The same ordered MRT draw writes lit scene plus explicit emission and the
independent emission target with actual coverage, preserving opaque/translucent foreground
occlusion. Masks use red with linear filtering; missing or nearest-mask dependencies reject.
No bright-pixel threshold or HUD emission is involved.

A separate fullscreen fragment pipeline filters ceil-half-resolution emission through at most
five down/four up levels, then samples scene and bloom for fixed SDR mapping. No 3D path or storage
image feature is required. Vulkan uses per-target barriers; DX12 uses RTV/SRV transitions; Metal
uses tracked textures in one command buffer. Every target/descriptor is frame-completion owned.
Unused targets retire on safe slot reuse; resize/drain release them. Allocation/pass/emission-draw
counters are separate from timing. The native test's independent double oracle covers selective
bloom, unchanged nonemitters/HUD, opaque/translucent edges, odd sizes and final zero ownership.
See [mask/lifetime contract](../TwoD/EmissionAssets.md) and [stage evidence](../TwoD/evidence/HD2D-05-Linux-2026-10-31.md).

Effects-off legacy rendering retires the completed slot owners without draining unrelated frames.
A per-acquisition recording flag protects both inline and subsequently appended HUD from retiring
the current linear targets. Three legacy acquisitions cover all supported slots; re-enable
recreates targets. This is tested separately from drawing an unlit opt-in linear frame.


### Completed-slot 2D timings and angular-map view (HD2D-06)

Optional native profiling records eight timestamps per slot for shadow/world/bloom/composite.
Collection follows the existing completion fence in Acquire; no extra GPU wait or CPU timer
substitution. Vulkan uses timestamp queries, DX12 a queue-frequency query heap/readback, Metal
native timestamp counters with supported encoder-stage or draw/dispatch boundaries. Unsupported
counters and allocation/read failures are explicit. Resource peaks describe observed engine
owners, not physical VRAM. [Public measurement contract](../TwoD/GameplayEffects.md).

The copied debug selector displays actual angular-map distances in the safe viewport, without
tone mapping; inactive slots are magenta. HUD remains separate. Native pixel fixtures compare
normal, selective-bloom and map views against independent CPU references with unchanged two-channel
8-bit tolerance, and persist `.bloom.ppm`, `.shadow.ppm` and completed-frame `.timings.csv` evidence.

## Explicit immutable Scene texture retirement

`ReleaseSceneTextures(ids)` runs on the render owner thread between acquired frames. Native
Vulkan/DX12/Metal validate the entire request before mutation: at most64 nonzero application IDs,
excluding the two reserved default IDs. Unknown/duplicate IDs are idempotent. Wrong-thread,
acquired-frame and malformed calls reject; unsupported surfaces retain the default Unsupported.
The native surface drains submitted work before freeing matching RGBA and linear Scene textures,
both color-space views/descriptors and cache bindings. UI/Sprite textures, reserved defaults and
other Scene owners remain live. `RenderSurface` forwards the operation and reports SurfaceLost
after destruction. Callers keep IDs immutable and avoid recycling them within a surface; CPU
owners may be released after the synchronous call returns. No C/Gameplay wire or shader changes.
The native retirement fixture submits80 replacement generations/160frames, exceeding cache
capacity while preserving another Scene owner and an independent same-integer UI texture.

## Optional Runtime text packet producer

[RuntimeText](../RuntimeText/README.md) is an optional client producer of ordinary indexed UiDrawData
and immutable grayscale-coverage RGBA atlases. It adds no shader, native handle, pass, renderer
fallback or ownership change. Existing one-UI-pass admission, texture generations and between-frame
retirement remain authoritative. New CPU producer tests are authored but unexecuted; native text
submission/GPU/display acceptance is not claimed. RuntimeText depends on Runtime and Presentation,
with neither gaining a reverse dependency.

## Optional NVIDIA Nsight Perf SDK loader notice

Copyright 2014-2025 NVIDIA Corporation. All rights reserved.

NVIDIA MAKES NO REPRESENTATION ABOUT THE SUITABILITY OF THIS SOURCE
CODE FOR ANY PURPOSE.  IT IS PROVIDED "AS IS" WITHOUT EXPRESS OR
IMPLIED WARRANTY OF ANY KIND.  NVIDIA DISCLAIMS ALL WARRANTIES WITH
REGARD TO THIS SOURCE CODE, INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY, NONINFRINGEMENT, AND FITNESS FOR A PARTICULAR PURPOSE.
IN NO EVENT SHALL NVIDIA BE LIABLE FOR ANY SPECIAL, INDIRECT, INCIDENTAL,
OR CONSEQUENTIAL DAMAGES, OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
OF USE, DATA OR PROFITS,  WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE
OR OTHER TORTIOUS ACTION,  ARISING OUT OF OR IN CONNECTION WITH THE USE
OR PERFORMANCE OF THIS SOURCE CODE.

U.S. Government End Users.   This source code is a "commercial item" as
that term is defined at  48 C.F.R. 2.101 (OCT 1995), consisting  of
"commercial computer  software"  and "commercial computer software
documentation" as such terms are  used in 48 C.F.R. 12.212 (SEPT 1995)
and is provided to the U.S. Government only as a commercial end item.
Consistent with 48 C.F.R.12.212 and 48 C.F.R. 227.7202-1 through
227.7202-4 (JUNE 1995), all U.S. Government End Users acquire the
source code with only those rights set forth herein.

### MSVC shader embedding

The 2D shader generator emits adjacent UTF-8 raw literals of at most 12,000
bytes to avoid C2026. Static verification rejoined the HLSL and Metal chunks
byte-for-byte and checked long lines and multibyte input. Sparse atlas heat
updates convert Boolean flags to unsigned before bitwise OR to avoid C4805
under /WX. Native Windows SDK validation requires a manual Actions run.
