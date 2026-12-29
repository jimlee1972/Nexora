# Nexora 2D contracts

A host can set an owner-thread `GameplayBridge::SetApiVeto` callback before
lending a C table to a module. The base table, source table and extensions
consult it before synchronization, including through cached contexts. A veto
returns a lifecycle error and preserves output. The callback cannot reenter
the bridge. Its borrowed context must outlive the bridge and any reload fork.

### Authored game playback

On the idle owner thread, `GameplayBridge::SaveAuthoredPlayback` records the
entity-keyed Animator2D state machines and event payloads within 64 MiB.
Use `RestoreAuthoredPlayback` on a fresh game session after preparing the
matching scene and animations. Graph fingerprints and entity order must match.
The compact path requires an untouched instance pool and every mapped package
entity. Once the bridge issues a mutable API table or restores a full checkpoint,
it stays on the full path. This preserves edits across an immediate second save
even when the module normally obtains its table several ticks after startup.
The Player verifies playback bytes and the extracted frame before accepting
the candidate. Mutable API borrows, pool edits and Physics2D bodies can use
[main Player checkpoints](#main-player-checkpoints). Eligible sessions can
fall back to a [journal](../../Tools/CLI/README.md#session-journals).

[Integrated 2D scene services](AdvancedIntegration.md) cover SortingGroup, Sprite Sliced/Tiled
(including linear filtering), independent alpha masks, animation graphs, main-project Tilemaps
and optional [Box2D rigid bodies](../Physics2D/README.md). Scene persistence, Inspector controls,
negotiated C/Zig extensions and entity/pool ownership use the canonical Editor/Player services.
The geometry and ordering details remain in [SortingGroups.md](SortingGroups.md) and
[SpriteDrawing.md](SpriteDrawing.md); acceptance is tracked in the
[advanced Sprite plan](../../Roadmap/en/Advanced_Sprite_Plan.md).

The additive [Sprite source asset contract](SpriteAssets.md) defines separately versioned
canvas/trim/pixel-Pivot/PPU metadata, stable Atlas-region references, persistent C++ scene/pool
source UUIDs and source-aware extraction. Source scenes use additive NX2S schema 3 with a schema-2
backward reader; source-free scenes still emit schema 2. Atlas, legacy Clip and C/Zig wires and straight-alpha
behavior remain unchanged. The optional gameplay source table and canonical Player extraction are
available, alongside the source animation Clips and Editor/source-catalog consumers described
below. Main Editor source/Atlas/Clip reimport recaptures dependency closures and preserves live pool
state and playback progress through the
[owning catalog transaction](GameSpriteSession.md#source-and-atlas-reimport). Complete native
module-reload acceptance remains a separate ED-WF-08 gate.

The optional Editor's `TwoDPlayAssets` freezes validated cooked Atlas/Clip/Sprite-source closures from one
explicit Runtime asset generation without retaining the store. It resolves Clip/source Atlas
dependencies, validates frame regions and source geometry, bounds unique payload/count totals and
preserves external residency/pins.
See the [Editor ownership contract](../Editor/README.md#frozen-cooked-2d-play-assets).
The Editor also offers project-scoped source/cooked admission through
`ProjectTwoDPlayAssets`; see the [project capture contract](../Editor/README.md#project-scoped-cooked-2d-play-capture).
The main Editor now binds an optional canonical bridge to its existing Play clone with frozen
project assets and fresh Sprite/pool state; see the [host contract](../../Apps/Editor/README.md#optional-2d-services-in-project-play).
The bounded main Game View now draws frozen multi-Atlas Sprite/pool frames through the existing
GUI compositor; [contract and native acceptance](../../Apps/Editor/README.md#bounded-2d-game-view).
Main-project Tilemap configuration and authored advanced Sprite persistence use these services.
Complete module-reload workflow and physical-host gates retain their independent acceptance.

`Nexora::TwoD` is the optional `NEXORA_ENABLE_2D` module. It depends on Runtime and
Presentation, requires Asset Pipeline and Window Presentation, and is removed from headless
and Dedicated builds. Runtime remains independent of TwoD, Presentation and Editor. Public C++
consumers must rebuild; the original C/Zig V3 prefix and schema-3 World format are preserved.
The optional append-only 2D ABI extension is described below.

## Ownership and execution

All mutable services are owner-thread objects. Serialize scene extraction, queries and snapshots
with World mutations. `SpriteScene` borrows a live Runtime World/scene; destroy it before that
World. Find/FindCollider pointers borrow metadata and must not survive metadata mutation, Restore
or owner destruction. It stores Sprite/collider metadata, uses the existing transform hierarchy, and extracts
one owning World pose snapshot per frame. InstancePool instead owns independent transient
instances; it does not copy or cache entities from a World. `ExtractSprites` consumes their
validated affine matrices through the same extraction and native rendering path.

For an embedding reload transaction, `InstancePool::ForkForReload` copies slot values, free-slot
order, live membership and generations into an unpublished branch with the same handle owner.
Ordinary constructed pools still have distinct owners. Source UUID, Pivot and sorting metadata
are copied with each Sprite. Branch allocation can fail without changing the live pool.
`SwapReloadState` exchanges only branches of that owner without allocation, preserving the
live pool object's address and handle identities; borrowed Find pointers expire on success.
The other branch then owns retired storage, so its destruction/removal cannot erase transferred
live instances. Fork and either direction of exchange reject during ForEach; all access remains
serialized on the owner thread. The embedding must keep candidate handles/state private before
commit and drain all users before exchanging storage. This copies no World, animation bridge,
native resources or module callbacks by itself; integrated Editor reload remains a separate gate.

`SpriteScene::ForkForReload` copies Sprite/collider metadata into an already cloned, distinct Play
World and validates that all metadata IDs still belong to that scene. It never edits either World.
`RebindForReload` validates membership without allocation before redirecting to the identical
state moved by the embedding at commit/retirement. Editor Worlds reject these reload operations;
normal Editor snapshot/Restore ownership is unchanged. Catalog-backed bridges reject the single-scene fork/rebind API without mutation; catalog reload
requires an explicit complete session branch rather than dropping its routing/transition state.
`GameplayBridge` in single-scene mode can fork its camera,
owned animation clocks/clip values and query snapshots over these isolated bindings. It requires
distinct mutable scene/tile/pool storage; pooled branches retain the same handle owner. Its
rebind operation preserves existing API context addresses while redirecting moved World/scene
state. Fork rejects callback reentry and foreign threads before reading supplied bindings.
Host-owned resolver captures and every borrowed World/scene/tile/pool must outlive their bridges.
The caller supplies identical cloned state and keeps every branch private until admission; these
operations do not copy native IO, authorize cross-thread service access, or replace the Runtime
barrier and complete Editor transaction. Public C++ consumers rebuild; C/Zig layouts are unchanged.

Source-aware extraction has one implementation in `Scene.cpp`; the source-free overload delegates
to it. Optional source UUIDs are checked before dereference, and `SpriteGeometry` is defined in
its declared `detail` namespace. The Sprite asset codec/standalone resolver does not define a
second extraction implementation. This preserves the scene/pool source-binding and sorting
contracts when integrating the additive optional-source and pooled-extraction changes.

Each visible Atlas UUID resolves once per extraction, including unavailable results, preventing
duplicate load requests while retaining per-object unavailable counts. An AtlasResolver supplies a shared immutable Atlas and a nonzero surface-local texture generation
ID. A frame retains those owners; upload spans borrow their pixels until Draw returns. Never
mutate a published Atlas or reuse a resident ID for different bytes. IDs must be distinct for
atlas generations, surface recreation and HUD resources; the two largest IDs are reserved.
`ReleaseSpriteTextures` between frames waits for native work before reclaiming images/descriptors.
The caller retires superseded IDs; there is no unbounded automatic generation cache. Resize keeps
resident atlases. A new surface requires uploads again. UI fonts remain mutable by default.

`SpriteFrame::Draw` requests native GPU instancing through `DrawSprites`: each visible Sprite
becomes one 44-byte affine/UV/tint record; native vertex shaders generate six Quad corners.
Vulkan, DX12 and Metal issue instanced draws. The existing extraction retains CPU triangle geometry
for Editor ImGui preview and inspection; projection, sorting, culling, animation and script updates
still run on CPU. GPU submission does not upload that expanded Sprite geometry. This is CPU-driven
GPU instancing, not GPU simulation, compute culling or indirect drawing. The borrowed overlay uses
the indexed UI pipeline in the same native pass, after the instanced Sprites and background.
Atlas lifetime/sampling and linear blending remain shared with Presentation.
Sprite batching merges only adjacent matching atlas IDs after `(layer, order, descending world Y,
entity ID)` sorting; it never groups translucent geometry across intervening layers. A rotated
orthographic camera projects affine-transformed Sprite corners and culls offscreen bounds.
Extraction checks all IDs, including invisible inputs, before calling the resolver. ID validation
uses contiguous scratch storage; ordering sorts compact references to the pre-resolver matrix/ID
snapshot, skipping a re-sort when the complete order already holds. Returned geometry and Atlas
owners remain independent of input storage; no persistent per-frame input cache is introduced.
Covered AABB pixels are an overlap diagnostic, not measured GPU overdraw or fragment invocations.
RGBA8 pixels/tints follow the shared UI linear-color contract; an sRGB swapchain encodes the final
linear blend. PNG preparation preserves byte values by default; explicit sRGB authoring can
opt into import-time RGB decode into linear RGBA8. Alpha remains straight coverage. See
[the color contract and diagnostic fallback](ColorAndFallback.md), including quantization limits.

## Assets, animation and queries

✅ The optional Editor indexes/reimports `.nx2atlas`/`.nx2clip` as immutable typed payloads with
embedded UUID/sidecar consistency, bounded capacity and atomic Clip dependency publication.
No source identity is silently rewritten. See the [project source contract](../Editor/README.md#typed-project-2d-source-import).
Project capture checks current source/sidecar/Content scope before cooking; main Editor Play/Game
preview remains separate.

Atlas packing uses canonical region-ID order, bounded shelf layout and one-pixel extruded gutters.
PNG rectangle/grid slicing is provided by [PrepareAssets.py](../../Tools/TwoD/PrepareAssets.py);
packing and validation use the C++ module. `.nx2atlas` and `.nx2clip` register with the existing
ImporterRegistry/AssetCooker/BundleBuilder/AssetGenerationStore. Stable UUID references survive
repeat imports; cooked data passes existing hash/schema checks before generation publication.
The little-endian codecs reject malformed, truncated, trailing and out-of-budget data. Limits:
1,024 regions, dimensions up to 4,096, 4 Mi pixels/16 MiB per Atlas; 4,096 frames and ASCII event
names up to 256 bytes per clip; containers are bounded to 64 MiB. Unsupported PNG formats fail
before publishing an output. See [tools](../../Tools/TwoD/README.md) for formats and commands.

Animator owns a validated clip, switches atomically, pauses/resumes without resetting elapsed
clock, and emits each entered-frame event in order. Play emits no initial-frame event. Nonlooping
clips finish on their last frame. Negative/nonfinite deltas and more than 65,536 transitions per
Advance reject without advancing state; large valid steps emit every event rather than dropping
updates. A relative 1e-12 frame-duration tolerance stabilizes decimal duration boundaries across
equivalent delta partitions. It is independent of skeletal animation and application behavior.

### Source animation Clips

`AnimationFrame::source` selects a Sprite source UUID. A Clip exclusively uses source frames or
legacy Atlas/region frames. Legacy Clips retain their exact schema-1 encoding. Source Clips use
little-endian schema 2: the same magic/header, a zero Atlas UUID, then each frame's zero U32 region,
float64 duration, length-prefixed ASCII event and two U64 source UUID halves. Source UUIDs must be
nonzero and distinct from the Clip UUID. Mixed modes and ambiguous Atlas/region bindings reject.
Existing 4096-frame, 256-byte event, duration and 64 MiB codec limits apply. Older decoders reject
schema 2. Public C++ consumers rebuild for appended optional fields; C/Zig tables do not change.

`ClipDependencies` returns sorted unique source UUIDs for schema 2 and the single Atlas UUID for
schema 1. Importers, cooked catalog admission and Editor generation capture require those exact
edges. Each source must resolve to a valid source/Atlas closure before Clip publication or snapshot
acceptance. Authored ND2D documents validate all source frames against their owning source catalog;
the existing source-bearing document schema retains the embedded Clip schema 2 without a new wrapper.

Play requires a source-bound Sprite for source Clips and a legacy Sprite for region Clips. Source
Play/Advance select `Sprite::source`, preserving World transforms, style, sort anchors and source
geometry resolution. The unchanged C animation result reports region zero; read the selected UUID
through the negotiated source API. Count-only/short event buffers never consume the clock. Editing
the same source's style preserves playback; changing binding mode or source, or a legacy Sprite's
Atlas, discards it. Legacy Atlas/region fields do not affect source-frame geometry.
The source playback retains the admitted immutable Clip owner and its validated Animator copy.
Registry replacement affects future Play calls; an existing playback continues its original sequence.
Active and retained retired source Clips prevent removal of every referenced source. Clearing or
forgetting playback releases that protection when no other owner remains. Source/Atlas publication
still occurs only on the host thread. Pool publication uses the existing explicit source batch API;
rendering and asset publication do not advance animations implicitly.

SpatialIndex atomically rebuilds a sorted-ID grid of circles/AABBs. Cell references are stored
contiguously in cell/shape order; queries deduplicate candidates and return IDs in the same sorted
order. Rebuilds reuse a separate staging snapshot and publish only after complete validation.
Both snapshots retain their high-water capacity until owner destruction and enforce the same
limits of 100,000 shapes and 1,000,000 references each; an invalid rebuild may grow staging capacity
but never changes published shapes or query results. This private C++ layout change requires all consumers to
rebuild; public signatures and the C/Zig ABI are unchanged. Overlap uses symmetric masks;
Query excludes the query's nonzero ID. Sweep is an exact point/disc sweep against circles and
rounded AABBs, sorted by fraction/ID, including initial overlap. Very large queries use a bounded
complete scan. Invalid queries return no hits; invalid builds preserve the prior index. Limits:
100,000 shapes, 4,096 cells per shape, 1 Mi total references. Scene collider offsets follow the
World affine transform. Circles use the largest XY singular value; rotated/sheared boxes become
conservative world AABBs. These are overlap/query services, without rigid-body integration or Jolt
changes. Returned observations own their data.

InstancePool preallocates at most 100,000 slots, uses owner/index/generation handles and validates
entire create/destroy batches before publishing. Stale, foreign and duplicate handles reject.
Exhausted slots retire rather than wrap IDs. ForEach permits value edits but rejects structural
reentry; exceptions release its guard and preserve already-performed value edits. Validate edited
values before extraction. Borrows expire when a slot is destroyed or the pool is destroyed.
FixedStepper returns monotonic ordered fixed-step ranges and retained remainder. Excess backlog
rejects without silently dropping time; applications decide recovery and execute the returned
steps. It does not replace the Core scheduler or dispatch gameplay callbacks.

## Scene and Tilemap persistence

NX2S schema 2 wraps the unchanged schema-3 World text plus Sprite/collider metadata. Optional
`Sprite::source` references use additive NX2S schema 3; writers keep schema 2 when no source is
present, and readers accept both. Source-aware scene/general extraction resolves immutable
Sprite/Atlas closure per frame and retains the original World/Y-sort anchors. Missing sources
are unavailable; invalid published closure rejects. See [source contracts](SpriteAssets.md). Parse,
identity, membership and value validation occur in a staging World before Editor replacement.
Play Worlds reject Restore; loading into a separate Play World preserves authoring isolation.
Deleted World entities must have their metadata removed before Save; stale metadata rejects
snapshots. Scene services do not silently resurrect/unload entities or write project files.

Tilemap supports 100,000 cells with layers, collision flags, grid painting and 16x16 chunks.
Paint batches are atomic; zero region erases and duplicate coordinates reject. Negative chunk
coordinates use floor division. A rebuilt chunk index culls whole chunks conservatively against
rotated camera bounds, followed by exact per-cell culling. Explicit unloaded chunks disappear
from both rendering and collision queries. Cells share Atlas regions and the same Sprite pipeline;
collision cells become AABBs with layer-specific stable IDs. Tilemap IDs and World IDs occupy
separate query spaces unless the application remaps them before combining. Its canonical schema-1
codec preserves layers, painting and chunk state. It has no disk streaming worker or gameplay map.

## Verification and remaining host gates

✅ Portable runtime, independent collision oracle, asset-tool, authoring/Undo/Play and graphical
control contracts are in [Tests/TwoD](../../Tests/TwoD/).
✅ Linux X11/Vulkan captures check cross-atlas alpha ordering, HUD, nearest/linear sampling,
gutters, UV/pivot/flips and negative chunk render/query boundaries. Mixed native stress loads
cooked PNG/clip assets asynchronously, animates/query-updates/recycles objects, reloads GPU
generations, and records 100/1,000/5,000/10,000, overlap and sparse cases.
✅ Monolithic Linux Shipping is staged with cooked assets, SHA-256 manifest and corruption
rejection, then runs without Editor or development engine libraries.

These establish portable/Linux correctness. The [local Windows record](evidence/Windows-2026-10-14/acceptance.md)
also verifies MSVC contracts, physical DX12 mixed stress, Studio save/reopen and staged Monolithic
Shipping with Cooked loading/corruption rejection, plus 600 native Zig frames using synthetic input.
Physical minimum-PC acceptance targets **30 FPS** (approximately **33.33 ms per frame**) under the
[2D roadmap](../../Roadmap/en/2D_Roadmap.md#5-performance-and-platform-evidence) and remains **NOT ACCEPTED**.
Historical 60 FPS screening records retain their original budgets and conclusions. The
[current-main Windows VM slice](evidence/Windows-VirtualBox-Current-2026-10-16/acceptance.md)
passes CPU/cooked/hash/corruption checks, DX12 software draw/present and Zig instancing/reload;
a visible 1,800-frame desktop run and separately verified human D/W movement/Escape are retained.
The guest keeps the previously installed VC++ Runtime and has no developer tools on PATH. This
supersedes the older frozen VM package's native failure only for the newly hashed binary.
Separate Monolithic Development Studio also has human four-tab/text/preview and Save/Open evidence,
independent read-only file checks and a repaired close-button path verified to exit 0. These are
supporting authoring checks. M7 remains **PARTIAL / NOT ACCEPTED**: controller, audible device audio, integrated product/UI/text/
save/shutdown, display/DPI and Windows Vulkan acceptance stay open. The older Benchmark/VM Zig fixtures
have no audible device output. The new explicit cooked-service validation mode is documented
[with the tools](../../Tools/TwoD/README.md#integrated-cooked-service-validation): it combines
cooked async Atlas/Clip/WAV, supplied ASCII fixture UI, native input and durable position-save/reopen
in the existing real Zig host. Linux software Vulkan and null-audio submission remain separate from
physical-device/audibility and Windows target-host acceptance. Software VM rendering does not accept physical-PC performance.
The older physical developer-PC screening predates GPU instancing. Follow the
[bilingual 2D roadmap](../../Roadmap/en/2D_Roadmap.md) and its linked acceptance evidence.

## C ABI and Zig gameplay control

`GameplayBridge` supplies the canonical `NexoraTwoDApiV1` table from
[`nexora.h`](../API/include/nexora/nexora.h). The host appends `get_twod_api` to its
`NexoraGameplayHostV3` and advertises `NEXORA_GAMEPLAY_CAPABILITY_2D_API` only when the live
bridge is attached. Check host structure size **before** reading the appended callback, then
check capability and the returned table's version/size. `nexora.getTwoD` performs those checks
and rejects missing callbacks. The original V3 prefix is still sufficient for other modules;
TwoD-off hosts leave the callback null and the capability unset. Runtime has no dependency on
TwoD. The original ABI baseline is retained alongside an additive 2D V1 wire baseline.

Single-scene reload fork/rebind operations reject both `SceneSession` and `GameSpriteSession`
routers before reading single-scene metadata. Main Game ownership remains on its existing World;
this rejection preserves live animation/pool state and does not accept full main Game reload.

The bridge borrows the supplied World, its matching SpriteScene and optional Tilemap/InstancePool;
reject a mismatched World/scene at construction. ClipResolver returns immutable host-owned clips;
Play validates their UUID and binding mode (plus Atlas identity for legacy Clips) and copies a Clip
into its animator. Source playback also retains the admitted immutable owner. Unavailable clips,
Tilemap or pool return `UNSUPPORTED`. Loading/cooking/asset generations remain host responsibilities;
the module cannot read native paths, upload textures, or hold renderer pointers through this table.
The host retains the table/context and services until all modules and callbacks have stopped.
The module may retain the copied table until destroy. Destroy the bridge before its borrowed owners.

All callbacks execute synchronously on the construction thread. Wrong-thread or bridge reentry
returns `LIFECYCLE`; resolver exceptions are contained at the C boundary. Never run a module
callback concurrently with extraction, pool ForEach, World mutation, asset publication or teardown.
The legacy Sprite/pool wire cannot represent C++ source bindings. Reading those values or
playing/advancing legacy region animation on them returns `UNSUPPORTED`; outputs and source state
remain unchanged. Explicit legacy setters replace the complete Sprite value, clearing a source.
The optional `get_source_api` suffix supplies `NexoraTwoDSourceApiV1`; check the parent
`NEXORA_2D_API_V1_SOURCE_SIZE`, version and callback before reading it (`NexoraGetTwoDSourcesV1`
or Zig `getTwoDSources`). Check the returned table size/version/callbacks before use. Acquisition
accepts the original TwoD table prefix and copies only a complete supported prefix, preserving
caller tails. Historical hosts remain usable through Zig `getTwoD`.

The independent, fixed-stride source Sprite/Instance wires are 80/160 bytes on the supported
64-bit targets; legacy wires remain 64/144 bytes. Zero source UUID means absent; a nonzero UUID
supplies geometry while retaining tint, sorting, visibility, flips and transform. Registration and
resolution are host-owned; setting an unresolved reference is valid and extraction marks it
unavailable. Changing the source binding clears its animation; same-source style edits preserve it.
Pool create/read/write validate and
stage the entire batch before publishing or copying outputs, reuse existing owner/index/generation
handles and destroy through the legacy API. Duplicate writes, stale/foreign handles and invalid
values reject atomically. Null buffers are allowed only for zero count; the maximum count is
100,000. The source table shares all owner-thread, reentry and borrowed-lifetime rules above.

Every descriptor/buffer is borrowed only during its call. Outputs are copied and may be retained.
The caller must provide correctly aligned, valid, nonaliasing buffers for their advertised capacity.
No native object, C++ pointer or exception crosses the API; its context is an opaque borrowed token.

| Operation | Contract |
| --- | --- |
| Sprite/collider set/get | Existing members of the bound scene only; null setter removes (idempotently). Unknown flags/kinds, invalid geometry or missing entities reject. Sprite fields cover Atlas UUID/region, size/pivot, tint, layer/order/Y sort, visibility and flips. |
| Camera set/get | Center, orthographic vertical size and radians; finite/bounded, height at least 1e-5. Viewport dimensions remain host-owned and come from `RenderCamera` for the current surface. |
| Animation Play/Pause/Advance | UUID resolves through the host, speed/loop/event rules reuse Animator. Play resets region and clock; pause preserves time. Removing/changing the Sprite Atlas discards its playback. Explicit Advance controls time; rendering does not advance animation again. |
| Animation buffers | Null events with capacity zero probes the result without advancing. Short nonnull buffers return `UNSUPPORTED` with required event count/result and consume no time/events. Retry the same delta after allocating enough capacity. Success with a nonnull buffer commits even when event count is zero. At most 65,536 events; each name is 0..256 ASCII bytes with explicit length and no required terminator. Invalid input leaves outputs unchanged. |
| Query rebuild/overlap/sweep | Rebuild once after World/transform or collider mutations, then query the immutable snapshot many times. Metadata changes through the bridge invalidate it; external World changes require an explicit rebuild. Missing snapshot returns `LIFECYCLE`. Scene source 0 and Tilemap source 1 keep separate ID namespaces. Overlaps sort by ID; sweeps by fraction/ID. |
| Query buffers | Null hits/capacity zero probes count. Short nonnull buffers return `UNSUPPORTED` and publish only required count, no partial hits. Invalid input leaves count/hits unchanged. At most 100,000 hits; caller interprets identities within the selected namespace. |
| Tilemap | Atomic paint batches, region zero erases, collision 0/1; read cell and load/unload chunks. Uses existing Tilemap limits. `Collect` returns owning loaded visible-chunk inputs for one globally sorted extraction with scene/pool instances; unloaded chunks never appear. |
| Transient pool batches | Create/read/write/destroy up to 100,000 copied instances per call using host-budgeted InstancePool. Handles carry owner/index/generation, never World IDs. Stale/foreign/duplicate writes or destroys, invalid transforms/Sprites and exhausted capacity reject the whole batch. Buffers remain unchanged on rejection. Transform writes normalize quaternions. Read may repeat a valid handle. No entity state is duplicated into the pool. |

`INVALID_ARGUMENT` covers rejected descriptors/IDs/geometry; `UNSUPPORTED` covers absent optional
services, unavailable assets and insufficient output/table capacity; `LIFECYCLE` covers execution
violations and caught host exceptions. A failed rebuild preserves the previous query snapshot.
There is no blanket rollback across several successful API calls made by a module.
After entity destruction the host calls `ForgetEntity` for every `LastDestroyed()` ID, including
descendants, before saving or retiring the scene. Unloading a module does not destroy host-owned
entities, animation state, tiles or pool instances. Reload can reuse migrated IDs/handles; the
host reclaims content at scene/session teardown. If new content must be rolled back after a
failed module start, the embedding owns that transaction.

The optional Editor's `TwoDPlayContext` supplies an owning isolated document snapshot with
frozen Atlas/Clip, copied Tilemap and a fresh 1..4096-slot pool around this bridge. It combines
scene/pool/loaded tiles through the existing extraction path with a shared 100,000-input cap.
Modules must stop before the context is destroyed; owning extracted frames retain Atlas pixels
afterward. Source history, source assets and native texture ownership remain separate. See the
[Editor contract](../Editor/README.md#owning-isolated-2d-play-context). This prerequisite does
not attach the bridge to the main project Editor or complete its Game View/reload acceptance.

The [Zig sample and usage guide](../../Gameplay/Zig/README.md) exercise static/dynamic loading,
fixed input/Transform/Sprite/animation/query control, bulk pool updates, Tilemap and migration.
`twod.gameplay_bridge` tests failures, buffer retries, query snapshots, lifetime cleanup,
thread/reentry, atomic batches and stale handles. The real Zig compiler checks every wire size
and field offset against C++ in `gameplay.zig_twod_wire_layout`; C11 and metadata gates also run.
Linux/Xvfb/Vulkan `gameplay.zig_twod_native` holds a normalized D key through 600 presented frames
and verifies Zig movement, reload and balanced allocation. This is engine control evidence,
not game rules or a physical-PC performance result.

## Optional gameplay UI

The optional C/Zig HUD, menu, supplied-font and native overlay contract is documented in
[GameplayUi.md](GameplayUi.md). `GameplayUi` stays within TwoD's existing Runtime/Presentation
dependencies; the host supplies immutable rasterized fonts and frame input, and retains owning
`GameplayUiFrame` snapshots through native drawing. No gameplay rules or font substitutes are added.

## Optional gameplay content

[GameplayContent.md](GameplayContent.md) documents cooked Atlas/Clip registration through Zig,
UUID discovery, dependency validation and owning native resolver generations. It reuses the existing
2D codecs and Sprite pipeline, with no additional module dependency or game-specific C++ loading.

## Display service and safe viewport

The standalone Player supports independently negotiated display state, project window settings, game-selected aspect bounds and DPI-correct logical UI. Camera gameplay policy stays in Zig. See [GameplayDisplay](GameplayDisplay.md); native Windows acceptance remains separate from portable implementation tests.

## Image UI and reusable fonts

The optional [image UI service](GameplayUiDraw.md) supplies copied RGBA images, clipped images/nine-slice, style-free interaction, glyph metrics and reusable font slots. The general Player handles snapshot-aware native texture retirement. Zig owns screen composition; final-art and physical acceptance remain open.

## Deferred assets and residency

The optional [asset lifecycle service](GameplayAssets.md) provides bounded catalog requests,
explicit content removal, retained-generation budgets and snapshot-aware native retirement.
The Player retains legacy preload defaults and adds deferred Atlas/Clip/opaque files plus
configurable content/pool capacities. Optional [indexed streaming](../../Apps/TwoDPlayer/README.md#indexed-streaming)
resolves requested dependencies and budgets native world Atlas residency. Games own transition
and event policy in Zig.

## Gameplay generation staging

The optional [gameplay generation owner](GameplayGeneration.md) stages complete mutable TwoD
values for strict Runtime transactions, retaining source clocks, queries, scene requests and exact
pool handles. Embeddings own callback quiescence, candidate/retired contexts and isolation of other
services. The standalone [Player embedding](../../Apps/TwoDPlayer/README.md#strict-generation-ownership)
adds stable generation contexts, read-only save capture and candidate/retired external-service
admission. Main packaged Player/Editor services and complete source-animation reload acceptance
remain separate integration work.

## HD2D effects snapshots

The [optional effects service](GameplayEffects.md) validates and owns atomic pending/active
snapshots on the host thread. This contract-only foundation advertises no native capability by
default; renderer, diagnostic and SDK acceptance remain separate roadmap stages.

The optional [emission companion contract](EmissionAssets.md) provides separate linear masks/metadata,
Zig blob parsing and ordered selective bloom without changing Atlas/Clip or Sprite ABI.

## Packaged authored 2D scenes

`AuthoredScene` reads ND2D schema-1/2 2D Studio documents: NX2S World/Sprite/collider
snapshot plus optional embedded Atlas, Clip and Tilemap. `TwoDDocument` uses this same codec;
Shipping never links Editor. A `.scene` extension is supported by Studio and does not turn a
3D Editor text scene into an ND2D document. Schema 2 adds owning Sprite source metadata; per-scene
Zig module binding remains separate. Open/validate with the appropriate editor; incompatible
bytes reject, rather than being treated as an empty scene.

Source-free encoding remains byte-identical schema 1. Schema 2 appends a little-endian U32 count
(1..4096) after the four existing length-prefixed sections, followed by length-prefixed 96-byte
`.nx2sprite` schema-1 records in strictly increasing UUID high/low order. The complete document
retains its 64 MiB wire limit. Duplicate/noncanonical catalogs, unsupported versions, trailing bytes,
missing source bindings, Atlas/Clip identity collisions and incompatible Atlas/region/trim geometry
reject before publication. The encoder canonicalizes source order; all geometry uses the shared
`ResolveSpriteAsset` implementation. Source-bearing reference validation checks the complete immutable
Atlas once, then shares the resolver's per-source metadata/region/geometry checks. Its source-catalog
cost is O(regions² + sources × log(regions)), avoiding repeated full Atlas overlap scans during edits.
Returned `AuthoredScene` owns every record; C++ consumers rebuild.

Player admits each document's Atlas, Clip and source records into the existing content registry
before gameplay starts. Equal UUIDs across scene/asset catalogs require byte-identical metadata;
conflicting owners reject startup. Existing global registry/byte budgets still apply, including
embedded assets, and scene imports preserve source UUIDs when remapping entity identities.

`SceneSession` owns immutable validated catalog sources and live Sprite/Tilemap metadata, borrowing
an exclusively managed Play World. The session and World outlive `GameplayBridge` and every module
using its stable API context. Serialize all operations on their construction thread. Stop modules
before destroying the bridge/session; drain render readers before calling `Process` outside module
callbacks, after `World::EndFrame`. Load requests never execute inside a Zig callback.

Scene V1 supports exact catalog-path resolution, deferred Replace/Additive/Unload, status, primary
and instance info without changing the C/Zig ABI. One request may be queued; another returns
`BUSY`. Status retains the current and most recently completed request. Replace retires all
nonpersistent session instances, Additive retains the primary (unless none exists), and unloading
the primary selects the first retained instance. Persistent instances survive Replace and reject
explicit unload. Unloading the last instance rejects. Duplicate Additive assets reject; Replace
can reload the same asset. Camera info is zero because this 2D camera is a service value, not a
3D camera entity.

Preparation validates and stages the World, fresh monotonically allocated entity/scene IDs, remapped
parents, Sprite/collider keys and owning Tilemaps before publication. The live World and every
metadata owner remain unchanged on failure/exception. A successful no-throw publication expires
all World/metadata borrows; retired scene records are collected without recycling IDs. Stale entity
IDs cannot address replacement content. Requests are Queued/Applied/Failed/Cancelled; stopped APIs
return `LIFECYCLE`, while status remains readable on the owner thread for cancellation inspection.
Malformed/missing paths, flags, duplicate loads and forbidden unloads conserve output buffers.

Limits are 64 catalog entries/live instances and 100,000 combined authored entities/tiles. Player
also bounds all eager source payloads, including scene documents, to a combined 64 MiB. Embedded
Atlas/Clip UUIDs may be shared only with identical payloads. Immutable assets are eagerly admitted
and remain resident for the host session; scene unload retires live entities/metadata, not shared
content residency. Missing/incompatible documents fail startup/export without replacing output.

The catalog bridge routes Sprite/collider/animation and entity queries across all live instances;
scene transitions invalidate query snapshots and prune retired animation state. Primary changes
reset the service camera. Tilemap editing/queries address the primary's Tilemap (or return
`UNSUPPORTED` without an Atlas); rendering globally sorts tiles/Sprites from all instances.
Transient pool handles, content, UI, input and effects remain host-session services. Gameplay must
release/reset its transient instances and bindings when changing modes; scenes do not silently
reassign pooled handles to entities. Legacy single-scene bridge behavior is unchanged.

See [Player descriptor/export](../../Apps/TwoDPlayer/README.md#authored-scene-catalog) and
[Studio selection](../../Tools/TwoD/README.md#multiple-authored-scenes). Portable regressions are
`twod.scene_session`, `twod.scene_project_zig`, `twod.authoring_contracts` and
`twod.project_manifest`; the SDK consumer additionally exercises real Zig/native DX12 transitions.

## Optional main-game package Sprite admission

`GameSpriteAssets` consumes Runtime's owning auxiliary NXABs without an Editor dependency.
Load validates payload codecs/UUID/dependency agreement, once-per-Atlas region indexes and source
trim closure, with 4096 assets/64 MiB payloads. It owns shared immutable decoded data and no files,
store, World, callback or publication authority. Copies retain matching immutable texture identities.
Extraction borrows one current `GameSceneView`, remaps template IDs through each live instance and
uses one actual World pose snapshot per scene. It returns an owning source-aware frame; retained
Atlas owners outlive draw submission. Source geometry and negative scale use the common extractor.
Destroyed authored entities contribute no geometry; malformed/unresolved metadata rejects.

The default 2D camera is centered at (0,0), rotation zero and vertical size 20. It projects a flat
Sprite overlay independently from the 3D camera. At most 100000 live Sprite inputs enter a frame.
The existing common extractor limit of 64 resolved Atlases per frame still applies; native Build
data admission checks the candidate before publication.
Each Atlas receives a monotonic immutable texture ID in [2^57,2^58); the native surface drains
before the asset owner is replaced/destroyed. Per-frame uploads borrow only for the native call.
Capability-4 catalogs additionally admit immutable legacy/source Clips with exact payload dependencies,
all legacy Atlas regions and complete source closure. `ResolveClip` returns a shared immutable owner
that survives catalog destruction. The same asset/byte budgets cover Clips and no playback starts
implicitly. This is packaged reference rendering and asset admission, not gameplay Sprite/pool APIs,
live source animation or hot reload.
See [the Runtime boundary](../Runtime/GameProjectPackage.md#sprite-source-capability-3).

## Main packaged-game gameplay metadata

The optional [GameSpriteSession](GameSpriteSession.md) augments the main native Player's and
configured Editor's existing
Runtime World and scene service with owning mutable Sprite/collider values, a stable source-aware
GameplayBridge and a bounded pool. Candidate scene metadata/frame admission precedes World commit;
retained instances preserve gameplay styles, animator clocks and pool handles. Current-frame
extraction combines remapped scene and pooled values without replaying immutable references.
The existing optional C/Zig 2D/source/animation/pool APIs are reused, with no Tilemap or mutable
content registration. Source-free/StaticView hosts retain their prior table. Configured Editor
Play guards the parent/source tables by gameplay generation and forks/rebinds this owner inside
the existing World reload transaction. Retired callbacks retain their quarantined World/metadata
until module teardown. Asset watching/publication, reimport and complete strict reload with 32
actual Zig replacements remain parent work; see the linked owner contract for the CPU/native scope.

## Player Atlas upload lifetime

`SpriteFrame::Uploads` includes the source Atlas ID alongside the surface generation.
`DrawLinear` accepts an optional prepared upload vector borrowed only for the call.
An empty prepared vector reuses resident textures. Without an override the frame
continues to supply its original RGBA data. See the [Player companion policy](../../Apps/TwoDPlayer/README.md#compressed-atlas-companions).

## Main Player checkpoints

`GameSpriteSession::Checkpoint` captures dynamic scene metadata, Tilemap revisions,
camera, published spatial indices, clip and state machine playback, pending events,
pool generations and free order, plus optional Physics2D state. The entire block
is bounded to 64 MiB, including nested physics and animation data. Import into a disposable paused Player after restoring
the corresponding World and scene mappings. The NPS3 payload references that
World instead of embedding each scene again. Standalone Sprite scene snapshots
remain self-contained. The reader also accepts NPS2 payloads.

The replacement adopts the saved capacity (1–100,000 slots) even when startup
allocated a smaller or larger pool. NPS3 reconstructs the never-issued tail of
the free stack from the capacity and stored slot count. Recycled slots retain
their generations and exact allocation order. The replacement can reclaim the
saved pool identity even when startup allocated a different one. A live unrelated pool or its reload fork blocks that import.
The bridge stays in place so a borrowed gameplay API remains valid.
At 1280 by 720, the Player checks geometry and resolves draw, mask and emission
textures to package Atlas IDs. It also compares sampling, clipping and lighting
settings. A changed GPU texture number alone does not affect the check.
Discard the candidate on any failure.

The Linux Vulkan fixture `twod.player_session_reload` launches the CLI and a new
Player for each load. It compares captured frames after immediate re-saves,
checks the migrated module can read and edit the same pooled instance, and
changes a draw signature under a valid file checksum to exercise rejection.
Native round-trip acceptance is pending.
