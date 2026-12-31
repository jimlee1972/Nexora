# Nexora Engine API Foundation Roadmap

Player exposes optional D3D12 and Vulkan frame pipeline statistics and Metal render-pass counters through CLI and MCP. Pipeline statistics include clipper input and output counts on all three backends and fragments passing tests on Metal. The Player retains counters for up to 600 observed submissions per device generation. D3D12 and Metal preserve individual slot results across out-of-order drain and merge them by submission ID. CLI and MCP count measured samples per metric and keep device intervals separate from submission metrics. External range correlation accepts contiguous slot-cycle and DRAM byte deltas and reports coverage separately from native readings. Metal can report per-pass stage cycles. Queue windows separate exclusive and concurrent time. Vulkan can query single-pass shader occupancy and memory bandwidth on compatible drivers. Optional AMD GPUPerfAPI support on D3D12 reports wave occupancy and local memory traffic. Only local memory counters that exclude cache traffic qualify for bandwidth conversion. Optional D3D12 device sampling reports Intel IGCL memory rates or NVIDIA NVML GPM SM occupancy and DRAM utilization separately from graphics submissions. Optional NVIDIA Nsight Perf SDK ranges measure occupancy and DRAM throughput for individual D3D12 graphics submissions and retain the measured submission ID across delayed decoding. CLI and MCP match externally supplied Intel D3D12 and Metal graphics measurements by surface and submission label. Player can record the final frame through CLI or MCP for D3D12 analysis in PIX or Metal analysis in Xcode. PIX captures have distinct submission labels for external measurement correlation. An optional build-time provider interface brackets graphics commands, validates completed submission IDs and checks raw slot-cycle and DRAM deltas. External SDK blockers prevent native per-submission shader occupancy and DRAM bandwidth collection on Intel D3D12 (`nexora-ali.1`) and Metal (`nexora-ali.2`). [Reader requirements](../../Engine/Presentation/README.md#optional-completed-gpu-timing) are tracked separately for each backend. Native acceptance remains pending.

Budgeted sampled texture compaction includes placements up to 16 MiB. Large moves are paced across frames. Native pixel and timing checks are pending.

Local crash/game-log persistence is tracked in [Crash Logging Delivery](Crash_Logging_Delivery_Plan.md). It includes native gameplay callback capture and keeps platform/physical-host gates separate; it does not complete this roadmap’s broader milestones.


> Version: v1.0 | Status: planning baseline | Updated: 2026-09-21

> **Progress: 100%** for the portable roadmap scope: API-M1 through API-M6 meet the gates
> defined here. Target-platform runtime evidence must not be read as validated in Linux cloud.

**Completed:** ✅ API-M1 math/geometry; ✅ API-M2 foundation types; ✅ API-M3 VFS/I/O;
✅ API-M4 services; ✅ API-M5 World/Game facade; ✅ API-M6 C/Zig bindings and ABI versioning.

The [CLI and MCP server](../../Tools/CLI/README.md) share a Python command registry
and a native UI-independent authoring host.
[Workspace resources and review prompts](../../Tools/CLI/README.md#workspace-resources-and-review-prompts)
expose read-only project, scene, dependency and asset queries, name completion
and reusable project and scene review instructions. Prompt retrieval runs no
project commands. Native and MCP client acceptance remain pending.

The command registry covers workspace and root scene
inspection, validation, revision-checked edits, preview and checkpoint undo. Tools
also create and bind OBJ meshes and scalar PBR materials, import assets, resolve
scene dependencies and inspect retained 60 Hz Body2D snapshots with raycasts,
CPU mesh previews and command host memory samples. An explicitly configured
[ProjectPlayer](../../Apps/ProjectPlayer/README.md#gpu-inspection) adds packaged
frame capture and GPU timing, budget and allocation reports for native
D3D12, Vulkan and Metal presentation. [Live GPU comparisons](../../Tools/CLI/README.md#compare-live-gpu-allocations)
track new and released leases against a device-local baseline alongside budget
headroom, recovery history, mesh LOD and cache residency. They separate
short-lived allocations from new live leases and rank live growth by source.
[Interval and page reports](../../Tools/CLI/README.md#gpu-intervals-and-mesh-pages)
cover skin compute, copy timing and compaction of retained mesh and sampled texture pages. Setup usage deltas
inform automatic private reserves. Shared budgets preserve recent peer observations
across short dropouts. Player reports distinguish exhausted and absent limits. [RHI filtered textures](../../Engine/RHI/README.md#hardware-filtered-textures)
support incremental updates for up to 64 regions. D3D12, Metal and Vulkan
can publish up to 32 missing tiles together after GPU completion. Moving
windows recycle tiles outside the filtering footprint. Staging pressure
reduces the batch size before eviction.
D3D12 and Vulkan can extend backing in place for up to 256 additional pages.
Metal supports a configurable initial reserve and replacement on overflow.
Player plans up to three sparse mip levels and predicts adjacent tiles without enlarging the heap. D3D12 and Vulkan use draw visibility and optional GPU mip footprint maps to prioritize sparse pages. Normal playback samples one draw per frame. GPU profiling attempts every sparse UI and linear world source and reports incomplete frames. A single-tile query remains available as fallback. Probes rotate across base, emission and mask textures. Masks request only level zero. Metal uses completed GPU tile feedback for eviction and copies retained regions on the device during heap growth. Native acceptance is pending.

[Player Sprite atlases](../../Engine/Presentation/README.md#sparse-sprite-atlases)
also update disjoint UV regions, including masks and transformed emission,
reuse tiles and preserve mip tails. D3D12 and
Vulkan grow backing in place. Metal replaces a full heap. CLI and MCP separate
physical backing from logical streaming bytes and report dense fallbacks.
RHI and Player can route multi-tile uploads to independent Copy with graphics
fallback. Vulkan accepts a separate sparse binding family and checks every
region against the transfer grid. Player reports the batch and byte split.
Both paths can drop spare pages before eviction or dense fallback. The
Player reports successful smaller admissions. Native pressure tests are pending.
RHI and Player profiling measure independent compute overlap. Player skinning
can use a separate GPU queue with inline and CPU fallback. CLI and MCP expose
comparable lane coverage and the share of compute overlapping graphics. Vulkan
uses the common valid timestamp bits and discards ambiguous clock windows.
Player exposes cross-frame graphics and transfer overlap separately from
same-frame intervals. Independent copy timing also works without skinning.
Both windows include lane coverage and parallel share over the full GPU
span. The standalone hardware queue fixture checks submission order,
readback and timing consistency. Player, CLI and MCP report completed and
timed frames per queue, including frames collected between polls.
Native acceptance is pending.
Residency maintenance
includes idle textures and buffers. Automatic maintenance can merge partly
occupied pages with contiguous gaps on the same heap and memory class.
Eviction still polls pending copies and defers new moves until a later frame.
[Player texture placement](../../Engine/Presentation/README.md#automatic-sampled-texture-compaction)
also compacts sampled Sprite and scene textures with graphics-ordered mip copies
and deferred retirement on D3D12, Vulkan and Metal. The manual
[streaming soak](../../Engine/Presentation/README.md#streaming-memory-soak)
checks pixels and surviving leases across device replacement. Native verification is pending.
The [controlled Player workflow](../../Tools/CLI/README.md#build-and-control-a-player)
adds static scene cooking, paused and continuous execution, movement script authoring
and reload, opt-in trusted V3 migration, keyboard, mouse and gamepad injection,
and bounded process, game log and crash queries.
The [P1 tools](../../Tools/CLI/README.md#scene-and-asset-authoring) add multi-scene
cooking and transitions, prefab capture and instantiation, reflected property
edits and UUID-preserving OBJ, TGA and WAVE reimport. Paused Player sessions
support swept 3D boxes and spheres, velocity control and volume queries,
skeletal translation, rotation and scale with timed crossfades, canvas buttons
and optional RuntimeText Unicode labels, mixer voices and buses, PBR parameters
and texture binding, camera and light controls, shadows and HDR post-processing.
[Player presets](../../Tools/CLI/README.md#saving-a-player-setup) explicitly
save and replay bounded setup calls for matching single-scene project builds.
The controller integrates angular momentum, solves distance, ball and hinge
joints and bounds angular approach speeds during oriented box sweeps.
Contacts transfer linear and angular impulses with friction and restitution.
[Vertex skinning](../../Engine/Presentation/README.md#scene-vertex-skinning)
uses D3D12, Metal or compute-capable Vulkan with a generated shader when
available. Reduced detail and unsupported configurations use the CPU.
[Simulation checkpoints](../../Tools/CLI/README.md#saving-simulation-progress)
restore a paused tick, poses, motion, animation, input and UI counters on a matching
CLI build without a native gameplay module. Music and SFX voice cursors resume
with matching WAVE data and available audio output.
[Direct session restore](../../Tools/CLI/README.md#direct-session-restore) adds trusted
V3 migration bytes, multiple 3D scenes, entity mappings and queued requests.
Logical scenes pending frame-end unload keep native bindings until the
resumed host retires them. The deferred unload and second save fixture
awaits native validation.
Repeated restores preserve normalized quaternion components to keep Sprite
geometry consistent. The eight-cycle fixture awaits native validation.
Eligible snapshots restore a verified hot-reloaded V3 generation at startup.
New files retain the original migration handoff so only the replacement
starts. The current state is imported after host bindings are restored.
Older snapshots retain their original startup migration sequence.
An ordered list of up to 32 trusted replacements can resume the saved generation
and continue migration. Generation-three process validation is pending.
Direct saves retain the current 3D physics, joints, animation tracks, blend
clocks, skin weights, canvas, render controls and script generation. Unloaded
bindings are pruned. Only current WAVE and TGA bindings are rechecked.
Direct sessions can exceed the 128-call preset history limit. Native cases
cover scene removal, repeated edits, active media and continued crossfades.
Execution remains pending.
[Session journals](../../Tools/CLI/README.md#session-journals) reconstruct deterministic
dynamic Sprite sessions through verified fixed steps. Direct snapshots cover
authored and runtime animation, Sprite pools, camera, Tilemaps, query indices,
Physics2D bindings and logical solver state, GameWorld audio, query bodies
and character motors. A replacement Player can reclaim saved pool, body and
joint IDs across allocation orders. Live owner conflicts reject the import.
Direct saves reuse the session World and restore the saved Sprite pool
capacity and allocation order, including from older NPS2 blocks.
Repeated saves retain runtime Sprite edits before the module reacquires its
2D API. New direct saves and journals check stable Atlas bindings, sampling,
clipping, masks and lighting alongside geometry. Native acceptance is pending.
Large session saves stream through the private Player pipe with independent
64 MiB World and Sprite budgets and a checksummed binary payload. The
launcher checks prior large saves in chunks and writes the new file without
duplicating the captured payload. CLI and MCP share background session publication and tick-based autosave. Linux can reuse unchanged file ranges on clone-capable volumes. Other filesystems retain full atomic writes.
Maximum handoff and damaged tail fixtures
await execution.
Direct snapshots also retain up to 129 MiB of mixer state, including module
assets, retired PCM generations, playback positions, routing and gains.
Deleted authored subtrees retain their reserved IDs across scene transitions.
Camera-less game scenes use the Player default camera after restore.
Direct restores publish input bindings, edges, device and pointer state in
place before V3 import and validate held controls against the recorded tick.
Checkpoint callbacks cannot change host bindings, storage, scenes, mixer or
2D state through cached APIs. An ignored denial also rejects the checkpoint.
Bounded Box2D operation history reconstructs contact and sleep state in a separate world. Legacy or over-limit snapshots keep logical restore. Native continuation checks are pending.
Native acceptance is pending.
[Fixed-step replay](../../Tools/CLI/README.md#replaying-fixed-steps) supports
multi-scene packages and trusted deterministic modules. It runs callbacks
again and checks all World scene records and controller progress. V3 modules
with migration support also contribute a bounded state fingerprint. The host can
require this check. `player_replay_verify` compares a paused session without a
restart. New recordings check each completed step call, including queued
scene operations and mixer state. They support resuming a verified prefix
and locating the first divergent step. Optional recording intervals support
per-tick verification and exact recorded tick selection. `player_replay_diff`
pages through changed commands, argument paths and failed state checks
without invoking module callbacks. Unserialized fields and external
effects remain outside verification.
The graphical Editor is outside this scope.
Writes require explicit host opt-in. Static checks only. Native integration and MCP
client acceptance remain pending and separate from API-M1 through API-M6.

## 1. Purpose and gap

Existing modules prove lifecycle, RHI, scene, and runtime contracts, but tested internal types are not yet a durable game-author API. This roadmap adds the math, transform, text, file I/O, time, identity, collection, and diagnostics surface expected from a 3D engine, with explicit C++, stable C ABI, and Zig boundaries.

## 2. Design rules

- Stateless value types belong in `Foundation`, process services in `Core`, and world/entity APIs in `Runtime`.
- C++ may offer typed conveniences; DLL/language boundaries use fixed-width scalars, PODs, handles, and pointer-length pairs only.
- Public coordinates are right-handed and Y-up. Angle names state radians or degrees; matrix layout and multiplication order are contractual.
- STL types, exceptions, RTTI objects, and allocator ownership never cross the C ABI.
- Deterministic and fast math are separate. Gameplay reaches files through VFS, never unrestricted OS paths.
- An API is incomplete until it has documentation, unit tests, ABI tests, and a sample consumer.

## 3. API tracks

### ✅ API-M1 — Math and geometry

Deliver `Scalar`, `Vector2/3/4`, `Quaternion`, `Matrix3/4`, `Transform`, `Color`, `Rect`, `Ray`, `Plane`, `Aabb`, `Sphere`, and `Frustum`, including safe normalization, interpolation, TRS composition/decomposition, projection, intersection, and epsilon policy. Gates cover scalar/SIMD tolerance, NaN and zero-length behavior, coordinate golden tests, serialization round trips, and C ABI layout.

### ✅ API-M2 — Foundation data types

Deliver UTF-8 `StringView`/engine-owned `String`, formatting/parsing boundaries, `Uuid`, `Name/StringId`, generational handles, `Result/ErrorCode`, `Span`, and `ByteBuffer`. C++ containers remain conveniences; ABI buffers are caller-owned or opaque engine allocations with matching destroy functions. Test malformed UTF-8, embedded NUL, locale-independent parsing, collision diagnostics, and cross-module allocation.

### ✅ API-M3 — VFS and file I/O

Expose mount URIs (`content://`, `user://`, `cache://`), canonical paths, small synchronous reads, asynchronous requests, streams, enumeration, metadata, atomic writes, and watches. Specify sandboxing, symlinks, case behavior, cancellation, partial reads, and completion threads. Gates cover memory/temp/bundle backends, traversal attacks, cancellation races, atomic replacement, large offsets, and injected failures.

### ✅ API-M4 — Engine services

Expose monotonic/game/fixed time, versioned random streams, structured logs, profiling markers, configuration, task dispatch, and event subscriptions. Wall-clock time cannot drive simulation. Every callback states its thread, lifetime, unsubscribe, and reentrancy contract.

### ✅ API-M5 — World/game facade

Use opaque world/entity handles and component type IDs for spawn/destroy, get/set/batch query, deferred commands, scene loading, asset references, input snapshots, and camera/light/renderable/physics/audio facades. Zig never receives movable C++ ECS storage pointers.

### ✅ API-M6 — Bindings and versioning

Create a canonical C header and ABI manifest. Generate or validate the C++ facade and Zig thin wrapper from the same declarations. Every export records `since`, ownership, nullability, threading, errors, and determinism. Extensible descriptors carry `struct_size`; semantic removal requires a major ABI.

## 4. Proposed layout

```text
Engine/Foundation/include/Nexora/Math/
Engine/Foundation/include/Nexora/Text/
Engine/Core/include/Nexora/IO/
Engine/Core/include/Nexora/Services/
Engine/Runtime/include/Nexora/Game/
Engine/API/include/nexora/nexora.h
Bindings/Zig/nexora.zig
Tests/API/
```

This is a target layout, not a claim that these paths are implemented today.

## 5. Sequence and definition of done

| Phase | Deliverable | Exit gate |
| --- | --- | --- |
| A | conventions, ownership/error table, ABI manifest schema | architecture review and ABI fixture |
| B | math, geometry, transform | unit/property/golden/layout tests |
| C | text, IDs, buffers, results | fuzz corpus and cross-module allocation test |
| D | VFS, streams, async I/O | backend contract and sandbox suites |
| E | services and world facade | deterministic replay and lifecycle/thread tests |
| F | C/Zig bindings and reference | C/C++/Zig consumer builds and compatibility diff |

Every API needs a public header, contract, success/failure examples, tests, version metadata, and a Showcase use site. Performance claims require measured benchmark baselines.

## 6. Non-goals, risks, and dependencies

This plan does not reinvent the STL, Unicode shaping, a general scripting VM, or expose all renderer internals. Principal risks are ABI drift, dangling views, allocator mismatch, non-uniform transform scale, and callbacks after shutdown; ABI snapshots, sanitizers, shutdown stress, and owner-tag diagnostics gate them. API-M1 through M4 precede the Showcase and Editor; M5/M6 keep both on supported public paths. The Showcase is the first external consumer and the Editor is the stress consumer—neither may build private bypasses.

## 7. API-M1 through M4 status (2026-09-22)

Checked against section 2's "documentation, unit tests, ABI tests, and a sample" bar, item by item. API-M1 through API-M4 are complete for the portable roadmap scope:

- **API-M1 Math (portable implementation complete)**: `Engine/Foundation/include/Nexora/Math/Math.h` delivers the full value surface, safe normalization, interpolation, TRS compose/decompose (including reflected scale), inverse/projection/look-at, geometry intersection, and the documented epsilon policy. `Tests/API/ApiFoundationTests.cpp` gates every POD's ABI layout and byte round trip, zero/non-finite behavior, geometry boundaries, and transform round trips. `Vector4::Dot` and `Matrix4` multiplication have SSE2 and ARM NEON implementations plus always-available scalar references; deterministic fuzz tests compare the selected path against the scalar result with reduction-order-aware tolerances. Coordinate golden constants were independently generated from DirectXMath's right-handed look-at and perspective functions and converted from its row-vector convention, so handedness/layout/depth errors cannot self-pass through Nexora-derived expectations. The public sample exercises transform, camera, projection, and frustum use. Linux x86-64 validates the scalar and SSE2 paths in cloud CI; the NEON path is implemented and compile-selected on ARM, but ARM runtime evidence must be collected on an ARM target and is not claimed by this Linux run.
- **API-M2 Foundation types (complete for the roadmap scope)**: `Engine/Foundation/include/Nexora/Foundation/Types.h` has UTF-8 validation, `StringView`/`String`/`ByteBuffer`/`Span`, `Uuid` (with `Parse`/`ToString`), `Name`, `Result<T>`, and locale-independent `ParseNumber`. The generational-handle deliverable is satisfied by the existing `nexora::core::Handle<Tag>`/`HandlePool<Tag>` (`Engine/Core/include/Nexora/Core/Handle.h`), deliberately not duplicated in Foundation. `Engine/Foundation/include/Nexora/Foundation/DataAbi.h` completes the crossing contract with pointer-length views, caller-owned copies with required-size reporting, and opaque Foundation-owned buffers with a matching destroy function. Its UTF-8 constructor preserves embedded NUL and rejects malformed encoding. The compiled API test covers invalid arguments, no-partial-write sizing, borrowed-view lifetime semantics, and allocation/destruction across the Modular Foundation boundary; the API sample consumes the same public C surface.
- **API-M3 VFS (complete for the roadmap scope)**: `VirtualFileSystem` provides directory, memory, read-only platform-package adapter, and Runtime bundle mounts through one URI surface. It includes whole and 64-bit ranged reads, positional read streams, priority/deadline/alignment-aware asynchronous requests with cancellation checks before and after I/O, metadata, sorted enumeration, atomic replacement, explicit polling watches, and read-only mappings (native host-file mapping; owned snapshots for memory/package data). Canonicalization rejects absolute paths, backslashes, traversal, and symlink escapes. Public arbitrary host-directory mounting is disabled in Shipping while `Engine` retains a private trusted bootstrap path. Contract gates run backend parity and failures, cancellation/alignment behavior, mapping, watch lifecycle, read-only packages, and a sparse-file read/map beyond 4 GiB. Identical in-flight requests are coalesced onto one underlying read while each returned handle keeps an independent cancellation result.
- **API-M4 Engine services (complete for the roadmap scope)**: `Engine/Core/include/Nexora/Core/Services.h`'s `MonotonicNanoseconds`/`RandomStream` (PCG32, versioned checkpoints)/`Configuration`, together with `FixedTickClock` (game/fixed time), `AsyncLogService` (structured logging), `JobSystem` (task dispatch), and `EventBus` (event subscription), cover all nine listed deliverables. `ProfilingMarker::SetSink` is a plain-function-pointer emission hook. `kEngineServicesApiVersion` and the random checkpoint version make compatibility explicit. The Core contract documents callback thread, ownership, lifetime, unsubscribe, reentrancy, failure, and deferred-dispatch behavior. `Tests/API/ApiCoreContractTests.cpp` gates monotonic time, profiling emission/disable, exact random checkpoint replay and incompatible-version rejection, configuration success/failure, event self-unsubscribe/reentrant publish/deferred dispatch thread, worker-thread dispatch, and contained task failure. `Tests/Core/CoreTests.cpp` additionally gates JobSystem drain, join-time callback-capture release, and restart after shutdown. The compiled API sample consumes random, configuration, and profiling services.

**Sample**: `Samples/Api/ApiFoundationSample.cpp` (`NEXORA_FEATURE_API_SAMPLES`, default ON) is a real, compiled-and-run minimal sample covering Math/Types/VFS/Services, wired into CTest as `samples.api_foundation`. It is not the windowed `NexoraShowcase` from [`V1-Visual-Showcase-Long-Term-Plan.md`](V1-Visual-Showcase-Long-Term-Plan.md) (a separate V1-M0 through M12 effort requiring Windows/DX12).

All of the above was verified only on the Linux `linux-development` preset (plus one manual ASan/UBSan build of the new tests and sample, with no memory errors, UB, or leaks). Windows/macOS/Android/iOS remain unverified here.

## 8. API-M5 through M6 status (2026-09-22)

- **API-M5 World/Game facade**: added `Engine/Runtime/include/Nexora/Game/GameWorld.h`. `World::FindEntity`/`FindScene` return a pointer into `World`'s own `std::vector<Entity>`/`std::vector<Scene>` storage, which `CreateEntity`/`LoadScene` can invalidate at any time; `GameWorld` wraps spawn/destroy, get/set, batch query (OR-mask), and scene load so every operation returns only a plain `nexora::runtime::Id` or a by-value `EntitySnapshot`, satisfying the roadmap's explicit rule that Zig must never receive a movable C++ ECS storage pointer. `Id` is **not** additionally wrapped in a generational handle: it is already a monotonically increasing, never-reused identifier, which the V1 Complete Plan's own ABI rules list as its own accepted C-ABI-crossing category ("EntityID"), distinct from an index+generation Opaque Handle -- stacking both would add nothing. Camera/light/mesh-renderer, physics, character, and audio are entity-integrated via `EntitySpawnDescriptor`/`EntitySnapshot`; physics hits resolve to entity IDs, character ticks synchronize the entity Transform, and entity destruction removes simulation/audio bindings. Audio resources are unique per world so resource-based stopping is deterministic. The asset reference deliverable re-exports the existing `AssetUuid` (API-M2), and the input snapshot deliverable wraps `InputSystem::Consume`. Optional physics/character methods follow the gameplay-simulation feature switch. This completes API-M5 for the roadmap scope.
`GameplayHostBridge` remains covered by the C++-only test (`Tests/Runtime/GameplayHostBridgeTests.cpp`) that calls the built `NexoraGameplayHostV2` function pointers directly. The V3 Zig Showcase uses a separate V3 host table rather than silently substituting the V2 `MakeHost()` facade. In the local Windows `windows-zig-showcase` preset, `Gameplay/Zig/src/game_module.zig` now builds with repository-local Zig 0.14.0; `NexoraShowcase` drives a live `GameWorld` Transform through the V3 ABI and produces a passing headless render/reload report. This local result does not claim the Linux gate or the windowed native backend.

- **API-M6 Bindings and versioning (complete for the roadmap scope)**: `Engine/API/include/nexora/nexora.h` is the canonical C11/C++ declaration; the legacy Foundation header is only a compatibility include. `Engine/API/abi_manifest.json` provides the required per-export metadata, `abi_baseline_v3.json` and `api.m6_manifest_compatibility` enforce append-only V3 descriptor evolution, and a compiled C11 consumer gates layout and inclusion. `Bindings/Zig/nexora.zig` is the thin wrapper used by the Zig gameplay sample. The real V2 `GameplayHostBridge` delegates event subscription and tick control to optional embedding-owned synchronous hooks, so it no longer reports implemented integration as a silent no-op. The C++, C11, manifest, baseline, and Zig views are all checked from the Linux gate; this does not claim validation on other operating systems. Append-only component wires `NexoraTransformV2` and `NexoraParent` serve `"Nexora.TransformV2"`, `"Nexora.WorldTransform"` (read only), and `"Nexora.Parent"`. Their layouts are fixed by C11 `_Static_assert`s, the baseline, and a Zig `comptime` check, and Zig cross-compiles for Windows, macOS, Android, and Linux. Every host table reads and writes them through one shared `GameWorld` path. Read-only world-transform positions now match the exact affine matrix origin through deep mirrored/sheared ancestry; the C/Zig wire layouts are unchanged (`runtime.entity_parenting`).

The historical Linux verification above remains clean for the API-M5/M6 changes. The 2026-09-23
Windows run additionally passed the full `windows-zig-showcase` CTest suite (26/26), including the
Zig ABI smoke test and the headless Showcase validation. Linux/macOS/Android/iOS and the windowed
native backend remain outside that local Windows result.


## Optional Zig 2D engine API (2026-10-14)

✅ The original V3 prefix now has an optional, size/capability/version-gated 2D extension.
Copied Sprite/collider/camera, animation event buffers, query snapshots, Tilemap and generational
pool batches reach the existing TwoD services. Actual Zig static/dynamic/reload and wire-layout
contracts pass; Linux native input acceptance presents 600 frames with Zig movement.
See [Zig usage](../../Gameplay/Zig/README.md) and [2D roadmap](2D_Roadmap.md). This additive
engine-control scope leaves the original roadmap percentage and physical Windows gates unchanged.

The 2026-10-15 GPU-instancing delivery reuses these copied V1 pool batches without changing
any C/Zig wire layout. Native 2D draw/upload evidence and remaining GPU API scope are tracked
in the [2D roadmap](2D_Roadmap.md).

## Optional Zig gameplay services (2026-10-16)

✅ The append-only V3 services negotiation now exposes independent C11/Zig action/pointer input,
HUD/menu/font atlas, audio, permanent-slot storage and cooked Atlas/Clip registration tables.
Zig authors can bind controls, submit UTF-8 UI, copy embedded font/WAV/cooked 2D assets, control
voices and save/resume schema-owned bytes without game-specific C++ code. Host ownership,
serialized callbacks, failure preservation and old-prefix negotiation are documented in
[the Zig guide](../../Gameplay/Zig/README.md#optional-zig-gameplay-services).

Acceptance uses real Zig/C++ every-field layouts and calls (`gameplay.zig_services_consumer`),
per-service failure/lifetime tests, dynamic V3 module launch in ProjectPlayer and Linux native
presentation. The [acceptance record](../../Tools/Build/evidence/Zig-Gameplay-Services-Linux-2026-10-16.md)
records the complete presets and limitations. The existing API-M1–M6 percentage stays unchanged;
this does not accept Windows device output, physical controllers, game artwork or Editor Play integration.


✅ The subsequent project-host integration now supplies the existing services in main Editor 2D
Play and in a generic, Editor-free project Player. It adds no C/Zig wire change: frozen asset
ownership, capture-gated input, Game View UI/Sprite composition, native audio retry, durable user
slots and explicit trusted-module export stay embedding responsibilities. Real Zig Shipping
launch, independent-module restart/corruption and Linux native Editor pixels have acceptance;
physical Windows devices/DPI/clean-host remain separate. [Evidence](../../Tools/Build/evidence/Zig-Project-Player-Linux-2026-10-16.md).

## SP-01 standalone display integration (2026-10-23)

✅ Portable implementation and regression checks: 252 passed, 16 native-prerequisite skips, 0 failed; Monolithic Shipping consumer passed.

The standalone 2D Player now has optional project window settings, an append-only independently
negotiated C/Zig display table, frame-stable pixel/logical/DPI snapshots, native window mode
requests, game-selected aspect bounds, safe-frame extraction/scissors and DPI-correct UI/input.
Historical service consumers and descriptors retain their prefixes/defaults. World camera span,
HUD layout and UI scale remain game-owned. This does not add Editor Play display wiring.

See [the display contract](../../Engine/TwoD/GameplayDisplay.md),
[Linux evidence](../../Tools/Build/evidence/SP01-GameplayDisplay-Linux-2026-10-23.md) and
[Windows procedure](../../Tools/TwoD/WindowsDisplayAcceptance.md).
Windows physical DPI/click/mode acceptance is NOT RUN / NOT ACCEPTED; 2D M6/M7 and existing
milestone counts remain unchanged. Portable implementation checks do not close those gates.

✅ Native X11 close-race regression: destroyed-before-pump metrics and cleanup pass on Xvfb; the preserved pre-fix DSO fails the same probe.

## SP-02 image UI and Zig composition (2026-10-23)

✅ Portable image/nine-slice UI, style-free interaction, glyph metrics, reusable font handles and
snapshot-aware texture retirement are implemented with independently negotiated C/Zig wires.
Original and SP-01 services prefixes remain compatible. Zig diagnostic screens cover HUD slots,
choices, loadout, wrapped subtitles and settings without game rules in the host.

A strict portable NXFONT1 baker reports complete supplied-corpus coverage, input/font hashes
and atlas budgets. Actual planning-document coverage is not final-script acceptance; diagnostic
icons are not final art. See [the UI contract](../../Engine/TwoD/GameplayUiDraw.md) and
[cloud evidence](../../Tools/Build/evidence/SP02-ImageUi-Cloud-2026-10-23.md). Final artwork,
Windows typography/input, physical gamepad and the existing milestone gates remain open.

## SP-03 deferred asset residency (2026-10-23)

✅ Bounded catalog IO, copied C/Zig request states, explicit asset removal, dependency-ordered
unloading and snapshot-aware native texture retirement are implemented. Original/SP-01/SP-02
services prefixes and legacy preload defaults remain compatible. Capacity is explicit rather
than an unconditional 64 MiB increase; Zig retains transition and gameplay/event policy.

Portable verification covers five simultaneous 2048² Atlases (>80 MiB) across eight unload/reload
rounds, retained-generation backpressure and real process RSS/working-set observations. A separate
Zig module is exported from a >80 MiB package and exercises 15 transitions, 1800 pooled instances
and 30 Animator events, with corrupt-file rejection. Native pixel coverage checks fresh 2048² GPU
generations and held-frame retirement; executed platform evidence must be distinguished from
compilation. See [the contract](../../Engine/TwoD/GameplayAssets.md) and
[cloud evidence](../../Tools/Build/evidence/SP03-AssetResidency-Cloud-2026-10-23.md).

Final game art/content, complete pickup/combat transitions and physical target-PC RAM/VRAM/frame
budgets remain unaccepted. Audio streaming/compression, color and existing M6/M7 gates are unchanged.

## SP-04 explicit authoring color and 2D fallback (2026-10-23)

✅ Opt-in sRGB PNG import now decodes RGB once into the existing linear RGBA8 Atlas contract,
preserving straight alpha, historical defaults, Atlas wire format and services ABI. Conflicting
profiles/ICC reject before publication. Zig raw-image/tint helpers share the transfer contract.
✅ The native 2D Player requires hardware sRGB UI/Sprite output on Vulkan/DX12/Metal; legacy
mixed 3D surface defaults remain unchanged. Native pixel tests require encoded gray, not UNORM.
✅ A separately exported Zig diagnostic composes top-down layers, Y crossing, foreground fading,
baked glow/shadow removal and an always-retained danger outline. These are procedural fixtures
and ordinary alpha layers, not dynamic local lighting, occlusion shadows or selective bloom.

See [color/fallback contract](../../Engine/TwoD/ColorAndFallback.md) and
[cloud evidence](../../Tools/Build/evidence/SP04-ColorFallback-Cloud-2026-10-23.md).
Final first-level art, dark-gradient quantization, transparent filtering/white edges, readability
and physical Windows target output/performance remain open (`nexora-ofe.1`). A native test must
actually run before pixel acceptance is claimed; local compilation does not suffice. Existing
M6/M7 gates and unrelated SP gaps are unchanged.

## SP-05 bounded offline voice playback (2026-10-23)

✅ Decoded PCM now has explicit active/live/count budgets with exact accounting for samples
retained by removed/replaced voices. An optional AudioState service adds copied usage and an
independent Voice bus, preserving Audio V1 and every original/SP-01/SP-02/SP-03 services prefix.
✅ A caller-owned Zig dialogue controller reuses deferred local blobs for WAV registration,
play/pause/skip/replay, independent voice gain/mute and subtitle fallback. The Player exports
explicit audio capacity separately from asset budgets. No complete voice pack is startup-preloaded.
✅ A standard-library inventory tool reports declared WAV bytes/duration, subtitle-ID gaps and
concurrent PCM sets; metadata/fixture results do not establish the final recording corpus.

✅ API-M6 pins AudioState C/Zig field order and all four callback metadata contracts; mutation
guards reject their removal/reorder. Zig remembers pause requested during loading and applies it
before mixing, including replay until explicit resume.

Portable verification uses real PCM samples, failure/reopen, cancellation and legacy canaries;
an independent Zig module/Player exercises twelve 87-second procedural lines in a >96 MiB offline
package with 16 MiB peak PCM and zero final residency. Captured/null sinks and sampled RSS are
diagnostic observations, not physical audibility or production RAM/frame-time acceptance. See
[voice contracts](../../Engine/Runtime/GameplayVoice.md) and
[cloud evidence](../../Tools/Build/evidence/SP05-OfflineVoice-Cloud-2026-10-23.md).

Final recordings/subtitle corpus, full offline installation, worst-case concurrency and physical
Windows playback/unplug/reopen/long-soak gates remain open in `nexora-6d6.1`. Compressed decoding,
audio disk streaming and realtime mixing are not implemented by this per-line PCM path.
Other SP assessments and M6/M7 acceptance remain unchanged.

## SP-06 gameplay lifecycle, close handshake and rumble (2026-10-23)

✅ Optional Lifecycle V1 preserves every previous services prefix (including SP-05's 88 bytes),
with enforced C/Zig field order and callback metadata. Retained focus/minimize/power/disconnect
sequences are visible before fixed updates; an explicit guard routes native close through a token
that Zig can cancel or accept after a real successful save. Legacy close behavior is preserved.
✅ Windows translates suspend/resume and noncoalesced minimize/restore notifications. Bounded
XInput rumble reports support/native errors, expires on owner ticks, and requests zero on blur,
minimize, suspend, close and Stop. DirectInput/DS4/Linux rumble remains unsupported.
✅ A real Zig V3 diagnostic retains a pending marker, pauses before fixed simulation, retries failed
atomic snapshots, reopens paused, and requires explicit confirmation plus a three-second preparation.
Portable tests cover native-output failure retry, token/prefix/thread guards and actual Storage
failure preservation; the independent exported Player exercises negotiation/UI/ownership.

See [lifecycle contract](../../Engine/Runtime/GameplayLifecycle.md) and
[cloud evidence](../../Tools/Build/evidence/SP06-Lifecycle-Cloud-2026-10-23.md).
Final game card/transaction integration and physical Windows focus/minimize/controller/sleep/rumble
acceptance remain open (`nexora-4j7.1`). Message injection is not actual OS sleep or motor sensation.
This does not complete SP-06 product acceptance, M6/M7, or unrelated SP gaps.

Fresh post-foreground movement is retained; UI confirmation still waits for neutral rearming.

## HD2D-01 optional contract extension

✅ Independently negotiated effects table, appended services getter, Zig wrapper and atomic snapshots preserve prior prefixes and V3. ABI baseline/metadata and reorder guards are covered; native effects are not claimed. [HD2D plan](HD2D_Lighting_Plan.md).

✅ HD2D-03 appends an independently negotiated pool-identity callback, preserving the original prefix and Sprite wire. Full owner/index/generation checks and C/Zig/native gates were accepted via PR #736 / `40c96072`; evidence is tracked in the HD2D plan.

HD2D-06 preparation adds independently negotiated diagnostics/debug-view suffixes (40/48/56/64-byte complete prefixes), C/Zig layout and compatibility guards, and completed native GPU observations; 137 metadata exports. Native acceptance follows the HD2D plan.

✅ HD2D-06 diagnostics/debug suffixes and137-export metadata were accepted in PR #739 / `67db45d2`, all41 final-head checks and actual three-backend Zig/CPU pixels passed. Complete40/48/56/64-byte negotiation remains compatible; unavailable GPU timing is explicit. [Evidence](../../Engine/TwoD/evidence/HD2D-06-Linux-2026-10-31.md).

## Optional advanced TwoD extensions (2026-12-02)

The [integrated 2D services](../../Engine/TwoD/AdvancedIntegration.md) append one independent
extension getter after the existing source-table prefix. Kind 1 provides draw/SortingGroup,
kind 2 graph animation, kind 3 Sprite masks and kind 4 optional rigid-body physics. Separate
version-1 baselines pin all new layouts; original ABI-3/service/source baselines stay unchanged.
API-M6 metadata validates 187 documented exports. C/Zig negotiation retains both older prefix
sizes, short-output refusal and owning-generation/thread/phase guards. This supporting addition
does not promote physical 2D M6/M7 or the independently owned Editor workflow gates.
