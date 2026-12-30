# V1-M4 through V1-M12 runtime contracts

## Game scene checkpoints

`GameSceneSession` emits NXW2 for game sessions. It stages scene records,
entity mappings and native GameWorld bindings before publishing a restore.
Package instances keep the exact ID range allocated in authored order. Removing
a parent and its descendants leaves gaps in that range. Restore verifies the
original mapping even for removed entities and rejects a substitution with a
new spawn or another scene's ID. A primary with no camera can use the game
host's default camera. Pending unload retains the original scene target.
A logical scene outside the package mappings can already be in
`Unloading` at capture. It retains its entities and bindings until
`GameWorld::EndFrame` retires them, including after a restore. A later
save keeps the empty `Unloaded` record and ID watermark. Persistent
scenes cannot enter either state. Package instances must remain active
and transition through the session request queue. Public `World::SaveScene`
still rejects both unloading and unloaded scenes.
Checkpoint import preserves stored quaternion components if their squared
length differs from one by at most eight double-precision epsilons. This
avoids rounding drift when restoring derived Sprite geometry. The reader
still rejects invalid transforms and normalizes larger deviations.
Ordinary scene loading keeps its existing normalization rule.
The World section shares a 64 MiB budget with its Player prefix and module
state. Restore bounds cumulative scene sizes before allocating each record.
Audio records preserve gain, spatial mode, playing membership and master gain.
Simulation builds preserve query bounds, body flags and velocities, character
configuration, ground contact, local position and motor velocity. A reduced
build rejects nonempty simulation sections. The receiving mixer enforces its
own voice limit. NXW1 remains readable with empty binding tables. Device
buffers and third-party solver objects are outside this format.

## Gameplay action input

The additive C/Zig action input service and native Linux/Windows gamepad adapters are documented in
[GameplayInput.md](GameplayInput.md), including ownership, focus/disconnect transitions,
rebinding, copied snapshots and platform acceptance limits.

## Optional 2D capabilities

✅ [Nexora::TwoD](../TwoD/README.md) augments Runtime World identities and affine poses with Sprite
and collider metadata, codecs, frame animation, circle/AABB indexing, generational transient pools
and fixed-step ranges. Runtime does not depend on this optional module or Presentation/Editor.
Atlas/clip import and Cook reuse Runtime's existing dependency/hash/generation admission; packaged
validation reads cooked blobs through Core VFS asynchronously. Existing World wire schema remains
unchanged; NX2S schema 2 wraps it and validates metadata in a staging World. Editor Restore and
isolated Play retain existing WorldKind restrictions. No gameplay or new physics dependency is added.


## Shader artifact admission and replacement

`ShaderArtifactSlot` accepts an RHI `ShaderModuleArtifact` after backend-format and canonical
reflection/layout-hash validation. Its mode comes from the Runtime build configuration, so
Development may stage dynamic compiler output and Shipping accepts cooked artifacts only. The
versioned `NXSHDR` container is loaded with `LoadCookedShaderArtifact` and validates its checksum,
payload bounds, and reflection table before staging; an unsupported version or trailing bytes after
the binding table are rejected with a specific error message. Staging never changes the active artifact;
`Commit(retire_fence, ...)` publishes
the validated candidate and increments its generation, while a failed validation leaves the active
generation untouched. An optional backend callback creates the native module before publication;
creation failure rolls back the transaction and discards the staged candidate, so a retried
`Commit` fails until a new artifact is staged. Calls are serialized on the owning thread, and returned
artifact pointers are borrowed until the next successful commit or slot destruction.
`CollectRetired(completed_fence)` destroys replaced artifacts and native modules only after the
owning GPU fence has completed, keeping hot-reload replacement safe for in-flight command buffers.
Destroying the slot itself destroys the active and all retired native modules immediately without
consulting fences; the owner must ensure the device is idle (or every retire fence has completed)
before the slot is destroyed.

`NexoraRuntime` is the dependency-ordered, platform-neutral baseline for the remaining V1
milestones. It deliberately contains no SDK-specific physics, media, mobile, or editor backend.
Instead, it makes the ownership and safety boundaries executable before those integrations land.

| Milestone | Executable baseline |
| --- | --- |
| M4 | Additive scene lifecycle, stable entity IDs, deferred safe unload, double-precision transforms |
| M5 | Hash-validated asset generations, dependency-cycle rejection, pinning and rollback |
| M6 | Reflection metadata, a real dynamic plugin loader with a stable C ABI gate and service registration, a scene editor built on Create/Modify/Undo, and prefab override/rebase (see below for the full vertical slice; `ExtensionRegistry`/`UndoStack` remain the lighter M6 row exercised by `runtime.v1_m4_m11_contracts`) |
| M7 | Device-neutral input routing, stable touch IDs, virtual-list materialization and locale fallback |
| M8 | CPU-authoritative batched physics queries; motor/controller separation; tiled navigation desired velocity; typed blackboard, compact behavior runtime, and budgeted perception |
| M9 | Skeleton/clip blending and root motion, skinning palettes, audio buses with voice-safe residency, particle SoA, and non-blocking timestamped video presentation |
| M10 | Separate cell/bundle identity, observable RAM/VRAM use, HLOD state and occupied-cell pins |
| M11 | App lifecycle, pressure policy and native WebView pointer ownership |
| M12 | Profile-driven plugin, shader, optional-asset and headless presentation stripping |

The contract tests exercise every row, including localization
fallback, unreachable navigation, animation looping, audio voice limits, media back-pressure and
seek invalidation. Platform SDK adapters and production authoring tools remain future work and
must preserve these interfaces rather than bypassing their lifecycle checks.

## Owning scene world poses

`World::SceneWorldPoses` resolves a whole scene's hierarchy into an owning, storage-order vector
of IDs, composed TRS and exact affine matrices. An indexed iterative parent walk visits each
entity once with expected O(n) work/storage, including reversed storage and deep chains. It
retains no World pointers and performs no writes, cache publication, callbacks or IO. Owner-thread
calls must be serialized with World mutation. Missing/unloading/unloaded scenes, zero/duplicate IDs,
missing parents, cycles, invalid transforms and non-finite affine composition reject the complete
snapshot. Empty live scenes succeed. Returned observations remain independent of later mutation.
Rotation/component-wise scale retain the scalar WorldTransform approximation under shear; origins
and matrices remain affine-exact. This additive public C++ API requires consumer rebuilds and
does not change scene schemas or the stable C/Zig ABI.

## World object identity exhaustion

Scene/entity allocation uses monotonically increasing IDs 1 through `UINT64_MAX - 1`;
`UINT64_MAX` is the exhausted allocation watermark. LoadScene/CreateEntity throw overflow_error
before mutation when exhausted, and increment the watermark only after successful vector insertion.
LoadSceneSnapshot rejects exhausted admission and reserved-max entity IDs without publication.
Near-limit valid snapshots, Save and replacement of existing objects remain supported; CloneForPlay
preserves the watermark. Existing mesh/shader resource IDs still accept full uint64 values. Calls
remain synchronous on the World owner thread, and normal successful insertion still expires vector
borrows. `runtime.world_identity_exhaustion` covers the last allocation, repeated failed creation,
import/replacement and owning clone behavior without changing serialized schemas or stable C ABI.

## Active entity observation

`World::ActiveEntityCount` returns a scalar sum of entity-vector sizes in active scene records.
It allocates nothing, performs O(scene count) work and returns no entity/scene borrow; inactive,
unloading and unloaded scenes are excluded. Call synchronously on the World owner thread.
Editor Play uses this query for the existing copied V3 diagnostics wire, without traversing entity
transforms or caching an Editor/Play snapshot. This additive C++ query requires matching Runtime
consumers to rebuild; it changes no World layout, stable C wire or serialized format.

## Editor scene owner teardown

`World::RemoveEditorScene` releases an Editor scene record after the host has destroyed its
document/history owners and stopped/drained all readers. It accepts persistent Editor authoring
scenes as well as inactive/active/unloaded records, removes their entities, and leaves monotonic
object allocation unchanged. All World vector borrows expire. Missing IDs reject without mutation.
Play Worlds reject this owner teardown API and retain deferred unload/persistence semantics. The
API invokes no lifecycle callbacks and performs no source IO; it is an owner-thread teardown
contract, not permission for live readers to retain pointers across removal.

## V1-M12 shipping, packaging, and hardening

`Shipping.h` is the platform-neutral delivery contract. `Packager` creates an owning,
deterministically ordered manifest and rejects empty identities/digests, unsafe relative paths, and
output collisions before publishing any result. Plugin and shader allowlists are independent;
Minimal removes optional content, Dedicated removes all shader and presentation artifacts, and SDK
content is opt-in. This makes every strip decision observable without copying files or invoking a
platform signing tool from the runtime.

`BundleUpdater` stages only newer, digest-bearing generations, retains the last installed
generation across activation/restart, and provides explicit confirm or rollback transitions.
`CrashReporter` copies required build/platform/reason metadata and retains a bounded tail of
breadcrumbs. `SoakMonitor` consumes caller-supplied monotonic frame samples and reports peak and
end-to-end growth without owning profiler memory. `DeviceMatrix` records unique startup evidence
for Windows, macOS, Android, and iOS; recording is a testable evidence contract, not a claim that a
device was run by this Linux build.

All objects are synchronous, caller-owned, and perform no background work or filesystem/network
I/O. Returned values own their storage. Configure with `-DNEXORA_ENABLE_SHIPPING=OFF` to omit the
implementation. Shipping builds require compiler IPO/LTO support and use
`NEXORA_SHIPPING_PROFILE=Minimal|Full|Dedicated`; Minimal and Dedicated strip the editor SDK at
configure time, while Dedicated also strips scene rendering and all presentation implementations.
The `runtime.v1_m12_shipping` gate covers a complete package/update/crash flow, invalid and unsafe
inputs, every strip axis, rollback/restart, a four-platform evidence matrix, leak-growth detection,
and 10,000-artifact / 10,000-sample performance baselines. Actual signed installers, store update
transports, native crash dump upload, physical-device startup, and multi-hour sanitizer/device soak
runs remain release-infrastructure gates and are not claimed by this portable foundation.

## V1-M11 mobile platform and native WebView runtime

`Platform.h` is the SDK-neutral contract for app lifecycle, permissions, safe-area insets,
orientation, thermal and memory pressure, haptics, clipboard, deep links, IME composition, native
sharing, platform login, and named Android GPU workarounds. `platform::Runtime` owns copied event
state and synchronously invokes optional platform-service callbacks on the calling thread. Invalid
safe areas, URIs, IME cursors, unavailable services, and terminal lifecycle transitions fail
without partially changing state. Callbacks must not outlive the runtime and are not thread-safe.

`NativeWebViewHost` exclusively owns opaque native view handles created by an SDK adapter and
destroys every live handle on explicit removal or host destruction. Engine-visible IDs never
expose native pointers. Navigation and pointer delivery validate the view before entering the
adapter. `IsNativeOverlay()` explicitly identifies WebViews as compositor-owned native overlays;
they are therefore not render items and never enter the RenderGraph UI pass. Counters expose
creation, destruction, routing, and rejected-operation activity for diagnostics.

Configure with `-DNEXORA_ENABLE_PLATFORM=OFF` to omit the M11 implementation and run its
feature-strip gate. The enabled test covers the complete callback/event vertical slice, lifecycle
background/resume, failure paths, deterministic handle destruction, native pointer routing, and a
10,000-event performance baseline. Android WebView, WebView2, and WKWebView adapters plus physical
iOS/Android device execution remain platform-SDK gates; this portable Linux gate does not claim
those device runs.

## V1-M10 large-world runtime

The V2-M4 portable layer provides deterministic adaptive XZ hierarchy splitting, stable integer-coordinate cell identities and hashes, hierarchical cell groups, fixed-grid/explicit 3D volume policies, quantized double-precision world-origin rebasing, and revision-ordered persistent cell deltas. Builds sort identities before hashing, so unordered input cannot affect output. `HlodV2` keeps full content visible until a selected merged-mesh or impostor artifact reports ready, preventing transition holes; `ImpostorBuilder` produces an order-independent artifact identity. `PersistentDeltaStore::Materialize` overlays deltas on scene defaults without retaining a runtime-memory snapshot. These synchronous, caller-owned contracts perform no filesystem I/O; gameplay keeps absolute identities/coordinates while only render-relative coordinates consume the rebase origin.

`LargeWorld.h` defines stable fixed-grid addressing, spatial lookup, streaming demand, room/portal
prefetch, offline HLOD, terrain patches, and instanced vegetation. `StreamingManager` keeps cell,
full-bundle, and HLOD-bundle identities separate; ranks source demand deterministically; applies
unload hysteresis; and exposes RAM/VRAM use and rejected transitions. Occupied cells remain fully
resident for collision continuity even when a source leaves or the budget is temporarily too small.
`SetOccupiedFootprint` atomically replaces each character's intersected adaptive/3D cell set, so both
sides of a boundary remain pinned until the character footprint leaves them.
Far HLOD has independent memory cost and residency and can therefore outlive its full cell.

Terrain uses cullable clipmap patches and vegetation uses species-owned instance arrays, so neither
creates `World` entities. All objects are synchronous and caller-owned; returned views remain valid
only until their owner is mutated. Configure with `-DNEXORA_ENABLE_LARGE_WORLD=OFF` to strip the
implementation. The enabled test covers every M10 gate, failure paths, portal prefetch, LOD/culling,
and a 10,000-item spatial performance baseline.

## V1-M9 presentation runtime

`Presentation.h` is the backend-neutral boundary for Animation, Audio, VFX, and Video. Animation
validates an acyclic parent-before-child skeleton, samples translation tracks, blends graph state
transitions, extracts root motion, and publishes a validated matrix palette for a renderer's GPU
vertex-skinning or baked-animation-texture backend. The graph and palette are synchronous and
caller-owned. Production clip compression and GPU upload remain backend responsibilities.
`AnimationGraph::FindClip` borrows the stored asset until graph destruction or skeleton replacement.
`RestorePlayback` installs validated active and previous sample clocks without emitting root
motion. Invalid references or crossfade times leave the current graph unchanged. The Player
supplies the saved tracks and clocks during paused session restore.

V2-M8's optional [`NexoraPoseSearch`](../PoseSearch/README.md) supplies a translation-only feature
extractor and deterministic weighted pose database/search through a separate Foundation-only
module. Runtime does not link it implicitly. A caller may use its owning clip/time result to select
animation state; the database owns no graph, character motor, transform, or gameplay event authority.

The optional higher-level [MotionMatching owner](../MotionMatching/README.md) composes actual
compressed selection/playback and CPU palettes without linking Runtime. Its explicit test/host
consumer uploads the returned matrices and converts/applies clip displacement once through
StandardCharacterMotor. Visual pose output never carries an automatic root delta. Streaming readiness,
collision response and event authority remain with gameplay; ✅ [native composition validation](../../Tests/MotionMatching/motion-matching-validation.md)
passed both selected Linux client link modes.

`AnimationGraph::Synchronize(time)` seeks the active looping clip within `[0, duration)` and
cancels any crossfade. Invalid/nonfinite/out-of-range times or non-looping clips return false
without mutation. `Update(0)` then returns the synchronized pose with zero root motion; a later
positive update extracts only displacement from the new clock. Seeking does not produce gameplay
events or character movement. An explicit consumer may use the Foundation-only
[`Animation SyncGroup`](../Animation/README.md) for marker-aligned sample times; Runtime does not
acquire an implicit Animation dependency. Synchronize/Play/Update remain caller-serialized. This
is a visual clock operation, not a motor/controller movement request.

An explicit CPU character consumer can link the optional Foundation-only
[`CharacterPoseRuntime`](../Animation/README.md) with Runtime. It consumes complete synchronized
TRS poses, owns visible inertial history/interruption policy, evaluates CPU hierarchy/inverse-bind
matrices, and returns in-place joints plus a palette for `SkinningPalette::Upload`. Runtime does not
link Animation implicitly. Authored world displacement remains separate from visual correction.
`animation.v2_m8_character_motor_integration` exercises compressed Idle/Walk/Run, interruptions,
teleport/reactivation reset and repeatable motor/palette consumption; GPU upload, clip-root-curve
extraction and production state/event integration remain separate gates.

`AudioEngine` enforces a hard voice limit, routes events through named buses, and acquires a
reference in `ResidencyTracker` for every active voice. Stopping one of several voices cannot
unload their shared clip. The `streaming` event bit is preserved for a MiniAudio/platform adapter;
this layer deliberately performs no device I/O. The optional higher-level
[AudioPlayback](../AudioPlayback/README.md) now owns the explicit event-to-existing-PCM-mixer/output
composition, natural completion/reference release and sampled room attenuation; Runtime has no reverse
dependency. Master gain applies once for Master-routed events. Its
✅ [native CPU validation](../../Tests/AudioPlayback/audio-playback-validation.md) passed both selected Linux client link modes; physical
sound, DSP/spatialization, compressed streaming audio and full V2-M9 remain open.

`ParticleSystem` uses separate position, velocity, age, and lifetime arrays with bounded capacity.
Sprite, mesh, and trail renderer kinds share this CPU simulation contract; GPU simulation and draw
expansion can consume the same spawn data without changing gameplay ownership. `PositionSnapshot()`
returns an owning copy of current live positions in simulation order, so render extraction does not
retain private SoA pointers. Snapshot, Spawn and Update remain serialized on the simulation thread.

Decoded video producers submit texture identities to a bounded `VideoPlayer` queue. `Tick()` only
examines already decoded frames, drops superseded frames against the audio clock, and publishes a
`VideoTexture()` identity usable by UI or materials, so gameplay never waits for decode. Seeking
flushes queued frames and rejects stale timestamps; subtitle selection uses the same clock. A
platform hardware decoder owns its worker and texture allocation outside this synchronous queue,
and video audio is expected to enter `AudioEngine`, making that audio clock the A/V sync authority.

Configure with `-DNEXORA_ENABLE_PRESENTATION=OFF` to omit the complete M9 implementation. The
disabled configuration exposes `NEXORA_PRESENTATION_ENABLED=0` and runs only the feature-strip
gate, supporting dedicated/headless builds without Animation, Audio, VFX, or Media code.

The standard locomotion branch uses current planar intent plus vertical jump/gravity state and
explicit current external velocity. Previous resolved X/Z velocity remains a movement diagnostic;
it is not added to the next command. Held walking stays at 5 units/second (sprint 8), direction
changes do not retain the old planar component, and releasing input/external planar velocity stops
that component. The authored root-authority branch retains its separate displacement contract.
✅ The fixed-speed/release/external-velocity regression passed selected Linux native acceptance
with the character prediction integration below.

The optional [NetworkIntegration bridge](../NetworkIntegration/README.md) stages complete character
state plus bounded pending inputs for actual Motor/controller prediction and authoritative replay.
It uses the same caller-owned immutable collision snapshot and explicit readiness, without adding
Runtime-to-Network linkage or claiming whole-world rollback. Its [native validation](../../Tests/Runtime/character-prediction-validation.md)
passed ✅ in the selected Linux client profiles.

## V1-M8 gameplay simulation

