# Nexora Project Player

Startup and device replacement use [bounded GPU budget recovery](../../Engine/Presentation/README.md#surface-creation-under-pressure).
After a refusal, the host retries at the current size before requesting smaller
windowed client extents. Fixed and borderless windows keep their size.
The report includes `gpu_creation_retries` and
`gpu_creation_resizes`. Native acceptance remains pending.

`--verify-game-package PATH` verifies the separate bounded multi-scene scene-catalog format,
reporting the configured startup UUID, scene/asset counts and native_rendering=false /
gameplay_loaded=false. It needs no authored `.scene` or source tree. This is CPU data verification;
native execution is a separate mode below; built games use executable-relative Game.launch metadata.
See [the catalog contract](../../Engine/Runtime/GameProjectPackage.md).

## Controlled sessions

The [CLI/MCP launcher](../../Tools/CLI/README.md#build-and-control-a-player) uses
`--control` with either native package mode and redirected standard streams.
Do not combine it with frame limits or one-shot inspection switches. The private
transport accepts one request at a time. Reserve stdout for replies. Log to
stderr or the gameplay diagnostic service. The launcher directs native crash
and game logs to a session-owned directory and retains bounded tails after exit.

After the first successful packet the Player pauses at tick zero. The render
thread pumps window events between acquisitions. While running, each delivered
packet advances one 60 Hz step. A paused capture renders without consuming
queued input or advancing the tick. Controlled input replaces native gameplay
input. Closing a window and other window lifecycle events still come from the OS.
An interrupted draw or presentation ends the controlled run to avoid replaying
a gameplay tick. The launcher bounds each exchange to 60 seconds and normally
stops the child by closing its input. GPU observations retain up to 600 samples.

[Paused tools](../../Tools/CLI/README.md#paused-player-tools) operate on the same
owner thread between acquisitions. A single bounded header optionally precedes
a length-delimited hex payload. The launcher limits media to 8 MiB decoded,
the trusted font to 16 MiB and UTF-8 runs to 4 KiB. The Player consumes
a complete media frame before rejecting it during continuous playback. Invalid
framing closes the connection. Project paths and UUID lookup remain in the
authoring host. Session-owned mixer sources, clip states, box and sphere colliders, UI
widgets and render overrides are transient. With no gameplay module, controlled
ticks pump 800 audio frames at 48 kHz. Input hits, animation and collider sweeps
precede movement scripts and module callbacks. Avoid competing writers on a
transform. Missing entities release body bindings and invalidate affected
skeletons. The game scene session owns transition publication. Query request
status after stepping and use fresh instance and entity IDs.

The launcher can explicitly restore a [saved setup](../../Tools/CLI/README.md#saving-a-player-setup)
against the matching static project build before returning the tick-zero reply.
For a [simulation checkpoint](../../Tools/CLI/README.md#saving-simulation-progress),
the launcher also sends bounded numeric state to a fresh static Player without
a gameplay module. The Player restores the saved tick, scene poses, inputs,
UI counters, physics, animation and music/SFX voice cursors before returning control. Only the
host opens save files. A rejected restore discards the candidate process.

[Direct session restore](../../Tools/CLI/README.md#direct-session-restore)
uses a separate trusted launcher file. The owner thread stages World scenes,
stable IDs, entity mappings, the active primary and queued transition before
restoring controller state. A new World section includes `IN1` so cached input
tables and the legacy snapshot agree before module import. The Player then
checks the sequence and held controls against the simulation state. Previous
saves seed held controls after module import and clear transient edges.
The optional `CT1` block follows `IN1` inside the World limit. It snapshots
the active 3D controls after pruning unloaded entities, including shape and
surface properties, joint anchors, local axes, bone parents, clip tracks,
crossfade clocks, inverse binds and runs of normalized vertex weights.
Skin bindings resolve immutable package geometry by live entity mapping.
The block also holds the movement script generation, canvas, original UTF-8
labels, texture identifiers, scalar materials, shadow and HDR parameters.
The launcher supplies the matching font and script before preparation.
Only active WAVE sources and TGA slots may be rebound between preparation
and restore. An unexpected texture, missing pixels or mismatched source
revision aborts the import. A file without this block still uses setup replay.
The module work gate closes during state transfer.
A failed candidate exits. This path requires a V3 module that accepts loading
after startup when a module is present. A direct snapshot after a hot reload carries an `R2` marker for generation two or
`R3` and the generation number for later replacements and the exact pre-start migration
bytes. Controlled reload guards both capture calls, including cached service
writes. The launcher checks the replacement digest before and after activation.
Its private `--resume-replacement` flag requires both authorized module paths.
The Player opens only the replacement during session preparation. It passes
the original handoff to `load_state` before `on_start`, restores host bindings,
then imports and verifies the current module snapshot. No ticks run during
preparation. The two V3 payloads each have a 1 MiB limit and count against
the World section. Earlier `R1` snapshots still migrate at tick zero.
World and Sprite sections each have a 64 MiB limit. For native payloads over 8 MiB,
`session_save` announces `worldBytes` and streams a separate hex frame through
a fixed-size buffer. The launcher stores the binary payload with bounded
metadata as `NexoraSession3`. The [background save worker](../../Tools/CLI/README.md#incremental-and-background-saves) only receives captured bytes and copied metadata. The Player owns all simulation access. The launcher streams checksum and revision
verification of prior large saves during inspection and replacement. It
writes the new payload directly from the captured buffer to the staged file.
A restore sends the same bytes verified before launch. A truncated or invalid
import aborts the candidate.
[Session journals](../../Tools/CLI/README.md#session-journals) reconstruct deterministic
dynamic 2D sessions by repeating fixed-step commands. Direct game saves include
native GameWorld bindings and an optional SP2 block. The Player keeps compact
authored playback support and can restore dynamic Sprite and Physics2D state
in the paused replacement process. It keeps the bridge address stable for
modules holding API tables and verifies the extracted frame before resuming.
The NPS3 payload inside SP2 reuses the restored World. NPS2 remains readable.
Older SP1 blocks use the original geometry check. Full checkpoints stay on the
full save path even before the module obtains its first 2D API table on resume.
Both formats restore the saved Sprite pool capacity and free order. The
replacement can reclaim saved pool, body and joint owner IDs across startup
allocation orders. Another live holder of a requested ID blocks the import.
A rejected import discards the process, including all partially restored state.
At the paused boundary, `session_probe` checks generation and native binding counts
plus extracted Sprite vertex, index and batch data at 1280 by 720. For 2D it
also reports `spriteBindings`, the SP2 fingerprint including stable Atlas IDs,
sampling bounds, clipping, masks and lighting. The launcher
discards any divergent process. Repeated external side effects cannot be rolled back.

With an explicit [replay file](../../Tools/CLI/README.md#replaying-fixed-steps)
the host can restart game packages and trusted modules from fixed steps.
The private paused `progress_v3` command fingerprints all World scene records,
including module-created logical scenes, entity poses, camera and light fields,
mesh references, package instances and controller state. It also requests a
bounded V3 module state probe. The host checks each recorded step before
executing the next call. Mixer state and queued scene transitions have
separate fingerprints. A caller can resume just the verified prefix of
a recording, then issue new commands while paused.

During a checkpoint probe or direct module import, the Player rejects World
writes, new host service requests and mutations through cached mixer, scene,
action binding and storage tables. All cached 2D calls are blocked because
even a query can synchronize live metadata. An ignored denial still fails the
operation. Private memory and external I/O remain the module's responsibility.
Replay re-executes callbacks and discards a divergent candidate. The original
`progress` and `progress_v2` commands remain for older recordings.

Rotation and scale share the Runtime translation clock and transition timing.
The controlled Player uses up to four joints per vertex. Bound geometry
is isolated from the immutable package. A full-detail draw can dispatch
[GPU skinning](../../Engine/Presentation/README.md#scene-vertex-skinning)
on a separate compute queue or inline on graphics. Reduced detail and unsupported devices use the
CPU path. Status samples are computed locally without GPU readback.
At 60 Hz the controller integrates world angular momentum and solves distance,
ball and hinge constraints before sweeping boxes and spheres in ID order.
Box contacts use the 15 separating axes of oriented boxes. Sphere contacts
use the closest feature in box-local space. Sweeps bound linear and angular approach
speeds along each separating plane. Contact-point impulses account for mass, inertia, friction and
restitution. Ray and overlap queries use the same collider orientation.
Direct saves append an NXA1 mixer block up to 129 MiB. Before V3 import the
Player restores registrations and every active or retained generation. During
setup it verifies media and reconstructs source handles without overwriting
mixer state. Legacy simulation saves retain the existing WAVE change token
checks. Live voices require available output. Native acceptance remains pending.

When RuntimeText is enabled the Player links its shaping adapter and accepts
a single trusted font at session start. The owner thread builds a text packet
per Unicode label, with fresh immutable texture IDs. Replacement retires the
old atlas between acquisitions after the candidate passes validation. Each
frame copies transformed vertices and scissor rectangles into the combined
UI packet. The label retains its atlas until removal or shutdown.

Material slots share a session override table. Texture replacement releases
the old generation between acquisitions. Shadow and HDR draws use offscreen
composition. Canvas vertices append to any Sprite packet for a single UI pass.
Snapshots include this overlay and preserve pending events. Native rendering,
audio output and cross-platform acceptance are pending.

A CLI-built static scene can run a bounded local movement program on the copied
Play World before module callbacks. Script replacement validates the complete
candidate and entity before swapping. It preserves transforms and held controls.
Trusted native V3 execution is separate. The original Player host's module-state
reload contract requires migration support from both libraries. An explicitly
supplied list of up to 32 distinct `--reload-module=PATH` options permits one
successful replacement per entry in order. Failed candidates do not advance the list. Only use modules that confine migration, creation, startup and teardown
effects to their own module state. World and external service mutations during
those callbacks cannot be rolled back. The launcher never compiles or accepts
executable code from a tool call. Native acceptance remains pending.

## GPU inspection

The Player retains up to 600 observed submissions per device generation.
On D3D12 and Metal the Player merges per-slot completions before presentation
and when writing the report. A final drain can therefore contribute several
samples even when it reclaims the highest submission ID first. The merge
keeps submission IDs unique and sorted, then resolves delayed queue ranges.
Each timing sample includes the available pipeline statistics, render cycles,
hardware counters and device interval observed at that submission. A delayed
NvPerf range updates its original sample if still retained. Missing submissions
are never synthesized. Cached device intervals appear only at their original
observation in the history. The top-level fields preserve the latest report.
Pipeline statistics include optional clipper input and output counts on all
three hardware backends and fragments passing tests on Metal. The Player
serializes these as integer counts and keeps missing values null.

The most recent completed submission can include native pipeline statistics.
The Player preserves the render pass or whole-frame scope and reports absent
measurements as null. Metal can also expose per-pass stage cycles when
invocation counts are unavailable. Vulkan can report graphics command buffer occupancy
and DRAM throughput when supported by driver counters. The optional AMD
GPUPerfAPI integration on D3D12 reports wave occupancy and local memory
traffic. Cache-inclusive byte counts leave the bandwidth field null.
On D3D12 the optional Nsight Perf SDK can measure warp occupancy and DRAM
throughput for one graphics submission. The latest decoded range retains
its submission ID even when newer frames have completed.
Optional D3D12 Intel IGCL and NVIDIA NVML GPM integrations report device
memory rates or SM occupancy and DRAM utilization in `gpu.device_counters`.
These readings can include other processes and span multiple submissions.
An optional [build-time counter provider](../../Engine/Presentation/README.md#optional-completed-gpu-timing)
can supply raw slot cycles and DRAM traffic for a completed graphics command
buffer. No Intel D3D12 or Metal vendor reader is bundled. Player preserves
the exact integer deltas alongside any computed values.
For Intel D3D12 and Metal, use the retained graphics submission labels to
[correlate external GPU measurements](../../Tools/CLI/README.md#correlate-external-gpu-measurements).
For a D3D12 PIX capture, enable `NEXORA_ENABLE_PIX_CAPTURE` in a
64-bit MSVC-compatible native Player build. Set `NEXORA_PIX_INCLUDE_DIR`
to the `Include` directory of Microsoft WinPixEventRuntime with
`WinPixEventRuntime/pix3.h`. The option defaults to off. Install PIX
for Windows and use `--gpu-profile --backend=dx12 --frames=60`
with `--pix-trace=C:\Traces\new.wpix`. The Player loads the installed
GPU capturer via the SDK before D3D12 device creation. Already loaded
GPU or timing capturers prevent this request. Recording starts before
the final frame and ends before surface teardown. The Player checks
the output file, device generation and final graphics submission.
The trace destination must be new. Capture and interactive control or
pixel readback cannot be combined.

For a native Metal trace, set `MTL_CAPTURE_ENABLED=1` before starting
the Player and combine `--metal-trace=/absolute/new.gputrace` with
`--gpu-profile --backend=metal --frames=60`. The output must be new.
Capture begins before the last frame and ends at device drain. Device
replacement during capture invalidates the result. Pixel readback and
interactive control cannot be combined with this option.
A fresh Player run produces new labels. The tool requires measurements
from the original capture.
See [GPU profiling](../../Tools/CLI/README.md#player-screenshots-and-gpu-profiling)
for scope and units. Native backend
verification is pending.

Build with `NEXORA_ENABLE_PROJECT_PLAYER_NATIVE`. Both `--run-package` and
`--run-game-package` accept `--gpu-profile` and `--capture-frame` with an explicit
`--frames=N` from 1 to 600. Capture implies profiling. Early close, failed
readback or drain, and an incomplete bounded run produce no success report.
The [CLI and MCP launcher](../../Tools/CLI/README.md#player-screenshots-and-gpu-profiling)
supplies trusted paths and converts the result into a PNG. A capture presents
the final complete packet exactly once and returns its top-down RGBA8 bytes as
hex in `capture.rgba8`. Dimensions are limited to 4096 per axis and 4096 × 2160
pixels total. Capture requires four-channel 8-bit readback support. It excludes
window borders and desktop overlays. Use a profile-only run for timings without
the final GPU copy.

The `gpu` object identifies the selected backend, device and timing source.
The render thread samples the latest completed command-buffer interval before
presentation and after drain. Submission numbers are deduplicated within the
latest device generation. Completions can be skipped when several finish
between observations. `completed_frames` counts every reclaimed graphics slot
in the current device generation, including those absent from the most recent
600 observations. It also counts frames with skin dispatches, independent
compute or independent copy and frames with valid durations on each queue.
An in-flight frame enters these totals only at collection. A missing
measurement is null. These intervals cover
graphics submissions, including recovery work where observed. CPU work and
display latency are excluded. `skin_ms` covers the first skin dispatch.
`compute_submitted` distinguishes a separate batch from inline work.
`compute_ms` covers the independent batch. `compute_overlap` uses the last
32 comparable completed queue intervals, including completions between
observations. Missing clocks leave it null. `copy_ms` covers independent upload work.
`copy_overlap_ms` reports the same-submission interval intersection. DX12
and Vulkan explicitly order these queues and report zero for this dependency.
Metal intersects completed command-buffer intervals, which can include waits.
`copy_overlap` separately compares rolling transfer and graphics intervals.
An upload can overlap earlier graphics even when the same-frame result is
zero. Each window covers up to 32 intervals in total and can be null.
`window_ms` includes gaps. `uncovered_ms` counts time outside both sampled
lanes and `parallel_percent` reports the share of the whole window covered
by both. The existing concurrent percentages still divide by the duration
of the compute or copy lane.
See [backend timing limits](../../Engine/Presentation/README.md#queue-and-compute-intervals).

The optional `mesh_heap` reports native backing, usable capacity, free bytes,
allocation count and largest continuous gap per retained mesh page. It includes
move counts, moved bytes and skips due to GPU activity or the scheduling budget.
The `texture_heap` covers sampled Sprite and scene image placements on eligible
devices. Its page IDs match surface allocation leases. Count each native page
once even while two generations of a texture occupy different ranges. Failed
or skipped moves preserve the published texture. See [texture compaction](../../Engine/Presentation/README.md#automatic-sampled-texture-compaction).
The Player enables [sparse Sprite atlases](../../Engine/Presentation/README.md#sparse-sprite-atlases).
`sparse_atlas` reports current mapped and reserved tiles, retained CPU bytes,
physical backing, incremental transfers, growth and dense fallback.
[Residency counters](../../Tools/CLI/README.md#gpu-intervals-and-mesh-pages)
separate secondary mip tiles, predicted uploads, Metal tile feedback and
device copies during heap replacement. D3D12 and Vulkan also report accepted
visibility queries and draws with nonzero coverage. Separate counters report
accepted mip probes and positive results. The report counts GPU tile
maps and the candidate pages each map contributes to those totals.
With GPU timing enabled, feedback counters track sparse draw sources
replayed or skipped and frames with complete bitmap coverage. Replays
contribute to measured GPU work. The source breakdown separates
base textures, emission textures and masks even when they share an atlas.
`copy_queue_batches` and `copy_queue_bytes` count the subset encoded on
independent Copy, excluding tile, staging and row padding.
`reserve_reductions` counts smaller successful admissions after a retry. Logical
package admission still charges the selected mip chain. Native memory admission
charges backing and staging. Check both when diagnosing budget pressure.
`driver_growth_bytes` and `pipeline_growth_bytes` are nullable setup observations.
Memory counters come from the live surface before teardown. Adapter reservations
include other participating surfaces. Driver-reported usage is nullable.
`allocations` lists live surface resource count and bytes and up to 16 largest
leases by size, with source basename, line and locality. Host allocation failure
can leave this snapshot null. Live allocations can include caches and in-flight
objects. Normal runs omit inspection output and keep native timing disabled.
A controlled Player accepts `profile set`, `profile` and `profile clear`.
The baseline retains a device-local checkpoint, live count, live bytes and
cumulative admitted bytes.
Lease IDs and checkpoints are decimal strings. `allocations.since_baseline`
reports `new_count`, `new_bytes`, `released_count`, `released_bytes` across all
tracked leases and a separate `largest` list for new live leases.
`transient_count` and `transient_bytes` cover leases admitted and released
after the checkpoint. `site_count` counts distinct source basename, line and
locality combinations among new live leases. `largest_sites` ranks up to 16
of these groups by summed bytes, breaking ties by source, line and locality.
Setting a baseline replaces the previous one, including when sampling fails.
Device replacement invalidates it. See the [CLI example](../../Tools/CLI/README.md#compare-live-gpu-allocations).

`headroom_bytes` is the smaller remaining surface or adapter allowance,
clamped at zero and null when neither has a limit. An active zero limit
triggers critical quality. `adapter_budget_active` distinguishes it from
disabled accounting. `unassigned_usage_bytes` reports usage outside the
shared local charges. `adapter_usage_retained` indicates recent usage
preserved across a capacity-only sample. Ordinary Player summaries prefix
these four fields with `gpu_`. This is accounting capacity.
Native allocation can still fail. The GPU object includes the Player budget
history described below. `mesh_input_vertices` and `mesh_selected_vertices`
describe the latest mesh selection before and after LOD. `geometry_residency`
reports cumulative uploads, hits and evictions alongside current native and CPU
bytes when supported. `sprite_cache` reports the game package sprite cache at
successful presentation, including resident payload bytes, cumulative upload
bytes, evictions and reduced mode. Unavailable caches are null.

Static checks only. Native backend and CLI/MCP acceptance remain pending.

## GPU budget recovery

Both native project and packaged game modes enable the automatic
[adapter budget](../../Engine/RHI/README.md#shared-adapter-admission). Acquisition can
suspend during pressure. A refused direct draw gets one retry after completing the image
and reclaiming idle allocations. The retry and the next 119 successful render packets
skip retained mesh geometry. The same mode starts on a new local or shared refusal or at
90% of either surface or adapter budget and persists until both fall to 75% or less and the cooldown expires.
Static batches with at least 128 vertices can use a cached, clustered mesh LOD.
Reduced and critical levels use grids of 24 and 12 cells per axis respectively.
Switching levels rebuilds the cache from original geometry.
It preserves instance and material ranges and falls back on excessive triangle loss.
Full detail uses the original CPU geometry. Inspect silhouettes and UV seams on hardware.
StaticView uses scalar PBR materials. Texture reduction applies to packaged game Sprite
Atlases. Scene and Sprite data are recorded together. Input,
gameplay and scene publication run once. A second draw refusal finishes the acquired
image and defers rendering until a later iteration. A suspended reacquire leaves no image
to finish. Both paths back off, keep reduced detail and increment `gpu_deferred_packets`.
Only a successful complete packet increments `delivered_frames`. Raw surface
`presented_frames` can include clear or partial images from recovery.

Before the first publication the host can requeue its startup scene on deferral within
the initial 30-second deadline. After publication a deferred candidate fails its request
and retains the live world. The next iteration renders that world unless a new request
arrives. Bounded runs still time out if delivery stalls. Device loss follows the separate
rebuild policy. Native pressure acceptance is pending.

Packaged games with TwoD reuse the [standalone Atlas mip policy](../TwoDPlayer/README.md).
For `--run-game-package`, put optional [BC Atlas companions](../TwoDPlayer/README.md#compressed-atlas-companions)
in a directory named by appending `.textures` to the package path. For example,
`game.nxp.textures/3-9.dds` supplies Atlas 3-9 for `game.nxp`. The same environment override
works for both Players. A background worker reads and validates these files outside the
package verifier. A complete game packet can use cooked RGBA pixels during a miss.
At a frame boundary the Player retires provisional IDs whose companions became ready
and uploads their selected mip levels on demand. Absent files retain the cooked image.
Malformed companions report a load error. Keep the cooked Atlas for layout and fallback.
A refused packet releases partial Atlas generations before retrying both passes. Between
frames, the cache retains up to 128 generations at full detail or 64 under pressure.
This leaves room for the candidate and retained scene packets, each with up to 64 Atlases.
An acquisition refusal can shed another eight cold entries. Resolution changes retire
old IDs before reloading from immutable package pixels. The native report includes
`sprite_upload_bytes` for accepted uploads and `sprite_evictions` for successfully retired
resident cache IDs. Cleanup of unconfirmed uploads and device teardown are excluded. These are logical cache
counters. Consult surface diagnostics for native reservation totals.

On device loss during texture retirement, acquisition, drawing or presentation, the Player allows
two [device replacement](../../Engine/Presentation/README.md#device-replacement) attempts
per session. It keeps the window and gameplay state, clears device-local cache records
and profiling history, and starts at reduced detail. Draw recovery reuses the CPU
packet once without repeating gameplay. A lost present drops the image. Failure to
replace the device remains an error. The report records all attempts in
`gpu_device_rebuild_attempts` and successful between-frame retirement recoveries in
`gpu_retirement_rebuilds`. Recovery waits for cache maintenance to return, replaces
the device without acquiring an image and invalidates old Atlas IDs. The next frame
requests visible content from CPU sources. Invalid release requests still fail.

Final frame, resize, draw, upload and recovery counters include earlier devices.
Current reservations, device identity, effects measurements and memory history describe
the latest device. Native fault recovery acceptance is pending.

Native Player JSON includes `gpu_feedback_bytes` and `gpu_memory_history` with the
latest 60 samples, oldest first. The first successful recorded packet and every 120th
packet thereafter sample the surface before presentation. Each row lists reserved bytes,
live resource bytes, added bytes, released bytes, suspect site count and bytes at those
sites. See the [growth criteria](../../Engine/RHI/README.md#allocation-profiles-and-frame-maintenance).
`gpu_profile_missed` counts skipped snapshots on host allocation failure.
`gpu_retained_allocations` and `gpu_retained_bytes` describe IDs surviving four samples.
These include intentional caches. `gpu_quality_level` reports full (0), reduced (1) or
critical (2) quality. Critical pressure starts at 96.875% local or shared usage, overage,
or a further refusal at reduced detail. Each recovery step needs a 120-packet cooldown.
Ordinary texture eviction uses [deferred retirement](../../Engine/Presentation/README.md#deferred-texture-retirement).

## Native packaged games

With native Player support enabled, `--run-game-package PATH` uses the verified catalog's explicit
startup UUID and the same native options as `--run-package`. An optional explicit
`--gameplay-module=PATH` attaches app-scoped trusted code after the first startup frame presents.
The module may negotiate the scene service and queue Replace/Additive/unload. It stays attached
across transitions. The first presented frame initializes the game; subsequent presented frames
run gameplay callbacks, so a bounded N-frame run reports N-1 updates when a module is attached.

The host processes requests after callbacks and GameWorld EndFrame. It captures remapped live
render items, reuses the StaticView geometry/material admission authority, validates the candidate
camera and records the candidate native draw before no-throw World/palette publication. CPU upload
spans are borrowed only for DrawScene; the surface owns copied, fence-protected upload/residency
resources through retirement/drain. Geometry residency is requested only when supported and its
copied counters are reported independently from CPU asset ownership. Resource preparation or
camera admission failure before native submission leaves the previous scene active and rendering;
the module can inspect Failed and retry. Native Unsupported/InvalidDescriptor admission rejection
also attempts the retained view in the same frame; it continues only if that draw succeeds. Unrecoverable
backend failure terminates with a diagnostic and retains the old World until teardown.

The primary scene owns the lowest-ID authored camera/light. Additive scenes retain that primary.
A camera-less game scene uses a separate host default camera at (0,0,5), facing -Z with default
CameraComponent projection; the live/authored World is not modified. Empty game scenes present
the acquired surface's clear background. Existing StaticView still requires a camera and nonempty
native mesh data. Legacy opaque-component and CLI behavior remain independently guarded.

`RENDERED_GAME_PACKAGE` reports startup/active UUIDs, camera, actual frames/draws, script updates,
scene commits/rejections, retained scene/entity counts, geometry residency counters, software-device
observation and successful drain. Native allocation bytes are backend allocation requirements,
not a physical VRAM measurement. A successful report requires successful native presentation,
drain, stdout flush and exit 0. Stop cancels pending transitions before module Stop/Destroy; the
borrowed session/services remain alive until module teardown finishes.

✅ Native Linux pixels, full exact-head CI, Editor Play/common Build, game relocation and the
Windows Editor ZIP pass the scoped [delivery plan](../../Roadmap/en/Project_Scene_Delivery_Plan.md).
See the [final evidence](../../Tools/Build/evidence/ProjectSceneDelivery-Acceptance-2026-10-26.md).
Windows native execution is developer-PC evidence; captured Windows pixels and an independent
clean host are not claimed. This is not complete support for every custom gameplay format.

Enable `NEXORA_BUILD_PROJECT_PLAYER=ON` together with the asset pipeline to build the Runtime-only
`NexoraProjectPlayer`. The current executable verifies a **StaticView cooked package**:

```sh
NexoraProjectPlayer --verify-package '/path/to/project package.nxproject'
```

It loads the actual World snapshot, resolves all cooked mesh/scalar PBR bindings and validates
bounded dependency/integrity/identity contracts. Success prints JSON with
`status: VERIFIED_STATIC_VIEW`, project/scene UUIDs, entity/asset/resolved-renderer/inactive-component
counts and at most 64 render item summaries. IDs remain decimal strings to preserve every uint64
bit. Up to 64 inactive-component summaries identify entity/type/name and payload size; names are
lossless hexadecimal so preserved non-UTF8 names cannot invalidate JSON. Unreported counts are
explicit. These are diagnostic caps, not loading/validation limits: all bounded scene entities,
bindings and opaque records are validated. Invalid arguments exit 2; invalid data/input exits 1.
Failures do not print a complete success report. Verification explicitly flushes stdout and checks
its stream state before returning 0; a failed report write returns 1 with a stderr diagnostic.
Consumers must require both a successful exit and a complete valid report.
Windows native builds use the GUI PE subsystem and Unicode `wWinMain`, decoding the operating
system command line with `CommandLineToArgvW` into the same dispatcher. The shared Editor Build
copies that exact player as `Game.exe`; there is no shell, batch file or child launcher. Neither
entry allocates/attaches/hides/detaches a console. Redirected stdout/stderr, exit codes, Unicode and
space-containing paths and verification modes remain available. Only absent standard handles get
NUL sinks for normal GUI shutdown; valid redirected/failing handles are never replaced. A separate
no-standard-handles game launch must also close with exit 0. Verifier-only Windows builds keep
CRT `wmain` and the console subsystem; POSIX keeps UTF-8 `main`. MinGW retains `-municode`.
`NEXORA_PLAYER_STARTUP_EVIDENCE` opts into stderr evidence of `GetConsoleWindow` at entry and two
actual successful native game presents. It does not change execution or frame limits.
The Windows package admission checks both shipped private player and Editor-built Game.exe PE
subsystems, verifies redirected CLI, then directly launches the exported game with **no arguments**
and ordinary process flags from a different Unicode/space-containing working directory. It requires
one responsive game window, no console/child processes, actual presents/gameplay updates, normal
WM_CLOSE/exit and teardown. The same admission runs on the staged and actually extracted Editor.
Hosted runner evidence does not establish independent clean-host or physical display acceptance.

Unknown opaque records remain present but inactive. Scalar material bindings override StaticView
appearance explicitly while preserving full legacy shader IDs; an unimplemented nonzero legacy
shader without such a binding rejects. No project source directory is required to verify an
already-produced package. Verification does not load gameplay. The player does not compile/export
an Editor project or deploy an application. Verification itself opens no native window. Optional native StaticView
rendering and explicit gameplay-module attachment are described below; build/deploy workflows remain open.

See [the Runtime package contract](../../Engine/Runtime/ProjectPackage.md) for the wire, limits,
resource collision policy and ownership. Linux cloud CLI acceptance covers real cooked artifacts,
corruption/truncation/missing-file and alias failures; physical display and other platform runtime
acceptance are separate.

## Editor export CLI output and failure diagnostics

The Editor fixture-to-player acceptance test retains escaped, bounded stdout and stderr alongside
its stage and exit code when fixture generation/verification fails or a zero-exit verification
returns malformed JSON. Each stream is limited to 2,048 characters plus its original length;
control characters cannot create additional log lines. Only this test's generated package is
consumed. Reports are still parsed as complete JSON, all package/schema/Unicode/determinism
assertions remain mandatory, and no child is automatically retried. Normal and optimized Python
regressions exercise successful reports, empty/non-JSON zero exits, nonzero valid-JSON exits and
bounded control-character output. Both complete fixture workflows require failed writes through
a real read-only stdout handle to return 1 with unchanged sink/package bytes. This supplies failure evidence, not a repair of the intermittent
hosted Windows failure. Successful JSON and package ownership stay unchanged; output write
failure now returns 1 explicitly instead of allowing a zero exit with no report.

## Optional native StaticView

Enable NEXORA_ENABLE_PROJECT_PLAYER_NATIVE=ON with NEXORA_BUILD_PROJECT_PLAYER=ON, Window
Presentation and scene rendering. The default remains verification-only; disabling native support
also permits a verifier build with Window Presentation and scene rendering disabled.

~~~sh
NexoraProjectPlayer --run-package '/path/to/project package.nxproject' --backend=vulkan
NexoraProjectPlayer --run-package '/path/to/project package.nxproject' --frames=4
~~~

Without a frame limit, the application runs until a real native close request. Optional positive
frame limits are at most 1,000,000 successful presents; a bounded run fails if presentation stalls
for 30 seconds. Backend selection is automatic, vulkan, dx12 or metal; unavailable selections fail
with an actual backend reason. Invalid/duplicate options exit 2. A verification-only executable
reports native rendering unavailable rather than pretending to draw.

The adapter consumes only the public owning Runtime package and public Presentation contracts.
It has no Editor, SDK, source directory or Showcase dependency. Its CPU candidate owns
converted geometry, tangents, exact affine instances, scalar PBR materials and diagnostic IDs.
Input storage is borrowed only during preparation. Draw descriptors borrow those immutable vectors
for one serialized owner-thread DrawScene call; the owning loaded World supplies the camera view.
Resize recomputes the projection from the current native aspect ratio.

Native admission is stricter than data verification: 1..4096 instances, at most 65,535 shared vertices
and 1,048,576 shared triangle indices, and 63 distinct scalar materials plus reserved neutral slot
zero. Shared mesh/material objects are deduplicated without discarding full package identity.
Finite float affine conversion, exact invertibility/normal packing, PBR tangent orthogonality and
public material/batch validation must succeed. A conservative aggregate CPU upload estimate is capped
at 8 MiB; backend allocation/alignment failures still return actual failure. No partial scene or
substituted proxy is drawn when admission fails. Package verification keeps its wider data bounds.

The lowest-ID authored camera is selected deterministically and must produce a valid native view;
there is no invented fallback camera. The lowest-ID authored LightComponent supplies neutral-white
intensity in [0,65504] and its scale-independent world orientation. With no light, the documented
Presentation default directional light is used. Runtime currently stores intensity only; this
does not invent authored light colors or evaluate all production lighting types.

StaticView preserves full legacy shader IDs and explicitly uses the resolved scalar override or
neutral material; absent-plugin opaque components remain inactive and are counted. Without an explicit module option it runs no plugin
or gameplay code. It writes no package/source data. Native window acquire/draw/present and teardown
use RenderSurface. Surface/resize recovery remains adapter-owned; device replacement follows the bounded policy above.
The GPU surface drains before its window/resources are released, including failed draws.

Success prints RENDERED_STATIC_VIEW JSON only after actual drawn presentation and successful drain.
The report owns camera/light IDs as decimal strings, actual draw/present/resize counts, inactive
component count, software-rasterizer observation and the explicitly requested backend. Requested
automatic selection is not claimed as an observed backend identity. Native failures exit 1 without
a success report. This is static native viewing, not a compiled/deployed application.

CPU tests use real AssetCooker/codec/package data and exercise exact budgets, mirror/shear ownership
and resized projection. Linux Xvfb tests inspect actual red/green scalar material pixels, resize,
WM_DELETE_WINDOW, drain, exactly four successful presents and unchanged package bytes. Hosted
desktop CI compiles this optional path on Windows/macOS/Linux; physical displays, hardware calibration
and other-platform native pixel acceptance remain separate.

## Explicit gameplay module (Zig V3 ABI)

✅ Native runs can explicitly attach a separately built Zig gameplay dynamic library:

```sh
NexoraProjectPlayer --run-package project.nxproject --gameplay-module=/absolute/path/to/game.so
NexoraProjectPlayer --run-package project.nxproject --gameplay-module=/absolute/path/to/game.so --save-directory=/absolute/path/to/saves
```

The module path is trusted executable code selected by the caller. Package verification never
loads modules, and neither packages nor their opaque components trigger module discovery.
`--gameplay-module` and `--save-directory` are native-run options; duplicate/empty options reject.
A save directory requires an explicit module. No save directory or save file is invented by default.
Storage slots use the package project UUID as their scope; the caller owns the directory and must
provide a dedicated directory per project and avoid simultaneous writers to it.

The player clones the verified scene into an owning Play `GameWorld`, preserving authored entity
IDs. The V3 host supplies copied component access, logical entity spawn/despawn, scene creation and
activation, allocation, native input snapshots and diagnostics. The legacy V3 snapshot maps held WASD to
movement axes and Space to button bit zero; focus loss clears held controls and reserved stays zero. Authored mesh transforms, camera and
light poses are refreshed from this World before drawing. Invalid or destroyed admitted render
objects fail the run visibly. The immutable StaticView mesh/material palette does not admit new
rendered entities; rendered/physics spawn flags, mesh-resource replacement, asset resolution,
raycast, debug drawing, 2D and UI return unsupported or have no advertised extension. This is a
module launch path for the existing static package renderer, not a complete 2D project exporter.

The optional services extension exposes rebindable input actions from native key/mouse/focus events
and the Linux gamepad adapter. The input service also exposes native pointer coordinates,
per-frame motion, mouse buttons and horizontal/vertical wheel values through `read_pointer`.
Repeated reads preserve the frame snapshot; focus loss clears held buttons and motion. Audio control uses the real output service; unavailable devices are
reported and playback returns unsupported. This package format contains no audio assets, so no
sound content is auto-registered. UI is absent. Persistent storage is exposed only with the explicit
save directory and stays separate from hot-reload `save_state`.

Callbacks run serially on the native owner thread: fixed updates at 60 Hz with a 250 ms frame clamp,
then update and draw. Suspended acquisition does not invoke updates; elapsed time is clamped when
rendering resumes. Callback/load failures produce no success JSON. Stop/destroy/unload complete
before native surface teardown and before the copied World and services are released, including
exception unwinding. Successful reports include actual gameplay update/fixed-update counts.

Acceptance: the Linux native test loads a real fixture dynamic library, exercises logical spawn,
component read/write, authored-pose changes, input/services negotiation, explicit storage roundtrip,
fixed/update callbacks, despawn, stop/destroy and real presentation. It also rejects missing/nonmodule
libraries, verifier module options and duplicate/empty CLI options, and checks unchanged package bytes.
The fixture follows the same V3 C ABI consumed by Zig; this does not claim additional 2D assets or
other-platform execution acceptance.

## Independent 2D game projects

With native support and `NEXORA_ENABLE_2D=ON`, this executable also accepts
`--run-2d-project game.nx2game` and delegates to the common engine-owned 2D Player host. That explicit
mode loads the selected trusted V3 library, project-owned cooked assets, UI/audio/input and durable
slots. It does not reinterpret StaticView packages or change verification-only behavior. See the
[2D Player guide](../TwoDPlayer/README.md) for export, Windows/MSVC CRT staging, font baking, CLI
options, limits and remaining physical acceptance.

## Crash and game logs

Application entry starts persistent diagnostics before gameplay loading and retains it through
module teardown and caught-error reporting. Each launch creates a unique run directory containing
`game.log`, `crash.log`, `context.txt`, `modules.txt`, and a best-effort Windows `crash.dmp`. Windows defaults to
`%LOCALAPPDATA%\Nexora\Logs`; Linux uses `$XDG_STATE_HOME/Nexora/Logs` or
`~/.local/state/Nexora/Logs`; Apple uses `~/Library/Logs/Nexora`. Set `NEXORA_LOG_DIR` to select a
writable root; the selected run path is printed to stderr. Keep the whole run directory when
reporting a failure. See [capture/retention/platform limits](../../Roadmap/en/Crash_Logging_Delivery_Plan.md).

## Main-game Sprite source references

With optional TwoD/native support, capability-3 `Game.nxgame` catalogs carry saved source UUID
references plus a deduplicated cooked source/Atlas closure. Both `--verify-game-package` and
`--verify-native-game-package` perform typed admission; a feature-OFF consumer rejects these games.
The Runtime-only loader's structural checks alone do not establish typed Sprite validity.
Source-free games retain capability 2 and prior bytes. No authored paths are accessed at runtime.

`--run-game-package` and zero-argument installed-game execution initialize remapped references with
default white Sprite style, then render current owning gameplay metadata and actual World transforms.
Source crop/Pivot and negative scale retain their geometry. The centered vertical-size-20 2D camera
projects an overlay after existing 3D drawing. Scene transitions prepare the candidate Sprite frame
before native submission/World commit; failed candidates keep the existing transaction policy.
Games with auxiliary typed assets negotiate the existing optional 2D/source/animation/pool APIs.
Their `GameSpriteSession` augments the same Runtime World/session, retaining gameplay edits,
animator clocks and global pool handles across Replace/Additive/unload. Source assets remain
immutable; no animation starts implicitly and the host adds no second clock. Tilemap/content
registration is unavailable. Source-free and StaticView hosts retain the original API table.
See the [ownership/preparation contract](../../Engine/TwoD/GameSpriteSession.md). Configured Editor
Play adoption, source publication and complete strict reload remain open.

`RENDERED_GAME_PACKAGE` adds actual `sprite_draw_calls` and last-frame `visible_sprites`; zero is
reported for source-free games. All module callbacks finish and the surface drains before asset
owners are destroyed. The [Build acceptance](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-Linux-2026-11-13.md)
uses the actual Editor producer, compiled Zig lifecycle, source deletion, Unicode relocation,
zero-argument launch, exact Sprite color masks and unchanged underlying native 3D pixels.
