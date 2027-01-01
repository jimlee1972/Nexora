# Standalone 2D gameplay Player

The standalone Player allows up to 32 MiB per gameplay state allocation, including
the Zig instance context and simulation scratch buffers. Requests above that size
are rejected with the requested and allowed byte counts in `game.log`.

Startup and device replacement use [bounded GPU budget recovery](../../Engine/Presentation/README.md#surface-creation-under-pressure).
After a refusal, the host retries at the current size before requesting smaller
windowed client extents. Fixed and borderless windows keep their size.
TwoD recording, replay and capture keep the requested extent. The report includes `gpu_creation_retries` and
`gpu_creation_resizes`. Native acceptance remains pending.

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
the latest device. Frame traces sample the presenting device before LRU retirement.
Time spent retiring textures falls into the next frame interval. Native fault recovery
acceptance is pending.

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

Native presentation enables the automatic [adapter budget](../../Engine/RHI/README.md#shared-adapter-admission).
`gpu_adapter_budget_active` distinguishes a saturated adapter with zero
headroom from disabled accounting. `gpu_headroom_bytes` reports the smaller
remaining allowance or null when unbudgeted. `gpu_unassigned_usage_bytes`
reports the shared residual. `gpu_adapter_usage_retained` indicates that a
capacity estimate reused a recent measured sample.
A refused acquire suspends presentation and releases up to eight low-priority
streamed Atlases between frames. The streaming plan can reload them on demand. A refused
draw completes the current image and retries the same packet once. The retry and the next
119 successful packets use the basic Sprite pass without optional linear lighting and
bloom. At 90% of either local or adapter allowance the same cooldown starts.
Recovery requires both to return to 75% or below. With project Atlas streaming enabled,
a refused draw switches to the lower mip during the retry itself. The Player retires
old generations and all IDs in the failed upload plan between images, since a prefix
may already be resident. It replans from the same extracted pixels without replaying
gameplay. At unchanged quality it retains visible residents and drops cold entries.
Only the accepted plan contributes recorded upload bytes and visibility. Eviction counts
exclude failed uploads whose native ownership is unknown.
Tightly packed even RGBA8 pages from 4 to 4096 pixels per axis use one lower mip
(nearest or alpha-weighted). At critical pressure, pages at least 8 pixels per axis
with dimensions divisible by four use two reductions. The cache target halves at each
level while protecting visible pages. Recently reused pages get priority over cold pages for 30 planning ticks.
Full detail reloads from the original pixels. Upload warmup still hides partial generations.
A second draw refusal ends the image and defers the packet. Suspended reacquisition
also defers without another present. The Player backs off for 8 ms and continues audio
and world housekeeping. Before planning again it retires uncertain upload IDs even if
mip quality is unchanged. Deferred packets increment `gpu_deferred_packets` and contribute
no `native_frames` or accepted upload bytes. Recording, replay and the requested capture
tick still require their frames. The report includes adapter budget and reservations plus surface recovery
passes and bytes. Native pressure and visual recovery acceptance are pending.

`NexoraTwoDPlayer` is an engine-owned host for an explicitly selected trusted V3 gameplay library.
It builds with `NEXORA_ENABLE_2D=ON`, independently of the Zig compiler and the Editor. A game can
implement its rules entirely in Zig using the existing public tables. No sample entities, test
Atlas, scripted movement or automatic module reload are injected in project mode.

```sh
NexoraTwoDPlayer --run-2d-project /path/to/game.nx2game
NexoraTwoDPlayer --run-2d-project /path/to/game.nx2game --frames 60
```

The first command presents until native window close. `--frames N` explicitly selects a bounded
headless run (1..100000); add `--native` for actual bounded presentation. Headless runs do not
poll system gamepads; native runs retain physical gamepad input. `--report FILE` retains
JSON observations. Invalid/missing content and callback failures exit nonzero without a success
report. The native-enabled `NexoraProjectPlayer` accepts the same `--run-2d-project` command when
2D is enabled; its verification-only build retains the existing minimal dependency boundary.
Windows uses `wmain` and UTF-16 native paths; the command boundary converts to UTF-8. Package roots,
module source directories, descriptor titles and save directories can contain Unicode. Generated
relative package filenames use ASCII to preserve the existing VFS contract on Windows.

Native runs accept `--backend auto|dx12|vulkan|metal`; `auto` retains the platform default.
An explicit backend requires native presentation (including the default unbounded project mode),
and an unavailable requested backend fails with its surface error instead of falling back.
Vulkan must be enabled in the build. `surface_backend_requested` records the request, not a
claim that `auto` selected a particular API. Reports also retain available native device IDs,
DPI scale range, focus/key/mouse/wheel event counts and unfocused movement frames. These are
observations, not an automatic physical-input, appearance or audibility acceptance.

`--frames N` bounds host-loop iterations. `native_frames` counts successful surface presentations;
recoverable resize results can make it differ from UI updates or Sprite draw totals. Reports expose
existing `acquired_frames`, `presented_frames`, `recoverable_present_frames` and backend-specific
`last_platform_result` diagnostics. Vulkan resize recovery is accounted separately from delivered
frames; these counters do not change presentation behavior. Headless surface observations stay zero.

## Export a game

Build `NexoraTwoDPlayer` using a target-host Monolithic Shipping preset, and build the Zig DLL
separately using the same target architecture and the public V3 binding. Create `game.json` next
to the module and your own assets:

```json
{
  "schema": 1,
  "id": "com.example.mygame",
  "title": "My Game",
  "scene": "Main",
  "module": "bin/gameplay.dll",
  "audio": "optional",
  "tile_atlas": [17, 23],
  "assets": [
    {"kind": "atlas", "path": "Content/World.nx2atlas"},
    {"kind": "clip", "path": "Content/Walk.nx2clip"},
    {"kind": "wave", "id": 1, "path": "Content/Hit.wav"},
    {"kind": "font", "id": 1, "path": "Content/UI.nxfont"}
  ]
}
```

Use your Atlas's actual full `[high, low]` ID for `tile_atlas`, or omit it if no Tilemap is needed.
Without it tile callbacks return `UNSUPPORTED`. Game logic names the configured startup scene via
`load_scene`; this host provides one scene, a 1024-instance pool and copied component access.
Other scene names and rendered/physics spawn descriptors return unsupported. An empty asset list
and UI-only modules are valid. Atlas/Clip identities and dependencies must match their payloads;
all Atlases, then Sprite sources, then Clips are admitted independently of descriptor order.
Schema-2 source Clips require their complete preloaded source/Atlas closure, use the existing
`clip` kind and retain region zero in C animation results; query the source API for the selected
frame UUID. Legacy Clips keep schema 1. No source art is bundled
by the engine. The game supplies its own assets and redistribution licenses.

From a Windows x64 MSVC developer shell:

```powershell
python Tools/TwoD/ExportGame.py path/to/game.json `
  --runtime build/windows-showcase-shipping/bin/NexoraTwoDPlayer.exe `
  --compiler build/windows-showcase-shipping/bin/NexoraTwoDAssetCompiler.exe `
  --vc-redist "$env:VCToolsRedistDir/x64/Microsoft.VC143.CRT" `
  --output dist/MyGame
```

With the Visual Studio multi-config generator, the executable directory is
`build/windows-showcase-shipping/bin/Shipping/`. Substitute that directory in the example above;
`bin/` is the single-config layout. See the [tested MSVC commands](../../Tools/TwoD/WindowsAcceptance.md)
for the explicit Visual Studio 2022 configuration and matching CRT selection.

The export validates contained relative source paths, rejects symlinks/traversal, cooks canonical
`.nx2atlas`/`.nx2clip` sources (or copies existing `.nxcook`), and copies the executable, selected
module, WAV and font atlases to a fresh output. It checks dependencies with `dumpbin` on Windows
or `ldd` on Linux, rejects Editor/shared engine dependencies in Shipping, and copies imported
MSVC runtime DLLs from the explicitly supplied redistributable directory. Output is published
only after staging succeeds. `inventory.json` records SHA-256 hashes. Double-click `Run.cmd` to
launch; no Python, compiler, Editor or source project is needed at runtime. OS/graphics/audio
prerequisites and redistribution licensing remain the distributor's responsibility.
`--allow-development` is for automated internal tests only: its inventory marks that fact and
it can copy engine libraries/use the build host CRT. It is not a standalone Shipping package.

When the executable or a module imports `vulkan-1.dll`, also pass
`--vulkan-loader path/to/redistributable/vulkan-1.dll` with the matching architecture. The Vulkan
loader is not a Windows OS DLL: a static import requires it before `main`, including headless
or DX12 execution. Export copies only this explicitly supplied loader, recursively checks its
imports and includes its hash in the inventory. Missing/misnamed loaders and unresolved transitive
imports fail before output publication, including development test copies. A Vulkan-disabled
DX12-only binary needs no loader argument. Host fixture and Zig project acceptance scripts accept
the same option. Supplying the loader does not install a Vulkan ICD/GPU driver or establish
clean-host acceptance; publish a newly hashed package and rerun that host gate. Preserve the
redistribution license obligations of the selected loader along with the existing CRT/assets.
The exporter currently targets Windows and Linux. It never changes existing output directories.

## Text and fonts

Bake a bounded UTF-8 corpus containing all UI strings on Windows with a licensed installed font
or an explicitly supplied licensed font file:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Tools/TwoD/BakeWindowsFont.ps1 `
  -TextFile Content/strings.txt -Output Content/UI.nxfont -FontName "Microsoft JhengHei"
```

`-FontFile` supports a local TrueType/OpenType collection through private GDI registration; its
first family is selected. `-PixelSize` is 4..96 and `-Columns` is 1..32. The baker checks actual
font glyph coverage, rejects missing glyphs and supplementary-plane characters, and publishes
atomically to a new file. It adds space and ignores control characters. It does not silently
substitute tofu or ship a system font file. This is a BMP atlas baker for HUD/menu CJK text,
not general shaping, dynamic OS font lookup or IME composition. Missing runtime glyphs remain
explicit UI errors. Zig modules can also embed the same file with `ui.registerBakedFont` and
caller-owned glyph scratch storage, including in Editor Play. Use a suitable font and retain its license for redistributed raster output.

NXFONT1 is little-endian: eight bytes `NXFONT1\0`; uint32 width/height; float32 pixel size/line
height; uint32 glyph count; `count` records of uint32 codepoint and nine float32 values
(advance, x, y, width, height, u0, v0, u1, v1); then tightly packed RGBA8. Dimensions are at most
4096, RGBA at most 16 MiB, and all metrics/codepoints/UVs pass the existing UI admission. Runtime
font handles are enumerated with `get_font(index)` in descriptor order; descriptor font IDs
1..32 reserve immutable texture identities and are not gameplay font handles.

## Input, audio and durable state

The existing services provide rebindable keyboard/mouse/gamepad actions, pointer/buttons/wheel,
active device observation, focus reset, immediate UI, WAV voices/buses and permanent storage.
Compatibility movement actions are 250/251, fire 252; UI next/previous/activate/cancel are
253..256. Games can clear/rebind these or define their own actions 1..249. Keyboard arrows/Tab,
Enter/Escape and conventional gamepad navigation bindings are supplied. Native window close exits;
Escape remains available to the game's cancel/menu action in project mode.

`audio` is `off`, `optional` (default) or `required`. Required output or explicit `--audio` fails
startup if unavailable. Optional output reports failure and retries once per second. A failed
pump closes the output and retries with bounded timing, preserving registered assets/voice state
and discarding device backlog. This is host recovery, not an audio-thread/device-notification API.
Successful submission does not establish that a person heard the sound.
Reports include `audio_open_attempts`, `audio_open_successes` and `audio_pump_failures`
to distinguish initial output, failed pumps and reopening during a device test. These counters
do not establish audibility or automatic default-device migration.

Default storage is `%LOCALAPPDATA%/Nexora/Games/game-<id>/saves` on Windows and
`$XDG_DATA_HOME/Nexora/Games/game-<id>/saves` (or `$HOME/.local/share/...`) on Linux.
`--save-directory PATH` overrides it. IDs are 1..128 lower-case ASCII letters/digits/dot/underscore/
hyphen, with alphanumeric ends. Prefixing the directory avoids Windows reserved device names.
Each Player holds an exclusive OS lease on `.nexora-writer.lock` for the storage lifetime.
A second cooperating Player fails before starting gameplay. The OS releases the lease on exit
or crash. Leave the file in place across starts. Use a local filesystem with locking support.
Independent tools that write saves directly must honor the same protocol.
The game chooses its save slots/schema and when to commit, including before exit. The host never
serializes live entity IDs, pool handles or hot-reload memory as a permanent game save. Existing
storage checks scope/schema envelope/integrity and atomically commits; corrupt state is not
silently replaced by the host. Error handling/migrations belong to the game.

All callbacks, input, mixing, module updates and rendering serialize on the host thread. Stop and
Destroy run while World and services still exist; then voices/output stop, the GPU drains and
Engine shuts down. Frame extraction globally sorts scene sprites, pooled instances and configured
tiles. Module-provided UI follows sprites in the same native submission. Assets load through VFS
with a combined 64 MiB payload budget; unknown/missing/corrupt/type/dependency failures reject.

See [the Windows acceptance list](../../Tools/TwoD/WindowsAcceptance.md) for the remaining physical
checks. Linux software Vulkan and hosted Windows CI do not establish physical PC acceptance.

## Display, DPI and safe viewport

Projects may provide optional schema-1 `display` settings for a 1920x1080 window or borderless desktop mode. Omitted settings preserve 640x480. The Player exposes the optional display service before module start, publishes real framebuffer/logical extent and DPI, and uses a game-selected safe viewport consistently for extraction and picking. UI geometry and pointer input convert DPI once. See the [display contract](../../Engine/TwoD/GameplayDisplay.md) and [Windows acceptance procedure](../../Tools/TwoD/WindowsDisplayAcceptance.md).

## Image UI service

The Player exposes the optional [image UI table](../../Engine/TwoD/GameplayUiDraw.md) alongside
unchanged UI V1 and Display. Zig composes images/nine-slice and custom buttons. Removed
image/font handles retire only after owning snapshots expire; the Player releases their immutable
native textures before the next acquire. Native release failures propagate as errors. Upper
65,536 texture IDs are reserved for automatic UI generations.

## Deferred chapter assets (SP-03)

Atlas/Clip entries may specify `"preload": false`. Deferred entries alone form the asset-service
catalog in descriptor order. A `"kind": "blob"` entry is always deferred and supplies opaque bytes
for Zig-owned parsers and existing font/image/audio registration APIs; deferred `wave`/`font`
entries are rejected rather than silently installing those services. Legacy omitted-preload
entries are still admitted at startup within the aggregate 64 MiB preload budget.

```json
{
  "capacity": {
    "active_assets": 256,
    "active_bytes": 100663296,
    "live_bytes": 134217728,
    "staging_bytes": 20971520,
    "pool_instances": 2400
  },
  "assets": [
    {"kind": "atlas", "path": "Content/Chapter.nx2atlas", "preload": false},
    {"kind": "clip", "path": "Content/Walk.nx2clip", "preload": false},
    {"kind": "blob", "path": "Content/UI.nxfont"}
  ]
}
```

This is a fragment of `game.json`; retain its normal required fields. The optional `capacity`
object requires exactly these five integer fields. Limits are 1..4096 identities, 1 byte..1 GiB
active, active..2 GiB live, 1 byte..128 MiB staging and 1..100000 pool instances. Defaults are
256/64 MiB/128 MiB/64 MiB/1024. Each file remains at most 64 MiB; only preloaded files count
toward the aggregate startup budget. Packages may therefore exceed 64 MiB without being loaded
all at once. Cooked identity/hash/dependency and contained-path checks remain in place.

The exported schema-1 descriptor appends `capacity A B C D E` and uses `deferred_atlas`,
`deferred_clip`, `deferred_sprite` and `deferred_blob` lines. A configured `tile_atlas` may be initially unavailable
when a deferred Atlas is present; Zig must load the matching UUID before painting/rendering its
cells. Legacy packages require explicit dependency requests. Old Players reject these new optional directives
explicitly; export and run with matching versions.

Sprite source entries use `{"kind": "sprite", "path": "Content/Hero.nx2sprite"}`;
add `"preload": false` for deferred loading. Export cooks canonical files with `--compiler`,
or copies an existing `.nxcook`. The Player validates cooked hash/type, payload/container UUID
and exactly one matching Atlas dependency, then the registry checks region/trim compatibility.
Preloads admit all explicit Atlas entries, then Sprite sources, then Clips regardless of descriptor
order. A preloaded source therefore needs an explicit preloaded Atlas entry; a deferred Atlas
cannot satisfy startup admission. Deferred sources appear as catalog kind 4 in descriptor order;
without indexing, request the Atlas with its source or load it earlier.
Two background reads may overlap. Each frame publishes at most one deferred result and collects
up to eight retired content textures. UI textures have a separate lifecycle. Kind 3 remains opaque bytes. These directives
admit immutable source metadata for the optional source-bearing gameplay descriptors described
below; main Editor authoring remains separate work. See [catalog validation evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SpriteCatalog-Linux-2026-11-12.md).

The [asset contract](../../Engine/TwoD/GameplayAssets.md) defines request transfer, cancellation,
clip-before-atlas removal, logical RAM/texture budgets and mandatory reader shutdown before VFS
teardown. It does not promise a fixed frame-time streamer or physical RAM/VRAM acceptance.

### Indexed streaming

Add the following optional field to the top level of `game.json` and export with the matching
Player. This example allows 16 MiB of new world Atlas pixels per frame and a 64 MiB cache.

```json
{
  "streaming": { "upload_bytes": 16777216, "cache_bytes": 67108864 }
}
```

Set both integer byte limits with `4 <= upload_bytes <= cache_bytes <= 1073741824`. Packages
without this field keep explicit dependency loading and existing upload behavior. Indexed
packages let a game request just the Clip or Sprite source. List all prerequisite files in
the descriptor. Each Atlas page must fit one upload. The full extracted set must fit the cache.
Oversized sets fail explicitly. Split large pages before export or increase the budgets.

The Player keeps at most 256 immutable world Atlas generations per surface and charges tightly
packed RGBA or selected BC mip bytes. The budget excludes UI, masks stored in separate UI resources, CPU content,
alignment, staging and driver allocations. Each frame protects its extracted Atlases, selects
missing pages within the upload allowance and evicts up to eight low-priority unprotected
generations when space is needed. Eviction runs after presentation, before reusing capacity.
A later draw can reload an evicted generation from CPU content. Texture release can wait for GPU
completion. While warming up, only the background and UI are drawn. Gameplay continues. An exact
capture tick during warmup fails explicitly. Use a loading overlay during large transitions.

The final report includes cumulative admitted `stream_upload_bytes`, peak logical
`stream_peak_bytes`, presented `stream_warmup_frames` and `stream_evictions`. Measure physical
VRAM and frame latency separately. Native acceptance of this feature is pending.

[Sparse Sprite atlases](../../Engine/Presentation/README.md#sparse-sprite-atlases)
are enabled on native surfaces. Warmup supplies hidden geometry, mask
rectangles and emission transforms for initial tile planning. Subsequent
frames can patch disjoint regions of a resident ID without another file read. `stream_upload_bytes` remains a
logical admission counter. `sparse_uploaded_bytes` counts payload recorded
for sparse transfers, including later tile updates. The report separates
resident source and backing bytes, recycled tiles, in-place extensions,
replacement heaps and dense fallbacks.
[Residency counters](../../Tools/CLI/README.md#gpu-intervals-and-mesh-pages)
separate secondary mip tiles, predicted uploads, Metal tile feedback and
device copies during heap replacement. D3D12 and Vulkan also report accepted
visibility queries and draws with nonzero coverage. Separate counters report
accepted mip probes and positive results. The report counts GPU tile
maps and the candidate pages each map contributes to those totals.
With GPU timing enabled, feedback counters track sparse draw sources
replayed or skipped and frames with complete bitmap coverage. Replays
contribute to measured GPU work. The source breakdown separates
base textures, emission textures and masks even when they share an atlas. TwoDPlayer prefixes each field with `sparse_`. Hardware verification is pending.

## Compressed Atlas companions

Store optional Atlas companions in `Textures/` under the game project root. Use the Atlas
asset ID as two unsigned decimal numbers separated by a hyphen, for example `3-9.ktx2`
or `3-9.dds`. The environment variable `NEXORA_PLAYER_TEXTURE_DIR` overrides the directory.
KTX2 takes precedence. A missing companion uses the cooked RGBA Atlas. A present file
must match the Atlas dimensions and layout. Invalid containers fail admission. Companions
are external to the cooked package and must be distributed alongside it.

Provide complete 2D BC1 RGBA or BC3 UNORM chains with no supercompression. Use at most
24 MiB per container and 16 MiB per selected upload. See the [RHI contract](../../Engine/RHI/README.md#hardware-filtered-textures).
Quality levels drop zero, one or two leading levels. The remaining levels are uploaded as
one texture. A Player worker reads and parses companions on cache misses. Frames poll
up to eight outstanding Atlas generations and keep the overlay active during warmup.
A missing file selects cooked pixels. Invalid files report errors on the owning thread.
Quality changes discard stale results. Device replacement preserves the worker. Missing Atlas
generations are batched into the surface frame including warmup and linear lighting draws.
A companion directory enables streaming with 64 MiB upload and cache defaults when
the project has no explicit budgets. Hardware acceptance remains pending.

## Offline voice and decoded PCM capacity

Optional `audio_capacity` requires exactly `assets`, `active_bytes`, `live_bytes` integer fields;
defaults are 256/64 MiB/128 MiB. Live includes old samples held by playing/paused voices. These
are separate from asset staging/content budgets. Use deferred `blob` entries for local WAVs and
`nx.dialogue.Line` to request/register/play/release one line; do not preload a complete voice pack.
The optional AudioState service reports PCM residency and exposes an independent Voice bus.
Audio V1 and original/SP-01/SP-02/SP-03 services prefixes remain supported. See
[voice integration and limits](../../Engine/Runtime/GameplayVoice.md). This is per-line/chapter
PCM admission, not compressed streaming or verified speaker output. Missing declared install
files still fail startup validation; unmapped dialogue and runtime IO/output failures can use subtitles.

## Optional lifecycle and close confirmation

Projects can negotiate Lifecycle V1 and explicitly enable a close guard from Zig. The Player then
keeps the native window alive until Zig resolves the current close token; saving and error/retry UI
remain game policy. Modules that do not enable the guard retain immediate close. Minimized/occluded
frames still call gameplay to observe transitions and save, without drawing. Observe lifecycle before
each fixed tick to prevent background combat advancement. XInput rumble expires and is cleared on
interruption/close/Stop; unsupported devices report capability honestly. See
[the lifecycle contract and Zig diagnostic](../../Engine/Runtime/GameplayLifecycle.md).

## Named standalone game executable

Configure `-DNEXORA_2D_GAME_TARGET=ExampleGame` with `NEXORA_ENABLE_2D=ON`, then build
`ExampleGame`. This opt-in target links `NexoraTwoDPlayerHost` directly into the executable;
it does not launch the generic Player as a child and contains no project-specific gameplay.
Gameplay remains in the selected V3 library. For distribution use Monolithic Shipping.

The default descriptor is `game.nx2game` beside the executable. Override its contained ASCII
filename with `NEXORA_2D_GAME_PROJECT`; absolute paths, traversal and directory components are
rejected at configure time. Normal Player options remain available. An explicit `--project`
or `--run-2d-project` overrides the implicit descriptor for diagnostics. Otherwise no arguments
are needed. Resolution uses the executable location, independently of the working directory.
Windows uses a GUI `wWinMain` entry and Unicode command-line decoding, so double-clicking the
executable creates the game window without a command prompt. Startup failure displays a generic
dialog except for diagnostic runs using `--frames` or `--report`, which retain nonzero exit codes.

Pass this engine-built executable to `ExportGame.py --runtime` just like the generic Player.
The exporter still validates dependencies, ships the V3 library and records hashes. A generated
Run.cmd remains an optional developer convenience; a game distributor may omit it and regenerate
the inventory. Keep the complete exported folder together, not only the executable.

Validation: local Windows entry tests cover implicit/explicit arguments, spaces/Unicode,
foreign working directories, two process launches and missing-descriptor rejection. Full Linux
development and Shipping CI and independent clean-host acceptance remain pending for this change.

The Player registers the optional [2D effects service](../../Engine/TwoD/GameplayEffects.md).
Capable native surfaces advertise flat point lighting and independently supported angular shadows;
headless surfaces advertise zero native
features. Zig must explicitly enable the pipeline and submit complete configurations. The host
publishes one immutable effects snapshot before updates, resolves current entity/full pool
identities after updates and carries copied styles through common Sprite/tile sorting. The same
frozen camera/safe-frame pixel rectangle prepares both geometry and world-space illumination.
No game-specific light rules or interactive diagnostic controls are implemented in the C++ host.

Selective bloom is independently advertised through the effects capability. Explicit linear mask Atlases
resolve through normal content; effect styles retain them during extraction and complete-frame rendering.
Load companion links through deferred blobs in Zig; [format and ownership](../../Engine/TwoD/EmissionAssets.md).


## DEV ONLY HD2D diagnostic

Build `NexoraZigHD2D_diagnosticBuild` and stage a persistent package with
`python Tools/TwoD/StageHD2D.py --app <NexoraTwoDPlayer> --module <diagnostic-library> --output <new-directory>`.
Use `--allow-development` only for an explicitly marked Development test copy. The inventory
includes licensed diagnostic font notices. Run its `Run.cmd` or Player with the exported project;
append `--gpu-timing` for real completed-slot per-pass timestamps. Reports retain counters,
observed owned-memory peaks and null for unavailable intervals. See
[Zig controls and validation commands](../../Bindings/Zig/diagnostic/README.md).

The interactive module has no capture delays. The separate automated validation module cycles
144 frames and uses two 1.5-second capture holds. Its wall-clock timing is not a performance test.
White HUD, synthetic test sprites and Noto font output are explicitly DEV ONLY. Native readbacks
and synthetic input do not establish physical Windows appearance, input or formal game acceptance.

## Crash and game logs

Application entry starts persistent diagnostics before gameplay loading and retains it through
module teardown and caught-error reporting. Each launch creates a unique run directory containing
`game.log`, `crash.log`, `context.txt`, `modules.txt`, and a best-effort Windows `crash.dmp`. Windows defaults to
`%LOCALAPPDATA%\Nexora\Logs`; Linux uses `$XDG_STATE_HOME/Nexora/Logs` or
`~/.local/state/Nexora/Logs`; Apple uses `~/Library/Logs/Nexora`. Set `NEXORA_LOG_DIR` to select a
writable root; the selected run path is printed to stderr. Keep the whole run directory when
reporting a failure. See [capture/retention/platform limits](../../Roadmap/en/Crash_Logging_Delivery_Plan.md).

## Authored scene catalog

The optional schema-1 `scenes` field enables actual engine-owned 2D documents. Omit it for unchanged
legacy single-scene behavior. In catalog mode `scene` is the exact listed startup path:

```json
{
  "schema": 1,
  "id": "com.example.scenes",
  "title": "Scene Game",
  "scene": "scenes/Start.scene",
  "module": "bin/gameplay.dll",
  "audio": "off",
  "assets": [],
  "scenes": [
    {"id": [101, 1], "path": "scenes/Start.scene"},
    {"id": [101, 2], "path": "scenes/Title.scene"},
    {"id": [101, 3], "path": "scenes/Main.scene"}
  ]
}
```

Paths are contained portable ASCII paths (up to 256 bytes); IDs and lookup paths must be unique.
Export requires the matching `NexoraTwoDAssetCompiler`, validates ND2D documents, and copies their
exact bytes into a fresh package. Manifest `scene_asset high low "lookup/path" "packaged/file"`
entries distinguish stable script lookup keys from generated package filenames. Inventory hashes
include every scene. Startup is loaded and activated before module `start`.

Use the existing Zig service from any game script:

```zig
const scenes = try context.scenes();
const request = try scenes.loadPath("scenes/Title.scene", .replace, false);
// In a later update: queued requests have not yet changed live content.
const transition = try scenes.status(request);
if (transition.state == @intFromEnum(nx.scene.State.applied)) {
    const scene_id = transition.scene;
    _ = scene_id;
}
```

Player processes requests after callbacks at frame boundaries in headless and native runs. Failed
requests preserve the current scene and remain visible through `status`; the module chooses its
recovery. Catalog mode rejects legacy synchronous `load_scene`/`activate_scene` to prevent mixing
two lifecycle owners. Entity spawning accepts live catalog instances, including additive scenes.
All authored scene Sprites and loaded Tilemaps share one sorted render extraction with the host
pool. [Ownership and limits](../../Engine/TwoD/README.md#packaged-authored-2d-scenes) apply.
The main 3D Editor's text `.scene` files are a different format; use 2D Studio ND2D documents here.

## Strict generation ownership

The Player uses Runtime's strict reload transaction from initial module Load. Each generation owns
its Play World, Sprite/Tilemap or catalog session, animation/query/camera values, exact pool handles
and stable host/API contexts. Render extraction resolves the current generation after replacement;
no World, Sprite or pool reference survives publication. The existing three-argument TwoD generation
factory remains available; an additive overload preserves a host's absent Tilemap capability.
C++ generation consumers rebuild for the updated owner layout; stable C/Zig wires are unchanged.

Initial dynamic Load and each replacement use a distinct host-owned temporary image. Snapshot
admission checks the selected regular file's size/write time before and after copying and never
writes the source/project directory. Candidate copies survive failure cleanup/finalizers; old
copies retire only after Runtime closes their libraries, and final Unload removes the active copy.
This avoids the strict Runtime rejection of reusing an already loaded image. The canonical SDK's
self-contained gameplay images use this boundary; sibling native dependency payloads are not copied.
Strict dynamic admission rejects TLS/Objective-C-pinned images before gameplay creation. The raw
TwoD and HD2D entry points use the SDK's TLS-free macOS panic handler to remain unloadable.

The private `GenerationHost::Reload` boundary enters read-only capture before Runtime calls
`save_state`. Cached TwoD/source/scene and external-service operations reject with `UNSUPPORTED`
during capture; ordinary state serialization cannot mutate published host values through them.
Component reads and copied input remain available. Use the boundary rather than calling the raw
Runtime Reload method. All calls, capture, staging and publication remain on the host owner thread;
Runtime closes dispatch and drains registered work leases before state capture/staging.

Candidates prepare against independent World/TwoD/scene/pool values. Input bindings, content and
deferred assets, UI, audio, storage, display/window, lifecycle and effects retain their host owners;
candidate operations through those external tables reject instead of changing live state. Their
tables may be negotiated and cached during preparation and become callable after publication.
Games opting into the canonical SDK reload lifecycle serialize values and retained handles, and
must handle unsupported preparation effects. A failed preparation owns its partial cleanup under
the SDK contract. Reload does not create a second native window or perform file compilation.

Old cached API contexts stay bound to the retired generation through Stop, Destroy and library
finalizers. Its World cleanup affects only retired values, and external service operations reject.
Rejected candidates retain their contexts through Destroy/finalizers before rollback. Normal final
Unload still allows the active generation to clean up external resources. Allocator counters outlive
all contexts, so candidate and retired state deallocations remain valid. Host API tables and scene
formats retain their C/Zig layouts; new helper ownership is private to the Player application.

The engine-owned raw Zig sample advertises its existing side-effect-free create/restored-start
behavior as reload-lifecycle capable and uses the SDK's TLS-free macOS panic handler for unloadable
dynamic images. Project-mode commands retain their explicit module selection;
this embedding work supplies no project file watcher or compiler. Packaged main Editor
source-animation/pool gameplay services and complete Editor reload acceptance remain separate work.


The focused `twod.player_reload_generations` fixture links the actual Player host factory and
generation owner. Its Linux native companion exercises 32 canonical SDK replacements, 128
rejected candidates, source reimport/repack and 192 acknowledged presentations, comparing complete
source/pool image rows before and after publication or rejection. Cached service calls from
prepare/Stop/Destroy and actual ELF/Mach-O unload finalizers exercise lifetime isolation. A
separate existing native sample process covers the complete Player loop with its bounded reload.
This does not establish 32 source SDK replacements through that entire application loop, a project
watcher, production Editor reload or complete ED-WF-08 acceptance. Full local validation passes531/531 and all14gates; fresh exact-head hosted CI
is required before delivery.

## Gameplay Sprite sources

The Player supplies `nx.getSpriteContent(services)` and `nx.getTwoDSources(twod)` after acquiring
the usual services/TwoD tables. Register an Atlas through Content first, then the canonical
96-byte Sprite source through `register_sprite_source`. Set its UUID in `TwoDSourceSpriteV1`
(or `TwoDSourceInstanceV1` for the pool); use the old pool table to destroy handles. Always check
optional acquisition results. Source-aware Player extraction resolves the immutable registry each
frame, including replacement geometry and Atlas generations; unresolved sources are unavailable.

Games may embed cooked bytes in their module and register them at Start, or use the preloaded
`sprite`/deferred `deferred_sprite` file directives above. Catalog kind 4 admits sources; kind 3
still means opaque bytes. The file-catalog Zig fixture removes its initial raw source/Atlas before
module compilation, then verifies relocated source Sprite/pool geometry and native pixels through
the same API. Editor source capture and source-animation reload remain open. The
[real Zig/relocated Player evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceAPI-Linux-2026-11-12.md)
checks scene and pooled source instances, negative scale, source/Atlas replacement and native pixels.

## Authored Sprite source documents

ND2D schema-2 scene documents embed a bounded immutable Sprite source catalog. Startup admits their
Atlas/Clip/source closure into the existing registry before module callbacks. Repeated UUIDs across
documents or file assets require identical encoded metadata; conflicts reject startup. Schema-1
source-free documents and all C/Zig tables remain compatible. The existing global capacity and
retirement budgets apply. Source paths and authoring files are unnecessary after export/relocation.
See [the shared wire contract](../../Engine/TwoD/README.md#packaged-authored-2d-scenes).

### World-space effects

During variable Update the standalone Player accepts independent mesh draws through
extension 5, shared ordering through extension 6, or posed meshes with surface
lighting through extension 7. All three write to the same frame. Submit the
current simulation snapshot even while paused. An empty frame clears the effects.
See [world mesh effects](../../Engine/TwoD/GameplayEffects.md#world-mesh-effects-in-twodplayer)
for the Zig example, camera convention, frame limits and transparency ordering.


## Offline runtime checks

Use [RuntimeCheck.py](../../Tools/TwoD/RuntimeCheck.py) from a matching SDK with an already
staged package. These operations are manual. Each mode accepts `--host` and `--project` except
`compare`. Execution modes require a fresh `--output` directory and run DX12 with fixed steps.

- `validate` invokes `--validate-project`. The player parses the package, admits startup assets,
  scenes, fonts and audio and checks catalog paths before returning without loading gameplay.
  Deferred payload decoding still requires a request. Windows named-game validation and
  automation flags suppress the startup error dialog even for malformed packages. Check
  the exit status and diagnostic log. Interactive startup retains the dialog.
- `run`, `benchmark`, `record` and `replay` accept `--frames` from 1 to 100000. A game may read
  a supplied 1–4096 byte `--fixture` from schema 1 slot `nx_fixture` in a fresh save directory.
  `--scenario` labels evidence. Game code owns the fixture format and workload.
- `record` captures only focused game-window keyboard events. `replay --keys keys.txt`
  submits sorted lines of one-based tick, numeric Window key and down bit. Both exclude
  gamepad and pointer events and reject interrupted or incomplete runs. Emit one
  `NX_STATE tick fields...` log per step for state comparison with `--baseline DIRECTORY`.
  Recordings may contain sensitive key input. Keep raw traces local.
- `capture --tick N` reads the actual DX12 back buffer before presenting it once. The output
  includes RGBA8 PNG and the tick, presented frame and dimensions. Capture stalls the queue.
  `compare A.png B.png --tolerance 0` reports first differing pixel, count and maximum channel
  error. Both images must be noninterlaced RGBA8 within 4096 per side and 4194304 pixels.
- `benchmark` collects raw submissions and joins completed GPU milliseconds by submission
  number in `frames.csv`. Missing results remain empty, including the in-flight tail.
  `metrics.json` reports sample count, p95, p99 and peak frame. CPU wall time covers the
  host loop before present, including acquisition waits. Present interval includes intervening
  work. Read and save times measure storage calls. RSS measures working set on Windows.
  DXGI local usage is process memory on the selected adapter. Texture bytes are registry
  estimates. Visible and submitted instances count sprites, not gameplay enemies.

A blob with `optional_voice: true` must exist when exporting. If absent at startup, the Player
keeps its position, warns in the title and log, and reports `missing_optional_voices`. A
dialogue line falls back to subtitles and exposes `repair_needed` for localized game UI.
An intentionally unvoiced line needs no repair. Required files still fail admission.

Multi-line label and button rectangles use glyph advances and CJK punctuation rules when
at least two lines fit. A single line keeps clipping behavior. Controls wholly outside the
logical canvas and zero-area controls are excluded from focus. Pointer hit testing intersects
the same logical canvas before DPI conversion.