Equal-distance `PhysicsWorld::Raycast` hits select the lower body ID, independent of unordered
insertion; batch queries share this policy. The optional Editor Play embedding binds bounded
owning local collider bounds to entity IDs, prepares conservative AABBs from current exact affine
World matrices and returns copied V3 hits. This application adapter performs CPU queries without
rigid-body stepping or a Jolt/backend acceptance claim; see
[Play collider contract](../../Apps/Editor/README.md#play-cpu-collider-queries).

`GameplaySimulation.h` is the public, backend-neutral boundary for Physics → Character → Navigation → AI. `PhysicsWorld` provides authoritative immediate and batch queries without exposing Jolt types. The standard motor owns desired locomotion, gravity, root motion, and external velocity; `CharacterController` owns collision resolution, ground snap, stepping, crouch clearance, and teleport semantics. Every result reports requested and actual motion separately. The portable motor position is a feet origin; ground snap sweeps downward from above the previous/candidate feet to the contact plane, avoiding the zero-distance inside-AABB ray that previously let gravity penetrate the floor. Centered rendering capsules add half their current height to this origin. Objects are synchronous and caller-owned; none are thread-safe.

`CharacterRootMotionDriven` explicitly selects authored displacement authority for a motor tick.
The requested motion is `root_motion + external_velocity * seconds`, in world axes. This mode
ignores planar/jump commands and gravity, and does not feed last tick's resolved velocity back into
movement. The controller still resolves collisions and ground/step behavior; reported velocity is
actual resolved displacement divided by the tick. Finite validation is transactional. Gameplay must
provide vertical motion when needed and select this mode explicitly; the default locomotion mode
retains its existing behavior. Clearing/changing motion authority and momentum on a mode switch is
caller policy. A zero authored displacement with zero external velocity produces no inertial drift
in an empty world; ground snap can still resolve contact.

Horizontal obstacle probes begin 1e-6 world units above the feet, so contact with the supporting
AABB floor/step top does not create a zero-distance obstacle and an artificial upward step.
Bounded step attempts and downward ground snap retain placement authority.

`StandardCharacterMotor::TickRootMotion` adds explicit optional-result authored authority. Valid
zero motion is a value; invalid math is nullopt. Requested/results, ground correction, positions
and velocities validate before publishing actor or motor state, including finite-input position
overflow. The existing flag-driven Tick delegates its ready root-authority path to it and retains
its return convention. The new higher-level [AnimationIntegration owner](../AnimationIntegration/README.md)
uses that refusal channel to keep animation time, pose history and actor movement transactional.
It links Runtime and Animation without adding a Runtime reverse dependency. Its frozen-window
hold/resume, collision, seek and replay cases passed ✅ [selected Linux manual native validation](../../Tests/Runtime/warped-character-runtime-validation.md).


`Move()`/`Teleport()` also take a caller-supplied `ground_ready`/`destination_ready` readiness flag and report `CharacterGroundState::StreamingPending` when it is false: locomotion, gravity accrual, and ground snap/step evaluation are all suspended and the character holds its current position instead of free-falling through geometry that has not streamed in, per the V1-M10 large-world streaming contract. This header stays independent of `LargeWorld.h` by design (either can be stripped without the other), so the readiness flag is the full extent of the contract here; a caller that wants the M10 `StreamingManager` to drive it is expected to pin the character's cells with `SetOccupied()` and query `Status(cell)->residency == Residency::Full` itself — declaring the character a high-priority streaming source and any automatic bridging between the two systems is gameplay/application-layer wiring this foundation does not provide.

The separate AI/Core-only [cooked triangle streamer](../AI/README.md#cooked-triangle-navmesh-streaming-reference)
adds a polygon-surface reference accepted in the selected Linux matrix. The higher-level cell owner
below supplies Runtime residency/pin admission; the older point-graph API retains its independent
ownership.

`NavigationWorld` owns streamed tiles and invalidates paths by generation when a tile unloads. It only returns a desired velocity and never receives a `World` or writable `Transform`. The AI foundation uses fixed typed blackboard slots, a compact shared behavior program with per-tick deterministic traces, and a stimulus query with an explicit work/result budget. Configure with `-DNEXORA_ENABLE_GAMEPLAY_SIMULATION=OFF -DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF` to strip this implementation and run the feature-strip gate. The enabled test validates batched physics queries, ground/wall resolution, teleport, streaming-pending hold/resume, cross-tile navigation and stale-path invalidation, blackboard typing, behavior execution, and perception budgets.

V2-M7's optional `NexoraAIIntegration::IntentAdapter` is a higher-level module that maps AI desired
XZ direction and speed into Runtime's requested horizontal motion. It rejects non-finite direction
components, invalid speeds, and any projection whose components or planar magnitude overflow, and maps `Disabled` to a zero-motion hold. Runtime retains motor
clamping and character ownership; the adapter runs synchronously and owns no state. It requires both
`NEXORA_ENABLE_AI_RUNTIME_BRIDGE` and `NEXORA_ENABLE_GAMEPLAY_SIMULATION`, and is not linked into
`NexoraRuntime` itself.

With Large World also enabled, optional AIIntegration provides
`ai::integration::NavMeshCellStreamer`. The host owns it and supplies actual StreamingManager
residency and occupied footprints to request/retire cooked navigation through Core jobs.
Runtime does not acquire an AI dependency. The host updates its manager before the adapter
and retains Full-resource/collision/motor authority; navigation readiness is separate.
Use the adapter's demand-aware Locate/Resolve gates for retired or quota-excluded cells. See
[the integration contract](../AIIntegration/README.md) and
[selected Linux native acceptance](../../Tests/Runtime/navmesh-cell-streaming-validation.md).
The optional AIIntegration [surface character follower](../AIIntegration/README.md#owning-surface-to-character-follower)
now owns corridor consumption through the actual StandardCharacterMotor/controller, preserving
current navigation/demand admission, separately supplied collision readiness and actual-position
progress. It does not add a Runtime dependency on AI or replace host motion/physics authority.
Root-motion and typed gameplay action execution remain separate owners. ✅
[Actual Core/file/collision/follower tests](../../Tests/Runtime/navmesh-character-follower-validation.md)
passed both selected Linux client modes at `63ddb3d0` in [manual Action 47332033079](https://github.com/jimlee1972/Nexora/actions/runs/47332033079);
the full selected four-profile matrix passed 216 cases with zero skips/failures/errors.

Large World `Bounds` exports its existing out-of-line operations for optional module callers in
Modular builds; the layout and calculations remain unchanged.

## V1-M7 input, UI, and localization runtime

`InputUi.h` is the device-neutral input and UI boundary; unlike M8-M12 it has no feature-strip
switch and always compiles into `NexoraRuntime`. `InputSystem` lets keyboard, mouse, gamepad, and
touch devices contribute to one user in the same frame, keyed by `(device kind, device id)`
ownership, and rejects a duplicate `sequence` so a platform backend can safely redeliver an event
without double-counting it; `PointerId` stays stable across an individual touch's down/move/up
events. `ActionMap` evaluates named actions from bound raw controls without engine code depending
on concrete device layouts.

`UIDocument` composes a parent/anchor `RectTransform` tree and dispatches pointer input through
explicit capture → target → bubble phases; `CapturePointer` gives one element exclusive routing
for a pointer until released, and `UIRouter` orders multiple documents by priority. `VirtualizedListModel`
keeps only the visible window plus overscan realized regardless of total item count.
`LocalizationTable::Resolve` checks the active locale first, then falls back to a configurable
fallback locale (`SetFallbackLocale`, default `"en"`) before returning the raw key, and
`RefreshLocalization` only re-resolves element text when its generation counter has advanced, so a
disabled document can defer localization work until it is shown again.

`TextEditBuffer` validates UTF-8 on every mutation and indexes IME composition ranges by
**code-point**, not grapheme-cluster, boundaries — a deliberate scope limit, not an oversight;
composing/committing/undoing text never exposes a byte offset that splits a multi-byte code point.
The enabled test (`runtime.v1_m7_input_ui_localization`) covers simultaneous multi-device input
and duplicate-sequence rejection, capture/target/bubble dispatch and pointer capture exclusivity,
list virtualization at scale, locale switching and fallback-locale resolution, disabled-document
localization refresh, logical-resolution independence, UTF-8 IME composition/undo and invalid-UTF-8
rejection, and a 10,000-event input routing performance baseline.

The optional [RuntimeText adapter](../RuntimeText/README.md) now provides actual HarfBuzz/FreeType
single-run shaping and owning Presentation packets for already-localized document Labels/Buttons.
Its enabled backend and target rendering await manual acceptance. It is OFF by default and keeps
Runtime free of a reverse dependency; paragraph bidi/fallback/style-layout gates remain open.

## V1-M4 scene vertical slice

`World` owns scenes and their entities. Entity identifiers remain stable across scene
serialization, and snapshots use the versioned `NEXORA_SCENE` text schema. Loading validates the
complete snapshot before publishing it; malformed versions, duplicate IDs, invalid transforms,
and IDs already owned by the destination world are rejected without partially adding a scene.
An entity count larger than the snapshot text could possibly hold (an entity record needs at least 25
characters in version 1, 39 in version 2, and 41 in version 3) is rejected before any allocation, and the up-front
reservation is capped at a small constant, so a hostile snapshot cannot make the loader throw or
reserve memory proportional to a claimed count.
Double-precision world transforms provide the large-coordinate foundation.

`World::SceneRecords()` borrows all scene records in storage order on the
owner thread, including inactive and unloaded records. Any World mutation
ends the borrow. The controlled Player uses it to cover logical scenes that
gameplay modules create independently of the package catalog.

`World::SaveScene(scene, max_bytes)` synchronously returns an owning snapshot only when its complete
serialized output fits the caller's byte cap. Missing, unloading/unloaded scenes, stream failures
and exceeded caps return `nullopt`, never partial bytes. The writer checks remaining capacity before
each append and preflights the escaped quoted scene-name size before invoking `std::quoted`, which
may allocate a formatter-owned temporary. The cap bounds logical output bytes, not string capacity,
total formatter/allocator memory or process RSS. Callers apply their own entity/count and metadata
budgets; Runtime does not impose the Editor capture's 100,000-entity or 64-MiB policy.

The legacy `SaveScene(scene)` delegates with the maximum `size_t` cap to the same production
serializer. Both paths preserve schema 3, classic locale, 17-digit numeric precision, quoted names,
entity storage order and full-width IDs; this overload adds no persistence migration. Serialization
is read-only, performs no IO/publication, and requires serialized access on the World's owning
thread like other World calls. Returned bytes retain no scene/entity borrow and survive mutation or
destruction of the source World. Successful serialization grants no Editor workspace access,
recovery or publication authority and does not establish an authoring revision.

`runtime::Transform` is one component holding a position, a rotation stored as a unit quaternion
(`qx, qy, qz, qw`, identity by default), and a per-axis scale (`sx, sy, sz`, one by default), following
the Unity and Unreal convention of a single transform with possibly non-uniform scale. Euler angles
are an Editor presentation and are not stored here. Negative scale mirrors an axis; a zero scale, a
non-finite value, or a zero-length quaternion is invalid (`IsValidTransform`). Every transform that
reaches a `World` is validated and its quaternion normalized (`NormalizedTransform`): a
`WorldCommandBuffer` containing an invalid transform is rejected whole before anything changes,
`GameWorld::SpawnEntity` throws `std::invalid_argument`, and a snapshot with an invalid transform is
rejected. Snapshots are written as `NEXORA_SCENE 3`, whose entity record is the ID, the parent ID,
the position, the rotation, and the scale, followed by the components. `NEXORA_SCENE 2` (no parent)
and `NEXORA_SCENE 1` (position only) remain readable: their entities load as roots, version 1 with
identity rotation and unit scale, and either is upgraded to version 3 the next time it is saved. The
text is written and read in the classic locale. Writers that own only the position (the Zig/C
`write_component` bridge and a character controller's per-tick synchronization) use `WithPosition` and
therefore keep the entity's rotation and scale.

Scenes enter `LoadedInactive`, may transition to `Active`, and unload through `Unloading` before
their entity storage is released by `EndFrame`. Persistent scenes reject unload requests. An editor
world can be copied into an isolated play world without changing stable IDs or active scene state.

`SystemScheduler::Compile` resolves names and caches the execution order until a successful
`Add`. `Execute` compiles on demand. Missing dependencies and cycles cache an invalid result
and prevent all callbacks. Forward references retain registration-pass ordering. Recursive
execution and registration during dispatch return false. The cache stores only indices.
Each execution receives the current world and a fresh command buffer. Systems enqueue
structural writes in a `WorldCommandBuffer`; validation and application occur after all systems,
so iteration never invalidates entity storage. The scheduler is synchronous and belongs to its
calling thread. `World`, returned entity references, and command buffers are not thread-safe;
entity references remain valid only until that scene's entity vector is structurally changed.

`RenderSceneFrame` performs read-only extraction across all active additive scenes. A frame is
rejected unless it finds a camera, a light, and at least one mesh with a material/shader; otherwise
it submits Shadow, Forward+ light-culling/draw, PostProcess, and Present RenderGraph passes.
`NEXORA_ENABLE_SCENE_RENDERING=OFF` compiles the
same data/scene lifecycle and serialization contracts while stripping presentation submission.
The `runtime.v1_m4_vertical_slice` test covers the complete data-to-render path, malformed input,
dependency cycles, safe unload, deterministic save/load, and a 10,000-entity time/size baseline.

### Entity hierarchy

Entities form a hierarchy following Unity's conventions ([plan](../../Roadmap/en/Entity_Parenting_Plan.md)).
`Entity::parent` is 0 for a root, and `Entity::transform` is **local**: relative to the parent, or
the world pose for a root. A parent and its child are always in the same scene and the hierarchy is
acyclic. Siblings (the children of one parent, or the roots of a scene) are ordered by their scene storage
order, which snapshots keep. `SiblingIndex` reads an entity's position and
`WorldCommandBuffer::SetSiblingIndex` moves it, clamping past the end, like Unity's
Get/SetSiblingIndex. A reparent makes the entity its new parent's last child. Both move the entity
within the scene storage, a structural change that invalidates entity references like creation and
destruction do. A child may still be stored before its parent; only the order among siblings is
meaningful.

- Reads: `World::Parent` (nullopt for a missing entity), `Children` (direct children in storage
  order), `Subtree` (the entity first, every parent before its children), `WorldTransform`, and
  `WorldMatrix`. `WorldTransform` takes its position from the exact matrix origin, including deep
  rotated, mirrored, and nonuniform ancestry. Its composed rotation and component-wise scale
  remain a TRS approximation when the affine linear part cannot be represented by those values;
  it is not a matrix decomposition or a nearest-TRS fit. `WorldMatrix` (column-major 4x4, `ToMatrix`
  per level) is always exact and is what rendering consumes (see "Render sync" below).
  `ComposeTransforms` and `RelativeTransform` are the public TRS building blocks.
- Writes: `WorldCommandBuffer::SetParent(entity, parent, keep_world = true)`, with parent 0 to
  detach. `keep_world` is Unity's `worldPositionStays`: the local transform is recomputed so the
  entity does not move; with `false` the local values are kept and the entity moves with its new
  parent. Self-parenting, a parent that is the entity's own descendant, a missing parent, and a parent
  in another scene are rejected. Under shear, keep-world reparenting uses each ancestor's local
  inverse to preserve the exact origin; rotation/scale retain the existing TRS approximation.
  `runtime.entity_parenting` checks closed-form three-level mirrored origins and save/load.
- Batches are validated against the hierarchy as the earlier commands of the same batch leave it, so
  "detach, then destroy the old parent" is valid while "destroy the parent, then move the child" is
  rejected whole, with nothing applied. A keep-world reparent whose re-expressed local transform is
  not representable (two valid but extreme poses can overflow) also rejects the whole batch: such a
  batch is rehearsed on a scratch copy of the world first and applied only if the rehearsal succeeds,
  so a rejected batch never touches the world's storage and borrowed entity references stay valid.
- `DestroyEntity` destroys the entity and every descendant, as in Unity and Unreal.
  `WorldCommandBuffer::LastDestroyed` lists every entity removed by the last successful `Apply`, so
  owners of per-entity state (such as `GameWorld`'s physics, audio, and character bindings) can release
  it for cascaded descendants too.
- Loading a snapshot rejects a parent outside the snapshot, a self-parent, and any cycle, without
  partially adding the scene. Hierarchy validation, `Subtree`, and cascading destruction are linear in
  the scene size, so one long chain cannot make loading or destroying quadratic.
- `Entity::parent`, like `Entity::transform`, is a plain field: writing it directly through
  `World::CreateEntity`'s reference bypasses all of the validation above and is reserved for code
  that maintains the invariants itself. Traversal stays bounded even on a hierarchy corrupted that
  way: `Subtree` tracks visited entities, `WorldTransform`/`WorldMatrix` walks are step-limited and
  then report failure, and validating a `SetParent` rejects the batch when the new parent's ancestor
  chain is dangling or cyclic.

A character controller may sit under a parent, as Unity's CharacterController on a child does. It
works in world space, using the exact `WorldMatrix` translation, since the world TRS is only
approximate under a sheared hierarchy.

- `SetCharacter` starts the controller at the entity's world position.
- Each `TickCharacter` starts from the transform's current world position, so a moved parent (a
  moving platform) carries the character and keeps its ground contact. A keep-world reparent does
  too.
- When something else changed both the local and the world position, the tick treats it as a
  teleport, with `CharacterController::Teleport` semantics: no ground and the velocity reset.
- The new world position is mapped back through the inverse of the parent's matrix, so only the
  local position changes.
- The tick runs on a copy of the controller state and commits only after the transform is stored;
  a move that cannot be stored changes neither.

### Render sync

`RenderSceneSync` (`RenderSync.h`) is the hierarchy's only path into the renderer: it mirrors the
mesh renderers of a `World`'s active scenes into a `renderer::GPUScene`, one GPU object per entity.

- Each object's transform is the entity's exact `WorldMatrix`, converted by `ToRenderMatrix` to the
  renderer's (row, column) `math::Matrix4`, so shear under non-uniformly scaled parents survives.
  `TransformBounds` bounds what the GPU actually draws: it applies the uploaded float matrix,
  scales the mesh's local sphere by that matrix's spectral norm (its largest stretch), and pads the
  radius by the worst-case float evaluation error of the shader's sums, so the bounds stay
  conservative under shear, coefficient narrowing, and large translations that cancel a far-off
  mesh center. That error bound holds only without overflow, so when an intermediate float sum
  could overflow (even with a finite result) the radius is infinite and the sync rejects the
  object.
- The caller's `RenderResourceResolver` maps a `MeshComponent` to resource indices and local bounds;
  returning nullopt (an asset that is not resident) keeps the entity out of the GPU scene.
- `Sync` creates objects for new mesh renderers, writes only the transform, bounds, or resources that
  changed, and destroys the objects of entities that were destroyed (including cascaded
  descendants), lost their mesh renderer, left an active scene, or became unrepresentable (a pose
  that overflows float, or a parent cycle written directly into `Entity::parent`). Visibility and
  LOD belong to other systems and are never overwritten after creation. An object destroyed behind
  the sync's back is mirrored again.
- World matrices are memoized per call (bit-identical to `WorldMatrix`). A walk up a parent chain
  fails as soon as it revisits an entity (a cycle written directly into `Entity::parent`), and
  entities on a failed walk are remembered as such, so a sync is linear in the entity count even on
  deep chains, one large corrupted cycle, or many small ones. Destruction runs in entity-id order, keeping GPU slot reuse
  deterministic.
- Ownership and threading: the sync owns only the objects it created and hands `retire_fence` to
  `GPUScene::Destroy`. GPU handles carry no scene identity, so while a sync owns objects it is bound
  to the `GPUScene::InstanceId` of the scene holding them: `Sync`, `RenderFrame`, and `Release`
  refuse any other scene (nullopt or `false`, with nothing touched), including a scene rebuilt at
  the same address or the same scene after `Clear()`. Moving the bound scene keeps the binding.
  `Release` destroys every object and unbinds; `Abandon` forgets them without touching any scene,
  for when the bound scene was destroyed or cleared. The sync cannot be copied or move-assigned (either would
  duplicate or silently drop ownership); move construction hands the objects over. Destroying a
  sync that still owns objects leaves them in the scene, so release it first. The sync, the
  `World`, and the `GPUScene` are externally synchronized on one thread, like the `GPUScene` itself.
- `CameraView` builds a camera entity's view the way Unity's Camera does: the position comes from
  its exact world matrix and the orientation from its world rotation (the product of the chain's
  rotations), so a camera under a moving or turning parent follows it while a non-uniformly or
  negatively scaled parent neither skews nor flips the view. Nexora is right-handed, so the camera
  looks down its local -Z. The projection uses `CameraComponent`'s vertical field of view and clip
  planes with `[0, 1]` depth, validated as the floats the renderer uses (a field of view that rounds
  to 180 or a near plane that rounds to 0 is rejected). The far plane culls through the frustum, so
  the view sets no radial distance limit that would cut off the frustum's far corners. Invalid
  camera data or a bad aspect ratio produce no view.
- `RenderSceneSync::RenderFrame` always syncs, then renders the GPU scene through the world's first
  camera: `BuildGPUDrivenCommands` culls by frustum and distance, and only the kept objects reach
  `ExecuteSceneFrame`. It needs a camera and a light, like `RenderSceneFrame`; a frame in which
  everything is culled still clears its targets. Upload extraction and `GPUScene::CommitFrame` stay
  with the caller that owns the GPU buffers. No application uses it yet; the Showcase keeps
  `RenderSceneFrame`, whose evidence counts every mesh renderer.

Limits: `PlaySession` apply-back copies transforms only and reports a conflict for an entity whose
parent changed during play. Core PhysicsWorld does not infer entity transforms automatically;
the optional Editor Play collider adapter prepares current exact World matrices explicitly.
Rendering consumes transforms through `RenderSceneSync`.

Gameplay modules reach the hierarchy through component wires in `nexora/nexora.h`, read and written
with `read_component`/`write_component`:
- `"Nexora.Transform"`: three doubles holding the local position. A write keeps rotation and scale.
- `"Nexora.TransformV2"` (`NexoraTransformV2`): the full local transform. A write is validated and
  normalized; an invalid one is rejected and leaves the entity unchanged.
- `"Nexora.WorldTransform"`: the same layout for the world pose. It is read only and lossy under
  shear, like `WorldTransform`.
- `"Nexora.Parent"` (`NexoraParent`): the parent id, 0 for a root. A write reparents through
  `GameWorld::SetParent`, with all of its rejections. `keep_local == 0` keeps the world pose
  (Unity's default); non-zero keeps the local values.

`ReadGameplayComponent`/`WriteGameplayComponent` in `GameplayHostBridge.h` implement every wire
once. The V2 bridge and the V3 Showcase host both call them, so the two cannot drift. The V3 host
used to reset rotation and scale on a position write, a defect the shared path removes.
The same functions also accept a borrowed `runtime::World`, so an embedding Editor can serve
an isolated PlaySession clone without constructing a second GameWorld or duplicating wire decoding.
Calls are serialized on the World's owner thread, reads copy into caller-owned buffers, and writes
use the same atomic WorldCommandBuffer validation as GameWorld. No Entity pointer escapes or
survives a write. Stop/module teardown must end callbacks before the clone is destroyed. The V2
host table and stable C wire layouts are unchanged; a V3 module adapter remains embedding-owned.


## Zig gameplay bridge

`GameplayModuleHost::SupportsFixedUpdate` reports the loaded module's advertised optional fixed
callback without invoking it, under the same mutex as load/unload. Embedders can tick a module
that only has per-frame Update without interpreting an absent fixed callback as a runtime failure.

`GameplayModuleHost` executes the versioned `NexoraGameModuleV3` C ABI while the V1 and V2 layouts
remain declared for source compatibility. V3 separates state creation/destruction from
`on_start`/`on_stop`, makes update failures observable through `NexoraGameplayResult`, adds an
optional fixed-update callback guarded by a capability bit, and exposes host/module capability
masks. It validates the host and
module structure sizes, ABI version, and required callbacks before initialization. Update, reload,
and unload operations are serialized; a replacement module is initialized before the active module
is shut down, and a rejected replacement leaves the active module running.

`GameplayModuleHost::Inspect` opens an authorized candidate and negotiates that same V3 table
without create/start/update/stop/destroy or a host/World borrow. The platform library initializer
and loader can execute, so inspection is not a sandbox. It is synchronous table admission only;
the library is closed before return and actual gameplay/device acceptance remains separate.

The host table exposes size-checked component reads/writes, logging, and an explicitly paired host
allocator. Every allocation and matching deallocation carries the same `NexoraAllocationOwner`;
gameplay state uses `NEXORA_ALLOCATION_OWNER_GAMEPLAY_STATE`, while migration scratch storage is
reserved for `NEXORA_ALLOCATION_OWNER_STATE_MIGRATION`. The allocating host owns the allocator and
the module owns the returned block until it returns that exact pointer, size, alignment, and tag.
A module may retain the table only from successful `create` until `destroy`; the table and module
state are invalid immediately after `destroy`. Lifecycle and update calls are serialized but run
on whichever caller thread entered `GameplayModuleHost`; callbacks must not re-enter the same host
or retain borrowed component buffers. The Zig module allocates its state through the host and
returns the exact allocation during `destroy`, so allocation ownership never crosses the C ABI
implicitly and reload candidates have independent state. No exception crosses the C ABI; every
fallible callback reports a `NexoraGameplayResult`, and an update failure does not implicitly
unload the active module. Event delivery remains a future additive capability.
Modules may additionally provide paired state save/load callbacks and STATE_MIGRATION. Reload
requires both callbacks/capability on both generations, closes new registered dispatch, drains the
embedding barrier and all `WorkLease` owners, then captures state. Missing migration reports
`ReloadFailure::RestartRequired`, keeps the old generation and does not silently reset it. Zero,
inconsistent or greater-than-1-MiB state rejects before candidate creation. The typed Zig SDK's
[NXGS codec](../../Tools/Zig/README.md#typed-reload-state) adds explicit versioned data, deterministic
query/write hooks and bounds without changing the existing V3 wire table.

Each generation owns a stable host-table allocation through module destruction and library
finalizers, including raw consumers that retain the table pointer. Reload creates and restores the
candidate before `on_start`, so start can reuse restored scene/entity handles. Descriptor, save,
initialization and restoration failures keep the active module alive. Failed start is followed by
destroy without stop. `GetReloadFailure` reports the last replacement failure separately from
update/fixed-update failures; success clears both. C++ consumers rebuild for these API/lifetime
changes; constructing the C++ owner may fail to allocate its shared work registry.
The owned table advertises at most its actual known allocation size, including after a transaction
supplies a candidate host. An older negotiated prefix stays its original size; an oversized future
suffix cannot be copied through this by-value C++ boundary and is not falsely advertised.

The trusted [controlled Player](../../Apps/ProjectPlayer/README.md) can call
`ReloadForCheckpoint` for each of up to 32 ordered replacements. This module-state-only
operation accepts the complete capture guard group with no other transaction
hooks. The guard brackets both save calls after quiescence. On success the
caller owns the same bytes passed to the candidate. Failure preserves the
previous output. `LoadReplacement` on a fresh module-state-only host uses
those bytes for create, import and start in that order. Successful activation
publishes the supplied generation (2 through 33) and opens its work gate. The original
two-argument overload retains its generation-two behavior. The Player later imports
the current checkpoint into this generation. Invalid handoffs, import or
startup failure leave the fresh host unloaded. Neither operation changes
the V3 wire table or the strict transaction contract. Candidate callbacks
still own their external effects. Native lifecycle verification is pending.

A transaction may add host-only `RELOAD_CANDIDATE` after staging its unpublished context. Before
candidate creation Runtime then requires module-only `RELOAD_LIFECYCLE` on both generations;
absence rolls back staging and reports restart required without creating a candidate. This opt-in
does not change legacy embeddings or any V3 wire layout. The typed SDK uses preparation/restore/
reloaded instead of fresh init/start in this mode; see its lifecycle and partial-failure ownership
contract. The bit is not for initial Play. It supplies no World/service isolation or save-side-effect
guard by itself; the embedding still owns those admission and quiescence boundaries.

On macOS, strict dynamic owners reject known dyld-pinned TLS/Objective-C images before initial
creation, or report restart required before staging a replacement. No host/context is handed to
an initially rejected image. Embedders must not independently retain loader handles; static-loader
callers own their code lifetime. This admission rule is scoped to the strict overload: legacy
module-state-only constructors retain their existing loading/reload behavior. The SDK's macOS
library entry uses Zig's message-and-trap panic namespace to avoid the default handler's implicit
TLS while retaining runtime safety checks and fatal panic behavior. Authored TLS/Objective-C code
is not made unloadable by that handler. Module cleanup remains explicit in destroy; modules must
not retain host pointers for delayed thread/process-exit callbacks.

World/resource embeddings use the strict three-argument constructor with `ReloadTransaction`.
All four nonthrowing hooks are required; absent isolation reports restart required. `begin` stages
unpublished World/resource state and may replace the candidate host context/services; rollback
must handle partial begin and is called after candidate destroy. Successful candidate start is
followed by `retire`, which quarantines old Stop/Destroy and library-finalizer effects so they cannot
delete transferred Play-owned objects. `commit` then publishes the candidate and releases retired
state. Commit/retire are infallible publication operations; every allocation/admission they need
must finish before final candidate validation is accepted. Hook/context/service owners outlive all module callbacks. A host that exposes
native audio/window/storage or other external effects must stage or reject those effects; a World
snapshot alone does not roll them back. All readers are drained before staging and no candidate
state may escape before commit. Runtime does not infer or copy opaque embedding service storage.
The older constructors preserve the original module-state-only contract for existing consumers;
they do not promise rollback of arbitrary host/World/resource side effects. The Editor integration
must use the strict constructor; that integrated workflow remains ED-WF-05 acceptance work.

`ReloadTransaction` also accepts an optional all-or-none `capture_begin` / `capture_valid` /
`capture_end` group. A partial group rejects before closing dispatch or calling save. After the
actual barrier and work leases drain, begin protects live host writes before either state-size
query or state write. End runs after partial begin, rejected/oversized/inconsistent state, or
allocation failure, and before candidate begin or work resumes. Valid rejects a module that
ignores a host-side-effect error and still returns a well-formed state blob. The embedding owns
write rejection/staging, violation tracking and restoration of its host's access; these hooks
alone cannot roll back arbitrary module-memory mutations or sandbox native code. Existing
transactions with no capture group retain their prior contract. An optional `validate` hook
rejects staged service errors after candidate start and before retirement; candidate destroy,
library finalizers and rollback still execute against unpublished state. Final validation may
perform fallible CPU/native frame preparation and catch failures before returning false. This
admits the unpublished candidate; it does not publish its World/services to gameplay readers.
Descriptor spans are borrowed only inside the hook; the embedding's native owner must copy or
retain the admitted frame resources through submission/fences. Retire/commit use the already
prepared owners without allocation. Every hook is nonthrowing and must not re-enter the serialized
host, including generation/stat queries. See [the Editor embedding](../../Apps/Editor/README.md)
for its single owning GUI submission. This additive C++ hook layout requires consumer rebuilds
and does not change C/Zig ABI tables.

The synchronous `GameplayModuleHost::ProbeState()` uses the same bounded
two-call `save_state` path as reload. It closes dispatch, drains registered
work and reopens the same generation on success or failure. Release all work
leases held by the caller before probing. Strict hosts must supply the complete
capture group. The probe never creates a candidate, calls `load_state`, changes
reload statistics or publishes serialized bytes. It reports the byte count
and a 64-bit FNV-1a fingerprint for 1 byte through 1 MiB of migration state.
An absent module, missing migration capability and failed capture have distinct
statuses. This change detector provides no authenticity guarantee. Save callbacks
must produce stable bytes without pointers, uninitialized padding or side effects.
A module can only attest to fields it serializes. The C and Zig ABI tables are unchanged.

Strict dynamic reload also requires a distinct loader identity: publish each candidate under a
unique generation filename. Reopening the active DLL/shared-object handle rejects before calling
its loader/create, so failed replacement cannot overwrite the old generation's module globals.
The path overloads discover platform-named modules and own each loaded library as one monotonically
numbered generation. Before capturing state, the host closes registered dispatch and invokes the
configured quiescence barrier while lifecycle serialization is held. The embedding drains/pumps
every job and deferred callback that can enter that generation, and the host waits for all
registered work leases. Only after that barrier, candidate admission, `on_stop`, and `destroy`
does the host release the old `LoadLibrary`/`dlopen` handle. Unload drains work before stop/destroy, so
shutdown racing a reload is serialized and cannot release callable code. Static function-pointer
loads remain supported for monolithic/Shipping consumers, but a dynamically owned generation may
only be replaced by another dynamically owned generation. `Generation()` and `GetReloadStats()`
expose the active generation, successful reload count, migrated bytes, and wall-clock reload
duration for diagnostics and profiler integration. Dynamic path reloads first require consecutive stable file-size and write-time samples, so a linker copy cannot be opened halfway through publication. `GetFailureState()` records the callback kind, ABI result, and generation for the latest variable/fixed-update failure; failures remain observable without implicitly unloading state and a successful transactional reload clears the prior generation's failure.

`AcquireWork(expected_generation)` registers before the callable is submitted, including queued
callbacks, and returns a move-only lease. It rejects stale/closed generations without entering the
lifecycle mutex and may be used while a module callback is active. Retain it until all module code
and callable captures have finished/destructed; it owns no callable or function pointer. The shared
registry remains alive through the final lease release. The owner must stop submitting before
teardown and must never re-enter Update/Reload/Unload from a barrier or leased callback. A barrier
may pump its already registered raw callbacks on their proper owner thread. Failed replacement
reopens the old generation, successful replacement opens the new one; unload keeps it closed.
Generation values are not recycled across unload/load of the same owner.

`Tests/Gameplay/GameplayConformanceVectors.h` is the single lifecycle/update vector set used by the
C++ fake and Zig consumer. The Runtime negative suite rejects a missing loader symbol, ABI and
structure-size mismatches, absent required callbacks, and callback failures. Linux sanitizer gates
are directly runnable with `linux-sanitizers` (AddressSanitizer plus UndefinedBehaviorSanitizer)
and `linux-thread-sanitizer`; TSan is separate because it cannot be combined with ASan.

Configure with `-DNEXORA_ENABLE_ZIG_GAMEPLAY=ON` to compile the minimal Zig GameModule and run the
`gameplay.zig_abi_smoke` test. Zig 0.17.1 is the pinned CI toolchain. This is the first executable
toolchain gate. The Runtime dynamic-generation suite uses real native libraries and covers
discovery, repeated reload, failed restore rollback, job quiescence, and shutdown during a barrier.
The Zig Showcase executable is wired to a Development shared-library artifact; mobile
cross-compilation, and device execution remain required follow-up gates.

Desktop CI builds the same module on Linux, Windows, and macOS. A separate CI smoke matrix also
runs `zig build-obj` for `aarch64-linux-android` and `aarch64-ios`; these checks validate object
generation only and do not claim Android NDK or iOS SDK linking, packaging, or runtime execution.

## Cooked static-project consumption

The asset-pipeline feature now provides owning [cooked mesh, scalar PBR and scene codecs](CookedSceneAssets.md)
and the [StaticView project package consumer](ProjectPackage.md). The separate
[multi-scene package catalog](GameProjectPackage.md) adds explicit startup/catalog identity and
shared immutable scene templates; it does not yet implement live scene transitions. Public schema-1 payloads use explicit
little-endian fields; the existing NXAB envelope requires a little-endian host. The loader validates
bounded framing, hashes, full UUID/dependency closure and mesh resource collisions, then constructs
an isolated Play World with owning typed resources and exact hierarchy matrices. Unknown component
bytes remain preserved and inactive. Failed candidates publish no replacement.

Calls are synchronous; inputs are borrowed only during each call and callers serialize mutations.
Returned resource ownership survives package replacement. Allocation exceptions propagate; invalid
input returns an error. The optional `NEXORA_BUILD_PROJECT_PLAYER` executable consumes real files
through `--verify-package`, without Editor or source assets. Static verification does not imply native
rendering, gameplay loading or application build success. Editor capture, cancellation, generation
checks and output publication remain the export coordinator's responsibility. See
[ADR-0006](../../Roadmap/en/ADR-0006-Cooked-Static-Projects.md).

## V1-M5 asset, cooker, bundle, and residency pipeline

`AssetPipeline.h` is the public, platform-neutral content contract. Authoring identities are
non-zero 128-bit UUIDs, references remain UUID-based after a source file moves, and importers are
selected by normalized source extension. Importers publish a complete `CanonicalAsset` or fail
without modifying the derived-data cache or any active runtime generation.

The cooker keys local derived data by UUID, type, platform, settings, dependencies, and canonical
payload. It emits the versioned `NXAB` runtime blob; deserialization validates the schema, bounds,
and payload content hash before publishing data. Runtime generations consume only these blobs and
bundle metadata—there is no source-path or source-format loading entry point in the runtime store.
The in-memory DDC is intentionally a replaceable local-cache baseline; cache loss never changes
runtime correctness.

`BundleBuilder` lays validated runtime blobs into a contiguous bundle and records UUID, offset,
size, and hash in its manifest. Verification rejects corrupt bytes, overlapping/non-contiguous
entries, duplicate UUIDs, and unsupported blobs. Bundle dependency validation requires every named
dependency to exist, rejects cycles before staging, and can return the complete closed cycle path.
Staging builds an isolated candidate generation and only publishes it on `ActivateStaged()`, so a
failed import, cook, verification, or dependency gate leaves the prior good generation active.
Rollback swaps the active and previous verified generations.

Generation pins are reference-counted. A pin keeps a generation available across activation;
asset residency is separately reference-counted per UUID and generation so old and new bytes can
coexist safely. `ResidentBytes()` exposes the current streaming-memory baseline. Collection never
reclaims the active, previous, staged, pinned, or resident generation. The store is synchronous
and owned by its calling thread; returned blob pointers remain valid until their residency is
released and the generation becomes collectible. No pipeline object is thread-safe.

`DataTable` provides the M5 typed-table foundation: immutable rows after successful build, unique
string primary keys, constant-time indexed lookup, and atomic rejection that retains the previous
good table. Rich schema types and JSON authoring adapters can be layered over this runtime
container without introducing a JSON DOM into gameplay hot loops.

Configure with `-DNEXORA_ENABLE_ASSET_PIPELINE=OFF` to omit the importer, cooker, DDC, bundle,
generation, and DataTable implementation from `NexoraRuntime`. The enabled test covers the full
source-to-import-to-cook-to-bundle-to-runtime path, corrupt data and dependency-cycle failures,
DDC reuse, rollback, generation pinning, residency accounting, DataTable atomicity, and a 10,000
asset performance baseline. The disabled configuration runs a dedicated feature-strip test.

`BundleMount.h` (also gated by `NEXORA_ENABLE_ASSET_PIPELINE`) is the API-M3 bundle-backend
deliverable: `MountBundle(vfs, name, bundle)` verifies the bundle (`BundleBuilder::Verify`), then
writes each asset's raw serialized bytes into a fresh `core::VirtualFileSystem` memory mount at
`<name>://<uuid>.blob`. A caller reads an asset back with the VFS's own `Read`, then
`AssetCooker::Deserialize` -- there is no bundle-specific read API, since the whole point is that a
bundle becomes ordinary, browsable VFS content. It refuses (and leaves no partial mount behind) a
bundle that fails verification, an already-mounted name, or a write failure partway through.

## V1-M6 reflection, plugin host, scene editor, and prefab foundation

`EditorSdk.h` is the public, platform-neutral contract for the tooling half of V1-M6.
`ReflectionRegistry` stores hashed-name `TypeDescriptor`/`FieldDescriptor` metadata and rejects a
duplicate type name or ID; it is deliberately independent of any specific reflected type, rather
than hand-annotating `World`'s existing structs.

`PluginHost` is a real cross-platform dynamic loader (`dlopen`/`dlsym` on Linux and macOS,
`LoadLibraryW`/`GetProcAddress` on Windows), not an in-process descriptor comparison. The required
plugin contract is the single exported C symbol `NexoraPluginAbiVersion()` (see
`Plugins/Example/ExamplePlugin.cpp`, which only includes the public `Nexora/Foundation/BuildInfo.h`
and `Nexora/Foundation/PluginAbi.h` headers). `Load()` resolves that symbol and closes the library
immediately, before resolving or calling anything else, if the symbol is missing or its reported
ABI does not match the host's -- an ABI mismatch never reaches a second engine call, including the
registration step below. Adding a new plugin requires only a manifest and this one exported symbol:
no Engine source changes and no private Engine header.

`ServiceRegistry` is a name-keyed lookup for typed services that plugins and engine subsystems
publish to each other, and `PluginHost` actually connects a loaded plugin to one: a plugin that
additionally exports the optional `NexoraPluginRegister` symbol (also declared in `PluginAbi.h`, as
a plain C function-pointer signature -- the plugin side of the ABI never needs a `Nexora::Runtime`
C++ type such as `ServiceRegistry` itself) gets it called once, after the ABI check passes, with a
callback the plugin uses to publish services into the `ServiceRegistry` passed to `Load()`.
`Plugins/Example/ExamplePlugin.cpp` exports this and registers a real string service, so
`runtime.v1_m6_editor_sdk` proves the full loop -- ABI gate, dynamic load, and registration --
against a built artifact, not a mock. Registration is optional: `Load()` without a `ServiceRegistry`
argument (or a plugin that omits `NexoraPluginRegister`) only proves ABI compatibility, which is a
legitimate plugin on its own. This `ServiceRegistry`/`PluginHost` pair is the real, dynamically-loaded
extension mechanism; the pre-existing in-process `ExtensionRegistry` (`Runtime.h`, from the earlier
M4-M11 contract sweep, exercised by `runtime.v1_m4_m11_contracts`) is a lighter descriptor/ABI-number
bookkeeping structure that predates this milestone and does not itself load anything.

### Qualified native service borrowing

`PluginHost::FindService(id, registry, name)` returns a borrowed service only when
that exact host admission is loaded and the supplied registry's visible owned entry
shares its provider identity. Another host's same numeric ID/name, a manual replacement,
missing/revoked services and empty/NUL-containing/over-256-byte names return null.
Registry copies retain the original weak provider identity; reload gets a new admission
ID, so a retired ID cannot resolve the replacement. Lookup does not publish, mutate
registries, invoke native callbacks or change lifecycle state.

The existing serialized owner-thread, no-reentrancy and release-before-mutation/unload
contract still applies. This query provides neither a lifetime lease nor document/IO
permission, and does not track in-flight service calls. Consumers copy metadata/results
and perform a fresh qualified lookup for each later invocation. Public C++ clients can
use the additive exported method after rebuilding; required C plugin ABI and lifecycle
schemas, class data layout, module graph and serialized formats remain unchanged.
This is a tool-SDK prerequisite, not a completed specialized-tool callback or reference
plugin workflow.

### Cooperative plugin lifecycle

The optional `NexoraPluginGetLifecycleV1` C export adds schema-one shutdown/quiescence callbacks
without changing the required engine ABI or registration signature. The header also compiles as C.
The host checks the required ABI first, then getter return/size/schema/callbacks before registration.
The getter and native initialization must not start work; activation belongs in registration. The
host supplies writable struct capacity; a plugin writes only that capacity and reports its prefix
size. Callbacks/context remain borrowed until native unload. Public C++ SDK consumers rebuild.

All host/registry calls and service access are serialized on one owner thread without reentrancy.
Registration callback/context exist only during the synchronous registration call. The host retains
no registry pointer afterward, so a registry may die before its host. Per admission, at most 64
attempted service callbacks may supply nonempty, valid UTF-8 names of at most 256 bytes and nonnull
service pointers. Duplicate, invalid, oversized, throwing or excess registration rejects the whole
admission; staged services are never visible until registration succeeds. Manual caller services
are preserved. Registry copies share weak owner visibility: disabling the owner hides its services
in every copy, and a later registration may reclaim revoked names.

Consumers must stop their own calls/jobs and release every borrowed service pointer before
`RequestUnload(id)`. The host revokes visibility before calling shutdown; this does not invalidate
an already borrowed pointer safely or replace consumer draining. Shutdown return zero accepts the
request. Quiescence returns one only after all plugin work/calls have ended; zero remains pending.
`PollShutdown()` advances pending entries without waiting, and native unload occurs only after one.
Nonzero shutdown, other quiescence results, or unexpected callback exceptions produce copied
`RestartRequired` diagnostics. Legacy plugins still load, but require restart when disabled. Methods
are idempotent, unknown IDs report `Missing`, and `UnloadAll()` requests shutdown once per entry.

The host destructor requests/polls once and deliberately leaves legacy, failed and still-pending
native mappings resident until process restart. Registration callbacks/contexts are valid only
during their registration call; revoked providers release normally instead of forming unreachable
self-owned cycles. The Runtime providing host code must also survive until restart. There is
no forced unload, in-flight service tracking, permission sandbox, signature verification or arbitrary
native crash isolation. Native plugins must obey the no-throw C boundary and truthful quiescence
contract; containing a C++ exception does not make untrusted in-process code safe.

Each host admits at most 128 lifetime plugin rows, including failed registrations and unloaded
rows; reload does not recycle the quota. Paths are nonempty, NUL-free and at most 32 KiB of bytes.
Windows converts UTF-8 paths to native wide absolute paths; POSIX preserves native path bytes.
`Snapshot()` owns paths, IDs, lifecycle state, observed ABI, callback results and visible service
counts without exposing native handles. `LoadedCount()` counts resident mappings, including pending
and restart-required ones. The cooperative ExamplePlugin and fourteen real compiled fixtures prove
registration, worker quiescence, native destructor events, revocation/copies, Unicode paths, ABI/
schema rejection, errors, rollback and exact budgets; `runtime.plugin_lifecycle_c_abi` uses the public
header from a real C translation unit. [ADR-0007](../../Roadmap/en/ADR-0007-Cooperative-Plugin-Lifecycle.md)
records the decision. The graphical PluginManager and trust/install/recovery policy remain open.

`SceneEditor` composes `World`, `WorldCommandBuffer`, and `UndoStack` (from the M4 vertical slice)
into Create/Modify/Undo operations. `SetTransforms` validates a non-empty unique-ID batch, applies
every transform or none, and records the entire multi-selection edit as one undo operation. Undoing a destroyed entity restores both its component data and
stable ID through the editor's privileged access to `World`; older transform and create undo cards
therefore continue to target the same entity. Destroy cascades to descendants, and undoing it restores
the whole subtree with its parents and local transforms (only when none of those IDs exists again);
if the subtree root's outside parent no longer exists by then, the root is restored as a root at the
world pose it had.
The same history now replays Redo for create, transform, Camera/Light/MeshRenderer, hierarchy edits, and subtree
delete. A new operation discards the undone branch; failed callbacks keep the history cursor in
place. Creation records its parent in the transaction so Redo restores the stable ID and hierarchy.
`CreateMeshEntity` creates one root with a validated/normalized transform and nonzero mesh reference.
Initialization uses one World command buffer before recording creation, so Undo removes the whole
entity and Redo restores the same stable ID, pose, component presence and full-width material ID.
Invalid poses, missing/unloading/unloaded scenes and zero mesh references reject before allocation
or history changes. `CreateEntity` shares the initializer and keeps identity-local child semantics.
Existing mesh component edits still allow zero/unresolved IDs as authoring data; this nonzero check
is specific to initialized mesh creation. Neither method resolves assets or manages GPU residency.
`SetCamera` validates finite field of view and clipping planes, then records the previous component
presence and values for Undo. Invalid edits leave the World untouched.
`SetLight` applies the same undo ownership to finite, nonnegative light intensity.
`SetMeshRenderer` delegates to `SetMeshRenderers`, which requires nonempty equal-sized spans
and unique live entity IDs. The batch validates all targets, then records component presence and
owning copies of mesh/material IDs as one Undo operation. Replay builds fresh World commands from
immutable owning values. Missing/duplicate entities reject without mutation or history. Zero and
currently unavailable resource IDs remain valid authoring data; asset resolution and GPU residency
are separate concerns.
Removal, replacement, and replay use the same public World command boundary and stable entity IDs.
`SetParent` is undoable and restores the previous parent and the exact previous local transform.
Destroy also validates that the entity belongs to the supplied scene before mutating the world. `CreateEntity` returns the new entity's stable `Id`, not a
reference into `World`'s storage: unlike `World::CreateEntity` (consumed immediately, within this
file, per the rule above), `SceneEditor` is the public data-model layer external callers such as a
future editor UI are meant to drive, so it cannot assume a caller consumes the reference before some
other call reallocates the owning scene's entity storage underneath it.

`Prefab` is a tree of named nodes with string properties, giving nested prefab composition for
free. `PrefabInstance` resolves a property by checking its own per-instance overrides before
falling back to the prefab tree, so an override on a missing path is rejected up front.
`Rebase()` retargets an instance at a new template and drops any override whose path the new
template no longer has, rather than leaving it silently dangling. `PrefabVariant` instead bakes a
fixed override set into a new, fully materialized `Prefab` tree that can itself be nested or
instanced downstream. `ProjectSettings` is a typed key/value store with an explicit-fallback
getter.

Configure with `-DNEXORA_ENABLE_EDITOR_SDK=OFF` to omit this file from `NexoraRuntime`; the disabled
configuration runs a dedicated feature-strip test. The enabled test additionally loads
`NexoraExamplePlugin`'s real built shared library through `PluginHost` when
`NEXORA_FEATURE_EXAMPLE_PLUGIN` is on, proving both the ABI gate and service registration against an
artifact built from nothing but the public plugin contract, not a mock.

**Scope note:** Runtime implements the data and command contracts, without graphical dependencies.
The optional `Apps/Editor` and `Engine/EditorImGui` front end drives these contracts for its
Hierarchy, Scene/Game views, Inspector, Content Browser, gizmos, and Profiler. Graphical milestone
acceptance is tracked separately in the Editor roadmap; the Runtime tests validate portable
`SceneEditor`, `PrefabInstance`, and Play contracts.

`PlaySession` is the portable PIE ownership contract. `Start` owns an isolated `WorldKind::Play` clone;
`Tick` runs only while playing, `Step` runs exactly one fixed update while paused, and input focus
starts released until explicitly granted by editor policy while Playing. Pause releases focus;
paused/manual-step sessions reject focus acquisition, and Resume leaves focus released until the
owner explicitly reacquires it. Debugger breaks and runtime failures follow the same released-focus
policy. This admission flag does not clear a caller's separate device buffer; adapters still revoke
their held controls when forwarding the paused session state. Stopping discards runtime mutations by
default. The only supported apply-back policy copies changed transforms for stable entity IDs;
runtime-created entities and all other component mutations remain isolated and are discarded.
Transform apply-back is a deterministic stable-ID diff against the source transform snapshot. It
considers only entities that play changed: a changed transform, or a parent different from the one
at play start. If such an entity's Editor transform changed concurrently, or it was reparented in
either world (even with unchanged local values, since those would mean a different pose under another
parent), the entire apply is rejected without
partial mutation and the conflict remains visible through `LastApplyBackStatus`. The Play World and update callback are released
before `Stop` returns, including after conflicts and contained update failures.

`RuntimeConsole` is a mutex-protected multi-producer ingress for owning structured records
(sequence, severity, category, timestamp, source, and message). The requested record capacity is
clamped to 4,096; zero disables admission. Category, source and message have respective limits of
256, 1,024 and 16,384 **UTF-8 bytes**, inclusive. Empty strings are valid. All fields reject embedded
NUL, truncated/overlong encodings, surrogate encodings and scalars above U+10FFFF; other valid
Unicode scalars, including newlines/tabs and other non-NUL controls, are preserved without
normalization. Severity must be one of Trace/Info/Warning/Error/Fatal. Caller timestamps are copied
without imposing a clock policy; caller sequences are ignored.

A malformed/oversized record, disabled capacity or exhausted sequence returns false, increments the
saturating cumulative dropped count, and preserves accepted history and the next accepted sequence.
An accepted record receives a strictly increasing sequence starting at one and evicts the oldest
record only after successful ownership publication; that eviction also increments dropped count.
UINT64_MAX is admitted once, after which the sequence is exhausted permanently and future pushes
reject without evicting the final retained history. Dropped count saturates at UINT64_MAX, never
wraps, and includes admission rejections, capacity evictions and explicitly reported upstream
loss. `ReportDropped(count)` saturates under the same mutex without inventing records/sequences
or changing retained history. The ingress has no reset API.

Accepted strings are rebuilt from their validated bytes to release producer-provided oversized
reserve allocations. At maximum capacity, retained text totals at most 72,351,744 bytes (69 MiB),
plus record/container/string allocator overhead; one extra bounded record exists during an eviction
transaction. `Push` takes an owning value, so callers still own budgeting the input allocation before
admission. Allocation failure propagates the standard allocation exception with history and counters
unchanged; it is not an admission rejection. `Snapshot` returns an owning sequence-ordered copy and
never exposes producer-invalidated storage; callers own the number/lifetime of such copies. Calls
are synchronous, safe across concurrent producers/snapshot readers, and perform no I/O or log-route
registration. The Editor now polls owning Core producer records into this ingress and reports unread source
loss once; full Runtime/build routing and native debugger integration remain separate ED-M3 work. The dedicated `runtime.console_record_admission` gate covers byte/Unicode/severity admission,
producer reserve compaction, rejected-history preservation, capacity clamping, concurrent owning
snapshots, exact drops, and production-transaction counter exhaustion.

`StartExternal` instead borrows an already isolated host-owned Play World, allowing the same
tick/pause/step/focus/inspection policy over a packaged-scene GameWorld without a second clone.
The host serializes calls and retains that World and its services through module Stop/Destroy,
then calls PlaySession Stop before destroying the external owner. Stop releases the borrow;
it never destroys or rolls back the borrowed World. External scene/entity IDs have no authoring
correspondence: `CanApplyTransforms` is false, review is empty and explicit transform apply-back
stops with Failed without modifying authoring. Existing owned-clone apply-back is unchanged.

`PlaySession::Inspect` similarly returns an owning, stable-ID-sorted entity/component snapshot with
both local and world poses rather than pointers into relocatable World storage. It includes copied
parent/scene state and optional Camera/Light/Mesh payloads; these remain valid after component
mutation/removal and Stop.
`ReportRuntimeFailure` lets embedding per-frame callbacks use the same failure policy as fixed ticks:
pause the owned clone, release input, record `RuntimeFailure`, and increment the crash count once per
reported failure. It rejects reports without an active clone and does not perform World rollback.
Failed fixed updates pause the session, revoke input, and expose `RuntimeFailure`, allowing the editor
to inspect, resume, or stop the still-owned Play World. User, step-complete, debugger-break, and failure
pause reasons are distinct. Native IDE/debugger integration stays behind the caller-owned
`DebuggerAdapter`; attach/detach and polling occur synchronously on the caller thread, and only copied
location/diagnostic state crosses the boundary.

`PrefabInstance` exposes its override diff as a read-only span. Individual entries or the full diff
can be reverted, while `ApplyOverrides` creates a new immutable prefab revision and clears the
instance diff. Rebase keeps only overrides whose stable node paths survive in the new revision;
these operations never mutate a shared source prefab in place.

## API-M5/M6 Game facade and gameplay host bridge

`Nexora/Game/GameWorld.h` is the API-M5 boundary over `World`: `World::FindEntity`/`FindScene`
return a pointer into `World`'s own `std::vector<Entity>`/`std::vector<Scene>` storage, which
`CreateEntity`/`LoadScene` can reallocate at any time, so nothing outside this file is meant to
call them directly. `GameWorld` wraps the same operations behind by-value `EntitySnapshot`/
`EntitySpawnDescriptor` and plain `nexora::runtime::Id` -- never a pointer -- satisfying the
roadmap's explicit rule that a Zig module must never receive a movable C++ ECS storage pointer.
`Id` itself is not re-wrapped in a generational handle: it is already a monotonically increasing,
never-reused identifier, which the V1 Complete Plan's ABI rules list as its own accepted
C-ABI-crossing category ("EntityID"), separate from an index+generation Opaque Handle.

`SpawnEntity` attaches camera/light/mesh-renderer at creation time via `EntitySpawnDescriptor`
(they are plain fields on `Entity`). Component setters attach, update, or remove those components;
`DeferredCommands` exposes atomic mutation batches and rejects a full batch if an entity is stale.
`SetParent`, `GetParent`, and `GetWorldTransform` expose the entity hierarchy; `EntitySnapshot::transform`
is the local transform.
The immediate setters and `DestroyEntity` use the same `WorldCommandBuffer` internally, reusing
the M4 command-buffer contract rather than adding new `World` friend access.
Use `GameWorld::EndFrame` for deferred scene unloads. It releases each
departing entity's audio, physics and character bindings before clearing
the scene. Calling `InternalWorld().EndFrame()` bypasses this cleanup.
Rebuild C++ clients to use the updated facade.
`Query(scene, mask)` is an OR-mask batch query over a scene's entities.
`CaptureInput` wraps `InputSystem::Consume` into a by-value `InputSnapshot`, and `AssetRef` is a
named re-export of the already-ABI-appropriate `AssetUuid` (API-M2). The facade owns its portable
`PhysicsWorld` and `AudioMixer`, binds bodies and voices to the owning entity ID, removes those
bindings on entity destruction (including descendants destroyed by the cascade), resolves ray hits back to entity IDs, and synchronizes an attached
`CharacterController`'s position to the entity Transform after each motor tick (its rotation and
scale are left untouched). Audio resource IDs
are unique within a `GameWorld`, making entity stop/destruction deterministic with `AudioMixer`'s
resource-based stop contract. Physics and character methods are omitted when the optional gameplay
simulation feature is stripped; the rest of the API-M5 facade remains available. All facade calls
are synchronous, caller-thread-only, and retain no caller-owned spans or references.

`Nexora/Game/GameplayHostBridge.h` is the API-M6 piece: it wires the `NexoraGameplayHostV2` C ABI
(`Nexora/Foundation/GameplayABI.h`, the "Zig gameplay bridge" contract above) to a real `GameWorld`
instead of the `read_component`/`write_component`/`log`/`subscribe_event`/`set_tick_enabled` slots
only ever being filled by a test-scoped stand-in (`Gameplay/Zig/ZigGameplayTests.cpp`'s `HostState`
is exactly that: a fake host with its own private value, unrelated to any real `World`). `MakeHost`
builds a real `NexoraGameplayHostV2` whose `read_component`/`write_component` actually read and
write a live entity's Transform, camera, light, and mesh-renderer state (the Transform wire is a
position only -- the local position under a parent -- so a write changes the position and keeps the
entity's rotation and scale). Stable component IDs are
derived from their `Nexora.*` names, and explicit wire structures keep internal C++ layouts out of
the ABI. `log` forwards to a
real `core::AsyncLogService` when `GameplayHostContext::log` is set (category `"Gameplay"`,
level validated against `LogLevel`'s own range before the `uint32_t` -> enum cast, message built
from the `(pointer, length)` pair rather than assumed NUL-terminated). Attached logging rejects
unknown levels, messages over 16 KiB, missing nonempty pointers, embedded NUL and malformed UTF-8
before allocating a record; rejected raw wire data increments the Core producer counter. A null
pointer with zero length is a valid empty message. It stays a silent no-op when
that field is left null, exactly as it always was. `GameplayHostContext` grew a field to carry it --
like every other Runtime C++ facade type (`GameWorld`, `EntitySpawnDescriptor`, ...), it has no
`struct_size` of its own and is not part of the stable, versioned C ABI surface
(`NexoraGameplayHostV2`/`NexoraGameModuleV2`, which do carry one and which this repo's ABI gate
checks); callers must be rebuilt against the current header when it changes, same as for any of
those sibling types. Giving it its own binary-compatibility guarantee would only make sense as part
of a real ABI surface for the whole Game-namespace C++ facade, not a single struct in passing.
`subscribe_event` and `set_tick_enabled` delegate to optional embedding-owned callbacks in
`GameplayHostContext`. A missing subscription hook returns `NEXORA_GAMEPLAY_ERROR_UNSUPPORTED`;
a missing tick hook is a safe no-op. The embedding owns event delivery and update scheduling, so
the bridge never retains callback state past the context lifetime and invokes both hooks
synchronously on the calling game thread.

The canonical language boundary now lives in `Engine/API/include/nexora/nexora.h`;
`Nexora/Foundation/GameplayABI.h` is a compatibility include rather than a duplicate declaration.
`Engine/API/abi_manifest.json` records since, ownership, nullability, threading, error, and
determinism metadata for every callback export. `abi_baseline_v3.json` plus
`api.m6_manifest_compatibility` reject field removal/reordering without a major bump, while the
C11 consumer and `Bindings/Zig/nexora.zig` gate both supported language views.

The append-only V3 scene API callbacks expose only copied wire descriptors and opaque scalar IDs. Scene and entity lifetime remain host-owned; asset handles are non-owning UUID-derived tokens; input and diagnostics are by-value snapshots; raycast results are copied; and debug lines are high-level requests copied synchronously by the host. Every callback runs on the serialized game thread, borrows pointer arguments only for that call, returns `NexoraGameplayResult`, and publishes no partial object on failure. No RHI, device, queue, native-window, or swapchain pointer crosses this boundary.

`Gameplay/Zig/src/game_module.zig` and its ABI test now build with the repository-local Zig 0.14.0
toolchain and are covered by `gameplay.zig_abi_smoke`. `Apps/Showcase/NexoraShowcase` uses a
separate V3 host adapter, which serves the component wires through the same shared read/write path,
to map the stable Transform wire to a live `GameWorld` entity and emits
headless render/reload evidence; the local Windows `windows-zig-showcase` preset covers it with
`showcase.zig_headless`. `GameplayHostBridge` remains a V2 C++ facade covered by
`Tests/Runtime/GameplayHostBridgeTests.cpp`; its generic V2 `MakeHost()` entry is intentionally not
silently substituted for the V3 Showcase table. Native window/swapchain execution and dynamic
module discovery remain open.

## V2-M9 Timeline, UI, Audio, and Media portable foundation

`PresentationV2.h` builds on the existing V1 UI and presentation contracts. `Timeline` owns
deterministic keyed tracks with clamped scrub/seek and interpolation. `Tracks()` borrows read-only
metadata until mutation/destruction; `EvaluateAt(binding,time)` is a pure finite/clamped lookup,
using double interpolation to avoid overflowing finite float endpoints. Evaluate keeps the existing
cursor behavior. The optional [AudioPlayback Timeline consumer](../AudioPlayback/README.md#runtime-timeline-control-playback)
copies these curves into bounded DSP sample-control playback; Runtime stores no audio dependency.
Other multisystem Timeline tracks and a device/global clock remain open. `CameraRig` resolves weighted
layers at the highest active priority. Flex and grid layout return owning `LayoutBox` values using
the existing logical `Rect` coordinate system. `RichText` resolves localization-key spans through
the existing `LocalizationTable`, and `StyleSheet` plus `Theme` provide deterministic class-order
cascade and inline overrides without introducing a second localization or shaping authority.

`AccessibilityTree` validates stable element IDs, parent existence, cycles, and required accessible
names, then exposes deterministic reading order. `ProjectSurfacePointer` maps a world-space ray
through triangle barycentrics to UV and then to the existing UI pointer coordinates. `RoomAudioGraph`
finds the strongest portal-transmission route without requiring a per-source physics raycast.

`AdaptiveMediaStream` models local, HLS, and DASH segment timelines but deliberately forwards seek
and decoded-frame publication through the existing V1 `VideoPlayer`; the local-player contract
therefore remains authoritative. DRM and capture/encoder are optional provider interfaces compiled
only with `NEXORA_ENABLE_MEDIA_DRM` and `NEXORA_ENABLE_CAPTURE_ENCODER`, both OFF by default and
fully strippable. The portable gate is `runtime.v2_m9_timeline_ui_audio_media`. Production text
shaping/rendering, audio device/spatialization backends, HLS/DASH transport/ABR, DRM systems, and
capture codecs remain backend gates.

The independent optional [Core-only CPU capture encoder](../MediaEncoder/README.md) now accepts
host-acquired RGBA/PCM and writes actual memory-only H264/AAC MP4 with cancellable Core jobs.
`NEXORA_ENABLE_MEDIA_ENCODER` controls that SDK/module independently of Runtime's opaque texture-ID
`ICaptureEncoder` boundary. The host retains acquisition/readback/resource/capture-clock authority;
Runtime gains no codec dependency. [Native/CLI/worker validation](../../Tests/MediaEncoder/capture-encoder-validation.md)
passed ✅ at `58b899cb` in [manual Cloud Action 47344933436](https://github.com/jimlee1972/Nexora/actions/runs/47344933436),234 required executions across
four profiles, zero skips/failures/errors. Physical/platform/hardware/live capture and full V2-M9 remain open.

The optional [MediaStreaming adapter](../MediaStreaming/README.md) now implements bounded real curl
VOD transport, restricted HLS/DASH catalogs, measured-throughput ABR and seek-epoch encoded handoff
back to this existing VideoPlayer contract. It is OFF by default; real-media/manual Action tests
are authored but unexecuted. It supplies neither native decoder/audio nor real device textures.

## V2-M12 hardening and reference-project portable foundation

`HardeningV2.h` defines the five V2 reference-project identities—Massive Outdoor, Indoor Portal
Dungeon, Network Arena, Crowd City, and Mobile Stress—and the capabilities each project must cover.
The portable hardening helpers add deterministic save-image corruption detection, a thermal
throttle policy/evidence validator, and an explicit V1-like footprint-growth budget. These are
evidence contracts, not substitutes for physical-device or long-duration runs.

`runtime.v2_m12_hardening_reference_projects` combines those contracts with the existing
`SoakMonitor`, `BundleUpdater`, and Network entity maps. Its fast gate checks 100,000 bounded
streaming-style resource samples, 2,000 disconnect/reconnect mapping resets, rollback to a
known-good generation, corrupted-save rejection, thermal-throttle evidence, and disabled-feature
footprint tolerance. It does **not** claim the V2-M12 shipping gate: five complete reference
projects, 24h+ streaming/network soaks, and real mobile thermal behavior still require target-host
execution and release-lab evidence.

## Editor snapshot replacement

`World::ReplaceSceneSnapshot` is an Editor-only synchronous transaction. It validates a snapshot in
a scratch World and rejects entity IDs owned by other scenes before replacing the target scene.
Success preserves the target scene ID and lifecycle state, keeps ID allocation monotonic, and expires
its entity/component borrows. Other scenes and their borrows remain valid. Gameplay Worlds and
unloading/unloaded targets reject replacement. Malformed snapshots or cross-scene collisions leave
the live World unchanged. The caller must clear authoring undo and invalidate document keys after
success; this API does not own renderer resources or asynchronous work.

`PlaySession::Generation()` starts at zero and advances to a nonzero value on each successful Start;
Stop retains it. It distinguishes owning reviews across new clones even when entity IDs/poses are
identical. Runtime's direct Stop(Transforms) remains separate from the graphical Editor's reviewed,
undoable SceneDocument transaction followed by Stop(Discard); applied_transforms counts only the
direct Runtime path. Editor's owning review also revalidates document/entity generations, supported
scene membership, and all copied original/Editor/Play values before mutation.

SceneEditor SetCameras/SetLights validate nonempty, equally-sized unique-ID batches and every proposed
presence/value before mutation, then apply all entries through one WorldCommandBuffer and one Undo
operation. Camera clipping and finite nonnegative Light intensity rules match their single-entity
wrappers. Undo/Redo own immutable command templates and replay fresh copies because Apply consumes
a command buffer; failed replay keeps the history cursor. Inputs are borrowed only for the call,
no Entity pointer survives a mutation, and methods remain serialized on the World authoring thread.
These C++ Editor operations do not alter the stable gameplay C ABI or scene snapshot format.

Camera/Light/Mesh presence-edit Undo owns both the original presence flag and its complete stored
values, including nondefault dormant data. Editor history uses a private command-presence override
while retaining ordinary immutable atomic command replay. Public `WorldCommandBuffer` removal
still clears stored data to defaults; Undo restores the exact previous data/flag and Redo repeats
that committed removal behavior. No whole-scene snapshot or new scene-size limit is introduced.
Mixed batches, stale/deleted targets and failed replay remain atomic and preserve the history
cursor. Public C++ consumers rebuild after the private command layout change; stable C/Gameplay
ABI and serialized scene formats remain unchanged.

## Atomic selected-subtree deletion

`SceneEditor::DestroyEntities(scene, ids)` validates a unique nonempty selection in one live scene,
collapses selected descendants, and applies the selected root deletions through one World command
batch and one Undo entry. `DestroyEntity` delegates to it. The entry owns removed entity payloads,
original order, root sibling indexes and fallback world poses. Undo rejects ID collisions or expired
scene lifecycle before touching the live World, rehearses restoration/sibling placement in a scratch
World, then publishes only the target scene's entity storage. Existing unrelated entities survive;
normal replay retains original serialized order. Missing outside parents restore roots at their
captured world poses, as in the single-subtree contract. Roots from different missing parents
join a common sibling group in merged storage order, preserving existing unrelated roots. Redo requires the current removed-ID set to match the recorded subtrees; external expansion or
contraction rejects without deleting unrecorded entities. Failed initial edits or replay preserve history.
Calls remain synchronous on the serialized authoring thread; no borrowed entity/scene storage is
retained in history, and successful restoration invalidates target-scene entity borrows.

## Initialized forest cloning

`SceneEditor::CloneEntityForest(scene, prototypes)` treats prototype IDs as source identities and
remaps every internal parent to a new entity ID. The owning prototypes may include forward parent
references; unique nonzero IDs, a rooted acyclic forest, normalized valid local poses, enabled Camera
clipping and nonnegative Light values are validated before publication. Invalid inputs preserve the
World, allocation counter and history. Returned IDs follow prototype order. Creation and Undo/Redo
share one owning initialized payload batch; replay retains transform/component data and stable IDs.
Undo rejects a changed descendant-ID set, while Redo rejects collisions and expired lifecycle without
partial publication. Unrelated entities survive. Calls are synchronous on the authoring thread;
prototype spans are borrowed only for the call, successful publication invalidates target entity
borrows, and this API performs no IO or asset resolution.

## Initialized Camera/Light creation

`SceneEditor::CreateCameraEntity(scene, parent)` and `CreateLightEntity` synchronously initialize
one default component at identity local TRS and attach it to a live parent in the same scene
(zero selects a root), then record the complete entity in a single Undo transaction. Missing,
unloading/unloaded scenes and foreign/missing parents reject before creating anything. Initialization
uses the existing command-buffer transaction; rejected application discards the provisional entity.
Undo removes the entity; Redo restores the same stable ID, parent, pose and component defaults.
The caller serializes all calls on the World authoring thread, retains no Entity borrow across a
mutation and owns workspace write policy. These additive Editor-SDK C++ methods require rebuilding
consumers, without changing stable gameplay C/Zig wires or scene snapshot formats.

The Showcase courtyard's `courtyard-ibl-rgba16f-v1` assets use the same generic NXAB pipeline:
bounded offline HDRI conversion produces canonical linear RGBA16F payloads, each depending on a
`courtyard-ibl-metadata-v1` asset containing source/distribution identity, CC0 license evidence,
source/derived/converter hashes and integration parameters. The verified bundle closes those
dependencies before activation. Showcase owns decoded bytes and adapts them to borrowed native
Presentation uploads; Runtime stores no native handles and reads no source HDRI at render time.
This adds application-owned payload types without changing NXAB schema 1 or stable gameplay ABI.

The original courtyard hero crystal and six surface-detail maps are application-owned payload
types in the same NXAB pipeline. Each depends on an art metadata asset containing repository
license/source/converter and derived hashes. The owning activated generation supplies the mesh
and map bytes before Presentation submission. Procedural architectural/vessel/sky geometry remains
Showcase-authored CPU geometry; this does not claim that every procedural shape is a Runtime asset.
The original maps are distinct from downloaded CC0 KayKit/Poly Haven resources. No schema change.

Courtyard original leaf and mote masks extend that same verified art generation with payloads
127/128 depending on metadata 119. The converter retains both RGBA/hash entries; Showcase owns
eight surface payloads (six detail maps and two masks), borrowing them for native submission.
Wind timing and deterministic particle positions are application state, not persistent NXAB fields.


### Optional V3 2D extension (2026-10-14)

The canonical host table now appends `get_twod_api` with a separate 2D capability bit.
`NEXORA_GAMEPLAY_HOST_V3_BASE_SIZE` preserves the original V3 required prefix for modules without
extensions. The original Zig sample accepts that prefix and never accesses the tail; the 2D
binding checks full host size, capability and returned table version/size before use. Existing
C++ host/table consumers must rebuild. Runtime depends on no TwoD implementation; hosts with
TwoD disabled advertise no 2D capability. The optional module supplies owner-thread copied wires
for Sprite/collider/camera, animation, query snapshots, Tilemap and generational pool batches.
See [TwoD contracts](../TwoD/README.md) and the [Zig consumer](../../Gameplay/Zig/README.md).

## Optional embedding-owned pointer input

V3's optional `capture_pointer_input` suffix follows `get_twod_api`; its capability is independent
of legacy input and 2D. The required V3 prefix, original snapshot and ABI major remain compatible.
`NexoraCapturePointerInputV1` checks size before accessing the suffix, then version/capability/callback.
Other embeddings leave both the pointer capability and callback absent until they implement it.
The graphical Editor supplies copied caller-sized V1 snapshots, preserving outputs on errors and
unknown larger-buffer suffixes. Context remains embedding-owned through Stop/Destroy, with serialized
game-thread calls and input revoked before teardown. No Runtime-to-Window dependency is introduced.
See [the owning Editor contract](../../Apps/Editor/README.md#optional-copied-play-pointer-input) for
native units/bounds, logical users, non-consuming batch sequences and focus/domain reset behavior.

## Durable Zig gameplay slots

`GameplayStorage` exposes `nexora/gameplay_storage.h` through a versioned, synchronous C table;
`Bindings/Zig/storage.zig` provides the matching extern table and bounded slice helpers. The host
owns the directory, project scope and payload limit (default 16 MiB, maximum 64 MiB). Configure a
dedicated trusted directory per scope and serialize one service/writer on its construction thread.
Table/context borrows expire with the service. No payload buffer or gameplay pointer is retained.
The module owns its payload schema and serialization; this API is separate from the module's
`save_state`/`load_state` hot-reload migration callbacks.

Keys accept 1..64 ASCII letters, digits, underscores and hyphens, never paths. A little-endian
versioned envelope stores schema, bounded payload length, exact scope/key identity and CRC32.
`load(NULL, 0, info)` probes only after full validation; a too-small copy, corruption, foreign scope,
invalid table/info header or other error preserves every output. `exists` validates committed data,
returning zero for a missing slot and an error for corruption. Files are opaque to gameplay.
Save writes and flushes a separate temporary file before atomic replacement (POSIX file/directory
fsync; Windows FlushFileBuffers and MoveFileEx write-through). A failed interrupted write cannot
promote its temporary file during a later load; a subsequent save discards a regular stale temporary
file. Symlink slot/temp targets reject. Trusted parent-directory ownership is required; the service
is not a sandbox against another process concurrently replacing directory ancestors. Remove deletes
the committed slot and does not promote orphan files. Filesystem/backend failures return IO errors;
a directory-flush failure after replacement may report failure after the new data is visible, so a
caller may safely retry the same save. CRC32 detects accidental corruption, not hostile tampering.
`runtime.gameplay_persistent_storage` covers restart persistence, binary/empty payloads, probing,
bounded output preservation, overwrite, corruption, scope/key identity, traversal, symlinks,
stale/orphan temporary files, deletion and owner-thread rejection.

## Negotiated Zig gameplay services

The V3 host has an appended `get_services_api` capability. `GameplayServices` copies independently
optional input, UI, audio, storage and content tables on the serialized construction thread;
missing tables return Unsupported without modifying output. The aggregate borrows its registered
contexts, which must outlive module Stop/Destroy. It owns no gameplay objects, device, directory
or renderer. The original V3/2D/pointer prefixes remain valid and require no service capability.
See [Zig authoring and examples](../../Gameplay/Zig/README.md#optional-zig-gameplay-services),
[action/pointer input](GameplayInput.md), [device audio](GameplayAudio.md),
[UI/font ownership](../TwoD/GameplayUi.md) and [cooked 2D content](../TwoD/GameplayContent.md).
The existing residency-only `presentation::AudioEngine` is unchanged; `GameplayAudio` supplies
separate PCM mixing/output for explicitly attached gameplay hosts. Its C++ owner
can capture and restore ordinary music and SFX voices with matching registrations
on a fresh mixer. Direct game sessions use the [full mixer checkpoint](GameplayAudio.md)
to preserve module registrations, retired generations and non-default voice routing.

`UserGameplaySaveDirectory(scope)` resolves an absolute per-user path without creating directories:
Windows reads native UTF-16 `LOCALAPPDATA`, Linux uses `XDG_DATA_HOME` or `HOME/.local/share`.
The suffix is `Nexora/Games/game-<scope>/saves`. Scope is 1..128 portable lower-case ASCII characters
with alphanumeric ends; invalid scope or missing/relative environment throws. The prefix avoids
Windows device-name collisions. Hosts may instead explicitly configure a trusted directory; they
must still serialize one writer per project and handle filesystem errors. This helper changes no
storage wire/envelope and never falls back to writing beside the executable or source project.


Cooked shader binding metadata also preserves tessellation-control/evaluation stage bits8/16.
The format1 encoding is unchanged; unknown bits reject both serialization and deserialization,
and older readers reject the new bits rather than misinterpreting them. Layout hashes include
those bits, while selected entry names remain in the checked payload identity. The new round-trip
coverage concerns metadata; Runtime does not assemble arbitrary native hull/domain programs.

Mesh stage bit32 is also retained by the existing cooked reflection/layout encoding; unknown bit64
is rejected on serialization/deserialization. Mesh entry identity differs from baseline programs.
These are metadata contracts, not general Runtime MS/PS assembly or native execution proof; the
bounded D3D12 mesh recipe is admitted and executed by RHI separately. Cooked format1 and stable C
ABI remain unchanged, and existing cooked artifacts retain their meaning.

Work Graph DXIL libraries have a separate bounded kind/profile inspector; they are not single-stage
ShaderModuleArtifact entries. Native program/export/entry ABI validation belongs to RHI. The new
optional bootstrap program does not add general Runtime graph-library cooking or assembly; existing
cooked format1, shader slots and stable C ABI remain unchanged.

Bounded RHI ray input/hit records and scene/program handles are C++ runtime contracts. The new
library inspector distinguishes DXIL library kind/profile from entry-stage metadata; it does not
infer RT exports or establish a cooked ray-program ABI. Current ray recipes validate actual build
reflection and pin exact generated DXIL before native state-object/shader-table construction.
General cooked ray-library/program assembly, AS streaming/update/compaction and lighting integration
remain separate work; the stable C ABI and existing cooked metadata acceptance are unchanged.

The sampler-feedback bootstrap uses C++ program handles and16-byte request records, with actual
reflected root/record/mode checks and exact compiled recipe identity. It adds no cooked feedback
format, application-texture binding, automatic streaming/residency or stable C ABI change. Its fixed
metadata footprint and GPU decoded-map output are RHI contracts; general authored/cooked feedback
programs and runtime material integration remain separate work.

## Optional display service suffix

The services V1 aggregate accepts its frozen historical prefix and optionally appends `get_display_api`, `get_ui_draw_api` and `get_assets_api`. It copies only the supported complete prefix; absent display/image-UI services leave caller outputs unchanged and report unsupported. The host owns the registered display context through module unload. Runtime contains no native display policy or Presentation dependency. See [the display contract](../TwoD/GameplayDisplay.md).

The image UI getter is independently negotiated; original and SP-01-sized callers retain their complete historical prefixes. Runtime does not own UI images/fonts or retirement. See [the image UI contract](../TwoD/GameplayUiDraw.md).

The optional [asset service](../TwoD/GameplayAssets.md) is supplied by the 2D embedding; Runtime
only negotiates its copied wire table. IO, publication, snapshot retirement and shutdown ordering
stay with that owner. Historical services prefixes remain supported independently.

## Optional gameplay lifecycle

The generic Player now offers an independently negotiated lifecycle/close/rumble table.
See [GameplayLifecycle.md](GameplayLifecycle.md) for owner-thread ownership, retained interruption
sequences, explicit close opt-in/tokens, bounded XInput output, errors and Zig pause/save policy.
Native physical Windows acceptance remains separate from the portable contract.

Windows gamepad discovery now uses a copied pending PnP notification instead of periodic full
DirectInput enumeration on stable input frames. The owner thread retains all device COM references
and drains notification callbacks before teardown; unsupported notifications retain an explicitly
reported bounded fallback. See [the input contract](GameplayInput.md#native-gamepad-adapter-and-evidence).

## Typed Zig script lifecycle

The optional [packaged game scene session](GameSceneSession.md) adds queued Replace/Additive/unload
through an appended C/Zig service. The host prepares a candidate World/presentation and publishes
after callbacks; failed preparation retains live scene and binding ownership. Native presentation
and application integration require their own gates.

The additive [Zig game SDK](../../Tools/Zig/README.md) owns instance allocation and V3 callback wiring. Raw V3 and host lifetime/threading contracts remain unchanged; see the SDK contract for initialization failure cleanup and error mapping.

## Optional 2D effects table

GameplayServices appends an independently negotiated effects getter while preserving complete
old prefix copies. Runtime owns no effects state or GPU resources and adds no TwoD dependency.
A missing registration returns UNSUPPORTED without altering the caller's table. See the
[effects contract](../TwoD/GameplayEffects.md).

## Native gameplay failure persistence

Application-owned Core diagnostics now journal Player V3 log callbacks and GameplayModuleHost
load/create/start/update/fixed-update/migration/stop/destroy/library-finalizer contexts. Nonzero
callback results record callback/result and update failures include generation. Exceptions are
recorded before retaining existing propagation semantics; throwing across the gameplay C boundary
remains forbidden. PlaySession callback errors and explicit runtime failures are journaled without
changing pause/input/failure-state ownership. Core workers record captured job exceptions while
preserving Failed/Wait behavior. A native fault inside an authorized module terminates the process
after best-effort capture; it is not caught as an ordinary error or treated as plugin isolation.

`Shipping::CrashReporter` remains the caller-supplied bounded portable report builder; it is not
renamed into a native crash handler. The application/Core process session supplies actual local
capture and persistence. See [Crash Logging Delivery](../../Roadmap/en/Crash_Logging_Delivery_Plan.md).
`runtime.crash_diagnostics` kills real child processes and a dynamically loaded gameplay fixture to
verify surviving logs; platform claims are limited to recorded native test evidence.

### Fresh authored-scene instantiation

`World::InstantiateScene` validates the existing World snapshot in isolation, stages a scene with
fresh monotonically allocated IDs and remapped same-scene parents, then publishes it inactive.
It returns an owning authored-to-live entity map. Invalid data leaves the World and ID watermark
unchanged; allocation/exhaustion exceptions occur before publication. It does not load renderer
resources or copy another module's metadata. `CollectUnloadedScenes` is an explicit owner-thread
collection point after deferred unload and host/native reader retirement. It removes only already
Unloaded records, does not recycle IDs, and expires all scene-vector borrows. The optional TwoD
module uses these generic operations without adding a Runtime dependency on TwoD or Editor.

## Optional Sprite source-content service

GameplayServices appends `get_sprite_content_api` and preserves every complete historical prefix.
A missing registration returns `UNSUPPORTED` without changing the caller's output. The TwoD
embedding owns the registered table/context until module teardown; Runtime only copies and
negotiates it, with no TwoD implementation dependency or asset IO. Owner-thread checks apply to
acquisition. See [the registry contract](../TwoD/GameplayContent.md#optional-sprite-source-registry-table).

## Advanced 2D runtime component envelopes

The main-project package recognizes versioned Sprite draw/SortingGroup, Tilemap, Animator 2D,
Sprite-mask writer/receiver and Rigidbody 2D opaque records. Runtime validates envelope identities,
owners and required typed asset roots without depending on TwoD or Box2D. The optional TwoD
consumer performs full geometry/graph/body admission against its frozen catalog before a scene
presentation commits. Independent mask writers root their source assets; graph records root all
state Clips; Tilemaps root their Atlas. Missing or malformed closure data rejects preparation.
Body-only packages request TwoD services even with an empty Sprite-asset list. Runtime Bundle
admission retains its nonempty-payload contract; the Editor's body-only capture owns an explicit
empty catalog instead of manufacturing an empty Bundle.

The existing World scene schema and old gameplay C prefixes are unchanged. Optional TwoD table
extensions negotiate render/groups, animation graphs, Sprite masks and physics independently.
See [the TwoD ownership/format contract](../TwoD/AdvancedIntegration.md) and the versioned ABI
baselines in `Engine/API/` for wire layouts. New optional types do not grant generic execution
of unknown opaque component data.


The optional higher-level [MediaDecoder](../MediaDecoder/README.md) consumes real fMP4/H264 through
software FFmpeg jobs, producing owning RGBA/PTS for an explicit host texture uploader and existing
MediaStreaming ticket/VideoPlayer queue. Runtime gains no reverse codec dependency or new clock.
✅ [Native CPU codec/HTTP composition](../../Tests/MediaDecoder/media-decoder-validation.md) passed both selected Linux client link modes;
no device texture/audio/display or full V2-M9 acceptance is inferred.


The optional higher-level [RuntimeTextLayout](../RuntimeTextLayout/README.md) now consumes the same
localized/laid-out UIDocument through shared RuntimeText geometry preparation. It adds CPU paragraph
bidi/font/wrap and owning draw/caret packets without a Runtime reverse dependency, second localization
store or new IME authority. [Native CPU paragraph/document validation](../../Tests/RuntimeTextLayout/paragraph-validation.md)
passed ✅ both selected Linux client link modes; production editing/GPU/display/mobile and full V2-M9 remain open.


The optional [MotionMatchingIntegration owner](../MotionMatchingIntegration/README.md) now owns
matching playback/history plus one StandardCharacterMotor, explicit yaw/root authority, streamed
holds and transactional same-tick failure recovery. Runtime remains independent of MotionMatching.
The host still owns the same actor, immutable collision world/controller and readiness oracle;
returned root/movement diagnostics have already been applied once. The
[260-execution cloud gate](../../Tests/MotionMatching/character-runtime-validation.md) passed ✅ at
`2e42e955` in [manual Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701), zero selected skips/failures/errors.
Physical devices, production graph/event/cook, root rotation/warping and full V2-M8 remain open.


Optional MotionMatchingIntegration now stages owning authored clip-event packets with the actual
root-authority motor. Streaming holds clear copied prior packets; failed motor/event-quota updates
preserve actor and playback so the same tick can retry. Collision-shortened accepted playback still
returns markers for host gameplay decisions. Runtime acquires no event-track/Animation reverse
dependency and dispatches no gameplay callback. The
[268-execution event gate](../../Tests/Animation/clip-events-validation.md) passed ✅ at `19de0903`
in [manual Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981), zero selected skips/failures/errors. Production
state/graph/dispatcher/cook/catalogs, devices and full V2-M8 remain open.

## Transactional text range replacement and IME

TextEditBuffer's additive ReplaceRange/BeginCompositionRange index original **codepoints** and
admit an explicit1..64 recent-undo limit (default32). ReplaceRange validates both ends and UTF8,
stages replacement plus bounded history, then publishes together. An unchanged replacement creates
no record but may trim prior history to the admitted bound. Range composition reserves selected
source bytes without modifying committed text; updates only change validated preedit, Commit
replaces that range once with one undo record, and CancelComposition drops preedit without text/
history changes. Undo and range edits refuse while composing, preventing stale composition ranges
after history traversal. Composing/CompositionByteRange/UndoDepth are owning-thread diagnostics.

The existing one-point BeginComposition remains insertion with its legacy uncapped history policy;
no global byte/scalar/grapheme or font requirement is added here. Commit now prepares replacement
text before recording undo, so allocation failure cannot leave an orphan undo record. Bounded
history copies and every potentially throwing allocation precede publication; standard allocation
exceptions propagate. Calls require external serialization; no callbacks/jobs/I/O are introduced.

The optional higher-level [RuntimeTextLayout editor](../RuntimeTextLayout/README.md#grapheme-safe-editing-over-the-runtime-buffer)
borrows this same buffer, enforces paragraph UTF8/grapheme/source identity and bounded edit policy,
and stages text/caret/history together. Runtime has no ICU/layout dependency or reverse edge.
Public C++ consumers must rebuild for the additive buffer layout; stable C ABI/serialized formats
are unchanged. [Native range/paragraph/IME validation](../../Tests/RuntimeTextLayout/paragraph-editing-validation.md)
passed ✅302 required executions at `1df33e3c` in [manual Action 47450762774](https://github.com/jimlee1972/Nexora/actions/runs/47450762774), zero selected skips/failures/errors,
including the existing Input/UI/Localization regression in both clients. Full editing, actual
OS IME/display/mobile and V2-M9 remain separate.

The C++ GameplayAudio host may install a borrowed pre-final-clip processor. Failure/nonfinite output
consumes the mixed interval and disables output; reload forks omit the hook and mixer swaps keep it
with the output owner. The optional AudioPlayback module owns prepared bounded stereo DSP chains
through this hook, without a Runtime reverse dependency or gameplay C/Zig ABI change. See the
[processor contract](GameplayAudio.md#host-processor-before-final-clipping); physical audio and
complete realtime/spatial DSP remain separate gates.


## Shared borrowed WAV inspection

`Nexora/Runtime/Wave.h` exposes `audio::InspectWave` with immutable borrowed encoded storage and
owning `WavePcmView::CopySamples`. Keep source bytes alive/unchanged while using a view. Metadata
inspection allocates nothing and validates exact RIFF size, padded chunks, unique fmt/data, PCM16
or IEEE float32 mono/stereo,8000..192000Hz and complete aligned frames within caller's≤64MiB limit.
Empty duplicate chunks also reject. CopySamples allocates owning float PCM, admits only finite values
within its explicit positive≤16 bound and does not normalize/resample; allocation exceptions may
propagate. GameplayAudio shares this parser, retains normalized±1 and checks decoded residency
admission **before** copying PCM. Registration publication/error/C/Zig and reload ownership remain
unchanged. Optional AudioPlayback uses an explicit±16 IR bound through Core VFS jobs; Runtime has
no reverse dependency. The shared source is compiled with GameplayAudio even when AudioPlayback is
OFF, and is omitted when Runtime is stripped. Native regression acceptance for this extraction is
accepted ✅364 selected Linux executions at `52207bdd` in manual Action `47481636611`, zero selected
skips/failures/errors; see [IR validation](../../Tests/AudioPlayback/impulse-validation.md).


## Fixed host auxiliary sends

C++ `VoiceSend` stores dry0..1 and four independent finite send0..1 gains on the existing voice;
SetVoiceSend/VoiceSends require the owner thread and valid live identity. Defaults preserve dry audio.
Resolved voice/bus/Master/spatial gain is applied once before dry/send splitting; routing does not
rewind cursors or create voices/references. Four fixed8192-float buffers cost131072bytes per mixer,
separate from decoded residency; only an installed AuxiliaryProcessor clears/accumulates them.
Empty/unhandled sends are silent while explicit dry gain still applies.

`SetAuxiliaryProcessor` borrows a no-throw/non-reentrant synchronous host hook/context. It receives
mutable dry plus four frame-sized send spans after voice mixing and MixedFrames advance, before
master Processor and final finite validation/clipping. Do not retain spans. False consumes mixed
voices, disables output and skips master/sink; nonfinite final output also prevents sink invocation.
Already processed state is never rolled back or replayed; later pipeline stages may not advance.
Voice sends copy/swap on reload, but hook/context/buffers remain output-owned and fork omits the hook.
Close/reopen preserves the hook; explicitly clear it before retiring its context. No C/Zig ABI or new
Runtime dependency is added. Optional AudioPlayback owns bounded prepared room returns through this
hook. [Native auxiliary validation](../../Tests/AudioPlayback/auxiliary-validation.md) passed ✅370 selected
Linux executions at `871185aa` in manual Action `47483695762`, zero selected skips/failures/errors.

## Network-owned transform view World

The optional [NetworkIntegration replicated transform owner](../NetworkIntegration/README.md#owned-replicated-transform-world)
applies complete NEV1 views to its own bounded active Play scene through existing World creation,
command destruction and atomic SetTransforms. It stages a copied World and independent generational/
local-ID bindings before receiver admission, then publishes only with proven nonthrowing moves.
Same-generation updates retain local IDs; departure/replacement removes them and re-entry gets a
fresh monotonic ID. Epoch reset preserves the World identity watermark. Observations are const and
borrowed until successful publication; SceneWorldPoses returns an owning observation.

This higher-level owner does not mutate an unrelated GameWorld or attach resources, hierarchy,
physics or audio, and Runtime acquires no Network dependency. Client-only scope and headless/
Dedicated stripping remain as declared by the existing bridge option.
[Validation](../../Tests/Runtime/replicated-world-validation.md) passed ✅888 required executions at
`37739bec` in [manual Action 47567597476](https://github.com/jimlee1972/Nexora/actions/runs/47567597476) (634 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles exercised actual World/TRS/local-ID/transaction/allocation/epoch
references, independent IEEE754/FNV process bytes and real UDP/DTLS/two-process publication; all
four regular profiles proved stripping/no reverse edges. Ten ZIP and278 canonical hashes(76 owner
inputs), plus five controls and configured OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-world-native-acceptance-2026-12-05.json). Headless/focused Windows/macOS scopes separate; production/platform/physical and complete scene replication remain open.

The optional [replicated presentation interpolation buffer](../NetworkIntegration/README.md#replicated-pose-presentation-interpolation)
uses owning SceneWorldPoses captures and exact network/local lifetimes to interpolate display TRS
without writing this World. It requires explicit increasing host timestamps and capture of each new
authoritative source frame, clamps retained history and snaps lifecycle/mirror discontinuities.
[Validation](../../Tests/Runtime/replicated-interpolation-validation.md) passed ✅902 required executions at `95a452bb` in
[manual Action 47571040079](https://github.com/jimlee1972/Nexora/actions/runs/47571040079) (648 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World capture, analytic lerp/shortest-arc SLERP,
latest generation/local lifetime, re-entry/mirror snap, clamp/no extrapolation, epoch/time/MAX and
owning/allocation rollback cases; independent Python math process and real UDP/DTLS/two-process
World/capture/midpoint references retained authority/generation/typed retry/opaque/loss/backpressure/
old epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and284 canonical hashes(82 interpolation
inputs), plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-interpolation-native-acceptance-2026-12-05.json). Headless and focused Windows/macOS scopes remain separate.
Runtime dependencies, resources, renderer-free hosting and physical gates remain unchanged.

The optional [authoritative transform capture](../NetworkIntegration/README.md#authoritative-transform-view-capture)
uses one active Play scene's owning SceneWorldPoses and actual ServerEntityMap bindings to construct
scoped typed network views without World writes. It flattens parented poses to world TRS; exact affine
origins and the existing lossy scale/rotation approximation under shear are explicit. Source/map/
provider/output calls are externally serialized. Runtime gains no Network dependency.
[Validation](../../Tests/Runtime/replicated-capture-validation.md) passed ✅916 required executions at `5549a8b7` in
[manual Action 47573948211](https://github.com/jimlee1972/Nexora/actions/runs/47573948211) (662 regular+254 focused), zero selected skips/failures/errors.
Both Linux client link profiles passed actual World/server map/hierarchy/scoped capture, canonical/
owning/generation/re-entry/empty and remote World/presentation references, source/mapping/scene/
candidate/selected/typed/byte/provider/MAX bounds and complete allocation rollback. Independent
Python affine/rotation/mirror IEEE754 process references and real UDP/DTLS/two-process source World
capture to remote World/midpoint retained typed/opaque/generation/stale/retry/loss/backpressure/
epoch/MTU assertions. All four regular profiles proved eight configured2-bridge-source/14-Network-
source/stripping/no-reverse graphs. Ten ZIP identities and290 canonical hashes(88 capture inputs),
plus five controls and selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/replicated-capture-native-acceptance-2026-12-05.json). Headless/focused Windows/macOS scopes remain separate.

The optional Network [entity-view Snapshot adapter](../Network/README.md#complete-entity-views-over-acknowledged-snapshot-deltas)
composes complete scoped views with acknowledged per-record deltas without adding Runtime dependencies
or automatic World mutation. The host must decode/admit a complete view before explicit World application;
a decoded-baseline ACK alone cannot commit Runtime state.
[Validation](../../Tests/Network/entity-view-snapshot-validation.md) passed ✅944 required executions at `9a56f2a2` in
[manual Action 47577209419](https://github.com/jimlee1972/Nexora/actions/runs/47577209419) (690 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed canonical EVS1/inner ID0/frame restore/owning/opaque/schema
references, actual ACKed channel/stream/complete generational receiver and unchanged30KiB record
exclusion,64 entities/65 outer fields/separate inner quotas, exact/one-byte-short full NDP1/NDLT/PRSN
byte budgets, structural allocation-free preflight/MAX and complete encode/decode allocation rollback.
Independent Python FNV/PRSN/EVS1 golden bytes and real UDP/DTLS/two-process remote-ACK/sparse/baseline
expiry/full-request/recovery/abandon/late ACK/epoch/backpressure/loss/MTU references retained actual
replacement/empty/re-entry/opaque views and stale-generation application rejection after stream
baseline decode/ACK. Eight configured14-source/stripping/no-reverse graphs passed in every regular
profile. Ten ZIP identities and296 canonical hashes(94 adapter inputs), plus five controls and
selected OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-snapshot-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate.

The optional Network [entity-view stream owner](../Network/README.md#owned-entity-view-stream-application-lifecycle)
provides bounded owning view/change events and application retry/backpressure without implicit World
writes. Accepted network Current is a generational data view; actual World publication remains a
separate host operation that can retain/retry the owning event. Runtime dependencies remain unchanged.
[Validation](../../Tests/Network/entity-view-stream-validation.md) passed ✅972 required executions at `1cbce9e3` in
[manual Action 47580442924](https://github.com/jimlee1972/Nexora/actions/runs/47580442924) (718 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed actual owned channel/ACK/application pump and owning epoch/
view/change/error events, event/backend/same-message backpressure, generation/empty/re-entry/opaque/
reset/lifetime references, codec/admission rejection, effective106/schema/field/count/identity/MAX
bounds and complete Submit/Pump allocation sweeps retaining raw work for retry without re-ACK.
Independent Python event/history/application-state process references and actual UDP/DTLS/two-process
owner Submit/Consume/PumpViews/events retained unchanged30KiB sparse exclusion, ACKed baseline expiry/
full request/recovery/abandon/late ACK/app-generation rejection/epoch/stale fragments/backpressure/
loss/MTU assertions. Eight configured14-source/stripping/no-reverse graphs passed per regular profile.
Ten ZIP identities and302 canonical hashes(100 owner inputs), plus five controls and selected
OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-stream-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate.

## Explicit per-peer entity field policies

The optional generic Network [field policy builder](../Network/README.md#explicit-per-peer-entity-field-policies)
filters a captured complete view using explicit known-field/ownership rules and the exact actually
ACKed per-viewer cache. OwnerOnly requires optional fields; InitialOnly freezes value or absence
for confirmed membership/generation, and newly granted owner access reseeds private initial fields.
Host owns authentication, bounded accepted-candidate cache and policy/epoch coordination. Only the
filtered frame goes on wire; owning cache metadata/fingerprint is host-only and is not authentication.
The builder is synchronous and stateless; aliased output/baseline and allocation refusal preserve
prior publication. It neither commits Runtime World nor changes this module's dependencies.
[Field policy validation](../../Tests/Network/entity-view-policy-validation.md) passed ✅1000 required executions at `cd538520` in
[manual Action 47584434458](https://github.com/jimlee1972/Nexora/actions/runs/47584434458) (746 regular+254 focused), zero selected skips/failures/errors.
All four Linux regular profiles passed explicit known-field/ownership/privacy/initial-value/absence/
grant/loss/re-entry/generation/canonical policies, exact actual-ACK/unconfirmed-cache refusal,
complete256-row/64-entity/source/baseline/combined quotas/MAX and full alias/allocation rollback.
Independent Python policy/state/fingerprint reference and real UDP/DTLS/two OS peers selected actual
ACKed bounded candidates and compared complete per-viewer views, retaining unchanged30KiB sparse
exclusion/baseline expiry/full request/recovery/abandon/lateACK/app rejection/epochs/stale fragments/
backpressure/loss/MTU. Eight configured14-source/stripping/no-reverse graphs passed per profile.
Ten ZIP identities and308 canonical hashes(106 policy inputs), plus five controls and selected
OpenSSL identities, independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-policy-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes remain separate. Generic reflection/codegen and physical/production/full replication remain open.

## Explicit integer quantized replication fields

The optional generic Network [quantized scalar codec](../Network/README.md#explicit-integer-quantized-replication-fields)
executes known Signed/Unsigned integer metadata with explicit int64 bounds and1..63-bit little-endian
codes. Nearest rounding chooses greater values on ties; invalid range/field/type/padding refuses.
Full signed intervals avoid floating point/wide compiler intrinsics. The host explicitly encodes
before policy/stream submission and decodes accepted fields; owning encoder output and scalar decode
publish only on success, with allocation rollback and allocation-free decode. No World mutation,
automatic typed field adapter, wire or module dependency change is introduced.
[Quantized field validation](../../Tests/Network/quantized-fields-validation.md) passed ✅1028 required executions at `49b516c1` in
[manual Action 47586846212](https://github.com/jimlee1972/Nexora/actions/runs/47586846212) (774 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual integer golden/signed/endpoints/ties/full-int64/all63 widths/
8193-input monotonic/constant/schema/wire/range/padding/strong-output/encoder-allocation and noalloc-
decode references. A separate native process matched8192 independent Python bigint input/code-byte/
reconstruction/error rows. Actual quantized fields composed per-viewer policies/ACKed owned streams,
UDP/DTLS/two OS peers and independent full-view code/reconstruction tables, preserving unchanged30KiB
sparse exclusion/baseline expiry/full recovery/abandon/lateACK/app rejection/epoch/stale fragments/
backpressure/loss/MTU. Eight14-source/stripping/no-reverse graphs passed per profile. Ten ZIP identities
and314 canonical hashes(112 codec inputs), five controls and selected OpenSSL identities independently
checked in the [source-bound receipt](../../Tests/Hardening/quantized-fields-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Float/vector/codegen and physical/production/full replication remain open.

Adopting this codec for an existing raw payload field requires an explicit schema ID/version
migration and agreement at both endpoints. Metadata hashes alone cannot distinguish a raw payload
from a quantized code with the same length; this helper cannot negotiate that selection.

## Owned per-peer policy view stream

The optional generic Network [per-peer policy stream owner](../Network/README.md#owned-per-peer-policy-view-stream)
retains copied schema/policies, fixed host-authenticated viewer and bounded accepted-candidate metadata
above the owned view stream. Submit internally binds the actual ACK; policy/filter/charge staging
precedes backend admission and reserved nonthrowing cache publication. ACK pruning, slot/byte
backpressure, full recovery/Abandon and coordinated Reset keep cache/backend/channel fences aligned.
Borrowed confirmed metadata and owning application events have separate lifetimes; decoder ACK/data
admission/World commit remain separate. Host owns IO/clocks/authentication/migration, without a new
Runtime dependency or automatic World mutation.
[Peer policy stream validation](../../Tests/Network/peer-view-stream-validation.md) passed ✅1056 required executions at `df458c07` in
[manual Action 47590233754](https://github.com/jimlee1972/Nexora/actions/runs/47590233754) (802 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual owned policy cache/ACK/unconfirmed batches/slot and byte quotas/
exact charges/ACK release/Abandon/lateACK/reset/application backpressure/owning events/schema-policy
copies/constructor/default-deny/epoch/MAX references and full Submit allocation sweeps preserving
metadata/backend/channel admission/fences before reserved nonthrowing cache publication. A separate
native process matched independent Python cache/charge/initial-value transitions. Real UDP/DTLS/two
OS peers replaced fixture-managed metadata caches with this owner and retained actual quantized
per-viewer code/reconstruction/ACK/baseline expiry/full recovery/abandon/lateACK/app rejection/epochs/
stale fragments/backpressure/loss/MTU/unchanged30KiB sparse exclusion and bounded cache invariants.
Eight14-source/stripping/no-reverse graphs per profile; ten ZIPs and320 canonical hashes(118 owner
inputs), five controls and OpenSSL identities independently checked in the
[source-bound receipt](../../Tests/Hardening/peer-view-stream-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Multi-client scheduling/codegen and physical/production/full replication remain open.

## Bounded fair entity view fanout

The optional generic Network [fanout scheduler](../Network/README.md#bounded-fair-entity-view-fanout)
copies bounded already-scoped source/ownership offers and borrows distinct per-peer policy owners.
Each caller-driven Pump attempts one recipient; backpressure rotates, completed peers are skipped,
and finite retries/exhaustion/one held owning event/cancellation are explicit. Source copies freeze
retries, and per-peer ACKs/epochs still govern real admission. All allocating staging precedes
nonthrowing cursor/event/accounting publication; accepted peers remain committed across later
exceptions/cancellation. Host owns Interest/authentication/IO/clocks and World publication. This
adds no Runtime dependency or implicit global tick, source capture, World mutation or router hosting.
[Fanout validation](../../Tests/Network/entity-view-fanout-validation.md) passed ✅1084 required executions at `80e73579` in
[manual Action 47594857465](https://github.com/jimlee1972/Nexora/actions/runs/47594857465) (830 regular+254 focused), zero selected skips/failures/errors.
Four Linux profiles passed actual two-peer round-robin/backpressure/frozen-source/ACK release/owning
 event/cancel/initial-policy references,64-target/source-byte/shape/semantic/epoch/MAX/options bounds,
full Begin/Pump allocation sweeps including partial-admission/backend-channel rollback, and separate
native process observations versus an independent Python scheduling/charge/finite-attempt/frozen-
frame/cancel/epoch/MAX ledger. Real UDP/DTLS server with two borrowed channels/two clients and three
OS peers proved peer1 completes while peer0 decode/ACK is paused, then peer0 retries the exact frozen
source after actual ACK release. Independent complete private/initial/quantized code/reconstruction,
unchanged30KiB sparse exclusion, real queue pressure/loss/MTU and fresh per-link stdin PSKs passed.
Eight14-source/stripping/no-reverse graphs per profile; ten ZIPs and326 canonical hashes(124 fanout
inputs), five controls and OpenSSL identities independently checked in the
[source-bound receipt](../../Tests/Hardening/entity-view-fanout-native-acceptance-2026-12-06.json). Focused Windows/macOS scopes remain separate. Global scheduling/World hosting/physical/production/full replication remain open.

## Shared-port fair entity view fanout

The explicit host composition connects [DatagramRouter](../Network/README.md#shared-port-datagram-routing)
to two independent UDP/DTLS transports, Connections, reliable channels and per-viewer policy streams,
then drives `EntityViewFanout`. The router owns the one physical bound server socket; host admits
both numeric client endpoints, pumps the router before advancing peer clocks and supplies independent
PSKs for DTLS. Distinct per-peer ACKs, queues, policies and source lifetimes remain authoritative.
No implicit listener, automatic admission, authentication change, shared ACK, World mutation or new
wire/C ABI/module dependency is introduced. Existing caller-serialized lifetime rules apply.

Four extra cases retain the original unshared host cases. They pause one receiver's decode/ACK,
prove the other completes first on the same server port, then retry the frozen source against the
released actual ACK. Complete independent private/initial/quantized and30KiB sparse references,
per-link loss/queue pressure/MTU and three OS peers with fresh per-link stdin PSKs remain required.
After full fanout, closing the first child must leave exactly one live route and the physical port;
the second completes a new actual request/reply. Parent close invalidates that remaining child and
retires all packet/payload counters. Host owns endpoint/session/IO/clock and source publication.
[Shared-port fanout validation](../../Tests/Network/routed-fanout-validation.md) passed ✅1100 required executions at `1ea966e2` in
[manual Action 47597817720](https://github.com/jimlee1972/Nexora/actions/runs/47597817720) (846 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed actual shared-port UDP/DTLS, two distinct clients/three OS processes,
paused-peer fairness and frozen actual-ACK retry with complete private/initial/quantized/30KiB sparse
references, real per-link queue pressure/loss/MTU and fresh per-link stdin PSKs. Closing child0 retained
one live route; child1 completed a new actual request/reply before parent closure retired all queues.
Ten ZIPs/JUnit/SDK/all prior proofs and328 canonical source hashes(126 domain inputs), five controls
independently verified in the [source-bound receipt](../../Tests/Hardening/routed-fanout-native-acceptance-2026-12-06.json). Eight14-source/Core-only/stripping/
no-reverse graphs and original unshared cases remain required. Focused Windows/macOS scopes separate. Automatic listener/cookie/key/PKI/NAT/discovery/migration, large-world
capture/global scheduling/codegen/reliable events/World hosting/physical/production/full replication
remain open. This validates explicit composition of existing production owners, not a new host API.

The receive fixture drains older completed owning messages before applying newly ready messages
when a release control overtakes not-yet-queued fragments. A deterministic actual loopback/RMC
regression stages full source0, holds it, releases, then supplies source1 before a separate drain;
both complete independent references and source order must pass. No sleep-based ordering assumption
or weakened value oracle is used. This check precedes every native and process server sequence.

## Reliable entity events with explicit application commit

The optional generic Network [typed event owner](../Network/README.md#reliable-entity-events-with-explicit-application-commit)
uses one exclusively borrowed RMC application channel and copied bounded schema. Host supplies
explicit epoch/strict source IDs/generational target/canonical snapshot payload and owns scope,
authentication/target validity/World effects/IO/clocks. NRE1 data and exact NRC1 application commit
ACKs are separate from existing state wires. Submit stages serialization before nonthrowing reserved
metadata admission; exact ACKs release only their admitted source. One owning RX event transfers
via allocation-free Take; taking never ACKs. Host applies once then retries Commit(epoch,id) on
ACK queue pressure/exception without reapplying. Old taken events cannot commit a new session's
same ID. Strict channel-first epoch Reset is the only explicit obligation invalidation. No auto
World publication, persistence/durable exactly-once claim, workers or dependency/C ABI changes.
[Reliable entity event validation](../../Tests/Network/reliable-entity-events-validation.md) passed ✅1128 required executions at `5a2b1ab8` in
[manual Action 47600491905](https://github.com/jimlee1972/Nexora/actions/runs/47600491905) (874 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles passed application commit versus Take/reassembly/transport ACK, individual
pending-ID eviction/byte and slot caps/required-opaque/type/strict schema-version-hash/target/length/
epoch/MAX/owning lifetime and full constructor/Submit/Consume/Commit allocation rollback, noalloc
Take. Native process matched768 independent Python FNV/NRE1/PRSN/NRC1 byte and commit rows plus
malformed identity/schema refusal/state corpus. Actual UDP/DTLS duplex50KiB/empty events and two
OS peers passed explicit host commit/reset-ready barriers, exact ACK/owning opaque references/old
complete event and old commit epoch refusal/epoch2/loss/queue pressure/MTU/fresh stdin PSK.
Ten ZIPs/JUnit/SDK/all retained-new proofs,334 canonical source hashes(132 event inputs), five controls
independently verified in the [source-bound receipt](../../Tests/Hardening/reliable-entity-events-native-acceptance-2026-12-06.json). Eight14-source/Core-only/stripping/
no-reverse graphs remain required. Focused Windows/macOS scopes separate. Codegen/event authorization/durable recovery/World hosting/production/
physical/full replication remain open.

## Generated typed replication codecs

[ReplicationCodegen](../../Tools/Production/README.md#generated-typed-replication-codecs) connects
canonical Clang metadata and explicit stable field-ID bindings to compiled C++20 state/event
adapters. Generated Schema/Policies/FieldIDs/Kind/ContractHash are immutable; Value owns source ID,
typed fields, per-ID optional presence and opaque foreign fields. Presence ordinals follow sorted
FieldIDs, not declaration order. Absent optional members decode to zero/empty and remain absent on
re-encode, preserving ACK-baseline InitialOnly absence. Unknown IDs never impersonate known members.
Host binds actual schemas/peers/targets and owns migration/authorization/World effects/IO/clocks.

Encode/EncodeWire and Decode/DecodeWire stage bounded outputs before nonthrowing move publication.
Errors/allocation exceptions preserve prior output; wire spans and outputs may alias typed byte
storage. Limits cap256 total known+foreign fields/64KiB canonical PRSN, with explicit per-byte-field
caps and integer quantization range checks. Raw signed/unsigned64 use canonical LE8; quantized
integers use the existing exact codec, with malformed length/padding refused. Owning unknown fields
survive canonical wire round trips. DecodeWire requires exact schema ID/version/hash; Decode of an
already bound Snapshot validates its fields under the chosen schema (Snapshot has no schema header).
No input spans or runtime Clang metadata are retained. Generated direct-member/switch paths use the
existing immutable numeric schema table, no slow runtime reflection member traversal.

Generated state policy tables compose with actual per-peer owned ACK streams, including OwnerOnly
and InitialOnly value/absence. Event adapters encode typed payloads for the existing explicit
application-commit event owner; event scope/authorization and effects remain host decisions. No
implicit packet routing, World writes, dependency/C ABI or existing wire change. Network remains14
sources/Core-only; generated headers live only in the build tree. These are bounded public aggregate
integer/byte adapters, not all reflection attributes/type families or production migration tooling.
[Generated replication validation](../../Tests/Network/generated-replication-validation.md) passed ✅1156 required executions at `65a7bf0d` in
[manual Action 47605135823](https://github.com/jimlee1972/Nexora/actions/runs/47605135823) (902 regular+254 focused), zero selected skips/failures/errors.
All four Linux profiles ran real Clang metadata/generation and compiled both consumers, validating
independent schema/policy/IDs/typed integer-byte-quantized/opaque/optional-absence/actual privacy and
ACK-initial absence, aliases and full four-entry-point allocation rollback. Native process matched
768 independent Python FNV/PRSN/typed/presence rows and real renamed-source/reordered-spec byte
reproduction, bounded invalid manifest/JSON/type/retired-ID/token/path and atomic-publication faults.
Generated actual UDP/DTLS reliable events/two OS peers passed independent full payload and typed
reconstruction/commit-reset barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIPs/JUnit/SDK/all
retained-new proofs and344 canonical hashes(142 generator inputs), five controls independently
verified in the [source-bound receipt](../../Tests/Hardening/generated-replication-native-acceptance-2026-12-06.json). Captured actual Clang driver/version/size/hash,
reflection and compiled-header bytes agree with source/JUnit/artifact witnesses; this is not full
toolchain pinning. Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Focused Windows/
macOS scopes separate; reference fixtures are native Linux only. Broader type/PredictionState/RPC/codegen migration/World hosting/physical/
production/full replication remain open.

ContractHash covers the versioned generator/binding semantics and is host metadata, not a PRSN wire
field, authentication or implicit negotiation. Adopting/changing typed codec, byte/presence/policy
semantics against existing raw fields requires explicit schema ID/version migration and host
agreement; the ordinary schema hash alone cannot establish that agreement.

## Finite floating replication codecs

The generated codec supports explicit `float32`, `float64`, `float32x3` bindings for public
aggregate `float`, `double`, `std::array<float,3>` members. IEEE754 binary32/binary64 support is
checked at compilation. Fixed existing Bytes fields carry4/8/12 canonical little-endian bytes;
no new WireType or packet format. Finite representations preserve exact bits, including signed
zero, subnormals and finite endpoints. Integer-bit exponent checks reject NaN/infinity on encode
and before constructing incoming values. All three vector components validate before publication;
raw finite fields perform no rounding or clamp. The integer-only quantization key and
maximum_bytes on these fixed numeric types still refuse; explicit floating_quantization
opt-in is described below. Existing integer
bindings and semantics remain unchanged. Unsupported vector sizes/element types still refuse.

The existing256-field/64KiB bounds, owning unknown values, per-ID optional absence, actual ACK
OwnerOnly/InitialOnly policies and all four staged output/alias/allocation contracts apply.
Absent optional members decode to positive zero and stay absent; latent nonfinite source values
in absent fields are ignored. Immutable code/schema/policy tables own no runtime source spans or
reflection metadata. Caller serializes access and owns binding agreement/schema migration, peer/
target authorization, event effect/commit ordering, clocks/IO and World publication. ContractHash
identifies typed binding semantics as host metadata, not authentication or wire negotiation;
Bytes schema hash alone cannot distinguish opaque and floating codecs. Adopting a typed codec
requires explicit schema ID/version migration and host contract agreement. Runtime FP environment
control, other type families/PredictionState/RPC, production/full replication
and physical acceptance remain open.

[Floating replication validation](../../Tests/Network/floating-replication-validation.md) passed ✅1184 required executions at `1856810b` in
[manual Action 47608458579](https://github.com/jimlee1972/Nexora/actions/runs/47608458579):930 regular+254 focused, zero selected skips/failures/errors.
All four Linux profiles ran real Clang generation/compiled consumers, independent schema/policy/hash/
finite scalar-vector bits, signed zero/subnormal/endpoints, optional absence/opaque/actual ACK privacy
and initial absence, aliases and all four allocation sweeps. NaN/Infinity/bad vector components and
fixed4/8/12 lengths refuse with old output preserved. Native process matched768 independent Python
integer-bit FNV/PRSN/presence/opaque rows, renamed-source/reordered-spec byte reproduction and unsafe/
float quantization/type/atomic-publication refusal. Actual UDP/DTLS reliable events/two OS peers passed
complete independent bytes and generated bit-exact typed decode, duplex50,000-byte/empty, commit-reset
barriers/old epoch/loss/queue/MTU/fresh stdin PSK. Ten ZIP/JUnit/SDK/all retained-new proofs and351
canonical hashes(149 domain inputs), five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/floating-replication-native-acceptance-2026-12-06.json). Actual Clang driver/header/reflection identities agree with
source/JUnit/artifact witnesses; not full compiler/shared-library pinning. Eight14-source/Core-only/
stripping/no-reverse graphs unchanged. Native Linux scope, focused Windows/macOS scopes separate. Actual Clang/reflection/generated header provenance and native tests run
only in native Linux manual Actions; no new dependencies, C ABI, Network sources or reverse edges.

## Exact finite floating quantization

`FloatingQuantization.h` adds explicit stateless `EncodeFloatingQuantizedField` /
`DecodeFloatingQuantizedField` overloads for float/double/array<float,3> and known Bytes schema
fields. Integer endpoints stay within[-2^24,2^24] for binary32/vector or[-2^53,2^53] for binary64;
code bits1..24/1..53 respectively. Finite source values outside the ordered interval refuse,
without clamp. Integer-bit ordering and bounded1280-bit stack arithmetic compute the exact rational
normalized code, nearest with ties toward greater values; subnormal source values participate
exactly. Reconstruction rounds the exact endpoint/code rational to IEEE nearest-even. Quantized
zero is canonical positive zero; constant intervals use only code0. No floating arithmetic,
rounding-mode dependence or compiler-specific128-bit operations occur.

Payloads contain exactly ceil(bits/8) little-endian bytes per component with zero unused high bits,
XYZ order for vector3 (max7 scalar/9 vector bytes). Wrong schema/options/field/wire/length/padding/
constant codes refuse. Inputs are synchronously borrowed, outputs caller-serialized; encoder stages
one owning payload allocation before nonthrowing move, and errors/allocation exceptions preserve
old output. Decoder allocates nothing and publishes only a complete scalar/vector. No cache,
callback, worker, clocks, transport IO or World effects. Generic codecs and integer/raw finite
codecs retain their formats/semantics; Network remains14 sources/Core-only, no new dependency/C ABI.

Options are explicit host metadata, absent from ordinary Bytes schema hashes and packet negotiation.
Host must establish identical options/type/order, migrate schema ID/version when adopting/changing
semantics, authorize peer/target, and own event effects/commit/IO/World publication. A matching Bytes
schema hash alone cannot identify floating quantization agreement. Explicit generated bindings
can opt in through floating_quantization as described below; integer quantization remains distinct. Automatic
codegen/policy discovery, arbitrary real endpoints/other vector types, physics and production/
physical/full replication gates remain open.

[Floating quantization validation](../../Tests/Network/floating-quantization-validation.md) passed ✅1212 required executions at `b44a27b8` in
[manual Action 47611456744](https://github.com/jimlee1972/Nexora/actions/runs/47611456744):958 regular+254 focused, zero selected skips/failures/errors.
All4Linux profiles passed independent scalar/vector exact codes and Fraction-authored IEEE-bit
reconstruction, all24/53 widths/full endpoints/ties/8193 monotonic inputs/constants/subnormals/
positive quantized zero, bounds/schema/options/malformed/vector-atomic/one encoder allocation/
noalloc decoder strong output. Separate process matched768 independent Python Fraction/IEEE-bit/
FNV/PRSN rows across full exact integer bounds/all widths/random ranges/constants. Actual UDP/DTLS
reliable events/two OS peers passed complete independent encoded references and actual bit-exact typed
reconstruction, duplex50,000-byte/empty/application commit-reset barriers/old epoch/loss-pressure-MTU/
fresh stdin PSK. Ten ZIP/JUnit/SDK/all retained-new proofs and357 canonical source hashes(155 domain
inputs), five controls independently checked in the [source-bound receipt](../../Tests/Hardening/floating-quantization-native-acceptance-2026-12-06.json). Eight14-source/
Core-only/stripping/no-reverse graphs unchanged. Native Linux new fixture scope; focused Windows/
macOS evidence separate. No local configure/compiler/native execution.

## Generated floating quantization bindings

The canonical reflection generator accepts an explicit `floating_quantization` field object with
exact integer `minimum`, `maximum`, `bits` for float32/float64/float32x3 members. Bounds and precision
match the accepted standalone floating codec: exact binary32/vector integer endpoints within
[-2^24,2^24],1..24 code bits; binary64 within[-2^53,2^53],1..53 bits. Ordered constants are valid.
Non-floating fields, null/extra/wrong scalar keys, reversed/out-of-range endpoints and unsupported
widths refuse before atomic output. The existing integer `quantization` key remains integer-only;
no implicit raw-to-quantized opt-in or maximum_bytes on fixed numeric fields. Unopted fields omit
the new normalized key, preserving prior contract/header bytes and wire behavior.

Generated direct members invoke the shared exact integer floating encoder/decoder, charge actual
per-component code bytes, and retain sorted stable IDs, complete policies, owning opaque fields,
per-ID optional absence/default positive zero and all four staged output/alias/allocation contracts.
Three noexcept allocation-free `ValidateFloatingQuantizedField` overloads share the encoder's exact
schema/options/source checks and integer code preparation. Generated Encode preflights every present
quantized scalar/vector before allocating any field payload; optional latent bad values are ignored.
Validation retains no inputs or state. Encode then recomputes codes into owning staged payloads;
no saved preparation ticket or cache. Decode publishes only the whole staged typed value. Quantized
reconstruction is intentionally lossy, with normalized ties-greater codes, IEEE nearest-even values
and canonical positive quantized zero. Existing raw finite codecs preserve bits when not opted in.

Floating options participate in normalized ContractHash as host metadata; ordinary Bytes schema
hash/PRSN fields do not include them. Host must explicitly agree identical bindings/type/order/options
and migrate schema IDs/versions when adopting/changing semantics. No automatic negotiation/auth,
policy attribute discovery, World effects, IO/clocks or dependencies/C ABI/wire formats are added.
Network remains14 sources/Core-only. Full attribute/type families/PredictionState/physics/arbitrary
real endpoints/production/physical/full replication gates remain open.

[Generated quantized validation](../../Tests/Network/generated-quantized-validation.md) passed ✅1240 required executions at `ead37793` in
[manual Action 47614411888](https://github.com/jimlee1972/Nexora/actions/runs/47614411888):986 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated headers compiled and passed independent schemas/IDs/policy/contract/
Fraction code and IEEE reconstruction, actual ACK privacy/InitialOnly absence/opaque/optional values,
all3 noalloc source validators/every floating family generated pre-payload range refusal, exact byte
limits/padding/aliases/all four allocation sweeps. Compiled process matched768 independent Python
Fraction/IEEE-bit/FNV/PRSN/presence rows. Real renamed-source/reordered specs/unsafe-bounded manifests/
atomic failure, explicit option-vs-schema contract identity/no implicit opt-in and both prior accepted
integer/raw-finite compiled-header SHA256 values passed after fresh real reflection. Actual generated
UDP/DTLS reliable events/two OS peers passed complete independent code bytes and typed reconstruction,
duplex50,000-byte/empty/commit-reset barriers/old epochs/actual ACK/loss-pressure-MTU/fresh stdin PSK.
Ten ZIP/JUnit/SDK/all retained-new proofs and364 canonical source hashes(162 domain inputs), five
controls independently checked in the [source-bound receipt](../../Tests/Hardening/generated-quantized-native-acceptance-2026-12-06.json). Actual selected Clang driver/
header/reflection hashes matched source/JUnit/artifacts, not full compiler/shared-library pinning.
Eight14-source/Core-only/stripping/no-reverse graphs unchanged. Native Linux new fixture scope;
focused Windows/macOS separate. No local configure/compiler/codegen/native execution.

## Reliable character replication session

`CharacterReplicationSession` is an optional caller-thread, noncopyable/nonmovable owner for one
client predictor or server authority on one exclusively routed borrowed ReliableMessageChannel.
The channel/Connection outlive it. Role and options are immutable; invalid role, pending capacity
outside1..1024, nonfinite/fixed step outside[1e-6,1] or maximum message below96 bytes throws
invalid_argument before construction. No command/world/controller pointers are retained.
Network remains14 Core-only sources; this bridge still has two implementation sources with no
reverse dependency. Existing headless/Dedicated/explicit-OFF stripping remains intact. The portable
CharacterController belongs to client Runtime: this is a CPU physics reference, not newly
renderer-free dedicated authority. No new module, dependency, C ABI or wire format.

Bind requires an epoch strictly newer than both owner and channel, valid complete initial state and
nonzero revision. It stages bounded client history allocation before resetting the channel; all
subsequent owner publication is nonthrowing. Success clears history, queued packets, pending work,
event and channel clock, while retaining Connection. Host negotiates peer epochs/reconnect/reset
barriers and advances the channel clock again. Outer message and inner NPC1/NPR1 epochs must both
match. Epochs are freshness identities, not authentication. Changing the channel independently
causes EpochMismatch until an explicit still-newer Bind; it is outside exclusive routing ownership.

Client Submit stages a complete predictor copy, actual motor step and existing42-byte NPC1 before
RMC.Queue. Only queue admission publishes sequence/history/state and one owning Predicted event.
Server Consume decodes/stores exactly the next contiguous command without simulation; ApplyCommand
stages authority, actual motor and96-byte NPR1 before queue admission, then publishes authority/
tick/ack/revision and AuthorityApplied event. Publish follows the same gate for an initial/idle
heartbeat with unchanged input ack and no simulation; it can coexist with a pending command.
Queue refusal or allocation exception preserves live state, fences, replay history and pending work.
CharacterPredictionBuffer value copies reserve the configured history capacity, with strong copy
assignment and noexcept moves, so staged prediction cannot silently shrink its bounded reservation.

Client Consume stores one fresh correction for a known submitted ack without replay; ApplyCorrection
explicitly replays pending input against the supplied current immutable snapshot/revision, preserving
original streaming holds and applying current readiness. Invalid replay/revision/allocation failure
retains both correction and live state/history for retry. All successful state transitions expose
one owning typed event. Its local state includes replay, while correction.state retains the received
or published authority state. A held event gates Submit/Apply/Publish until allocation-free TakeEvent;
Consume may independently fill one pending-work slot. Backpressure requires retaining/retrying the
same complete message before later ordered messages. Decode/store performs no allocations. Events
are observations, not World/gameplay effect commits or remote application acknowledgements.
Server LastAcknowledged means input included in a locally queued correction; client means a locally
applied correction ack. State/PendingInputs are borrowed until successful mutation/destruction;
all taken events/corrections own complete state across subsequent updates and epoch reset.

Host owns authenticated peer-character routing, rates/budgets, fixed scheduling/ticks/controller
agreement, trustworthy current collision snapshots/revisions/readiness, Connection IO/channel clocks,
external World/effects and visual smoothing. No worker, implicit polling, waits, historical/dynamic
world rollback, Jolt rigid-body snapshot, root-motion/external-force authority or disconnect/reset
policy is added. Non-Linux/platform determinism/physical/production/full M6 remain open.

[Character session validation](../../Tests/Runtime/character-session-validation.md) passed ✅1254 required executions at `3132673e` in
[manual Action 47619427044](https://github.com/jimlee1972/Nexora/actions/runs/47619427044):1000 regular+254 focused, zero selected skips/failures/errors.
Native Linux client Modular/Monolithic passed seven new cases:2048 delayed actual-channel steps
against independent raw floor-wall motor/jump/crouch/streaming/readiness replay; all five allocating
publication paths exhausted failure sweeps with complete state/history/fences/work/event/channel/
borrowed-view retention and exact retry; bounded event/work/history/queue pressure, noalloc consume/
event transfer, reserved predictor copies and malformed/role/epoch/ack/tick/revision/terminal guards.
Independent Python integer-bit oracle matched768 complete NPC1/NPR1 actual-channel rows, signed-zero/
subnormal/full unsigned/six ground/eight flags/full state/heartbeat-with-pending. Actual numeric UDP/
DTLS and two OS peers passed128 inputs in two epochs, raw motor authority/client replay, initial
heartbeat, retained messages/reset-ready barrier/inner-outer stale epochs/owning state/actual loss/
pressure/MTU/fresh private stdin PSK. Headless only graph evidence with false native session flags.
Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new proofs and370 canonical hashes(175 domain
inputs)/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/character-session-native-acceptance-2026-12-06.json). Network14
Core-only/bridge2/no-reverse/eight stripping graphs unchanged. Native Linux fixture scope; focused
Windows/macOS separate. No local configure/compiler/native execution. Host owns authenticated
routing/rates/ticks/config/current snapshots/revisions/readiness/IO/clocks/World effects; renderer-free
dedicated/Jolt/historical rollback/root-external authority/non-Linux/physical/production/full M6 open.

## Generated Boolean and UTF-8 members

Canonical reflection bindings additionally accept exact public `bool`/`std::string` members with
explicit JSON wires `boolean`/`utf8`. Both map to existing Bytes schema fields. Boolean has exactly
one canonical byte0 or1; every other value/length refuses before publishing typed output. UTF-8
requires maximum_bytes0..65536 (a byte bound, not character count); field and whole-wire limits both
apply. Empty text can be present, independently of optional absence. Required presence, OwnerOnly/
InitialOnly state policies, event host authorization, owning unknown fields and four staged output/
alias/allocation contracts remain unchanged. Numeric/floating quantization on either family,
maximum_bytes on Boolean and mismatched/unsupported reflected string families refuse before atomic
header output. No implicit mapping from string to arbitrary raw bytes.

Shared allocation-free `generated_detail::ValidUtf8` validates complete Unicode scalar sequences:
reject lone/truncated continuations, overlong forms, surrogate encodings and values aboveU+10FFFF.
It preserves every valid byte, including embedded NUL, BOM, combining forms and noncharacters; no
normalization, grapheme segmentation, locale or text rendering. Encoding preflights capacity and all
present UTF-8 source fields before any field payload allocation; absent latent bad strings are
ignored. Decoder validates the complete incoming string before allocating/staging its owning string,
then moves without throwing. Primitive failure/allocation preserves the old destination; generated
Decode still stages the whole aggregate before publication. Unknown opaque Bytes remain opaque.

Contracts/digests and generated output for existing integer/raw finite/quantized bindings remain
unchanged. New type/byte-limit semantics participate in ContractHash host metadata, not ordinary
Bytes schema hash or automatic wire negotiation. Host agrees identical bindings/types/options and
migrates schema IDs/versions on adoption/change; generated members do not use runtime reflection.
Network stays14 Core-only sources, with no new module/dependency/C ABI/PRSN format/World effects or
IO. Broader type-attributes/PredictionState/RPC/production/physical/full replication remain open.

[Generated text validation](../../Tests/Network/generated-text-validation.md) passed ✅1282 required executions at `58303f64` in
[manual Action 47622632039](https://github.com/jimlee1972/Nexora/actions/runs/47622632039):1028 regular+254 focused, zero selected skips/failures/errors.
All4Linux real Clang-generated Boolean/UTF8/zero-capacity headers compiled into both consumers.
Independent schemas/IDs/policy/kind/contract/complete typed bytes, all1,112,064 valid Unicode scalars,
NUL/BOM/noncharacters/combining preservation, present-empty/false versus absence/opaque, actual remote
ACK privacy/InitialOnly absence and aliases passed. All noncanonical Boolean bytes/lengths and UTF-8
lone/truncated/overlong/surrogate/above10FFFF, quotas/exact schema/required/unknown collision/zero-capacity
refusals preserve output. Immediate allocation denial confirms every present string source preflights
before payloads and malformed incoming primitive validation allocates nothing; valid string allocation
and all four generated entrypoint allocation sweeps retain whole source/output and exact retry.
Compiled process matched768 independent Python strictUTF8/FNV/PRSN/full typed/presence/opaque rows.
Fresh real reflection/renamed sources/reordered specs reproduced compiled headers and all three prior
accepted integer/raw-finite/quantized header digests. Text quota changes ContractHash while Bytes
schemas remain equal; bounded invalid spec/JSON/type/options/keys/retired-ID/tokens/path and real atomic
output failure passed. Actual generated UDP/DTLS reliable events/two OS peers passed complete independent
payload and typed Boolean/UTF8 bytes, duplex50,000-byte/empty/commit-reset barriers/old epoch/owning/
actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-
new proofs and377 canonical hashes(182 inputs)/five controls independently checked in the
[source-bound receipt](../../Tests/Hardening/generated-text-native-acceptance-2026-12-06.json). Actual selected Clang driver/header/reflection identities matched
source/JUnit/artifacts, not full toolchain pinning. Network14 Core-only/eight stripping/no-reverse
unchanged. Native Linux fixture scope; focused Windows/macOS separate. No local configure/compiler/
codegen/native execution. Host owns binding/type/options agreement/schema migration/auth/effects/IO;
broader types-attributes/PredictionState/RPC/non-Linux/physical/production/full replication remain open.

## Reliable RPC method dispatch

`RpcDispatchStream` adds caller-thread method routing above existing reliable entity events, over
one exclusively borrowed RMC/Connection that outlives the noncopyable/nonmovable dispatcher. It
copies/sorts immutable1..64 method definitions: unique nonzero uint16 ID, ClientToServer/ServerToClient/
Both direction, explicit requires_ownership, nonzero host-assigned64-bit argument_contract and valid
argument schema. Bound options and every descriptor before copying: per-schema<=configured1..256
fields/names<=64 bytes, total<=1024 fields. Invalid role/options/definitions throw without changing
the borrowed channel. Methods/options are immutable borrowed views until dispatcher destruction.

RegistryHash is canonical FNV over RPC1/version1, argument byte/field limits and sorted method IDs/
direction/ownership/argument-contract/schema ID/version/hash. Local Client/Server role and pending
resource caps are excluded, so complementary peers with different local resource budgets agree.
The host explicitly versions argument_contract for actual typed bindings/options: Bytes schema
hash alone cannot distinguish Boolean/UTF8/quantization semantics. This consistency fingerprint is
not authentication, automatic negotiation or cryptographic collision resistance. An owning RpcCall
contains epoch/ID/registry/method/generational target/parameter Snapshot. Submit rejects a mismatched
registry stamp before encoding, including a captured call from a different contract.

New calls reuse unchanged NRE1/PRSN/NRC1 framing. Fixed RPC1 schema0x31435052/v1 has exactly three
required fields: method1U64, registry2U64, arguments3Bytes containing canonical exact current argument
PRSN. Nested/outer snapshot IDs equal NRE1/call ID; RMC message IDs are independent. Envelope overhead
is97 bytes plus nested PRSN. Options bound wire125..65536<=RMC, arguments28..wire-97(default60000),
argument fields1..256(default256), pending calls1..8(default8), pending bytes wire..524288(default131072).
Required/type/count/duplicate/byte checks and logical pending caps precede parameter serialization;
source/envelope stages before the existing event admission gate. Only accepted queueing publishes
source IDs/full-wire charges. Each source obligation persists until its exact remote application
ACK, even after RMC fragmentation completes; newer ACKs do not silently evict older calls.

Consume performs allocation-free NRE/RPC envelope/registry/method/remote-direction/trusted ownership/
bounded nested TLV/schema/id/required preflight. sender_owns_target defaults false; host supplies its
current authoritative decision after binding the authenticated peer and target. It stages owning
arguments before the existing event Consume last fallible gate, then transfers the outer event and
publishes the complete RpcCall without throwing. Refusal/exception preserves state/fences/charges/
call/channel. Structurally valid stale IDs discard before parameter decoding, without redelivery or
new ACK. New data backpressures while one application commit is pending, even after TakeCall;
unaccepted complete data must be retained/retried in order. ACK traffic can still retire local TX
while an incoming call remains untaken. Rejected unauthorized/malformed outstanding TX is never
silently acknowledged: host explicitly retries, disconnects or coordinates reset per its policy.

TakeCall moves owning parameters without allocation, does not run a callback or ACK, and preserves
the epoch/ID obligation. The generic layer checks schema/shape, not generated typed value semantics;
host must explicitly select/decode the registered typed codec and recheck current target generation/
ownership immediately before effects. Host handles a call once(applied or intentionally rejected),
then Commit(epoch,id). Commit before host Take refuses. ACK queue refusal/exception retains the exact
identity for retry without repeating effects. No handler result/request-reply/cancellation/timeout/
rate scheduler, implicit IO/clocks/workers, native function-pointer deserialization, World writes,
persistence or durable/cross-crash exactly-once behavior. Logical charges exclude RMC/transport/
decoded outputs/temporary copies/allocator/RSS overhead.

Strictly newer channel-first Reset clears both-direction obligations/call/ID fences/channel clock,
retaining immutable registry. Taken calls own parameters and registry identity across reset/destruction.
Reconnect, dispatcher or registry replacement requires a fresh coordinated epoch before reuse;
NRC1 ACKs identify epoch+ID without a registry field. Host owns authenticated routing, rates,
controller/application scheduling, current ownership/generation, binding agreement/schema migration,
IO/clocks/effects and reconnect policy. Network stays14 sources/Core-only/no reverse dependency;
implementation extends existing SnapshotStream.cpp, with no new module/dependency/C ABI/old-wire change.
Full method/function reflection-codegen, request/reply, unreliable/rate/hosting/non-Linux/physical/
production/full RPC and replication gates remain open.

[RPC dispatch validation](../../Tests/Network/rpc-dispatch-validation.md) passed ✅1310 required executions at `4e29cfef` in
[manual Action 47627490586](https://github.com/jimlee1972/Nexora/actions/runs/47627490586):1056 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual Clang-generated Boolean/UTF8 argument codecs into RPC consumers;
shared actual compiler/header/reflection/source witnesses independently verified with the retained
GeneratedText domain. Independent literal registry/schema identities,512 duplex typed-decoded/handled
calls, multiple methods/directions/default ownership denial+same-input retry, explicit Take versus
Commit/exact ACK, noalloc logical source caps/Take/registry-role-ownership-nested preflight, immutable
copied registry/owning stamps across reset and zero emitted optional parameters passed. Constructor/
Submit/Consume/Commit full allocation sweeps preserve source/registry/call/fences/charges/channel and
exact retry;64 methods/1024 fields/names/options/typed-contract mismatch/same-schema fence, malformed
nested identity/schema/type/count/order, exact125-byte minimum, retained logical TX byte charges
post-fragmentation, ACK queue pressure/retry/ACK progress while call untaken and terminal identities
passed. Host explicitly rejected malformed generated Boolean before simulated effects, confirming
schema/shape dispatch does not substitute typed semantic validation. Separate compiled process matched
768 independent Python registry-FNV/schema/nested PRSN/NRE1/NRC1/full parameter+ACK rows, four methods/
two sender roles/full unsigned identities-target generations/large-empty-zero args/opaque and actual
generated typed decode. Actual UDP/DTLS/two OS peers passed independent complete call/registry/method/
target/parameter bytes and generated typed values, real owner denial+trusted retry/duplex50,000-byte-
empty/application commit-reset-ready barriers/old epochs/owning/actual loss-pressure-MTU/private fresh
stdin PSK. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/retained-new proofs and383 canonical hashes
(188 inputs)/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/rpc-dispatch-native-acceptance-2026-12-06.json). Network14
Core-only/eight source-stripping/no-reverse graphs unchanged. Native Linux fixture scope; focused
Windows/macOS separate. No local configure/compiler/codegen/native execution. Host owns auth/routing/
rates/typed binding agreement/schema migration/current generation-ownership/effects/IO and fresh
coordinated epochs on reconnect/dispatcher-registry replacement. No callbacks/workers/World writes;
full method-function codegen/request-reply/unreliable-timeout/rate-hosting/non-Linux/physical/
production/full RPC-replication remain open.

## Generated typed RPC bindings

The optional exact `rpc_registry` object in ReplicationCodegen bindings has a safe unique name
ending in RpcRegistry, explicit binding_version1..uint32MAX and1..64 methods. Each method has a
unique nonzero uint16 ID/safe nested name, selected event codec name, client_to_server/
server_to_client/both direction and required boolean requires_ownership. Codec/static member/
registry-name collisions, implicit callbacks/timeouts/unknown keys/invalid scalars/duplicate IDs
and names refuse before publication. Sum of argument schema fields across methods is<=1024.
Unopted normalized models/generated headers remain byte-for-byte unchanged.

Each argument_contract is the first8 SHA-256 bytes interpreted little-endian(nonzero required)
of canonical sorted compact ASCII JSON+newline: generator nexora-rpc-binding-v1, binding_version,
relative header and the complete normalized selected codec including types, IDs, required/optional,
policy, retired IDs and byte/integer/floating quantization options. Methods sharing one codec/version
share its typed argument contract; dispatch registry separately fences method ID/direction/ownership.
Version or typed options changes alter the contract even when generic Bytes schema hash is unchanged.
This consistency identity is not authentication/cryptographic collision proof/automatic negotiation.
The host agrees versions and coordinates fresh epochs on reconnect/registry replacement.

Generated registry Methods() returns a borrowed immutable static sorted span until process teardown;
first initialization may allocate/copy schemas and throw, with normal C++ static initialization retry.
The dispatcher still copies/bounds these definitions. Each nested method exposes Id/Direction/
RequiresOwnership/ArgumentContract/Codec and direct Matches/Prepare/Decode functions. After schema
warmup, matching checks are allocation-free and compare the full descriptor/schema ID/version/hash.
Prepare requires nonzero bound epoch/ID/valid target, matching method, then actual typed Codec::Encode;
it stages owning RpcCall stamped with current stream epoch/registry and publishes by no-throw move.
It does not queue, enforce call direction/ownership, execute effects, mutate stream/channel or ACK.
Decode requires current epoch/registry/ID/method/valid target/equal argument Snapshot ID and matching
method before actual typed Codec::Decode; typed semantic errors and exceptions preserve the previous
output. Malformed identities refuse before decoding/allocation. Successful values own their data.

The host explicitly Submits prepared calls, authenticates/routes peers and supplies current ownership
to dispatcher Consume. It Takes a call, selects generated typed Decode, rechecks live target generation
and ownership, applies or intentionally rejects once, then Commits/retries ACK without repeated effects.
No callback/function-pointer serialization/World write/implicit IO/workers/automatic method discovery,
request-reply/timeouts/persistence/durable exactly-once. Existing Network14 Core-only/eight stripping/
no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. Generated output is not committed.

[Generated RPC validation](../../Tests/Network/generated-rpc-validation.md) passed ✅1338 required executions at `b882d014` in
[manual Action 47630951650](https://github.com/jimlee1972/Nexora/actions/runs/47630951650):1084 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux actual Clang generated the registry/typed wrappers and codecs compiled into both
consumers, including methods named RpcCall/std with fully qualified runtime/standard types; actual
driver/version/bytes/hash/header/reflection/fixture/binding witnesses independently
verified, shared compiler/reflection/fixture identities match retained GeneratedText. Four prior
accepted generated headers reproduced byte-for-byte. Independent literal complete typed-contract/
schema/registry references,512 duplex explicitly handled calls/generated Prepare-Decode/real channels/
full nested wire/exact ACK/owner denial-trusted retry/owning noalloc Take/two event codecs/exact empty
UTF8/old owning call refusal after fresh epoch passed. Full identity/descriptor noalloc refusals,
source UTF8/capacity/canonical Boolean semantics, both actual allocation sweeps with different prior
sentinel outputs/whole stream-channel unchanged/exact retry and no implicit queue/direction gate
passed. Actual codegen64methods1024fields bounds/rejected65methods1088fields/exact manifest/scalars/
unsafe collisions, independent canonical SHA-256 typed contracts/version-options migration beyond
same Bytes schema, reordered methods-bindings-metadata/renamed source/determinism/atomic publication
faults/bounded JSON passed. Separate compiled process matched768 independent Python complete typed-
contract/FNV/schema/registry/nested PRSN/NRE1/NRC1/full parameter+ACK rows, multiple methods/two roles/
full unsigned identities-target generations/large-empty-opaque and actual generated typed wrappers.
Actual UDP/DTLS/two OS peers passed full independent owning call/registry-method-target-param/typed
values, real ownership refusal+retry/duplex50,000-byte-empty/application commit-reset-ready barriers/
old epochs/owning/actual ACK/loss-pressure-MTU/fresh private stdin PSK. Ten ZIP/source/recipe/jobs/
JUnit/logs/SDK/retained-new proofs and389 canonical hashes(194 inputs)/five source controls verified
in the [source-bound receipt](../../Tests/Hardening/generated-rpc-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/native execution. Native fixtures
Linux only; focused Windows/macOS separate. Host explicitly owns auth/routing/current ownership-
generation/effects/Commit/schema-version agreement/fresh coordinated epochs. No callback/implicit
queue/effects/ACK. Full function AST/attribute discovery/automatic effect binding/request-reply/
unreliable-timeout/rate hosting/non-Linux/physical/production/full RPC-replication remain open.

## Fair reliable RPC fanout

`RpcFanout` owns bounded frozen per-peer RpcCall sources and caller-thread fair admission above
existing RpcDispatchStream. Options require1..64 offers,125..4194304 logical source bytes and
1..65535 attempts. Each nonempty Begin cycle is a strictly increasing nonzero uint64 and requires
idle/no held event. Host supplies unique nonmovable borrowed stream pointers and unique nonzero
opaque peer tags; tags do not authenticate or select routes. Serialize input/peer/scheduler access.
The host keeps each peer alive until that offer completes or Cancel releases it.

Before any allocation/copy, bound the entire batch: nonnull peers/sources, nonzero call epoch/ID/
registry/method, valid generational target, argument Snapshot ID equal to call ID,<=256 known+opaque
fields with unique nonzero IDs/valid wire types, canonical PRSN charge28+7perfield+payload<=65439.
Full logical RPC wire charge is that amount+97,125..65536 per offer. Sum must fit the configured
source budget. Bounds/duplicates/cycle/busy refusal changes no scheduler/peer/channel state.
Then deep-copy every source into a staged vector before no-throw batch publication; caller source
mutation/destruction cannot affect retries. Logical caps exclude allocator/RSS/temporary/peer/RMC/
transport costs. Per-peer method/schema/typed semantics/direction/options/epoch/registry and actual
queue admission remain explicit peer Submit results at Pump; typed decoding remains host-owned.

Pump attempts at most one unfinished peer, round-robin past completed entries. Backpressure alone
retries while attempt<maximum_attempts; every other result and exhausted Backpressure finish that
offer. Exactly one held owning scalar metadata event gates further work/new batches. It contains
cycle/tag/frozen epoch-ID-registry-target-method/current peer epoch/attempt/result/retry; no source
pointer or parameter span. TakeEvent moves without allocation. A failed Submit allocation preserves
this attempt/cursor/frozen source/event/peer/channel; accepted earlier peers remain committed.
After Submit returns, only statically proven no-throw event publication/scalar/destruction remains.
An accepted/terminal offer immediately drops its borrowed peer and source charge. Acceptance means
queued RPC admission, not remote typed handling or ACK; existing exact per-peer ACK obligations remain.

Cancel drops pending data/references only, preserves cycle fence and any held event(whose retry bit
records publication time), and leaves already admitted peer/channel obligations untouched. Host may
Consume/Reset borrowed peers between pumps; frozen call epoch/registry guards report stale refusals
without automatic rewriting/retry. No cross-peer transaction, auth/routing/ownership decisions,
callbacks/IO/clocks/workers/current target checks/effects/Commit/remote ACK are implicit. Existing
Network14 Core-only/eight source-stripping/no-reverse graphs/dependencies/C ABI/NRE1-PRSN-NRC1 remain
unchanged. Implementation extends existing SnapshotStream.cpp.

[RPC fanout validation](../../Tests/Network/rpc-fanout-validation.md) passed ✅1366 required executions at `226ccb4b` in
[manual Action 47634685559](https://github.com/jimlee1972/Nexora/actions/runs/47634685559):1112 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled actual retained Clang-generated typed registry/codecs into both consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
Actual blocked-peer fairness with two uncommitted source obligations, other peer full typed handling/
Commit/exact actual ACK before first retry, large frozen source surviving input mutation and512
additional typed deliveries in256 cycles passed. Whole owning parameter/wire checks, independent
peer ACKs, held owning metadata/noalloc Take and stale captured epoch refusal after host reset passed.
All noalloc batch refusal/unique peers-tags/field bounds/structural checks/125..65536 exact charges/
configured budget,64 actual owners/exact4MiB source copies, finite Backpressure attempts, Cancel
preserving held event/fence/admitted work and terminal method/direction/registry/epoch refusals passed.
Both Begin/Pump actual allocation sweeps preserve whole source/scheduler/attempt-cursor/peer/channel
and exact retry; terminal unsigned cycle/tag and noalloc cleanup passed. Separate compiled process
matched768 independent batch scenarios: Python round-robin/skip-done/finite-attempt/frozen charge-
release/cancel/owning event/full unsigned ledger, separately authored FNV registry/schema/complete
typed arguments/nested PRSN/NRE1/NRC1 accepted wire+ACK, large-empty-opaque params and actual typed
consumers. Actual shared single server port/UDP-DTLS/two clients/three OS peers passed explicit
numeric admission/router pumping/fresh per-link private stdin PSKs, full independent registry-method-
epoch-ID-target-parameter bytes/actual typed decode. Paused client0 decode-ACK allows client1 complete
first; exact frozen retry waits actual per-peer ACK, host effects/Commit explicit, complete input/raw
fragment retained under pressure. All4 outbound calls fully handled/remotely ACKed before child0
closure; child1 then completed a fresh actual C2S RPC/default ownership denial+trusted same-input
retry/typed host effects-Commit/exact remote ACK before parent invalidated the remaining child and
retired owning queues. Actual loss/queue pressure/MTU and deterministic loopback/RMC older completed
message before newly ready message on release passed without a sleep-based value/order oracle.
Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new proofs and395 canonical hashes(200 inputs)/
five source controls verified in the [source-bound receipt](../../Tests/Hardening/rpc-fanout-native-acceptance-2026-12-06.json). Network14 Core-only/eight
stripping/no-reverse/dependencies/C ABI/NRE1-PRSN-NRC1 unchanged. No local configure/compiler/codegen/
native execution. Native fixtures Linux only; focused Windows/macOS separate. Host owns auth/routes/
current target-generation-ownership/typed handling/effects/Commit/epochs/lifetimes/IO. No implicit
callbacks/IO/effects/ACK or cross-peer transaction. Full global hosting/function AST/attributes/
requestreply/nonLinux/physical/production/full RPC-replication and parent remain open.

## Caller-clock RPC receive admission

RpcDispatchStream retains its old four-argument constructor symbol and unlimited default. An
additive five-argument constructor copies/sorts immutable RpcAdmissionRule entries: method0 is
this peer's aggregate, nonzero scopes must be registered methods; absent scopes are unlimited.
At most65 unique scopes(aggregate+64methods), calls per_second/burst1..65535, bytes per_second
1..4194304/burst125..4194304. Preflight all bounds/scopes/duplicates before rule copy. Local
policy is excluded from the existing registry hash; C ABI, NRE1/PRSN/NRC1, generated bindings,
old enum values, Network14 Core-only/eight source-stripping/no-reverse graphs remain unchanged.

New RateLimited is appended to RpcConsumeResult. Canonical outer identity/registry/method/role/
trusted ownership/nested schema preflight precedes a nonallocating aggregate+method eligibility
check, before decoded allocation. Charge one call and the full complete NRE1 message bytes to
both applicable scopes once, only after the existing reliable event receive succeeds. Refusal
or allocation failure changes no admission clock/credits/fractions/counters, stream/channel or
caller-owned input. ACKs, stale calls and pending-commit handling keep existing behavior without
quota accounting. Caller retains the same complete rate-limited message for ordered retry; do
not discard it or block control ACK draining behind it. A message larger than a configured byte
burst never becomes eligible; host chooses an explicit rejection/disconnection/reset policy.

AdvanceAdmissionClock(milliseconds) is explicit, monotonic, noexcept and allocation-free: backward
returns false unchanged, equal is a no-op; it reads no system clock and never advances channel/
transport IO. Integer thousandths retain fractional credit; clipping a full bucket drops excess.
Saturation precedes multiplication to handle uint64 MAX elapsed without overflow or floating point.
AdmissionRules is immutable borrowed storage for the stream lifetime; AdmissionState is an owning
optional scalar snapshot with remaining whole/fractional credit and saturating epoch-local admitted
call/byte counters. Serialize stream/clock/input access. Successful strictly newer channel-first
Reset refills bursts and clears fractions/clock/counters; failed Reset preserves all state.

Admission is not typed application acceptance. Host still TakeCall, decodes generated parameters,
checks live target generation/ownership, applies or intentionally rejects effects once, then Commit;
ACK pressure retries Commit without replaying effects. Typed rejection after admission consumes
credit; no refund. No callbacks, automatic IO/workers, authentication, global listener/transport
policing or request/reply behavior is added.

[Receive admission validation](../../Tests/Network/rpc-admission-validation.md) passed ✅1394 required executions at `02294af7` in
[manual Action 47639369254](https://github.com/jimlee1972/Nexora/actions/runs/47639369254):1140 regular+254 focused, zero selected skips/failures/errors.
All4nativeLinux compiled retained actual Clang-generated typed bindings into both new consumers;
shared actual compiler/header/reflection/fixture/binding and OpenSSL SDK identities verified.
512 actual typed calls passed independent full nested wire/aggregate-method full-byte charges,
noalloc quota refusals/default ownership denial/same-input retry/stale and ACK no charge/explicit
host Take-decode-Commit-actual ACK, clock-only refill/MAX saturation/owning snapshots/epoch reset.
65 copied scopes/extreme valid rates-bursts/all bounds/fraction333-334ms/byte-ceiling boundaries/
unlisted-method independence/duplex ACK with exhausted held call/typed rejection charged/preflight
priority and both complete constructor/receive allocation-failure sweeps passed with whole input/
channel/stream/quota-clock-counter strong retry.768 independent Python Fraction scenarios matched
2304 exact observations of whole-thousandth credits/counters/status/pending obligations/equal-
backward-MAX caller clocks/permanently oversized calls/full independently authored FNV schemas-
registry/nested PRSN-NRE1-NRC1 bytes+actual ACK through compiled paired channels/typed consumers.
Actual UDP-DTLS duplex/two OS peers/50000-empty typed args/default-owner denial/trusted same-input
retry/host commit-release barriers/owning old calls/epoch2 reset-ready/loss-pressure-MTU/fresh
private stdin PSKs passed caller-clock rate-limited retries; bounded complete Data staging drains
control ACKs independently. Host remains responsible for ordered complete-input retention, current
target-generation/ownership/typed handling/effects or intentional rejection once and explicit Commit;
typed rejection never refunds admission. Ten ZIP/source/recipe/jobs/JUnit/logs/SDK/all retained-new
proofs and401 canonical hashes(206 inputs)/five source controls independently verified in the
[source-bound receipt](../../Tests/Hardening/rpc-admission-native-acceptance-2026-12-06.json). Network14 Core-only/eight stripping/no-reverse/dependencies/
C ABI/old constructor/old enum values/registry/NRE1-PRSN-NRC1/codegen identities unchanged. No local
configure/compiler/codegen/native execution. Native fixtures Linux; focused Windows/macOS separate.
No global listener/transport policing/auth/implicit IO/clocks/workers/callbacks/effects/ACK. Full global
hosting/function AST/attributes/requestreply/nonLinux/physical/production/full RPC and parent open.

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
Targets remain frozen until Bind; rebinding has no automatic continuity or moving-target policy.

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


## Transactional NavMesh follower World publication

`NavMeshCharacterFollower::TickWorld(world, root_entity, actor, seconds, physics, controller,
tick, settings, collision_ready)` adds one parentless World root to the existing surface follower
transaction. The destination must exist and have a valid TRS before any allocating navigation or
motor work. It retains destination rotation and scale and writes the collision-resolved feet
position, including a valid hold. The host owns the actor/entity association, coordinate agreement,
scene lifetime and serialized access to navigation, actor, owner and World. No entity/World borrow
is retained; no orientation/yaw/root-motion authority is inferred.

Legacy Tick and TickWorld share the exact corridor/funnel/step/motor decisions. Candidate actor,
motor, face cursor, accepted tick and owning optional frame prepare before the existing strong
World.SetTransforms call, the last fallible gate. Refusal or allocation exception keeps the entire
scene, actor (including old velocity), motor, corridor cursor and tick unchanged; the same tick can
be retried. Successful publication is followed only by nonthrowing assignments/return. This applies
to Idle, NeedsPath, Arrived, Paused, WaitingForCollision and Blocked as well as normal following.
Holds retain existing velocity/streaming rules and do not accumulate skipped motion. Destination
rotation/nonuniform or mirrored scale, children, unrelated siblings and components keep the existing
World transform contract, including full inherited affine matrices.

This is synchronous caller-thread work with the existing bounded navigation allocations plus one
ordinary World publication. No World clone, added module/source edge, worker, callback, I/O, physics
mutation or persistent actor/destination borrow is added. The legacy coordinator Update retains per-agent Tick; opt-in UpdateWorld associations and
publication are scoped separately below. Batch atomicity and automatic entity mapping remain open. Existing
actor/World-origin, model/root-pivot and movement authority conventions remain host responsibilities.
Public owner/frame data layouts, C ABI and NXNM/source formats remain unchanged.

Native cloud validation passed ✅ at `353b8241` in [manual Action 47698296235](https://github.com/jimlee1972/Nexora/actions/runs/47698296235): 1,652 required executions (1,218 regular + 398 retained focused + 36 retained Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. All thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities and every old/new exact proof were independently verified, preserving 443 canonical code hashes (36 navigation-owner inputs). See the [source-bound receipt](../../Tests/Hardening/navmesh-world-native-acceptance-2026-12-06.json). See
[validation](../../Tests/Runtime/navmesh-world-validation.md). The new owner cases run on the two
selected Linux client link modes; retained Windows/macOS CPU-animation regressions do not execute
this navigation API. Production navigation/avoidance/action/root-motion orchestration, non-Linux
navigation-owner/device acceptance, physical performance and full V2-M7/parent remain open.


## Navigation goal coordinator World associations

`NavMeshCharacterNavigation::UpdateWorld(world, span<NavMeshWorldAgentInput>, seconds, jobs,
physics, controller, tick)` explicitly pairs each registered agent/borrowed character with one
parentless World root for this call. The new input contains agent, character, root_entity, settings
and collision_ready; legacy input/frame/owner layouts remain unchanged. Root IDs are not derived
from agent IDs and no association/World/actor borrow is retained. The host owns matching units,
feet/root pivots, association continuity, lifetimes and serialized navigation/actor/World access.

At most64 inputs project into fixed stack arrays. After ordinary tick/time/pool guards, World mode
checks the complete batch before allocating map/set/frame storage or collecting old jobs: registered
valid agents, finite/bounded actor/settings, distinct agents/actors/nonzero root IDs, existing
parentless roots and valid TRS. Invalid admission returns nullopt without collection, omitted-agent
cancellation, actor/World or coordinator-clock mutation. The root/actor duplicate scan is bounded
quadratic work; World lookup and existing navigation work retain their own caller costs.

The existing nonblocking Update pipeline then runs unchanged: missing agents suspend, old snapshots
collect, latest goals coalesce, only deny-all-action surface paths adopt, failure latches and query/
retained-ticket budgets remain, and dispatch follows actor processing. Each included follower uses
TickWorld, including planning/idle/navigation/readiness holds, preserving root rotation/scale and
full child affine/unrelated scene data. A late per-agent World refusal reports Rejected and preserves
that actor/root/follower movement state. Other agents and shared query collection/adoption/cancellation
may already have advanced; an accepted frame consumes the coordinator tick even when one agent is
Rejected. Retry that refused interval on a later coordinator tick with valid host association.

This is per-agent publication, not a whole-batch transaction. Ordinary allocation exceptions retain
existing partial-batch semantics: earlier actors/roots or query state can already be committed even
without a returned frame or advanced coordinator LastTick. The host reconciles actual per-agent work
and attempted ticks; there is no general same-frame allocation retry guarantee. The exhaustive
single-agent prepared-following tests below specifically have no new/retained requests, so all counted
allocations precede follower publication; their retry result does not expand the general contract.

No World/owner clone, internal wait/thread, callback, source I/O, physics mutation, new module edge,
action/root-motion authority or automatic entity lifecycle is added. Workers own existing immutable
query snapshots/results only. Calls remain synchronous and externally serialized; the pool/nav owner
and module code keep their existing retirement contracts. C ABI/NXNM and AI/Runtime/Core/follower
algorithms stay unchanged.

Native cloud validation passed ✅ at `f6fd85be` in [manual Action 47704062129](https://github.com/jimlee1972/Nexora/actions/runs/47704062129): 1,658 required executions (1,224 regular + 398 retained focused + 36 retained Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. All thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities and every old/new exact proof independently verified, preserving 445 canonical code hashes (38 goal/World inputs). See the [source-bound receipt](../../Tests/Hardening/navigation-goals-world-native-acceptance-2026-12-06.json). See
[validation](../../Tests/Runtime/navigation-goals-world-validation.md). New navigation-owner cases
execute only in selected Linux client Modular/Monolithic profiles. Retained Windows/macOS CPU-
animation/GPU/offlineMetal/fault profiles keep their own scopes. Physical/non-Linux navigation-owner/
production/action-root-motion orchestration/full V2-M7/GFX/parent remain open.

## Prepared Runtime NavMesh batch admission

The optional AIIntegration cell owner now exposes explicit `ApplyPreparedTiles` for up to 32
already prepared current desired keys selected by its last accepted Synchronize. It preserves
Runtime residency/occupied-pin admission and pending capacity reservations while publishing one
mesh generation. Failed adoption retains topology, cancellation, failure and clock state; successful
adoption cancels only affected reads and retains their charged identities until ordinary collection.
Live readiness changes immediately; frame Metrics is unchanged until Synchronize. The host must
synchronize changed Runtime demand first and continues to own all collision/content coordination.
No automatic physics publication or Runtime-to-AI dependency is introduced. See the
[contract](../AIIntegration/README.md#prepared-runtime-cell-tile-batches) and
[authored tests / pending native acceptance](../../Tests/Runtime/navmesh-prepared-batch-validation.md).
Historical native receipts do not certify this API; full V2-M7 and parent acceptance remain open.
