# Nexora 2D Engine Roadmap

Bounded Box2D operation history reconstructs contact and sleep state in a separate world. Legacy or over-limit snapshots keep logical restore. Native continuation checks are pending.

Player plans up to three sparse mip levels and predicts adjacent tiles without enlarging the heap. D3D12 and Vulkan use draw visibility and optional GPU mip footprint maps to prioritize sparse pages. Normal playback samples one draw per frame. GPU profiling attempts every sparse UI and linear world source and reports incomplete frames. A single-tile query remains available as fallback. Probes rotate across base, emission and mask textures. Masks request only level zero. Metal uses completed GPU tile feedback for eviction and copies retained regions on the device during heap growth. Native acceptance is pending.

The [Player Atlas cache](../../Apps/TwoDPlayer/README.md#indexed-streaming) can prefetch hidden Sprite, mask and emission regions during warmup, recycle sparse tiles as the camera moves and fall back to full uploads. Logical and physical counts are reported separately. Native pixels and pressure tests are pending.

[Main Player checkpoints](../../Engine/TwoD/README.md#main-player-checkpoints) retain dynamic Sprite state through repeated saves and check resolved draw bindings on restore.
The Linux Vulkan test `twod.player_session_reload` covers a late API borrow, masked frame readback, a V3 replacement, pool handles and a mismatched signature. Native acceptance is pending.

### Indexed streaming pending native acceptance

Optional [Player streaming](../../Apps/TwoDPlayer/README.md#indexed-streaming) adds automatic
Clip and Sprite dependencies, a per-frame Atlas byte limit, surface LRU eviction, upload metrics
and Metal blits alongside existing DX12 and Vulkan command copies. C and Zig tables are unchanged.
Only static checks ran. Native gameplay assets, project manifest, Sprite catalog export, GPU
pixels, RAM/VRAM, transitions, recovery and frame pacing remain pending. M6/M7 status is unchanged.

### Concurrent deferred streaming pending native validation

[GameplayAssets](../../Engine/TwoD/GameplayAssets.md) now overlaps two reads and decodes within
the existing staging budget. Submit dependencies together in any order. Publication follows
Atlas, Sprite source, Clip and opaque order within a batch, one result per Tick. The Player
collects up to eight content textures per frame. C and Zig tables are unchanged.
C++20 syntax, formatting and diff checks passed. New concurrency and retirement cases await
manual native execution. Upload latency, peak memory and M6/M7 acceptance remain open.

### Standalone 2D integration pending native acceptance

Windows diagnostic arguments, including standalone project validation, now suppress the startup error dialog so automation can collect the exit code. Interactive launches retain the dialog.

The [Player](../../Apps/TwoDPlayer/README.md#offline-runtime-checks) adds per-present traces,
DX12 capture, keyboard replay, isolated saves, writer exclusion, optional voice admission and
multiline CJK layout. [Asset preparation](../../Tools/TwoD/README.md#atlas-pages-and-runtime-checks)
plans full-resolution pages. [Deferred IO](../../Engine/TwoD/GameplayAssets.md) moves verification
and decoding to background workers. Static source checks only. Native builds, device validation,
cross-process recovery, game-specific scene evidence and SDK publication remain pending.

### Exported navigation capacities: compile repair pending (2026-12-04)

Source8a6e7984/full47340060855 Windows mimalloc145065621334 fails before CTest with MSVC
C2487 for the second comma-declared constexpr member MaximumQueries. The two public size_t
capacity declarations are now separate; both64 values, class export and all budgets are unchanged.
The earlier NodeId expectation repair also awaits actual Windows qualification. New-source full
native acceptance remains pending; originals are preserved. [Evidence and limits](../../Tools/Build/evidence/EditorWorkflow/MSVC-Navigation-Limits-2026-12-04.md).

### Preserved Windows compile failure; typed-expectation repair pending (2026-12-04)

Source9c9b5b4d/full47335208585 Windows mimalloc145048993372 fails before CTest:
MSVC C4389/C2220 for optional unsigned NavNodeId versus int expectations1026/1025.
The same two expected values are now explicitly typed; predicates and warning policy are unchanged.
New-source complete native acceptance remains pending. Original worker failures and physical/image/
full-parent gates remain separate. [Failure and repair scope](../../Tools/Build/evidence/EditorWorkflow/MSVC-NavNode-2026-12-04.md).
✅ Independent reader source9c9b5b4d/read-only47335807170 passed64 guards and verified the
same original920 three-report artifact bytes; it executes no native test and does not replace a failed producer.

### Original macOS cook failure and bounded read-only diagnosis (2026-12-04)

Original source92016424/full47321357973 macOS mimalloc145001777669 fails the unchanged worker
retry-budget assertion with KeyError `attempt`:317=310passed+6skipped+1failed. ✅ Collector
source86d63339/read-only47325975956 verified the original2,941-byte ZIP and three JSON hashes,
with55 existing plus8 diagnostic guards. The actual service row remains running at attempt2;
the original completed CLI status was not retained, so cause remains unclassified. This does
not qualify that failed producer. The bounded test-only helper now retains one redacted last
completed observation for later caller assertions; new-source native acceptance remains pending.
Original inputs/assertions/deadlines, unrelated failures and all physical/image/full-parent gates
remain unchanged. [Evidence and limits](../../Tools/Production/distributed-cook-failure-inspection.md).


### Preserved integration failure; full acceptance pending (2026-12-04)

Source85fa manual Build47254790752 has a mandatory Windows mimalloc worker failure:
313=304 passed+8 skipped+1 failed. Actual exit/streams were not retained by the old driver;
cause remains unclassified. PR858 was a draft at that point. Bounded test-only failure retention/control is
implemented with11 local pure guards; hosted process acceptance passes at source888159ca below.
Final integrated-source full CI remains pending. [Preserved failure and diagnostic scope](../../Tools/Production/distributed-cook-acceptance.md#preserved-windows-failure-and-diagnostic-retention-2026-12-04).
Earlier source3ab3 success stays source-specific; original failures and all broader gates stay open.

Earlier integration includes delivered PR863/864/main3ec7dba2. Its source27ca exact-tree
merge and114 selected Linux cases were independently checked; the new combined source still
requires full manual CI/actual receipts/reviews. Original85fa run is terminal:21 successful jobs,
failed mimalloc plus failed aggregate, one expected skip. The d655 base guard stopped before
any PR-head update or Build dispatch. That checkpoint’s cloud recipe requires38+38+19+19=114; earlier
88/94/102-case evidence cannot accept that updated recipe.

Subsequent PR865/866/main e6bbcc8f is also integrated. Actual sourceb675 logs verify122 selected
Linux cases and the exact feature tree; its documentation has a current-head read-only audit.
Current required sets are40+40+21+21=122. New combined-source full CI/receipt/review/delivery
acceptance is pending at this pre-dispatch checkpoint; earlier114 evidence remains source-specific.

Later delivered PR867/868/main3c63b923 adds optional MotionMatching. Source4318’s actual132-case
Linux receipt remains scoped to that source; the new combined candidate requires its own complete
manual CI (44+44+22+22=132), original receipts and review. Source4aad’s running full CI/PR head
are preserved while this separate candidate is prepared. No new parent milestone is accepted.

A later default-OFF MediaDecoder composition (main0c0207e3) is staged; the two existing full
runs remain intact. Its142-case peer CPU proof does not accept the new combined candidate.
[Latest staged-source status](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md#later-media-composition-staged-without-another-native-dispatch)
retains pending full validation and all visual/device/full-parent gates.

✅ Windows test-only retention source888159ca passes manual47262131760: original positive
worker fixture,11 pure guards and real401/exit1 control; two reports survive fixture cleanup.
Artifact15807970294/1,187 bytes/upload SHA verified. This supporting diagnostic scope does not
classify the original85fa failure or replace final integrated-source full CI/delivery. See
[source-bound proof](../../Tools/Production/distributed-worker-failure-evidence.json).

### Source3ab3 native workflow and compiler-close proof (2026-12-04)

✅ Full manual Build47240155497 and five actual original-byte/log audits verify Linux616,
Editor303/303, SDK33/seven rejects/reimport70/Build/reopen and both compiler-active native-close
receipts. Each Linux archive verifies8 original JSON/35 PNG byte hashes plus2 new close JSON;
all23 process-scope records are clean. [Source-bound evidence](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md)
keeps this unmerged source separate from new main52713653/PR859/860. CI for the integrated commit
and PR858 delivery were pending at that point. Images/nativeOS2x/physical/clean-host/full ED-WF parents and
original causes remain unaccepted; workflow6/9, Editor0/8, TwoD9/11 and other claims are unchanged.

### ED-WF-05 → ED-WF-08 → ED-WF-09: hosted sourcee1 review (2026-12-03)

✅ Original native SDK33/seven rejects/Stop cancellation, services five phases, reimport70,
interleaved5/13 and GUI save/read-only reopen/Build/source-free relocated Player pass at
`e1aeace8`. Dedicated Editor299/299 passes; full Linux610 still fails with608 passed, one font
skip and one cooked-product resize/movement assertion failure. [Ordered evidence and receipt](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)
preserve both original job conclusions and the separate read-only collector. Earlier cohorts below
retain their own sources and failures. Full ED-WF-05/08/09, platform/physical and current-head
CI/delivery gates remain open; **6/9**, **0/8**, **9/11** and other owners are unchanged.

✅ The same receipt now separately records original published main48c: Editor299/299 and
Linux609 passed/one font skip/610, zero failures, including the native workflow scopes above.
Its whole Build still fails four cloud provenance guards. Read-only audit47033314639 reruns no
native tests and does not diagnose the later e1 failure or qualify the later commit.

### ED-WF-05 → ED-WF-08 → ED-WF-09: later source55 Cloud result (2026-12-02)

The [latest recorded cohort](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Cloud-ReloadFailure-2026-12-02.md) is **not accepted**:
Development configure/build pass, but full CTest is **570/571, exit 8,6623.28s**. Native SDK replacement 28
misses the unchanged 90s wait after 27 valid replacements/six initial rejects. Complete passing
five-phase,70-publication, interleaved5/13 and GUI Build/relocation scopes are marked ✅ only in
their source-specific record. The unpublished overlay and original failure/compiler inputs remain
retained; this docs-only update does not certify later clean main or deliver that implementation.
Old causes and ED-WF-05/08/09 stay open; **6/9**, **0/8**, **9/11** and other owners are unchanged.
Profile/platform/physical gaps and separate PR821 evidence retain their own stated scope.

### ✅ Live Clip and dependency reimport — Linux (2026-12-02)

Configured Play now stages changed Clip content and expanded/shrunken typed asset closures,
preserving normalized cycle progress, pause/speed and stable World/API/pool identities. Skipped
events are not replayed; native/stale/missing/capacity failures retain the live generation.
Current gameplay bindings remain dependency roots. Scene catalog/Build Settings roots and
Editor/TwoD/physical milestone verdicts remain unchanged. Linux core **302/302**, final graphical
checks **5/5**, Monolithic Shipping and actual optimized Shipping consumers pass; exact-head CI
and delivery remain pending. See [acceptance and scope](../../Engine/TwoD/evidence/LiveClip-Linux-2026-12-02/acceptance.md)
and [the ownership contract](../../Engine/TwoD/GameSpriteSession.md#source-and-atlas-reimport).

### ED-WF-05 → ED-WF-08 → ED-WF-09 Cloud verification (2026-12-02)

The [ordered verification](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Cloud-2026-12-02.md)
marks only actually passing native/Build/relocation scope with ✅ and records exact source and
Shipping scope. The complete original Development gate fails: **570/571 pass**,
with the unchanged 150s Sprite-source-editing case timing out at 150.66s. Original failure evidence
is retained; actual close/project-switch during real compilation and additional GUI fault/work
scenarios remain unestablished; fresh TwoD-OFF/Full native Shipping profiles are not run. Windows ZIP,
macOS and physical/clean-host checks are not run in Linux Cloud. **05/08/09 remain unaccepted**;
workflow **6/9**, graphical Editor **0/8**, TwoD **9/11** remain unchanged.

### ✅ Modifier-preserving Editor input

Keyboard presses retain their press-time modifiers when later modifier transitions share a native
input batch. The original native Plugin Manager passes in 40.87 s and the 128-scenario regression passes in 65.75 s,
including 1x/2x, writer/read-only, plain-key, focus-loss and text-owner guards. The final eleven-source
Linux gate passes **562/562 in 7170.52 s**, zero failures/skips/retries, after configure/build.
See [input evidence](../../Tools/Build/evidence/EditorWorkflow/Modifier-Chord-Linux.md).
Earlier failed gates remain preserved; historical pointer/F5 causes remain unproven.

Local crash/game-log persistence is tracked in [Crash Logging Delivery](Crash_Logging_Delivery_Plan.md). It includes native gameplay callback capture and keeps platform/physical-host gates separate; it does not complete this roadmap’s broader milestones.


The approved [Editor workflow delivery plan](Editor_Workflow_Delivery_Plan.md) tracks Sprite
source C/Zig/catalog and Editor authoring, animation and pool integration in
[Epic #741](https://github.com/jimlee1972/Nexora/issues/741). Plan acceptance is **6/9 (66.7%)**:
ED-WF-01 ✅ PR #751, ED-WF-02 ✅ PR #754, ED-WF-03 ✅ PR #756, ED-WF-04 ✅ PR #758,
ED-WF-06 ✅ [acceptance](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md),
ED-WF-07 ✅ [integrated Editor authoring](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07.md).
This does not promote full Editor, physical M6/M7 or advanced Sprite rendering acceptance.
Historical supporting records below retain their original checkpoint counts.

One configured Game session publishes Atlas/Sprite sources during actual SDK compilation while
old-module Update continues, retaining counters and scene/entity/pool identities. The final native
case passes **305.98 s**: five replacements/thirteen publications, negative retention/rejection,
valid recovery and all five scene/animation phases. The same full Linux gate passes **562/562 in
7170.52 s**, zero failures/skips/retries, including 33 actual SDK replacements and 70 publications.
See [scoped evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-Interleaved-Linux.md).
This accepts the supporting slice only: workflow **6/9**, complete Editor **0/8**, TwoD **9/11**,
ED-WF-08/parent 8.3, independent 8.2/ED-WF-05 and physical/clean-host gates stay separate.


> Version: v1.7 | Status: cloud delivery accepted; PC host gates open | Updated: 2026-10-19

> **Progress: 82% capability acceptance** (9/11, rounded; P0 6/8). M0–M5 and M8–M10
> have portable/Linux functional evidence. M6 now requires 5,000-object integrated acceptance
> on the current PC: NOT RUN. Retained 10,000-object stress screens are 23/24, integrated 3/4
> and 30-minute soaks 1/2; those historical verdicts remain unchanged. M6 remains open.
> M7 clean Windows runtime/Shipping remains **PARTIAL / NOT ACCEPTED**. The rebuilt current-main VM
> package passes CPU, native software DX12, Zig instancing and human keyboard movement. The current
> physical developer PC passes the scoped Runtime checks, including PS4 USB, hardware DX12/Vulkan,
> human Chinese UI/audio and 100/150/175% DPI; independent clean-host acceptance remains open.

## 1. Scope and baseline

Deliver the engine capabilities for sprite-heavy, top-down single-player Windows PC applications
on the V1 foundation. Orthographic cameras, Unlit materials, instancing, VFX sprites, UI/text,
input, audio, asynchronous assets, serialization and packaging have existing plans or slices.
The optional TwoD module supplies scene Sprite extraction and lightweight 2D queries, reusing
World, assets, Core VFS, native Presentation and EditorImGuiHost. Physical PC performance and
clean Windows integration remain separate. No Jolt replacement or gameplay is introduced.

Scope: reusable rendering, assets, queries, runtime lifecycle, profiling, packaging and authoring.
Gameplay rules, combat, spawning logic, progression and game content are outside this roadmap.

## 2. Capability milestones

P0 establishes the usable runtime and evidence. P1 improves production workflows; Tilemap is
conditional. Every row remains unaccepted until its complete condition passes; only then use `✅`.

| ID | Priority | Capability | Required scope | Acceptance condition | Current assessment |
| --- | --- | --- | --- | --- | --- |
| ✅ 2D-M0 | P0 | Scene Sprite Renderer | Atlas regions, pivot, flip, tint/alpha, sorting layers and stable Y ordering; existing transforms/orthographic cameras | Native captures verify UVs, pivot, flips, transparency and overlapping order; save/reopen retains fields | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M1 | P0 | Frame animation | Frame duration/rate, looping, switching and animation events, separate from skeletal animation | Frame/event traces verify loop boundaries, switching, pause/resume and large time steps without duplicate events | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M2 | P0 | 2D asset pipeline | Slicing, deterministic Atlas packing, import/sampling settings, transparent-edge handling and stable references | Identical inputs/settings/tool versions reproduce Atlas layout, regions and output hashes; import/cook/reimport retains references; native sampling has no edge bleed; invalid input preserves published assets | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M3 | P0 | Lightweight 2D collision/queries | Circle/AABB overlap, filters, range queries, spatial index and swept checks for fast movement | Compare indexed results with an independent brute-force oracle; cover boundaries, filtering, fast motion and insert/remove | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M4 | P0 | Bulk lifecycle/updates | Batch create/recycle, generational identity, allocation control, data-oriented updates and fixed-step scheduling | Repeated cycles reject stale handles, preserve safe teardown and report allocation/frame spikes; varied frame deltas verify fixed-step count, ordering, accumulated remainder and equivalent state for the same simulated time | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M5 | P0 | High-volume Sprite rendering | Atlas batching/instancing, visibility culling, transparency ordering and overdraw control via existing RHI | Native captures preserve order across batches; sparse/overlapping workloads retain draw counts and CPU/GPU timings | ✅ Portable/Linux capability acceptance; evidence below |
| 2D-M6 | P0 | Profiling/stress acceptance | CPU/GPU frame time, memory, draw counts, allocation spikes and transparent overlap | Reproducible 5,000-object integrated workload meets declared 30 FPS/frame-time and resource budgets on the specified PC; retain 10,000-object stress results and traces/configuration | 5,000-object integrated gate NOT RUN; historical 10k stress retained; M6 NOT ACCEPTED |
| 2D-M7 | P0 | Windows runtime/Shipping acceptance | Input (including any physical game controller), UI/text, audio, async loading, serialization/save, cooked assets and standalone packaging | Clean Windows machine runs cooked 2D validation app without Editor/developer dependencies; keyboard/mouse and a physical game controller, UI/text rendering, audio playback, async-load completion/failure, reload, save/reopen and shutdown pass | VM CPU/software DX12/Zig plus scoped physical-host DX12/Vulkan UI, human keyboard/audio and 100/150/175% DPI passed; PS4 USB/current-host Runtime slice passed; clean-host gate open; M7 NOT ACCEPTED |
| ✅ 2D-M8 | P1 | 2D scene authoring | Sprite placement, pivot/order editing, collision visualization and orthographic Editor preview | Edit-preview-Undo/Redo-save-reopen preserves authored scene; isolated Play does not change authoring World | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M9 | P1 | Atlas/animation tools | Slice/Atlas preview, packing diagnostics, frame editing and playback/event preview | Cooked output matches runtime rendering; Undo/Redo, invalid data and reimport are verified | ✅ Portable/Linux capability acceptance; evidence below |
| ✅ 2D-M10 | P1, conditional | Tilemap | Layers, painting, collision metadata, chunk loading/culling | Implemented painting, layers/collision metadata and chunk loading/culling pass Undo/save/reopen and chunk-boundary render/query tests; a decision to defer leaves this milestone unaccepted | ✅ Portable/Linux capability acceptance; evidence below |

### M7 physical game controller acceptance

Any physical game controller may be used for M7 input acceptance, including DUALSHOCK, DualSense,
Xbox controllers or other joysticks; no brand or XInput requirement applies. The game must actually
receive and verify the buttons, axes/deadzones and UI navigation/confirm/cancel required by the
product, plus disconnect/reconnect, keyboard/mouse switching and focus reset. Retain the model,
connection type, input backend and observed results. A pass covers that model and connection;
it does not establish compatibility with every controller.

The native Windows adapter retains XInput and adds DirectInput joysticks with DUALSHOCK 4
button/axis mapping. Other models expose rebindable controls; compatibility is limited to tested
models and connections. OS detection of a DUALSHOCK or another HID
device alone does not establish game input. See the current implementation scope in the
[input contract](../../Engine/Runtime/GameplayInput.md#native-gamepad-adapter-and-evidence).

Windows discovery correction (`nexora-573`, validation pending): stable input frames no longer
periodically enumerate all DirectInput controllers. Initial discovery, PnP interface changes and
XInput slot changes request owner-thread scans; notifications during a scan are retained and
failed scans back off from completion. A physical consumer API probe found all eight old scans
above 33 ms (median 290.123 ms, maximum 437.260 ms); this identifies synchronous blocking, not a final
game performance pass. The 0.3.1 SDK candidate/promotion requires a real native consumer receipt
confirming notification discovery. CI, SDK publication, game stutter and PS4 hotplug retests remain
pending; the M7 clean-host and production performance gates are unchanged.

### M7 Runtime/Shipping acceptance scope (revised 2026-10-19)

M7 accepts one standalone cooked 2D Shipping validation application; a finished production game
is not a prerequisite. Required checks cover keyboard/mouse and any physical joystick actions/
deadzones, UI navigation/confirm/cancel, disconnect/reconnect and focus reset; Chinese UI,
human-confirmed audio and available output-device recovery; asynchronous load success/failure,
cooked corruption rejection, reload, cross-process engine save restoration/isolation/error
protection, and repeated startup/normal shutdown with resource release.
Any physical joystick may pass; no brand, XInput or additional controller purchase is required.

The current single-monitor DPI acceptance set is **100/150/175%**, using the retained human
display/interaction evidence. **200% is neither required nor pending**. Cross-monitor cases apply
only to a declared multi-monitor configuration and do not block this single-monitor gate.
Audio acceptance covers audible playback and available unplug/switch recovery in the tested
output configuration, reusing the user's confirmed earlier checks instead of repeating passes.
Untriggered endpoint-loss/reopen paths limit compatibility claims; speaker-cable reconnection
does not establish USB endpoint failure, and an unobserved local fault is not an additional exit prerequisite.

Move these conditions out of M7: minimum hardware, 30 FPS/spikes, integrated UI/VFX, allocator/VRAM and
soaks belong to [M6](#2-capability-milestones); main Editor Game View acquisition and Play/Stop
belong to the [Editor Roadmap](Editor_Roadmap.md); production gameplay/content and save schema/
migration belong to individual game projects. M7 uses a fixed fixture schema to test the engine
storage contract, without requiring production content completion.

Record current developer-host acceptance separately from the **independent clean Windows host
gate**. The latter still requires the same package to start without Editor/Zig/Python/MSVC
development tools, with complete dependencies, basic interaction and normal shutdown.
Developer-PC PATH isolation, VM software rendering and CI do not replace that gate.
M7 remains incomplete until the clean-host gate passes.

✅ The cloud exporter now requires an explicitly supplied `--vulkan-loader` when a Windows binary imports
`vulkan-1.dll`, stages it with recursive dependency checks and inventories its hash. This fixes
the implicit OS-DLL distribution assumption; missing loaders fail before publication. Cloud
mocked-import regressions do not execute Windows. Old frozen packages remain unchanged and a
newly hashed package still needs missing-loader-host startup and clean-host acceptance.
[Cloud validation evidence](../../Tools/Build/evidence/TwoDCloudAcceptancePreparation-Linux-2026-10-20.md).

✅ 2026-10-19 physical PS4 USB slice: the Shipping Player reads Sony DUALSHOCK 4 (054c:09cc)
through DirectInput. DX12/Vulkan each exit normally after 120 frames; initial acquisition no longer
submits half-pressed triggers. Two human DX12 sessions total 5,578 frames and confirm left-stick
movement, both triggers, right-stick RX/RY -1..1, D-pad/confirm/cancel, focus, keyboard switching
and USB disconnect/reconnect. Normal teardown, cross-process state restoration and Shipping
corrupt-save rejection pass; full local MSVC Development/Shipping tool builds and 27/27 related
regressions pass. The user additionally confirms all is normal and was tested previously; retained
Chinese UI/audio/supported-DPI evidence is reused without another manual run.
[Raw counters, human replies, source/binary hashes and acceptance boundaries](../../Engine/TwoD/evidence/Windows-PS4-M7-2026-10-19/acceptance.md)
are retained separately. This slice does not establish every controller or untriggered audio
endpoint-loss/reopen behavior. Available current-host acceptance is complete; the clean-host gate
remains open. M7 NOT ACCEPTED, 9/11 (82%), P0 6/8 are unchanged.

## Windows M7 Shipping preparation (2026-10-28)

✅ Current-main MSVC dual-backend Monolithic Shipping Player/tools and independent C/Zig fixtures
build after repairing the merged optional-Sprite-source integration. Existing Sprite source,
runtime and legacy ABI consumers pass 3/3 against the actual Shipping libraries; fresh Zig/Host
exports pass storage/corruption/dependency contracts with an inventoried app-local Vulkan loader.
The same repair preserves source-free Editor admission; source-bound access through legacy Editor/C/Zig wires remains
unsupported. Optional source APIs are tracked in the later source API slice.

✅ The native panel probe now checks the Player's sRGB output; actual Shipping DX12 samples and
negative-color regression pass. Source-repair head passes hosted Linux Development
**475 passed / 1 skipped (476 total)** (`twod.portable_font_bake`, optional tool dependencies)
and the full Shipping/desktop CI matrix. These supporting checks do not accept a VM cycle.

✅ Original Windows VM revalidation passes **two cold boots / 14 cases**, native software DX12,
real Zig DLL/Cooked content, restart/Unicode/corruption checks, presented-panel normal close,
balanced allocations and zero residual Players. Durable visits survive shutdown **0→2→4**.

✅ The same Host fixture passes native keyboard movement, SAVE/OPEN, normal launcher exit and
independent resume; all 23 old saves and both snapshots are unchanged. Original VM configuration
and normal poweroff are verified, with no system Vulkan loader installed.

The independent clean hardware host remains a separate pending gate. This supporting delivery does not close M7 or change
**9/11 (82%), P0 6/8**. M6 and SP/SDK work are unchanged.
See [exact commands, package/source hashes and target boundaries](../../Engine/TwoD/evidence/Windows-M7-Shipping-VM-2026-10-28/acceptance.md).

**2026-10-31 refresh:** ✅ Shipping build cut `67db45d2`, complete app-local dependency
inventories, three actual Shipping consumer tests and developer native DX12 panel checks pass.
✅ The newer package passes **two cold boots / 14 cases** on an isolated full clone of the
existing clean Windows snapshot, with visits **0→2→4**, balanced teardown, zero Players and
normal poweroff. ✅ The same Host fixture passes launcher input, SAVE/OPEN and independent
resume; the isolated VM ends normally powered off, with both older VMs' saved states and
original snapshots preserved. Earlier Hypervisor/Guest Control/CIM failures remain retained.
The 2026-10-28 original-VM passes above apply only to that older
artifact. Clean physical Windows remains **NOT RUN**; M7 and
**9/11 (82%), P0 6/8** are unchanged. See the [fresh artifact and retained failures](../../Engine/TwoD/evidence/Windows-M7-Shipping-VM-2026-10-31/acceptance.md).

## 3. Dependencies and implementation order

1. Inventory Runtime, Renderer, asset/cook, queries, Editor and public C ABI support. Record reused
   contracts, gaps and platform evidence before introducing modules/APIs.
2. Define M0/M2 Sprite/Atlas data, then rendering, import/cook and M1 animation. Synthetic fixtures
   can verify the runtime before full authoring tools exist.
3. Complete M3 queries and M4 lifecycle/update integration without duplicating World, scheduler,
   asset manager or 3D physics services.
4. Integrate M5 batching/culling with M0/M2/M4; instrument performance early. Accept M6 only after
   the combined rendering/query/update path is present.
5. Complete M7 cooked Windows packaging against the other accepted P0 capabilities.
6. Deliver M8/M9 through existing Editor shell, asset and scene transactions; evaluate M10 after
   choosing the map workflow. Editor milestone acceptance remains separate.

## 4. Integration boundaries

- Renderer extracts Sprite data and owns batching/order; RHI keeps backend-neutral resources and
  commands. Do not fork a private UI/VFX scene renderer.
- Runtime owns component state, fixed-step update and identities. Atlas/clip assets reuse existing
  import/cook, stable references, generation and retirement rules.
- Queries return generic overlaps/hits; applications interpret them. Full 2D rigid-body simulation is now implemented by the optional Box2D module;
  see the [advanced integration delivery](Advanced_Sprite_Plan.md) for current acceptance.
- Editor owns authoring metadata/transactions. Shipping must not depend on its UI or tools.
- Future public C++/C ABI, serialization and optional-module changes need contract review; module
  dependencies belong in `Config/Modules/modules.json` with feature options. TwoD is feature-gated with Runtime/Presentation dependencies; Editor
  conditionally depends on it. Public C++ additions require consumer rebuilds; the original V3 C/Zig prefix is preserved with an optional 2D extension.

## 5. Performance and platform evidence

M6 targets 30 FPS on the specified minimum PC. Before acceptance, fix minimum CPU/GPU/RAM, Windows version, backend/driver,
resolution, build and frame pacing. Fix visible/updated/colliding counts, Atlas/material count,
Sprite pixel coverage/overlap, animation rate, VFX/UI load and loading churn. Product minimum hardware/workload
budgets remain **TBD**; dated current-host fixture plans below declare their own fixed loads and
resource limits. Object count alone is not a performance claim.

Use deterministic synthetic objects, animations, moving query shapes, VFX and UI, without game
mechanics. Include baseline, high-count, transparent-overlap and allocation/loading spikes.
Retain warm-up/duration, average/p95/p99/max frame time, separate CPU/GPU intervals when available,
memory peaks and dropped samples. A 30 FPS target has an approximately 33.33 ms frame budget; define allowed
spikes before acceptance. Software rasterizers establish correctness only.

On 2026-10-18, the user revised the required M6 target from 60 FPS to 30 FPS. Existing
60 FPS/16.67 ms screening records retain their original budgets and conclusions. This target
change alone does not establish physical minimum-PC acceptance.

### M6 current-PC workload revision (2026-10-19)

At the user's request, the required current-PC integrated acceptance load is **5,000 ordinary
objects**. Retain 10,000 objects as additional stress coverage; its load-specific timing failures
do not alone block the 5,000-object gate. Keep their original results and unresolved correctness,
resource or submit/present issues; reducing the target does not prove those issues fixed.

| Ordinary objects | Purpose | Acceptance role |
| --- | --- | --- |
| 1,000 | Functional smoke | Quick correctness checks; does not accept M6 |
| 5,000 | Daily integrated performance and sustained validation | Required current-PC M6 load |
| 10,000 | Additional stress and regression comparison | Retain every result; not the required performance load |

The current test PC is AMD FX-6100, 16 GiB RAM and GTX 960 2 GiB, Windows 10 x64 build 19045.
Use native DX12 and Vulkan separately, Monolithic Shipping, 640x480 and VSync; pin the exact
driver, build and executable identity before measuring. This defines this host's fixture target,
not a universal production-game minimum specification.

All 5,000 objects must still receive updates, transforms and query-index participation every frame,
with moving queries, animation, extraction/culling/sorting, pool/atlas/codec reload and loading
allocation work. Retain the extra 256 translucent VFX, two Sprite atlas batches and 120 actual
GameplayUi quads/commands. Keep mixed and sparse phases; no update skipping or render-only substitution.

Keep full/cycle and per-phase p95/p99 <= 1000/30 ms and maximum <= 2000/30 ms. The planned suite
retains two 600-measured-frame screens per backend after four warm-up frames, reload every 300
frames, followed by 1,800 measured seconds per backend after 1,200 warm-up frames and reload
every 600 frames. Keep the existing sampled resource caps/growth limits, correctness oracles,
complete frame/completed-GPU sample accounting and teardown checks from the
[fixed plan](../../Engine/TwoD/evidence/Windows-M6-IntegratedSoak-2026-10-18/plan.json).

**5,000-object physical integrated acceptance: NOT RUN.** ✅ Cloud benchmark/runner support accepts
explicit `--objects 5000`, retaining 1,000 functional smoke and the default 10,000 stress load.
Every selected object is fully updated/queried; UI/VFX/reload and existing budgets are unchanged.
All original six-case correctness and timing verdicts remain retained; only cases at or below
the selected load gate performance. Cloud checks can validate workload/report contracts; the
physical PC/30-minute gates still require execution. Existing 5,000-object single-case screens
and 10,000-object integration/soak data cannot substitute for fresh integrated evidence. Keep every historical verdict under its original
load and budget. Mark M6 `✅` and close its acceptance task only after all revised required checks
have retained passing evidence; until then M6 stays NOT ACCEPTED and 9/11 (82%), P0 6/8 is unchanged.

Windows DX12 is primary; record Windows Vulkan separately when offered as supported. Evidence
does not transfer between backends. Linux can validate portable contracts and Vulkan correctness.
Physical Windows PC and clean-machine evidence must come from those hosts; missing gates are
`NOT RUN`, never `PASS`.

## 6. Status, deferred scope and related documents

Count these 11 milestones equally for this roadmap only; report actual accepted P0 as x/8
(currently 6/8), reaching 8/8 only when every P0 milestone has acceptance evidence.
Deferred Tilemap stays in the denominator until a reviewed scope revision changes it. Planning
completion does not change V1 foundation, Editor or focused AI-plan percentages. Retain detailed
acceptance beside the module/tool or in evidence directories; Beads remains the durable task tracker.

Deferred: multiplayer, additional platforms and advanced authoring
beyond the listed P1 workflows.

## 7. Cloud delivery and retained acceptance

✅ M0/M5: affine orthographic extraction, pivot/UV/flips, color/alpha, stable layer/order/Y sorting,
adjacent Atlas batching, culling, shared native DrawSprites/HUD, nearest/linear sampling, immutable
residency and GPU-safe retirement. `twod.native_pixels` verifies actual Linux Vulkan pixels,
including cross-atlas translucent overlap, gutters and chunk boundaries.
✅ M1/M2: deterministic PNG rectangle/grid slicing, canonical pack/import/Cook/reimport, UUID
references and codecs; loop/switch/pause/large-step/event traces and invalid publication rejection.
`twod.asset_tool`, `twod.runtime_contracts` and cooked native cloud acceptance retain evidence.
✅ M3/M4: independent brute-force collision oracle, circles/AABBs/masks and exact point/disc sweep;
transactional rebuild, generational batch create/recycle, stale/foreign/reentry rejection and
fixed-step partition equivalence. Mixed stress performs updates, queries, animation, recycle and reload.
✅ M8/M9/M10: existing Editor World/UndoStack/ImGui host, isolated 2D document and Studio tabs,
Sprite/collider/orthographic preview, Atlas/clip frame/event controls and layered Tilemap painting.
Save/reopen, Undo/Redo, read-only/invalid-edit rejection, isolated Play and negative chunk render/query
boundaries pass. Full main Editor milestone acceptance and project-lease integration remain separate.

M6 cloud slice: ✅ CPU/GPU timing, load/reload spikes, process RSS, batches, AABB coverage, sparse
and overlap scenarios are reproducible. Hardware/minimum-spec/frame-spike budgets remain TBD;
software Vulkan results do not accept the physical 30 FPS gate.
M7 cloud slice: ✅ Linux Monolithic Shipping staged with cooked hashes, Core asynchronous loading,
corruption rejection and no Editor/development engine library dependency. Section 10 records
partial Windows VM prerequisite/CPU checks; native DX12 failed and Vulkan was unavailable.
Input/controller, UI/text, actual audio, save/reopen, display/DPI and full product shutdown remain
unverified. **M7 is NOT ACCEPTED**; Windows backend compilation in CI is not that acceptance.

Retained [Linux acceptance record](../../Engine/TwoD/evidence/Linux-2026-10-14/acceptance.md)
contains commands, platform scope, captures and workload CSV. See [module contracts](../../Engine/TwoD/README.md)
and [tools](../../Tools/TwoD/README.md). Generated reports remain under `build/<preset>/artifacts/`.
The accepted cloud baseline above is complete. Beads also tracks the remaining product/device
integration slices and their separate physical target-host gates.


## 8. Zig engine-control extension (2026-10-14)

✅ An append-only, capability/size/version-gated C ABI now exposes Sprite/collider/camera, clip
Play/Pause/Advance with ordered event buffers, cached overlap/sweep queries, Tilemap painting/chunk
state and atomic generational pool batches to Zig. Runtime does not depend on TwoD; disabled
hosts expose no capability. Original V3 consumers retain their prefix.
✅ The actual Zig 0.14 consumer drives the existing World and 2D extraction in static/dynamic
modules, migrates IDs/handles without duplicate content, and passes C/C++/Zig wire and bridge
negative contracts. Linux/Xvfb/Vulkan input acceptance presents 600 frames and verifies normalized
D-key movement through Zig. See [usage](../../Gameplay/Zig/README.md) and
[contracts](../../Engine/TwoD/README.md).

This adds the engine interface for application gameplay; game rules remain excluded. It does
not increase the 9/11 milestone count or accept physical Windows M6/M7. Main Editor project/Play
attachment and game production content are separate integrations.

✅ The optional Editor now provides an owning `TwoDPlayContext` prerequisite: isolated document
World/Sprite/collider state, frozen Atlas/Clip, copied Tilemap/chunks and a fresh bounded pool
with the canonical 2D bridge. Real module callbacks, 32 session lifetimes, owning frames and
source/history preservation are verified; Linux native pixels distinguish frozen red, animated
and retained green, and new-session blue under the same Atlas UUID. Main project/cooked-asset
admission and bounded Game preview is described below; seamless reload remains open; milestone counts are unchanged.
[Evidence](../../Tools/Build/evidence/EditorEDM3-TwoDPlayContext-Linux-2026-10-15.md).

✅ `TwoDPlayAssets` now freezes a bounded cooked Atlas/Clip closure from an explicit Runtime
asset generation, validates dependencies and frame regions, and retains owning payloads across
replacement, collection and store destruction. Temporary pins/residency balance on success and
failure. This prerequisite does not establish project/source provenance or attach main Editor
Play/Game preview; those integrations remain open and milestone counts are unchanged.
[Evidence](../../Tools/Build/evidence/EditorEDM3-TwoDPlayAssets-Linux-2026-10-15.md).

✅ Optional project indexing and synchronous/queued reimport now retain typed immutable
Atlas/Clip payloads. Initial embedded UUIDs, authoritative sidecars, capacity budgets and atomic
Clip dependencies preserve prior model/history on invalid, stale or cancelled publication.
This is a project asset prerequisite; main host API attachment is described below, while bounded Game preview is described below and seamless reload remains open.
Scoped cook/freeze admission is supplied by the following capture owner. Milestone counts are unchanged. [Evidence](../../Tools/Build/evidence/EditorEDM1-TypedTwoDContent-Linux-2026-10-16.md).

✅ `ProjectTwoDPlayAssets` now cooks and freezes the selected current project Atlas/Clip closure
with project UUID/root, Content generation/revision, writer/access/recovery, exact source/sidecar
and dependency admission. Owning observations revalidate before activation and retain frozen data
after project destruction. Main host API attachment is described below; bounded Game preview is described below; seamless reload remains open;
ED/2D milestone counts are unchanged. See the [capture contract](../../Engine/Editor/README.md#project-scoped-cooked-2d-play-capture)
and [evidence](../../Tools/Build/evidence/EditorEDM3-ProjectTwoDPlayAssets-Linux-2026-10-16.md).

✅ The main Editor Play start path now captures/revalidates project Atlas/Clip Content and binds
optional 2D gameplay services to its actual cloned World and selected active scene. Fresh Sprite/
collider metadata and a bounded instance pool survive through module Stop/Destroy; generic subtree
despawn forgets every destroyed ID. Full module replacement and failed load cleanup are covered
by 32 CPU clone lifetimes alongside the existing 3D host. Bounded Game View 2D rendering is described below; authored Sprite
persistence, Tilemap binding, seamless hot reload and physical acceptance remain open. No ED/2D
milestone count changes. [Contract](../../Apps/Editor/README.md#optional-2d-services-in-project-play). [Evidence](../../Tools/Build/evidence/EditorEDM3-MainPlayTwoDServices-Linux-2026-10-16.md).

✅ The main Game panel now offers explicit 3D/2D selection and bounded native 2D preview from the
actual Play clone, frozen multi-Atlas assets and pool. Canonical ordering, 4096-input admission,
GUI texture generations/budgets, DPI/clipping, concurrent/overlapping Scene behavior and Stop
conservation are covered. New sessions/Play owners reset to 3D; full native image resends include
the font. The actual Linux Editor passes 32 native cycles with blended pixels,
Pause/Step/input, unchanged authoring files and concurrent 3D source pixels, and zero Vulkan
validation errors. Authored Sprite persistence, Tilemap binding, seamless DLL reload and physical
acceptance remain open; ED/2D milestone counts are unchanged. [Contract](../../Apps/Editor/README.md#bounded-2d-game-view)
and [evidence](../../Tools/Build/evidence/EditorEDM3-GameTwoDPreview-Linux-2026-10-16.md).


[Retained Zig/Linux acceptance](../../Engine/TwoD/evidence/Zig-Linux-2026-10-14/acceptance.md)
records the complete suite, initial GUI failures/retry and Shipping scope.

## 9. Zig-controlled GPU instancing (2026-10-15)

✅ `SpriteFrame::Draw` now submits compact 44-byte affine/UV/tint records through native
Vulkan/DX12/Metal instance-rate vertex pipelines. Six Quad corners are generated by vertex ID.
The existing Zig V1 create/read/write/destroy batches require no ABI change. CPU projection,
culling, sorting and updates remain; CPU triangle snapshots still serve Editor preview/inspection.
Only adjacent Atlas-compatible Sprites after transparent sorting share a draw; background/HUD,
immutable Atlas generations, nearest/linear sampling and in-flight buffer ownership are preserved.
Malformed/non-affine packets and overflowing instance ranges reject before native submission.

✅ Linux Vulkan pixel tests exercise a 256-instance draw, cross-Atlas transparency, HUD,
UV flips, linear sampling and Tilemap chunk changes. The real Zig input/reload test presents
600 frames and checks native instanced draw/instance/upload-byte counters.
See [usage](../../Gameplay/Zig/README.md#gpu-instanced-2d-rendering-from-zig),
[Presentation contract](../../Engine/Presentation/README.md) and
[acceptance](../../Engine/TwoD/evidence/GPU-Instancing-Linux-2026-10-15/acceptance.md).

This completes the native instancing addition to accepted M5, without increasing 9/11 or
P0 6/8. Physical Windows M6/M7 remain unaccepted; the older VM package slice below does not
validate this instancing addition. Compute simulation/culling, indirect draws,
script-owned GPU buffers and general Mesh/Material instancing are deferred beyond this 2D slice.

## 10. Windows VirtualBox partial acceptance (2026-10-15)

✅ A frozen Monolithic Shipping package has matching EXE/Atlas/Clip hashes in the Windows 10
VirtualBox guest. After explicit installation of Microsoft-signed VC++ Runtime 14.51.36247.0,
two configurations each pass six CPU workloads, cooked asynchronous load/reload and corrupt-Atlas
rejection. The original baseline launch failed with `0xC0000135` due to missing Runtime DLLs.
[Acceptance and raw evidence](../../Engine/TwoD/evidence/Windows-VirtualBox-2026-10-15/acceptance.md)
retain exact runtime provenance, commands, hashes, exits and limitations.

**M7 remains PARTIAL / NOT ACCEPTED.** With 3D off, the software DX12 path fails at `stress draw`;
with 3D on, the VirtualBox adapter rejects DX12 device creation (`0x887A0004`) and the application
fails at `stress acquire`. Vulkan loader/ICD were absent and the tested package had Vulkan disabled.
Physical input/controller, audio, UI/text visuals, VM Studio save/reopen, display/DPI and successful
native presentation remain unverified. The frozen executable predates the latest instancing code;
this slice does not validate current main. M6 stays open; progress remains **9/11, P0 6/8 (82%)**.

The VM was shut down normally and restored to 3D off/64 MiB VRAM, retaining the installed Runtime.
Beads parent `nexora-j4q` remains open; execution is `nexora-j4q.4`. Work stops here at the user's request.

## 11. Local Windows developer-PC slice (2026-10-14–15)

✅ The physical AMD FX-6100 / GTX 960 / Windows 10 host ran the complete MSVC Development
suite, native DX12 Studio document lifecycle, a 600-frame Monolithic Shipping Zig consumer,
and an isolated Cooked Shipping package with async-load/hash/corruption checks. Six mixed
native Shipping workloads retain CPU/GPU/frame-time distributions and process memory samples.
[Windows evidence](../../Engine/TwoD/evidence/Windows-2026-10-14/acceptance.md) records exact
commands, device/driver, pre-run screening budgets, raw results and the MSVC fixture repair.

M6 remains **NOT ACCEPTED**: all cases exceed the predeclared screening budget; 10,000 normal/
sparse objects have whole-frame p95 53.68/61.00 ms, with GPU p95 below 0.8 ms. This screening
does not declare product minimum hardware or validate sustained integrated UI/VFX/allocator budgets. This developer-PC run did not execute the M7 clean-host gate (the separate VM slice above is partial/not accepted);
actual keyboard/controller, audible playback, clean-host redistributables, display/DPI transitions
and separate Windows Vulkan execution remain open. Computer Use initialization failed, so no
physical-input or screenshot acceptance is inferred. Native Zig movement was synthetic input.
The user explicitly limited this run to available local-host checks. Progress stays **9/11,
P0 6/8 (82%)**; Beads parent `nexora-j4q` stays open, with this slice in `nexora-j4q.1`
and the CPU/pacing follow-up in `nexora-j4q.2`.

The frozen executable used for this physical run predates the GPU instancing addition above; these measurements do not validate current-main rendering performance.


## 12. Rebuilt Windows VirtualBox M7 slice (2026-10-15–16)

✅ Source `350c40ee` was rebuilt as Monolithic Shipping and admitted by four guest SHA-256 checks.
Six CPU cases (48 measured frames each), six native DX12 cases (eight each), Cooked asynchronous
load/reload and corrupt-Atlas rejection pass. The Microsoft Basic Render Driver software path
presents 120-frame and 1,800-frame Zig GPU-instancing runs; another 1,800-frame run completes on
the visible guest desktop. The older binary's `stress draw` failure is not reproduced by this package;
no root-cause fix is inferred. A human confirms D/W movement and Escape exit; its independent report
retains 353 frames, 48 movement frames, positive entity X, exit 0 and balanced allocations.
It exits before reload, which remains covered by the separate scripted runs.

✅ Separate Monolithic Development Studio passes synthetic save/reopen and independent read-only
reopen. A human confirms all four tabs/text/preview and Add sprite / Save / Open; the changed file's
hash is preserved on independent reopen. The original close button exits 1; a two-line tool fix
rechecks close after native event pumping. The rebuilt binary then exits 0 on the user's close,
leaves no Studio process and preserves the document. Linux native close regression is added to
`twod.cloud_native`; full manual CI validates it. This is supporting authoring evidence, not full M7.

[Current-package VM evidence](../../Engine/TwoD/evidence/Windows-VirtualBox-Current-2026-10-16/acceptance.md)
retains exact builds, hashes, raw results, screenshot and remaining scope. This guest retains the
previously installed VC++ Runtime, with no developer tools on PATH. M7 remains **PARTIAL / NOT ACCEPTED**:
controller, audible platform audio, integrated product/UI/text/save/shutdown and display/DPI gates
remain open. Existing Benchmark/Zig programs do not produce device audio; Runtime's AudioEngine
performs no device I/O. `nexora-j4q.7` tracks the missing integrated acceptance flow.
M6 physical performance and 9/11, P0 6/8 (82%) stay unchanged.

- [Roadmap index](../ReadMe.md)
- [V1 Complete Plan](Cross-platform_3D_Engine_V1_Complete_Plan_v1_2.md)
- [V1 AI Implementation Plan](Cross-platform_3D_Engine_V1_AI_Implementation_Technology_and_System_Plan_v1_2.md)
- [Graphical Editor Roadmap](Editor_Roadmap.md)
- [Focused Roadmaps AI Plan](Focused_Roadmaps_AI_Implementation_Plan.md)
- [Renderer](../../Engine/Renderer/README.md), [Runtime](../../Engine/Runtime/README.md) and
  [Editor contracts](../../Engine/Editor/README.md)
- [Traditional Chinese edition](../zh-TW/2D_Roadmap.md)

## Zig runtime service integration (2026-10-16)

✅ The optional Zig service slice now reaches rebindable keyboard/mouse/gamepad action snapshots,
focus/disconnect resets, pointer position/delta/wheel, native UI packets with supplied UTF-8 glyph
atlases, PCM/WAV music/SFX controls, schema-owned durable saves and existing cooked Atlas/Clip
registration. The 2D module host feeds native events, reserves rebindable UI actions, renders its
UI overlay, and resolves registered content; the startup fixture is no longer its only content path.
ProjectPlayer can explicitly load V3 gameplay for its existing StaticView adapter; it advertises
no unsupported UI/2D/content table. See [Zig contracts](../../Gameplay/Zig/README.md#optional-zig-gameplay-services)
and [Linux acceptance](../../Tools/Build/evidence/Zig-Gameplay-Services-Linux-2026-10-16.md).

This supports game-author Zig code; it adds no combat rules or formal artwork. M6/M7 and the
82% capability summary remain unchanged: physical Windows performance, device audio/controllers,
font appearance, full 2D project export and clean-host product acceptance remain separate gates.

## Windows gameplay audio prerequisite (2026-10-16)

`GameplayAudio` now has a synchronous Windows default-device waveOut adapter in addition to ALSA
and portable host sinks. A Runtime-only `NexoraTwoDAudioProbe` submits a quiet tone, closes/reopens
the device and reports output availability independently from human audibility. It is available
in Editor-free Monolithic Shipping. The existing Zig host's explicit `--audio` path uses this
adapter; modules still register/play their own WAV assets. No game rules are added.

✅ Linux full gate (167 passed, three unrelated Vulkan skips), actual ALSA null/missing-device
lifecycle, Windows cross-compilation/linking and isolated Monolithic Shipping checks passed.
[Retained evidence](../../Engine/TwoD/evidence/Device-Audio-Linux-2026-10-16/acceptance.md). Windows native playback/audibility,
controller, integrated product and display/DPI gates remain open; M6/M7 and **9/11 (82%)** are unchanged.
See the [audio contract](../../Engine/Runtime/GameplayAudio.md).

## Windows gamepad routing prerequisite (2026-10-16)

The native gameplay adapter now dynamically polls Windows XInput in addition to Linux raw
joysticks. Complete per-slot snapshots reuse the existing action provider for rebinding,
focus/disconnect release and unchanged-packet recovery. Interactive Zig 2D movement/pause now
uses the same action service (WASD/Space or the default left stick/A), preserving deterministic
noninteractive fixtures. Native Windows controller/device and full M7 acceptance remain open;
9/11 (82%) is unchanged.

✅ Full Linux Development gate passes 311/311 with no skips/failures; Shipping and Windows
cross-compilation pass. [Retained evidence](../../Engine/TwoD/evidence/Cooked-Services-Linux-2026-10-16/acceptance.md).
See the [input contract](../../Engine/Runtime/GameplayInput.md#native-gamepad-adapter-and-evidence).

## Integrated cooked service validation prerequisite (2026-10-16)

The existing real Zig 2D host now has explicit `--validation-package` mode: async hash/type/identity/
dependency-checked cooked Atlas/Clip, WAV decoding/output, a supplied readable ASCII fixture font,
UI SAVE/OPEN, action-based native keyboard/gamepad routing, cross-process position-save/resume,
immutable cooked/module reload and ordered callback/audio/storage/surface shutdown. Reproducible
staging refuses Editor dependencies and requires an isolated Monolithic Shipping executable for
normal use. Development test copies are labeled separately.

The fixture validates engine service integration without adding game rules, production artwork,
generic project export or main Editor project Play. Linux software Vulkan pixels/clicks/resize and
null audio do not establish Windows devices, physical audibility, DPI/font appearance or clean-host
acceptance. M6/M7 remain open and **9/11 (82%)** is unchanged.

✅ Retained evidence covers 311/311 Development tests, isolated Shipping, 900 native UI/Sprite frames,
mouse Save/Open, actual text pixels, resize and corrupt/missing-data rejection.
[Acceptance](../../Engine/TwoD/evidence/Cooked-Services-Linux-2026-10-16/acceptance.md); see the [tool contract](../../Tools/TwoD/README.md#integrated-cooked-service-validation).

✅ The Windows audio follow-up uses four owned PCM slots and waits on pending-slot reuse rather
than on a newly submitted block. The actual portable queue verifies copy lifetime, endpoints,
backpressure/timeout, no pending overwrite and reset. This removes the explicit per-block wait
feedback in the host loop; physical latency/FPS/audibility remain unaccepted. See the linked evidence.

✅ Final queued-audio integration gate: 313/313 Linux Development tests, zero failures/skips;
Shipping/isolated native package and strict Windows cross-compilation pass. Physical gates and 82% are unchanged.

✅ Native cooked-service input acknowledgement follow-up: the acceptance driver now requires
positive keyboard-driven position in a CRC-valid SAVE publication before OPEN, then compares the
restored position. Five native repetitions pass; a deliberately missed first D press recovers,
while missing every press still fails. The local Zig-enabled full gate passes 190/190 without
skips. This is a supporting harness correction; M6/M7 and 9/11 (82%) are unchanged.
See the linked cooked-service acceptance evidence for CI failures, scope and controlled experiments.

## General Zig project Player and Windows delivery tools (2026-10-16)

✅ `NexoraTwoDPlayer` and native ProjectPlayer's explicit 2D mode load a separately built trusted
V3 module and project-owned Atlas/Clip, WAV and font atlases without the fixed sample scene/counts.
Fresh-directory export, MSVC CRT staging, a launcher and hash inventory support Shipping delivery.
The Windows font baker checks a real selected font against a bounded UTF-8 BMP corpus; missing
glyphs fail. User-scoped permanent saves remain module-schema-owned and separate from migration.

✅ The main Editor composes scene/pool sprites plus gameplay UI in the selected 2D Game View using
the frozen project asset owner, without duplicating sprites in the HUD submission. Focus/acquisition-gated actions, native audio control/retry and project-scoped
storage remain valid through Stop/Destroy, and native texture retirement is host-owned. CPU and
Linux Vulkan pixels validate 32 Play lifetimes; real Zig Shipping export and independent module
restart/corruption checks validate the general Player path. See the [acceptance record](../../Tools/Build/evidence/Zig-Project-Player-Linux-2026-10-16.md)
and [Windows checklist](../../Tools/TwoD/WindowsAcceptance.md).

Formal art/fonts/game rules and physical Windows sound, physical game controllers, focus/DPI, clean-machine
runtime and minimum-PC acceptance require the actual project/target host. Authored Sprite
persistence, Editor Tilemap binding and seamless reload remain open. M6/M7 and **9/11 (82%)**
are unchanged. Hosted MSVC CI and software Vulkan are not physical product acceptance.

## Local MSVC Player acceptance slice (2026-10-17)

✅ The PR #620 Player and separate Zig module built as native x64 MSVC Monolithic Shipping.
Independent export/Unicode/save-restart/corruption contracts, Windows GDI font checks, three-frame
physical-host DX12 UI submission and Run.cmd passed. waveOut submitted 48,001 frames and reopened;
human audibility is still NOT VERIFIED. The Visual Studio multi-config output path is documented.
[Acceptance and raw evidence](../../Engine/TwoD/evidence/Windows-MSVC-PR620-2026-10-17/acceptance.md)
retain exact scope, inventories and commands. VM individual native cases and final hashes were
observed, but later Guest Control/RPC failures aborted the VM; a full VM lifecycle is not accepted.
Physical input/controller/audio recovery, Chinese/DPI appearance, clean hardware PC and minimum-PC
performance remain open. M6/M7 remain NOT ACCEPTED; **9/11 (82%), P0 6/8** are unchanged.

## Windows VM transport recovery slice (2026-10-17)

✅ The acceptance harness now serializes each VM, preserves raw VBoxManage byte streams, rejects
NUL/invalid UTF-8 inventories, flushes/hash-checks fresh staging, and records actual process exits.
Native cases wait for desktop level 3 and run in an InteractiveToken task; window close waits for
presented fixture pixels. RAM reclamation waits retain the reserve, and failed cleanup reports
unknown rather than reusing an earlier poweroff. Local regressions: 12 Python tests and 2/2 CTest.

✅ A full current-state recovery clone passed **two cold boots, 14/14 cases, save visits 0–4,
120 native Zig frames per cycle, zero residual Player and two normal poweroffs**.
[Raw reports and scope](../../Engine/TwoD/evidence/Windows-VM-Recovery-2026-10-17/acceptance.md)
preserve the old 806-NUL inventory and failed attempts. At that run's end the original guest's second-boot Windows
login stall remained unresolved and its RAM/disks remained saved; only the new clone's duplicated RAM
state was discarded. No old snapshot was restored or original save deleted. This is a recovered
VM/software correctness slice using frozen source `63bb5f7a`, not pristine/physical-PC acceptance.
Physical controller/audio/DPI, integrated product and minimum-hardware gates remain open;
**M6/M7 NOT ACCEPTED, 9/11 (82%), P0 6/8** stay unchanged.

✅ Original-VM recovery follow-up (`nexora-j4q.7.7`): after the user's restart restored the desktop,
the original UUID passed **two cold boots, 14/14 cases, visits 0–4, 120 native Zig frames per cycle,
zero residual Player and two normal poweroffs**. This is bounded recovery verification; the prior
Welcome stall's root cause is not proven. See the [original-VM record](../../Engine/TwoD/evidence/Windows-Original-VM-2026-10-17/acceptance.md)
for preservation checks, historical RAM-state limits and frozen binary identity. A third read-only
cold boot confirms 16 old save hashes, both snapshot UUIDs/current selection and older snapshot RAM
unchanged, followed by normal poweroff. Full M6/M7 and
**9/11 (82%), P0 6/8** remain unchanged.

## Physical Windows developer-host M6/M7 slice (2026-10-17)

✅ Current Shipping Player renders the independent public-C-ABI Chinese host fixture on GTX 960
with explicit DX12 and Vulkan selection. The human confirms audible probe, looped Music/SFX,
three bus gains, pause/resume/stop, external speaker reconnect, keyboard/rebinding, SAVE/OPEN,
focus/minimize/resize and readable Chinese at 100/150/175%. Three manual DX12 lifetimes exit
normally; the repeat records 87 wheel events and four UI cancels. Position and rebind state persist
across independent DX12/Vulkan processes. Raw host counters and human observations are retained
separately in the [acceptance record](../../Engine/TwoD/evidence/Windows-Host-M6M7-2026-10-17/acceptance.md).

PS4 USB HID is present, but the XInput backend used in that run received no input from it;
physical controller acceptance remains open. A subsequent run may use DUALSHOCK or another
joystick under the criteria above; a separate XInput device is not required. The
standard display menu stops at 175%; 200% and multi-monitor tests were NOT RUN at that time.
The 2026-10-19 scope removes 200% and makes cross-monitor testing inapplicable to this single-monitor run. Speaker cable
recovery caused no waveOut failure/reopen and does not prove USB endpoint-loss/default-switch
recovery. The UI-only fixture is separate from the sprite stress workload and a production game.
Those clean-host, minimum-PC/integrated-load/soak, Editor lifecycle and full-device gates were open
at that time; M6/Editor/game conditions are now tracked separately under the scope above and do not block M7;
**M6/M7 NOT ACCEPTED, 9/11 (82%), P0 6/8** remain unchanged.

✅ The real Zig cooked-service fixture additionally passes two 120-frame native processes per backend: 34 visible sprites, one cooked reload, 96,000 audio frames, save/resume and balanced teardown each. Automated fixture movement and audio submission do not add human controller/audibility acceptance.

Current-PC screening completes all six 600-frame cases on both hardware backends, but all 12 rows exceed the predeclared p95/p99/max budgets. 10k mixed frame p95: DX12 31.97 ms, Vulkan 30.99 ms; 10k sparse: 40.33/49.06 ms. External process peak working set is 90.9/148.0 MB; no allocator/VRAM or minimum-PC claim. Functional gates pass independently of this unaccepted M6 performance result.

These rows already use GPU instancing. A separate 60-frame DX12 diagnostic points to CPU extraction (10k mixed p95 16.48 ms) and spatial-index rebuilding (10k sparse p95 27.16 ms); a render-only baseline and optimization remain pending. The host fixture also exposed system gamepad input entering headless Linux runs; native polling is now confined to native mode, with zero-input storage/resume assertions. Linux headless fixture audio uses an explicit ALSA null configuration under sanitizers, independently of physical output. See the same acceptance record for failure evidence and diagnostic limits.

## Windows M6 30 FPS local revalidation (2026-10-18)

✅ Rebuilt x64 MSVC Monolithic Shipping from `9e3adfdd` against the revised 30 FPS target.
The physical FX-6100/GTX 960 host completed two repeats per DX12/Vulkan backend, each containing
six unchanged mixed workloads of 600 frames. All four processes exit 0 with hardware identity
and native lifecycle checks passing. Advance limits were p95/p99 ≤ 33.3333 ms and maximum
≤ 66.6667 ms; 10k mixed and 10k sparse exceed them in both repeats on both backends.
All 24 rows, raw CPU/GPU/frame metrics, process memory samples, advance plan and binary hashes
are retained in [the new evidence](../../Engine/TwoD/evidence/Windows-M6-30FPS-2026-10-18/acceptance.md).

This is a current developer-PC revalidation without engine changes or reduced mixed workloads.
The older 60 FPS screening retains its original verdict. Product minimum specification,
integrated UI/VFX, allocation/VRAM, sustained operation and per-frame traces remain open.
**M6 NOT ACCEPTED; 9/11 (82%), P0 6/8** are unchanged; M7 gates were not exercised in this run.

## Shared 2D path optimization and same-host revalidation (2026-10-18)

✅ The shared grid now uses contiguous cell references and reusable staging snapshots; extraction
uses contiguous ID validation and compact sort references, avoiding re-sorts for already ordered input.
Full per-call rebuild, query/sweep, transparent order, matrix snapshots, owning geometry and invalid-input
rejection remain intact. Public functions and C/Zig ABI are unchanged; private C++ layout changes require consumer rebuilds.

The full MSVC Development build, Shipping benchmark/compiler and 20/20 related local contracts pass.
The FX-6100/GTX 960 retains all six mixed workloads including both 10k cases: DX12 repeats pass
6/6 and 6/6, Vulkan repeats 4/6 and 5/6 under unchanged 30 FPS/spike limits; all four processes exit 0.
Visible/culled counts, batches, coverage, query hits and sample counts match the baseline for all 24 rows.
No reduced workload or relaxed threshold is used. [Raw evidence and comparison](../../Engine/TwoD/evidence/Windows-M6-SharedPath-2026-10-18/acceptance.md)
retain source patch/hashes, CPU/GPU/frame distributions and process memory. Full Linux/native pixel gates are tracked on the final manual CI.

This is a shared engine improvement and developer-PC screen. Product minimum specification,
integrated UI/VFX, allocator/VRAM, per-frame traces and sustained acceptance remain open.
**M6 NOT ACCEPTED; 9/11 (82%), P0 6/8 unchanged.**

## Vulkan FIFO pacing and same-host revalidation (2026-10-18)

✅ The shared Vulkan surface now admits FIFO CPU work after image readiness, using one reusable
fence and per-image presentation semaphores. Immediate acquisition stays asynchronous; two/three
upload slots follow the descriptor independently of image synchronization. Initial SUBOPTIMAL
recovery, partial allocation cleanup, zero extent, resource drain and abandoned frames have native
regression coverage. Default image count, VSync, resolution, benchmark source and all 10,000-object
update/query/extraction/reload work remain unchanged.

The physical FX-6100/GTX 960 screen passes **23/24**: Vulkan passes 6/6 in both repeats,
with four warm-up plus 600 measured frames per case at 640x480 and the original p95/p99 <= 1000/30 ms,
maximum <= 2000/30 ms limits. Visible/culled counts, batches, coverage, query hits and GPU samples
match the prior screen in all rows. Full local MSVC Development and Shipping builds pass;
31/31 related local contracts pass without skips. [Evidence](../../Engine/TwoD/evidence/Windows-M6-VulkanPacing-2026-10-18/acceptance.md) retains the complete
results, executable/source hashes, process memory and separate per-frame/render-only diagnostics.
Full Linux/native pixel and other hosted gates are tracked on the final manual CI.

DX12 passes 6/6 then 5/6. The second 10k sparse run has p99 21.55 ms but maximum 72.36 ms,
exceeding the unchanged 66.67 ms spike limit. This failure is retained and remains open;
Vulkan's three prior p99 failures are resolved by this screen. No all-backend acceptance is claimed.

This records the current developer-PC screen. Product minimum specification, integrated UI/VFX,
allocator/VRAM and sustained acceptance remain open. **M6 NOT ACCEPTED; 9/11 (82%), P0 6/8 unchanged.**

## DX12 VSync admission and same-frame screening (2026-10-18)

✅ Shared DX12 VSync now admits CPU frame work through one DXGI frame-latency handle, with
queue capacity equal to the existing two/three frame slots. Separate GPU fences retain upload,
allocator and retirement ownership. Immediate, buffer count, resize/recovery, zero extent and
teardown remain covered. A single-queued-frame trial regressed 10k p99 and was rejected; its
failed repeats remain in the evidence. The final policy preserves CPU/GPU overlap.

✅ Optional benchmark `--frame-trace` buffers every frame's CPU/full interval and eight contiguous
stages, with explicit warm-up flags and no in-frame file output. It adds measured clock cost;
all original animation, movement, complete query rebuild/sweep, extraction/order, instanced
draws and midpoint pool/Atlas reload work remain. Aggregate CSV schema and interval boundaries
stay intact. Portable regression recomputes p95/p99/max from the same samples and checks output errors.

The physical FX-6100/GTX 960 screen passes **24/24**: DX12 and Vulkan each pass 6/6 in both repeats,
at the original 640x480 VSync, 600 measured + four warm-up frames, p95/p99 <= 1000/30 ms and
maximum <= 2000/30 ms. All counts, coverage, queries, GPU samples and native identity match the
prior screen. Complete local MSVC Development and canonical Shipping builds pass; related CTest
passes 33/33 without skips. [Evidence](../../Engine/TwoD/evidence/Windows-M6-DX12Pacing-2026-10-18/acceptance.md) retains every formal frame, rejected trials,
exact source/binary identities and the original failed-screen reference. Final-head full hosted
Linux/Shipping and other platform gates are recorded on [PR #644](https://github.com/jimlee1972/Nexora/pull/644).

The earlier 72.3556 ms DX12 event was not reproduced in fixed diagnostic repeats; its unique
same-frame cause remains untraced, and current Windows policy prevents kernel CPU tracing.
This screen does not prove that historical cause eliminated. Product minimum specification,
integrated UI/VFX, allocator/VRAM and sustained acceptance remain open.
**M6 NOT ACCEPTED; 9/11 (82%), P0 6/8 unchanged.**

## Integrated 10k UI/VFX and physical 30-minute soaks (2026-10-18)

✅ An opt-in benchmark mode and fixed-plan runner preserve the original six-case `Measure` body,
all 10,000 CPU updates/query shapes and the original 30 FPS limits. The integrated native pass adds
256 animated translucent VFX, two Sprite atlases/batches and actual GameplayUi panels/buttons/text
(120 UI quads/commands). Full-pool/immutable-atlas recycling, codec reload and a touched/freed 8 MiB
scoped allocation repeat while mixed/sparse layouts alternate. Real-time simulation, production
art, asynchronous disk IO and physical input are not inferred from these deterministic fixtures.

✅ Both hardware backends complete 1,800 measured seconds after 1,200 warm-up frames, with zero
lost frame/completed GPU samples and balanced teardown. The formal suite retains 210,785 raw
frames and exact source/executable identities. Original workload non-timing outputs match the
preceding screen. Local Development/Shipping builds and 34/34 related tests pass without skips.

Strict performance is **NOT ACCEPTED**: original screens are 23/24 (DX12 11/12, Vulkan 12/12),
integrated short screens 3/4 and soaks 1/2. DX12 soak has 95,701 measured frames, cycle p99/max
28.4662/62.8658 ms. Vulkan has 95,772, p99 27.7955 ms but max **134.9232 ms**, exceeding the
unchanged 66.6667 ms maximum. DX12 original mixed-10k repeat 1 p99 is 39.3942 ms; Vulkan integrated
repeat 2 p95/p99 is 33.5469/49.2560 ms. No failed rows, cold measured frames or spikes are excluded.

Vulkan frame 24,415 has CPU 14.9771 ms, Draw 5.6583 ms and EndFrame **113.6250 ms**, with neither
reload nor resource polling. Matching submission 24,416 has GPU interval **0.448736 ms**, observed
two frames later. This isolates the broad submit/present boundary, not an individual API or OS/driver
cause. Native API/thread-cycle/scheduling tracing is tracked by `nexora-j4q.2.6`; the earlier DX12
72.3556 ms cause remains separately untraced under `nexora-j4q.2.4`.

✅ All six integrated resource screens meet fixed sampled caps/growth limits. Both soaks retain
two native buffer reallocations, 161 balanced scoped allocations/frees and zero rejected textures.
DX12 private-memory first/last-five-minute median growth is 0.3984 MiB; Vulkan is -0.0078 MiB;
local GPU usage median growth is zero for both. Post-frame RSS/commit/WDDM budget usage and the
explicit loading allocation do not establish full allocator accounting or physical VRAM residency.

[Complete plan, results, failed frames and compressed raw evidence](../../Engine/TwoD/evidence/Windows-M6-IntegratedSoak-2026-10-18/acceptance.md).
[Tool contract](../../Tools/TwoD/README.md#integrated-10k-load-and-sustained-native-validation).
This record supplements the earlier successful 24/24 screen without replacing its historical verdict.
Keep **M6 NOT ACCEPTED; 9/11 (82%), P0 6/8 unchanged**. Product minimum specification and broader
allocator/production/device/clean-host gates remain open. At the user's explicit request, the harness
and retained evidence were merged in [PR #646](https://github.com/jimlee1972/Nexora/pull/646); this
did not accept M6 or change any failed result. The revised 5,000-object gate above is NOT RUN.

## ALSA configuration lifetime repair (2026-10-20)

✅ `GameplayAudio` now opens Linux output with a private ALSA configuration tree/update
record and releases both after PCM close and before library unload, including failed opens.
It preserves system/user/`ALSA_CONFIG_PATH` selection without replacing or freeing another
client's global configuration. The real-adapter regression matrix covers 65 opens per process
for null, missing-device, malformed, absent-file and system configurations, both alone and
with an external live PCM/retained global reference. A second Nexora owner remains usable.
Local ASan/UBSan/LSan passes all ten cases (650 opens), without suppression; old-code leak
and external-reference failures are retained in the [evidence](../../Engine/Runtime/evidence/ALSA-Lifetime-Linux-2026-10-20/acceptance.md).
Hosted sanitizer CI retains the same matrix's stdout/stderr. Silent/null output does not add
physical audibility or device-recovery acceptance. M6/M7 and 9/11 (82%) remain unchanged.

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

### Named game executable integration (2026-10-24, validation in progress)

The opt-in `NEXORA_2D_GAME_TARGET` builds a named executable directly from the engine-owned 2D
Player host. Windows GUI startup resolves the adjacent project descriptor without a shell,
command script or child Player process. Zig V3 gameplay stays external and project-owned.
Local Windows entry unit/integration tests pass (2/2); full Linux development and Shipping CI
and clean-host acceptance remain pending. This supporting change does not close M7.
See [Player build and startup contract](../../Apps/TwoDPlayer/README.md#named-standalone-game-executable).

### Engine-owned Zig script build and ABI adapter (2026-10-24)

✅ The SDK now owns generic Zig compilation, V3 export and host instance allocation. Authored
projects provide a manifest and typed Game script; build/entry files stay in the SDK and caches
stay outside the authored project. Command-line CMake and future Editor actions share the same
entry. Local Windows adapter tests pass 4/4 and game entry/script tests pass 4/4. The external Unicode project build and unchanged-source checks pass. The external game Shipping build/package, two 600-tick replays, 180 DX12 native frames, zero-argument startup and package inventory pass on the Windows developer host. Hosted Linux gates remain pending. Editor UI integration
and clean-host/product acceptance remain open. See [SDK contract](../../Tools/Zig/README.md).

[Scoped Windows evidence](../../Tools/Build/evidence/Zig-Script-SDK-Windows-2026-10-24.md).

### Precompiled Windows script-only SDK

The Windows x64 DX12 SDK packages a generic Monolithic Shipping host, asset compiler,
Zig bindings/build entry, portable PE dependency validation and pinned Ninja. Consumer
builds use CMake/Python/Zig without engine source or MSVC/Windows SDK. The candidate
workflow checks a fresh, source-free worker with native toolchain files denied.
Release publication promotes identical tested bytes after the full Build gate.
See [SDK contract](../../Tools/SDK/README.md). This development workflow does not
complete M6/M7 or any physical game/display/controller/audio acceptance.

✅ Portable PE normal/delay dependency admission and Linux Development/Shipping regression
are verified; [supporting evidence](../../Tools/Build/evidence/Precompiled-2D-SDK-Linux-2026-10-26.md).
Windows consumer/release and physical acceptance remain separate gates.

## Sprite source geometry foundation (2026-10-28)

✅ The additive `SpriteAsset` source wire preserves stable Sprite/Atlas/region identity,
untrimmed canvas, trim rectangle, bottom-left pixel Pivot, PPU and validated border metadata.
The explicit C++ resolver prepares pivot-relative quads for existing extraction without moving
the world/Y-sort anchor. Source geometry/Flip composes with negative World scale; repacking changes
UVs rather than source identity. Existing instances retain their historical geometry/UV behavior.

✅ PNG grid import accepts selected original cell indices, margins and spacing. A 4x4 sheet
can retain only 12 valid cells; sparse selections retain `first_id + originalCellIndex`, and
selection reordering leaves canonical Atlas bytes unchanged. `.nx2sprite` validates/cooks through
the existing CLI/Importer/Cooker/generation pipeline with an explicit Atlas dependency.

This is the first source-geometry slice, not completion of the full Sprite expansion. Public C++
consumers rebuild; historical Atlas/Clip/C/Zig wires and straight-alpha color remain unchanged.
Scene source references are delivered below; automatic animation/pool/Editor/Player source references,
SortingGroup, Sliced/Tiled rendering,
masks, advanced animation controls and full platform acceptance remain separate work. Border storage
does not establish nine-slice rendering. M6/M7 and the existing 9/11 assessment are unchanged.

[Source geometry contract and examples](../../Engine/TwoD/SpriteAssets.md) ·
[Executed Linux verification and limitations](../../Engine/TwoD/evidence/SpriteSource-Linux-2026-10-28.md).

## Sprite source scene references (2026-10-28)

✅ C++ Sprites now retain optional source UUIDs through scene save/reopen and isolated Play.
NX2S schema 3 adds explicit source presence/identity; source-free scenes retain canonical schema-2
bytes. Staging validation rejects malformed sources and preserves live state after failed Restore.

✅ Source-aware scene/general extraction resolves immutable source/Atlas closure per call, applies
trim/Pivot/flip geometry and preserves authored styles and World/Y-sort anchors. Shared sources and
Atlases resolve once; missing dependencies are unavailable and invalid closure rejects the frame.
Repacking updates the next frame's UVs while retained frames keep their prior Atlas generation.

[Contract](../../Engine/TwoD/SpriteAssets.md#source-references-in-scenes-and-extraction) ·
[Linux verification](../../Engine/TwoD/evidence/SpriteSourceScenes-Linux-2026-10-28.md).
Public C++ consumers rebuild. Editor source indexing/immutable Play capture are delivered below;
Inspector source assignment and Player catalogs remain open.
Source descriptors and embedded-module Player extraction are delivered below; file catalogs,
source-animation reload and complete native/platform acceptance remain separate. This portable scene slice does not close Editor M3-08, M6/M7 or change 9/11 (82%).

## HD-2D extension work items

[Lighting, soft-shadow and selective bloom plan](HD2D_Lighting_Plan.md): Beads `nexora-m6m`, engineering 7/7, physical NOT_RUN. Existing 9/11, M6/M7 and SP acceptance remain unchanged.

✅ HD2D-01: public effects contract/Zig and atomic snapshots validated; native effects and SDK remain subsequent work. See the plan and linked evidence above.

✅ HD2D-02 accepted: opt-in FP16 world/emission and SDR/HUD composition passed all 41 current-head checks and native DX12/Vulkan/Metal pixels. [PR #735](https://github.com/jimlee1972/Nexora/pull/735), squash `ed0e51e4`; engineering 2/7, physical NOT_RUN.

HD2D-03 preparation integrates flat point lights and live identity styles into the generic Player. Vulkan oracle/compatibility tests are local evidence; all-backend acceptance remains pending and engineering credit stays with Beads.

HD2D-04 preparation adds native angular shadow compute with a 52-frame independent CPU pixel oracle; full Linux Development/Shipping passed locally. Windows/Metal CI and dependent validation remain pending. [Evidence](../../Engine/TwoD/evidence/HD2D-04-Linux-2026-10-31.md).

HD2D-05 preparation adds companion linear masks, ordered emission and <=5-level selective bloom, with asset/export/lifetime tests. Acceptance remains pending; [evidence](../../Engine/TwoD/evidence/HD2D-05-Linux-2026-10-31.md).

HD2D-05 follow-up fixes pipeline-off retirement: completed-slot legacy frames release offscreen owners; appended HUD stays protected and re-enable recreates targets. Local/native gate evidence remains linked; no acceptance credit before CI.

✅ HD2D-04 accepted via PR #737 / `0845c078`: native52-frame DX12/Metal CPU-oracle readbacks and full current-head CI, Linux483 tests. Engineering4/7; HD2D-05 final rebased CI pending, physical PC NOT_RUN.

✅ HD2D-03 accepted via PR #736 / `40c96072`, current-head native DX12/Metal pixels and complete CI passed; engineering 3/7. HD2D-06 local Zig scene, four-size native Player, copied GPU diagnostics and map readbacks passed full Development/Shipping; dependent/native CI still gates acceptance. [Evidence](../../Engine/TwoD/evidence/HD2D-06-Linux-2026-10-31.md).

✅ HD2D-05 accepted via PR #738 / `a28f1001`, actual53-frame three-backend CPU pixels and complete final-head CI; engineering5/7. HD2D-06 real Zig/native profiling/debug and Development-only Mac export await final-head CI. Physical PC NOT_RUN.

✅ HD2D-06 accepted via PR #739 / `67db45d2`: all41 checks, real four-size Zig on DX12/Vulkan/Metal and55-frame CPU pixels; full Windows430/Linux488/Metal405 tests. Engineering6/7; SDK publication/game integration and physical PC remain separate gates.

HD2D-07 SDK promotion retains immutable source93a8dd51 and successful main Build/candidate evidence. First publication failed only at nested artifact receipt discovery; the recovery path keeps exact-byte/native/offline/full-CI gates and progress6/7. See the paired HD2D plan.


✅ HD2D-07 accepted: immutable SDK0.2.0/source93a8dd51, tested ZIP promotion41190794168 and game PR31/f404f59d. Both final Windows cold/no-native-toolchain/offline/inventory/NX00/native F9-retirement/negative-failure gates passed atbe8a5a5b. Beads07 CLOSED, engineering7/7; epic and physical HD2D-PC remain open/NOT_RUN. See the paired HD2D plan for SHA/source, failure/retry history and current acceptance. Existing 2D9/11/SP/M6/M7/formal game/target FPS are unchanged.

## Authored 2D scene catalog integration（2026-11-03）

Engine implementation adds a shared ND2D document decoder, fresh-ID World instantiation, deferred Scene V1 sessions, Player startup/catalog export and the 2D Studio scene-file selector. Acceptance and remaining SDK/consumer delivery gates are recorded in [scene evidence](../../Engine/TwoD/evidence/AuthoredScenes-Linux-2026-11-03.md). This supporting integration does not change M6/M7 or main 3D Editor Sprite-persistence acceptance.

## ✅ Gameplay Sprite source registry (2026-11-12)

The ED-WF-06 supporting registry slice supplies a separate size-checked C table, Zig wire/wrapper
and owning immutable source resolver; source/Atlas closure, rejection, snapshot retention and
active/live budgets are covered by the [Linux evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceRegistry-Linux-2026-11-12.md).
Original gameplay descriptors and the content table are unchanged. Content kind 3 identifies a
Sprite source only in the content registry; asset catalog kind 3 remains opaque bytes. Canonical
Player capability exposure, source descriptors and embedded-module Player extraction are delivered
below; Editor authoring and source-animation reload remain open. ED-WF acceptance stays 5/9; 2D stays 9/11 (82%), with M6/M7
physical/clean-host acceptance separate.

## ✅ Gameplay Sprite source APIs and Player extraction (2026-11-12)

Independent fixed 80/160-byte source wires and optional C/Zig tables preserve the old 64/144-byte
descriptors and every historical services/TwoD prefix. Scene and pool operations retain source
identity, stage failed batches atomically and share existing handle ownership. The Player exposes
source registration and extracts immutable source/Atlas closure. A real SDK-built Zig game verifies
relocated, source-free module-embedded content and native pixels across geometry/Atlas replacement;
see [acceptance evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceAPI-Linux-2026-11-12.md).
Inspector source assignment, authoring persistence/Build capture and source-animation reload remain open.
ED-WF acceptance stays 5/9, Editor 0/8, 2D 9/11; physical M6/M7 acceptance is unchanged.

✅ The independent [Sprite catalog slice](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SpriteCatalog-Linux-2026-11-12.md)
adds catalog kind 4, preloaded/deferred Player file admission and canonical source export with
explicit Atlas closure checks. Relocated-package C ABI tests preserve opaque kind 3 and source-free
consumers. A real Zig file-catalog game additionally checks relocated source Sprite/pool native
pixels and replacement through the accepted source API. Main Editor authoring remains open in ED-WF-07. The combined ED-WF-06 acceptance below
raises workflow completion to 5/9; graphical Editor and 2D milestone counts do not change.

## ✅ Editor Sprite source snapshots (2026-11-12)

Typed source indexing/reimport now owns existing Sprite metadata, and frozen project/cooked Play
capture validates its exact Atlas closure. Main Editor gameplay scene/pool instances resolve those
immutable snapshots; real composed native pixels verify trim/Pivot geometry, negative scale and
old-owner retention across reimport. [Evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceSnapshots-Linux-2026-11-12.md).
Main Scene View, configured package Play/Build, source animation/reload and complete
Editor acceptance remain open. ED-WF stays 5/9, Editor 0/8, 2D 9/11; M6/M7 physical gates unchanged.

✅ The module-free main-scene consumer (`nexora-whr.7.6`) captures only referenced source/Atlas
closure and owns its preview in the actual Play clone. Thirty-two real Editor native sessions
verify source pixels, Pause/Step/Resume, exact restart masks and Stop cleanup with unchanged
authoring pixels/bytes. Source-free 3D Play ignores unrelated unavailable assets. Configured
package Play/Build, Scene View and animation/reload remain separate; the merged Inspector
assignment is preserved, and
workflow **5/9**, Editor **0/8**, 2D **9/11** and physical-host gates do not change.
[Contract](../../Apps/Editor/README.md#module-free-main-scene-sprite-play) and
[evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ModuleFreePlay-Linux-2026-11-13.md).

✅ Main module Play now freezes and binds authored source UUID references before module Create
(`nexora-whr.7.4`), rechecks exact authored drift and rejects stale/missing/unsupported bindings.
Legacy/authored/legacy native snapshots retain source/Pivot geometry and negative-scale pools
after reimport and source/project destruction. Scene View, configured package
Play/Build and animation/reload remain open; counts do not change.
[Contract and evidence](Editor_Workflow_Delivery_Plan.md#-authored-sprite-references-in-main-module-play-2026-11-13).

✅ The 2026-11-13 main Editor reference-model prerequisite (`nexora-whr.7.3`) adds owning source/Atlas
lookup and complete-selection UUID assignment/clear with one Undo/Redo and wrapped Save/Reload.
Exact Content generation/revision rejects stale reimports. This adds no Inspector widgets, authoring
rendering, main Play conversion, Build export or ND2D catalog; counts remain unchanged.
[Contract and evidence](Editor_Workflow_Delivery_Plan.md#-main-editor-sprite-source-reference-model-2026-11-13).

## ✅ ED-WF-06 source API and Player acceptance (2026-11-12)

The actual SDK-built Zig file-catalog fixture now verifies asymmetric X/Y/combined flips,
Pivot-relative geometry and negative-scale pools, followed by an Atlas-only extent/region repack
with stable source identity and handles. Development and strict Shipping native captures pass;
the original embedded/catalog modes and C-only compatibility cases remain unchanged.
[Evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-NativeSource-Linux-2026-11-12.md)
retains initial fixture/setup failures. Full regression passes 486/486 without failures or skips;
all 41 latest exact-head hosted checks pass and PR #772 is merged. The combined
[acceptance record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md) completes ED-WF-06
with legacy compatibility, immutable cooked closure and feature-OFF builds. Workflow acceptance
is 5/9 (55.6%); Editor 0/8, 2D 9/11 and physical/clean-host gates remain unchanged.

## ✅ Main Editor Sprite source Inspector (2026-11-13)

Supporting `nexora-whr.7.5` exposes imported source choices and Clear in the real main Inspector.
Complete selections share one metadata Undo/Redo and wrapped scene Save/Reload. Mixed, missing
source/Atlas and unsupported references have distinct states; unsupported bytes remain protected.
Writable project, stopped Play, focus/recovery and live selection/version checks guard every action.
The popup owns its bounded immutable catalog, paths and keys; stale imports or context changes
cancel it. No filesystem work or Runtime Sprite mutation occurs in the widgets.
Actual 1×/2× controls and Linux X11 interaction verify batch assignment, Clear, exact Undo/Redo,
save/reopen and unchanged read-only project bytes. See [execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceInspector-Linux-2026-11-13.md).
Module-backed main Play was independently delivered by `nexora-whr.7.4` / PR #776; Scene View, configured package Play, Build,
source animation/reload and full ED-WF-07 remain open. Workflow **5/9**, Editor **0/8**, TwoD **9/11**
and physical acceptance are unchanged.

### ✅ Source geometry inspection (2026-11-14)

Supporting `nexora-whr.7.10` adds initially collapsed, read-only main Inspector details for
source/Atlas UUIDs, original size, top-left trim/Atlas region, bottom-left Pivot, PPU, borders
and source-local bounds before entity transforms. The shared geometry resolver reads current
imported immutable metadata without file IO, authoring mutation or GPU texture registration.
Actual 1×/2× widgets cover assignment/history, mixed/missing/unsupported references, reimport,
read-only/Play inspection and context removal. Native Linux X11 checks asymmetric values,
presented pixels, exact Undo/Redo/save/reopen and unchanged read-only project hashes.
Full Linux **511/511**, Shipping, TwoD-OFF/testing-OFF and graphical Monolithic gates pass;
exact-head hosted CI was required at that point. See [execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceDetails-Linux-2026-11-14.md).
Workflow **5/9**, Editor **0/8**, TwoD **9/11**, full ED-WF-07/08, production animation/reload
and physical/clean-host acceptance remain unchanged/open. PR #786 owns the independent Clip catalog.

### ✅ Main Editor existing Sprite source editing (2026-11-15)

Supporting `nexora-whr.7.12` adds an owning Content **Edit Sprite source** dialog and a serialized
same-UUID/path file service. Original size, top-left Trim, bottom-left Pivot, PPU, stable same-Atlas
region and valid full-canvas border metadata use shared validators. Exact imported/disk/sidecar
baselines, canonical ordinary directories, sole-link files, bounded case-alias checks, writer/
recovery, focus, stopped Play and busy guards precede prepared normal import/Undo/dependency
publication and same-parent atomic replacement. GUI drawing has no file IO. Saved/rejected/
uncertain outcomes stay distinct; Scene/Runtime bytes, C/Zig tables and codecs are unchanged.

Actual 1x/2x controls, transient-focus rejection and real X11 create/assign/edit/Save verify stable
UUID/sidecar, an independent old-only/shared Scene-pixel transition under an unchanged camera,
current Inspector metadata, preserved file-move Undo/immutable owners, cancel and byte-identical
read-only reopen. Full Linux **527/527**, zero failures/skips, **1895.68 s**, Shipping Full,
actual TwoD-OFF/testing-OFF Editor/native Player and graphical Monolithic controls/native gates
pass. Exact-head hosted CI was required at that point. [Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceEditing-Linux-2026-11-15.md)
retains original failures, incomplete review gates and precise fixture-portability provenance.
Workflow **5/9**, Editor **0/8**, TwoD **9/11** and complete ED-WF-07/08 remain unchanged/open.
Atlas slicing/Clip authoring, sliced rendering and physical/clean-host gates remain separate;
independently owned reload and live source/pool publication work is preserved.

The latest-main integration with PR #793 was independently revalidated before delivery:
complete Linux **528/528**, zero failures/skips, **2212.45 s**, including actual configured
source/Atlas reimport and source editing; Shipping/OFF/Monolithic source-and-Play/native/docs gates
pass on frozen combined sources. Original-base **41/41** hosted checks are retained as history;
the integrated tree required fresh hosted checks at that point. PR #793 publication remains
preserved; native reload and complete parent/physical acceptance stay open.

### ✅ Main Editor Sprite source creation (2026-11-14)

Supporting `nexora-whr.7.11` creates a new canonical source from an imported Atlas region through
the actual Content context menu and owning modal. Users set original dimensions, top-left trim,
bottom-left pixel Pivot and PPU; trim size follows the stable region and borders start at zero.
The authoring owner exclusively publishes a fresh UUID/file and imports only that saved source,
preserving existing Content view/history. Undo-reserved names and case aliases reject before writing;
released paths reconcile from current Content and immediately import after rename/move.
Scope/version, focus, writer/recovery, stopped Play,
busy state, names, geometry, capacity and destination identities guard writes. GUI rendering has
no new file IO. Created-file/import-failure and uncertain-publication outcomes stay distinct.
Actual 1×/2× controls and native X11 create/import/assign/inspect/Save/read-only reopen pass with
exact generated UUID/metadata, reserved-name rejection, released-path reuse, unchanged existing
asset bytes and byte-identical read-only projects.
Full Linux **516/516**, Shipping Full, actual TwoD-OFF/testing-OFF Editor/native Player,
and graphical Monolithic controls/native gates pass; exact-head hosted CI was required at that point.
See [execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceCreation-Linux-2026-11-14.md).
Workflow **5/9**, Editor **0/8**, TwoD **9/11** and full ED-WF-07/08 stay unchanged/open.
Existing-source editing, Atlas slicing, production animation/reload and physical acceptance remain
separate; independently owned Clip/reload tasks are preserved.

## ✅ Authored Sprite source document persistence (2026-11-13)

The ED-WF-07 supporting slice `nexora-whr.7.2` adds an owning source catalog to ND2D schema 2,
TwoDDocument history/reopen and isolated Play, plus Studio source import/assignment/preview.
Source-free schema-1 bytes and C/Zig tables remain compatible. Player admits the embedded closure
before gameplay; moved packages run after authoring-source deletion. Native pixels verify persisted
trim/Pivot and negative-scale geometry, and malformed export/conflicting sources preserve rejection.
Reference validation scans the complete Atlas once per document, then reuses the shared per-source
resolver checks; regression coverage combines 4096 sources with 1024 Atlas regions.
See [cloud evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-AuthoredSources-Linux-2026-11-13.md).
Main Editor authoring rendering/configured package Play/Build conversion, source-animation/reload and complete ED-WF-07 remain
open. Workflow **5/9**, graphical Editor **0/8**, 2D **9/11** and physical M6/M7 acceptance are unchanged.

## ✅ Main-scene Sprite source Build support (2026-11-13)

Supporting `nexora-whr.7.7` captures saved source UUID references with owning, deduplicated imported
source/Atlas closure and exact publication baselines. Capability-3 games preserve source-free
capability-2 bytes and keep Runtime independent of optional TwoD payload codecs. The canonical
Player validates typed closure and renders actual remapped World transforms as a 2D overlay.
CPU cases cover stale/malformed/missing closure, owning lifetime and additive ID remapping;
real Build/SDK Zig, source deletion, Unicode relocation and zero-argument Player execution verify
exact Sprite color masks and unchanged underlying native 3D pixels. See [Build evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-Linux-2026-11-13.md).
Configured packaged Play preview, Scene View, source animation/pool and hot reload remain open;
independent module-free Play work is preserved. ED-WF-07 remains open. Workflow **5/9**, graphical
Editor **0/8**, TwoD **9/11** and physical/clean-host gates are unchanged.

Integration with independently delivered module-free Play (PR #778, main `2e900aa2`) is covered by
the [main integration supplement](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-MainIntegration-Linux-2026-11-13.md):
full **521/521**, zero failures/skips, actual Development/Shipping native pixels, Monolithic and
2D-OFF builds. Native test transport repairs retain the same deadlines and all original assertions;
the earlier failed full gate remains separate evidence. Parent acceptance and milestone counts are unchanged.

## ✅ Source animation Clip foundation (2026-11-13)

Supporting `nexora-whr.8.1` adds source-only Clip schema 2 while preserving exact legacy Clip bytes
and C/Zig tables. Typed import/cook/catalog and Editor snapshots validate the complete source/Atlas
closure; explicit Play/Advance, immutable retained Clip ownership, ND2D history and Studio preview
preserve source identity and style. Real SDK/relocated Player Development and Shipping pixels cover
trim/Pivot, flips, negative scale, a second preloaded source/Atlas and stable source pool handles.
Full Linux **523/523**, zero failures/skips, Shipping/native, Monolithic and TwoD-OFF
gates pass. [Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-Linux-2026-11-13.md) retains earlier
failed/interrupted attempts. Source reimport, 32 real Zig reloads/rollback, configured packaged main
Editor Play and full ED-WF-07/08 remain open; the `repacked` native phase names a preloaded animation
frame, not live reimport. Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and physical/clean-host
gates are unchanged.

The [compiler portability supplement](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-Portability-Linux-2026-11-13.md) records the
corrected full **523/523**,zero failures/skips,Development/Shipping native,Monolithic and TwoD-OFF
gates. GNU 15.2 before/after probes reproduce the original benchmark temporary warnings and verify
all 17 affected C++ translation units; explicit bounded test integer types address MSVC warnings.
Warning rules and native oracles remain intact. Initial `1ec968b6` local passes and failed CI remain
historical; complete ED-WF-07/08 and milestone counts are unchanged.

Additional `nexora-whr.8.1` native-fixture portability coverage passes523/523 and all12 local gates;
GCC15.2 compiles all309 actual TwoD consumer command variants, including the inherited CPU/native
PlayContext test. [Final native-context evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-NativeContext-Linux-2026-11-13.md)
preserves both earlier committed receipts and the additional failed hosted head. Production32
source reloads/configured packaged Play and complete ED-WF-07/08 remain open; **5/9**, **0/8**, **9/11**
are unchanged.

## ✅ Isolated source reload generation foundation (2026-11-13)

Supporting `nexora-whr.8.2.1` stages independent TwoD World/metadata, camera/query, animation
clock/pause/style, scene requests/revisions and exact pool handles. Allocation/admission/reentry
failures preserve live values. Actual canonical SDK tests pass32 unique library replacements,
128 candidate rejections, leased old-code quiescence and sourceUUID reimport preserving anchors.
Full525/525, Shipping/native regression, Monolithic and TwoD-OFF gates pass; [execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-GenerationStaging-Linux-2026-11-13.md)
retains initial failures and the interrupted run. This is a reusable isolated TwoD prerequisite:
production Player/Editor services and native reload integration remain open under `nexora-whr.8.2`;
full ED-WF-07/08, **5/9**, **0/8**, **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Fenced Scene images in single-pass UI (2026-11-13)

Supporting `nexora-whr.7.8.1` adds explicit offscreen LDR Scene references sampled inside one UI
submission with pre-upload stale/foreign validation and fenced per-view resources. Actual Linux
Development/Shipping fixtures each pass12 frames,24 Scene draws,48 UI commands,two resizes and
asymmetric pixel/occlusion checks; an inverted-UV negative control fails as expected. Full527/527,
Monolithic and TwoD-OFF gates pass. [Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneUiComposition-Linux-2026-11-13.md)
retains initial failures and separates local Linux from hosted platform checks. Parent `nexora-whr.7.8`
configured packaged Editor source Play remains guarded/open; production reload, full ED-WF-07/08,
Workflow **5/9**, Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Editor Sprite Scene-tag rejection (2026-11-14)

Supporting `nexora-whr.7.8.1` now rejects nonzero Scene references in the existing indexed Sprite
translator before appending ImGui geometry. The same real external fixture fails against the old
library and passes after the production guard; complete/partial tags reject while ordinary
submission remains valid. Fresh full 527/527, Shipping native, Monolithic five-test and TwoD-OFF
gates pass. [Supplementary evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneUiComposition-EditorTag-Linux-2026-11-14.md) preserves
both original native evidence files and the reproduced failure. This does not implement owning
ImGui Scene bindings or guarded packaged source Play; parent `nexora-whr.7.8`, production reload,
full ED-WF-07/08, **5/9**, **0/8**, **9/11** and physical/clean-host acceptance remain open/unchanged.

## ✅ Configured packaged Sprite Play (2026-11-14)

Supporting `nexora-whr.7.8` integrates the delivered Build catalog and fenced Scene-image primitive
in the actual main Editor. All package Atlases are admitted before Play; candidate remapped source
frames and the complete Scene/Sprite/GUI pass precede World publication and initial callbacks.
Read-only native acceptance repeats 32 sessions, verifies full crop/Pivot/mirror masks and unchanged
underlying 3D pixels, then exercises actual SDK Zig Additive/Replace/return, floating-window
occlusion, resize and stale-source refusal before module Start. The source-free direct path and
TwoD-OFF refusal remain. [Contract](../../Apps/Editor/README.md#configured-packaged-sprite-play) and
[execution record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ConfiguredSpritePlay-Linux-2026-11-14.md).
The earlier foundation-only notes describe their delivery boundary; configured Play is now this
separate consumer. Scene View authoring, production source publication/reload and complete
ED-WF-07/08 remain open. Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and physical /
clean-host acceptance are unchanged.

## ✅ Standalone Player strict reload integration (2026-11-14)

Supporting `nexora-whr.8.2.2` adopts isolated TwoD generations in the production Player host,
including stable cached service contexts, read-only state capture and candidate/retired external
service admission. The focused production-host fixture passes32 canonical SDK replacements and
128 rejects; its Linux native companion verifies192 acknowledged source/pool presentations across
replacement, rollback and source reimport/repack. The separate complete native Player sample
regression also passes. [Ownership contract](../../Apps/TwoDPlayer/README.md#strict-generation-ownership)
distinguishes these fixture/loop scopes. Full531/531,14local gates and ten actual GCC15 command variants pass; exact-head hosted
CI was required at that point. Main packaged source-animation/pool gameplay services, project watching and complete ED-WF-07/08
remain open; Workflow **5/9**, Editor **0/8**, TwoD **9/11** are unchanged.

[Full local execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-PlayerGeneration-Linux-2026-11-14.md) retains initial failures and complete scope.

## ✅ Native Scene Sprite source preview (2026-11-14)

Supporting `nexora-whr.7.9` displays owning imported Sprite sources as cutout planes in the actual
native 3D Scene View. Trim/Pivot/PPU, mirrored/full hierarchical matrices, exact source/mesh union
bounds, alpha-aware picks and ordinary transform preview/Undo/Redo share the same source geometry.
One application Scene texture owner retains exact immutable Atlases and retires replaced native
textures between frames. Two fenced sampled LDR views precede the same owning GUI submission;
source-free rendering and guarded configured Play publication remain intact. Scene/Game canvases
still require disjoint rectangles; floating auxiliary-window occlusion follows GUI order.
[Contract](../../Apps/Editor/README.md#native-scene-sprite-sources) and
[execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneSpritePreview-Linux-2026-11-14.md).
This uses existing linear PBR sampling and alpha cutoff0.5. Partial blending, pixel-perfect2D/XY
editing, main packaged source animation/pool/publication/reload and full ED-WF-07/08 remain open. Full Linux 510/510, Shipping, actual TwoD-OFF/noTests and graphical Monolithic gates pass.
Exact-head hosted CI was required at that point; Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and
physical/clean-host acceptance are unchanged.

## ✅ Explicit main-game animation root capture (2026-11-14)

Supporting `nexora-whr.8.3.1` adds explicit immutable Clip roots to Build settings, exact owning
Clip/source/Atlas capture and distinct game-package capability 4. No-root settings and capability-2/3
package writers retain their prior bytes. Typed admission validates legacy regions and complete
source closure; retained Clips own their frame UUIDs after producer/source removal. Full Linux **536/536**, zero failures/skips, **2184.80 s**, 13 local gates,
Development/Shipping native pixels, Monolithic and TwoD-OFF refusal pass.
[Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-GameClipRoots-Linux-2026-11-14.md) records ownership and compatibility.
Fresh exact-head hosted CI was required at that point. Configured Editor source/animation/pool integration, live
publication and complete ED-WF-07/08 remain open. Workflow **5/9**,
Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Graphical animation root selection (2026-11-14)

Supporting `nexora-whr.8.3.2` selects/removes explicit immutable Clip roots through the main Build Settings Animation assets popup. A bounded owning metadata snapshot and separate virtualized lists preserve missing UUIDs, reject stale/foreign/busy/read-only edits and retain existing Build/Run/Stop layout. Actual 1x/2x controls and native X11 Save/Reload/read-only reopen feed both SceneOnly and canonical SDK ScriptProject Build; deleted-source Unicode relocation checks 8192 Sprite pixels, an independent central 80x80 3D region and native drain in each mode. Full Linux **538/538**, zero failures/skips, **2273.16 s**, all **13 local gates**, four actual GCC15 commands, Shipping native, Monolithic five CPU cases and actual TwoD-OFF refusal pass.

[Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-BuildClipPicker-Linux-2026-11-14.md) records original failures and precise scope. Exact-head hosted CI was required at that point. Configured Editor animation/pool integration, publication/reload and complete ED-WF-07/08 remain open; Workflow **5/9**, Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Main native Game Player source services (2026-11-14)

Supporting `nexora-whr.8.3.4` provides main native Player Sprite/collider state and existing optional 2D/source/animation/pool APIs on the same Runtime World. Candidate metadata/native frames prepare before World publication; retained styles, animator clocks and global pool handles survive Replace/Additive/unload. Missing sources, stale mappings, outstanding preparation and foreign-thread calls reject. Source-free/StaticView tables and C/Zig/package/asset formats remain compatible. There is no automatic playback/clock, Tilemap or mutable content registration.

Full Linux **540/540**, zero failures/skips, **2671.41 s**, all **14 local gates** and **13 actual GNU15 compile commands** pass. Development/Shipping canonical SDK main Build, deleted-source Unicode relocation and five native input phases verify **65,536** independent Sprite/pool pixels, stable second captures, exact central 80x80 3D pixels, preserved pool identity and actual SDK shutdown. Monolithic graphical Editor/Player plus seven CPU cases and actual TwoD-OFF refusal pass. [Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-MainGameServices-Linux-2026-11-14.md) preserves scope/history; exact-head hosted CI was required at that point. Configured Editor adoption, source watching/publication, complete strict reload/32 replacements and ED-WF-07/08 remain open. Workflow **5/9**, Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Main Game/reload bridge integration repair (2026-11-14)

Supporting `nexora-whr.8.3.5` restores the merged World-pointer binding, missing bridge state-copy/fork methods, shared private pool-copy consumer, packaged Sprite typed admission, no-module authored preview and Scene/Sprite compositor ownership while retaining the new reload hooks/startup observations. Main Game/session routers safely reject single-scene reload operations without changing live World/source/pool state. Existing bridge/owning-generation and main Editor reload paths remain covered. Private conflict-option observations now exclude hidden sizing frames; the retained native trace establishes the incorrect provisional target, while input bounds and result oracles stay unchanged. Fresh authored bindings validate captured Runtime/source references and seed private Sprite metadata before Create; Source callbacks share the generation gate, and parent negotiation preserves the caller’s supported prefix/tail. Windows Showcase export again consumes the existing owning snapshot wrapper; the actual PowerShell reader/consumer regression preserves fresh input, bounds and exact scene evidence.

Combined full Linux **549/549**, zero failures/skips, **2280.01 s**, all **15 local gates**, **16 actual GNU15 compiler commands** and **10 Monolithic CPU cases** pass. Development/Shipping canonical SDK/deleted-source Unicode relocation verifies **65,536** independent Sprite/pool pixels each, unchanged 3D, stable handles and real shutdown; existing static Shipping animation and actual TwoD-OFF refusal pass. [Execution and integration history](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-MainGameIntegration-Linux-2026-11-14.md) distinguishes original41-check success from the different externally merged failing tree and this combined repair. Exact-head repair CI was required at that point. Full main Game watching/source reload and ED-WF-07/08 remain open; Workflow **5/9**, Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance are unchanged.

## ✅ Configured Editor main Game source services (2026-11-15)

Supporting `nexora-whr.8.3.6` adds a same-World `GameSpriteSession` to configured Editor Play. Gameplay source/animation/pool values now drive the existing Scene/Sprite compositor, and saved SDK ScriptProject/manual library paths receive generation-guarded parent/source tables. Explicit owner fork/rebind participates in packaged World/Runtime scene reload; candidates stay private and retired callbacks keep quarantined World/metadata through teardown. C/Zig layouts, codecs and the module graph stay unchanged.

Focused acceptance passes 32 successful CPU replacements plus 160 injected failures and an actual read-only Editor SDK compile/load with five complete source/pool masks (**5,184 pixels**), stable pool identity, independently unchanged 3D and authoring bytes, and native shutdown. Full Linux **550/550**, zero failures/skips, **2289.26 s**, all **14 local gates**, **20 actual GNU15 commands**, full Shipping and TwoD-OFF pass. Monolithic graphical Editor/Player, **11 CPU cases** and the same actual SDK native Editor proof pass. Metadata/document gates and unchanged own exact-head CI were required at that point; see [the execution record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorGameServices-Linux-2026-11-15.md). This is initial-generation native acceptance, not 32 native Zig replacements or asset watching/reimport/publication. ED-WF-07/08 remain open; Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and physical/clean-host acceptance stay unchanged.

The final premerge review found metadata-only host despawn retaining animation/query state. A red regression reproduced stale overlap/sweep snapshots; bridge cleanup now invalidates them immediately, preserves outputs on Lifecycle and rebuilds to empty hits while retaining pool identity/value and composition. The complete550/14-gate/GNU15 acceptance was repeated after this correction. Original16afa135 passed41 checks but was held in draft; the policy at the time required fresh CI for the corrected commit and verification of the reviewed threads before merge.

## ✅ Configured Editor Sprite/Atlas reimport (2026-11-15)

Supporting `nexora-whr.8.3.7` publishes captured Content source/Atlas changes with matching native
registrations after one complete GUI frame, retaining the same Play World, scene/entity IDs,
animation clocks, styling and pool handles/values. Unchanged Atlas registrations are shared;
stale/missing/corrupt/capacity/native failures retain live owners. That initial delivery fixed Clip bytes and asset identity/type inventory.
Current Clip/dependency hot reimport extends that scope; see the live Clip update entry above. Existing source-free/custom paths
and C/Zig/codecs/module graph stay compatible; C++ consumers rebuild.

Corrected-test full Linux passes **551/551**, zero failures/skips, **2717.30 s**. The unchanged
runtime retains the **14 local gate** baseline at `8448806d`, including full Shipping, TwoD-OFF,
Monolithic graphical Editor/Player and two native Editor cases. **11 rebuilt Monolithic CPU cases**
and **21 GNU 15 variants/19 translation units** pass with the source scopes recorded below. Real Reimport verifies
**32 rounds/ 70 publications**, **31,104** independent source/pool pixels plus five scene/animation
phases (**5,184** pixels), unchanged 3D/authoring, stable handles/half-clock, changed canonical SDK
Build and saved reopen. Development/Shipping SDK Player each checks **65,536** pixels after
deleted-source Unicode relocation. [Execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorSourceReimport-Linux-2026-11-15.md)
retains original fixture failures and the repeated final source gates. Exact-head hosted CI was
required at that point. 32 actual main SDK Zig replacements remain open in 8.3.8; joint ED-WF-07/08,
Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and physical/clean-host gates stay unchanged.

Windows MSVC exposed four implicit numeric conversions in two test files. The first
correction passed full Linux 551 in 2680.03 s before the CLI warning was found. Both
corrected files retain the same oracles; final full 551, actual GNU 15 compilation and
rebuilt Monolithic 11 pass. All runtime/native sources and 15 of 17 implementation/
build/test files remain unchanged from the 14-gate baseline at `8448806d`. The machine
receipt separates these source scopes. At that point, the final commit still needed a fresh CI run.


## ✅ Configured Editor native SDK source reload (2026-11-15)

Supporting `nexora-whr.8.3.8` adds complete candidate binding/frame admission before old code
retires. Hidden pool and entity references must resolve, and source-bearing saved SDK replacements
submit the owning Scene/Sprite/GUI frame before World/module publication. Late scope/artifact
checks, failed native preparation and exceptions retain the old generation. Cold/source-free
admission remains at its ordinary dispatch boundary; queued scene operations and source reimport
retain their existing owners. The same Runtime World, scene/source APIs and codecs are reused.

The new real SDK fixture encodes 80 bytes of explicit scalar state, reacquires transient tables,
checks the first published Update, and drives saved edits through the ordinary watcher/compiler.
It checks independent source/pool and 3D pixels, scene/entity/pool identities, a half-frame animation
clock, compile/prepare/restore/reloaded/binding/Capture rollback, actual retired Linux image
finalizers, obsolete results and Stop cancellation. The CPU regression first reproduced unresolved
entity/hidden-pool admission and old teardown, then checks rejection and native failure conservation.
Combined final-base Linux **554/554**, zero failures/skips, **4678.26 s**, all **14 local gates**,
**21 actual GNU15 variants/19 translation units**, full Shipping SDK Player and actual TwoD-OFF
refusal pass. Monolithic graphical Editor/Player, **11 CPU cases** and all three actual native Editor
cases pass, including **33 real SDK replacements**, seven rejected failures, five scene/animation
phases, real image finalizers, obsolete results and Stop cancellation. Source reimport remains a
separate **32-round/70-publication** proof. The failed Stop-driver ordering and earlier base scopes
are retained separately; the complete gate was repeated after correction and PR794 integration.
See [the execution record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorNativeReload-Linux-2026-11-15.md).
Unchanged own-head hosted CI and source/review guards were required at that point.
Joint ED-WF-07/08, Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11** and physical/clean-host
acceptance stay open/unchanged. The independently owned standalone reload task is unchanged.

## ✅ Main Editor Atlas slicing and Clip editing (2026-11-16)

Main Content now edits Atlas Grid/individual rectangles and Clip frames, duration, events, loop,
source and order through owning drafts, independent draft Undo/Redo and immutable previews.
Identity-preserving typed publication enforces current baselines, Ready dependency closure,
writer/idle/stopped-Play admission and unchanged Scene/Runtime. Actual 1x/2x UI and native
edit/save/read-only reopen/Build/source-deleted relocated Player flows pass.
Modular and Monolithic native acceptance each completes33 canonical SDK replacements,7 rejected
candidates and32 reimport cycles/70 publications. Shipping Full edited-assets/SDK flows and actual
TwoD-OFF Editor/Player refusals pass. The complete Development run and explicit native recoveries
are recorded separately; no single all-green558-case invocation is claimed. CI retains raw native
proofs. At that point, delivery depended on every applicable check for the tested commit.
Workflow **5/9**, graphical Editor **0/8**, TwoD **9/11**, ED-WF-07/08 and physical/clean-host gates
remain unchanged/open; independently owned standalone reload claims are preserved.
See [execution evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Linux-2026-11-16.md)
and the [source/acceptance receipt](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Linux-2026-11-16.json).

Review followup covers maximum Clip closure cost, usable choices despite unrelated broken
sources and slice selection across ID sorting/history; see the [review record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Review-Linux-2026-11-16.md).


## Advanced 2D integration (2026-12-02)

The [six-feature delivery](Advanced_Sprite_Plan.md) supersedes earlier Sprite/mask/animation,
main Tilemap and rigid-body deferrals. Scene persistence, Inspector and C/Zig entity/pool
services are implemented; focused Linux contracts/native software Vulkan pixels and Shipping
build pass. ✅ All six implementations have Linux acceptance, including complete-gate recoveries
and 32 native source replacements. Manual CI for that version was tracked in
[PR #841](https://github.com/jimlee1972/Nexora/pull/841). Existing ED-WF ownership,
TwoD 9/11, Editor 0/8 and physical M6/M7/HD2D acceptance remain unchanged.
