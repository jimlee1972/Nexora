# Editor ED-M0 Dear ImGui Integration Plan

> Version: v1.8 | Status: implementation in progress; target-host evidence pending |
> Updated: 2026-10-22 | Relates to: `Editor_Roadmap.md` (ED-M0),
> `ADR-0001-Editor-UI-Framework.md`, `Window_Presentation_Roadmap.md`

> **Repository audit (2026-10-05):** implementation is **in progress**. The checked foundations
> below are present in source and contract tests, and **✅ WP0 has passed its baseline exit gate; WP1–WP8 remain open**.
> Retained GPU resources, direct rendering to the borrowed presentation target, project-owned
> layout persistence, DPI font-atlas rebuilding, and recovery failure contracts are implemented.
> Automated X11 coverage now includes startup, resize, close, corrupt-layout replacement, legacy-layout
> migration, and crash/relaunch recovery for both recover and destructive-discard choices. Portable
> coverage also exercises stale texture generations, deferred font-atlas retirement, every DPI bucket,
> and a bounded 512-frame docking/layout soak. Physical-display Linux and Windows DPI/IME target-host evidence
> remain open, so these foundations must not be interpreted as ED-M0 acceptance.

✅ Scoped restart/build repair (2026-11-12): portable fresh-context coverage at all four DPI buckets
preserves saved dock selection and exact floating Content/layout bytes; the real X11 process
reopen gate also compares selected dock tabs. Explicit focus remains available. Test-only observer
definitions now compile out consistently, and the desktop matrix rebuilds graphical Editor with
`BUILD_TESTING=OFF`. [Evidence](../../Tools/Build/evidence/EditorLayoutBuild-Linux-2026-11-12.md).
This does not complete WP4's physical docking/input gate or ED-M0 acceptance.

✅ Dependency maintenance (2026-12-02): Dear ImGui `v1.93.1-docking` retains the prebuilt atlas,
bounded DPI rebuilds and engine-owned texture retirement. Focused font, recovery, literal Content,
Apply and native display checks pass. Legacy opaque selected-tab hashes may fall back once after
the upstream hash change; current-version save/reopen remains checked.
[Qualification evidence](../../Tools/Build/evidence/Toolchain-Upgrade-2026-12-02.md) records the full
gate status. Pre-integration Linux qualification passes; newer-main integration remains pending
manually initiated CI. Physical-display and Windows DPI/IME acceptance remain open.

## 1. Goal, acceptance boundary, and current truth

ADR-0001 selected Dear ImGui with docking. This plan is the execution specification an AI agent
must follow to finish ED-M0 without creating a second window, presentation, or editor-data model.
ED-M0 is accepted only when the Editor opens through the public `RenderSurface`, renders a usable
GPU-backed docked shell, consumes real input, handles DPI and Windows IME, exposes recovery before
normal editing, and has reproducible automated and target-host evidence.

The repository contains a feature-gated `NexoraEditorImGui`, a pinned Dear ImGui docking dependency,
context ownership, input translation, stable-ID docking, a live Hierarchy, recovery modal,
DPI/theme policy, generation-checked textures, completion-tracked resource rings, and native
Vulkan/DX12/Metal draw recording through a backend-neutral presentation contract. These remain
foundations rather than final renderer acceptance because real-display Linux evidence and Windows
DPI/IME evidence are still absent. Therefore ED-M0 remains open.

### Verified implementation checklist

- ✅ Horizontal wheel input converts Window's right-positive axis to ImGui's left-positive
  convention; a scrollable-child regression and physical Windows 10 Home Inspector round trips
  cover both axes. Starter scene storage is prepared on demand, allowing first Save All and
  Save and Exit without relaxing batch safety. Other DPI/monitor, redocking and held-input gates
  remain open ([evidence](../../Tools/Build/evidence/EditorEDM0-WindowsWheelSaveAll-2026-10-23.md)).
- ✅ Win32 system keys retain default handling after input forwarding: Alt+F4 reaches the
  application-vetoable close path. Visible-window regression and physical Windows 10 Home
  observations cover the close prompt, cancellation, and clean exit. Additional 100% IME
  caret-follow evidence is recorded; other target-host gates remain open
  ([evidence](../../Tools/Build/evidence/EditorEDM0-WindowsAltF4-2026-10-23.md)).
- ✅ Dear ImGui and direct consumers share 32-bit Unicode text storage. Real Rename input retains
  supplementary scalar values through UTF-8 metadata replay and persistence; default font coverage
  and target-host DPI/IME acceptance remain open.
- ✅ The graphical shell is optional and isolated in `NexoraEditorImGui`; Editor Core has no
  Dear ImGui dependency.
- ✅ Dear ImGui is pinned to `v1.93.1-docking`, docking is enabled, and unmanaged `imgui.ini`
  persistence is disabled.
- ✅ `NexoraEditor --graphical` creates one public `RenderSurface` and consumes its `WindowEvent`
  stream and live `FrameInfo` extent/DPI state.
- ✅ The host owns one `ImGuiContext`, presents stable-ID Hierarchy/Console panels, builds the
  initial dock layout, and round-trips Hierarchy selection through `SceneDocument`.
- ✅ The portable RHI draw-contract overload uploads vertices/indices, applies scaled scissors,
  preserves index/vertex offsets, and is exercised on the validation device.
- ✅ Key/modifier, pointer, wheel, focus, Unicode text, DPI, and IME candidate callbacks have
  implementation foundations.
- ✅ Recovery UI calls only `ProjectWorkspace` recover/discard operations, preserves failures,
  and exposes exactly-once result consumption.
- ✅ The production surface overload emits backend-neutral textured/indexed `UiDrawData`; Vulkan,
  DX12, and Metal implementations record native GPU draws without `CompositeRgba8`.
- ✅ Pipeline, sampler, generation-checked textures, bounded upload rings, and
  completion-protected retirement are implemented for the production surface and validation paths.
- ✅ Project-owned layout persistence, DPI font-atlas rebuilding, and recovery
  failure/exactly-once contract coverage exist.
- [ ] Physical-display Linux graphical validation and Windows DPI/IME target-host acceptance
  evidence are complete. Automated X11 rendering and kill/relaunch recovery are
  available in the feature-on Linux gate. **Status note (2026-10-01):** running that gate for the
  first time on a virtual display (Xvfb with Mesa lavapipe) exposed three real defects, now fixed: the
  Editor treated an empty first ImGui frame as fatal, the X11 window ignored `DestroyNotify` and
  destroyed an already-destroyed window (`BadWindow`), and the Editor exited non-zero on a recoverable
  surface loss. The acceptance script also had a `kill()` on an already-finished process. It now
  passes 5/5 locally. This is virtual-display evidence only: the dedicated CI job
  `editor-linux-display` (Xvfb, Mesa software Vulkan, `xdotool`, `NexoraEditorImGui` on) now builds and
  runs it and fails if the test is not registered, so its latest result is the source of truth. A separate
  Windows/DX12 developer-host smoke opens the real Editor window for 240 frames and reports
  acquired=240, presented=240, ui_draws=717, ui_uploads=1, ui_rejected=0, recovery=none;
  the same configuration passes 59/59 CTest. These bounded developer-host checks do not cover
  physical-display Linux or Windows per-monitor DPI/IME acceptance. The box stays unchecked.

**Recovery evidence update (2026-10-02):** the Xvfb acceptance now explicitly fsyncs a seeded
workspace journal and its directory, launches the real graphical Editor, and sends SIGKILL before
a recovery choice. It requires the journal and committed workspace to remain unchanged, then
relaunches as a writer and checks keyboard-only Recover and Discard separately. A nonzero recovery
process exit fails acceptance even if graphical diagnostics were emitted. This proves recovery from
abrupt process termination with an existing journal; it does not inject a crash into the workspace
write transaction or establish physical-display/Windows acceptance. ED-M0 remains open.

**Persistence failure update (2026-10-07):** workspace-owned files now reuse the scene/asset atomic
replacement helper. Existing sibling stages, including symlinks, are preserved; failed replacement
never deletes the destination to retry. Portable tests preserve committed workspace/model state
and retain the new recovery journal, then explicitly recover after the staging collision is resolved.
This strengthens failure behavior without claiming crash-during-write or target-host acceptance.

**Recovery input limits update (2026-10-07):** ✅ Workspace and recovery reads now share a bounded
record parser with matching save limits: 4096 documents and 1024 UTF-8 bytes per path. Portable
tests reject oversized/corrupt/aliased metadata while preserving committed files, journals and
authoring state; maximum-size CRLF and no-final-LF records remain compatible. This does not close
physical-display or Windows recovery acceptance.

### Definition of "done"

All of the following must be true at the same commit:

1. `NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=OFF` preserves the headless Editor and does not fetch or
   link Dear ImGui.
2. With the feature ON, `NexoraEditor --graphical --project=<path>` uses exactly one
   `RenderSurface`; no native graphics API or OS window handle escapes into Editor Core.
3. The native path submits vertex/index data, projection constants, scissor rectangles, font and
   user textures, alpha blending, and resource transitions to the acquired backbuffer. The CPU
   compositor is removed from production use (it may remain only as an explicitly named test
   oracle if justified).
4. Resize, minimize, out-of-date/suboptimal surface status, DPI change, focus loss, and shutdown
   follow the `RenderSurface` recovery state machine without leaking or using in-flight resources.
5. Hierarchy selection round-trips through `SceneDocument`; recovery failures remain actionable;
   stable panel IDs, rather than visible labels or ImGui IDs, are persisted.
6. Linux automated gates pass, Linux/X11 real-display evidence covers render/input/resize/recovery,
   and Windows target-host evidence covers per-monitor DPI and IME composition/candidate position.
   Unsupported platforms are recorded as unverified, never inferred from compilation.

## 2. Fixed architecture decisions

These decisions are closed for ED-M0. An implementation may change one only by updating
ADR-0001 (or adding a superseding ADR), this document in both languages, and the affected contract
README before delivering the code.

| Topic | Decision | Reason / consequence |
| --- | --- | --- |
| UI framework | Dear ImGui docking, pinned to `v1.93.1-docking`. | Immediate-mode UI fits a custom RHI; do not track a moving branch. Record the exact tag and MIT license. |
| Acquisition | CMake `FetchContent`, reachable only when `NEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=ON`. | Keeps the dependency optional. Configure-off must work without network/cache. Do not add a submodule or system-package requirement in this milestone. |
| Module boundary | `NexoraEditorImGui` depends on public `Editor`, `Presentation`, `Window`, and `RHI`; Editor Core never depends on ImGui. | UI ownership stays outside the portable document/transaction model. Keep `Config/Modules/modules.json` authoritative. |
| Window/presentation | The application owns one `RenderSurface`; the UI host borrows it during a frame. | No GLFW/SDL, second swapchain, private native handles, or backend-specific window creation. |
| Renderer | One backend expressed against public RHI, not separate ImGui Vulkan/DX12/Metal copies. Platform-specific code belongs below RHI/Presentation. | Avoids three drifting renderers and makes validation-device tests possible. If public RHI cannot express a need, extend RHI generically and document its contract rather than downcasting. |
| Multi-viewport | Docking is enabled; OS-level ImGui multi-viewport is deferred. | Extra platform windows require a multi-surface ownership design. ED-M0 needs a docked main window, not detached native windows. Keep `ViewportsEnable` off. |
| Context | One `EditorImGuiHost` owns exactly one `ImGuiContext`; all calls occur serially on the window-owner thread. | Draw data is borrowed only until the next `BeginFrame` or context destruction. No background thread may call ImGui. |
| IDs/persistence | `ProductShell` panel/command IDs are semantic identity; `###stable.id` separates visible labels. | Renaming/localizing labels must not break layout or future accessibility semantics. Persist a versioned workspace layout through Editor Core, not an unmanaged global `imgui.ini`. |
| Input | `WindowEvent` is the only input source. Key events carry a full modifier snapshot; text events carry Unicode scalar values. | Do not poll Win32/X11/Cocoa directly. Text input is distinct from key shortcuts. |
| DPI/fonts | Coordinates are logical UI units; framebuffer scale and surface extent determine pixels. Rebuild font resources when the chosen DPI bucket changes. | `FontGlobalScale` alone is a temporary scaffold and is not sufficient for crisp final output. Style sizes must be derived from an immutable base to prevent cumulative scaling. |
| IME | Text arrives through `WindowEventType::Text`; candidate placement goes through `RenderSurface::SetImeCandidatePosition`. | No native window handle is exposed to ImGui. Windows target-host proof is mandatory. |
| Textures | `ImTextureID` maps to a generation-checked Editor UI texture registry; the font atlas occupies a reserved entry. Unknown/stale IDs use a diagnostic fallback and report an error. | Never reinterpret arbitrary pointers or raw RHI handles. This is required before ED-M1 thumbnails can reuse the backend. |
| Recovery | The data layer owns journal operations; the UI presents recover/discard before normal editing and keeps the modal open on failure. | UI code must not delete or rewrite journals itself. A choice is consumed once. |
| Accessibility | Stable panel/command IDs are the semantic seed; native accessibility remains ED-M7. | Dear ImGui has no accessibility tree. ED-M0 records the handoff and supplies keyboard-operable recovery/basic shell; it must not claim screen-reader completion. |
| Failure policy | Expected surface states skip/recreate a frame; invalid contracts return a typed status/error; programmer invariants assert in development. | No silent fallback to a private renderer, no exception across module boundaries, and no busy loop while minimized. |

## 3. Ownership, lifetime, and frame contract

The required ownership graph is:

```text
NexoraEditor process
  ProjectWorkspace / World / SceneDocument / ProductShell (owned by application)
  RenderSurface (owned and drained by application)
  EditorImGuiHost (owns ImGuiContext and renderer cache)
    font atlas + UI texture registry + per-frame upload allocations
    borrowed WindowEvent span, models, and acquired frame target
```

The frame order is normative:

1. `RenderSurface::BeginFrame()` pumps events and acquires or describes the next target.
2. Interpret `SurfaceStatus` with `RecoveryAction`. Abort exits; skip does not begin ImGui render
   submission; recreate/resize is completed before resources for the new frame are recorded.
3. Feed the borrowed event span exactly once. Apply focus, pointer, button, wheel, key/modifier,
   text, close, resize, and DPI events in queue order.
4. Read `FrameInfo()` after `BeginFrame`; call `SetDisplay` with current logical extent, DPI, and
   framebuffer scale. A zero extent means suspended/minimized: wait for events and do not allocate.
5. Call `BeginFrame(delta)`, build dockspace/panels/modals, then `EndFrame()` exactly once.
6. Convert `ImDrawData` to RHI commands: upload buffers, bind projection/pipeline/texture, clamp
   scissors after applying `DisplayPos` and `FramebufferScale`, execute callbacks according to the
   callback policy, and draw with `IdxOffset` plus `VtxOffset`.
7. Transition to presentation state, submit, then call `RenderSurface::EndFrame()` once.
8. Retire upload/font/descriptor resources only after the completion value that protects their
   last use. On exit, wait/drain, destroy the host, then destroy the surface.

Borrowed spans, `ImDrawData`, and acquired image handles must never be cached across frames.
`ProjectWorkspace`, `SceneDocument`, and `ProductShell` must outlive the `DrawProductShell` call.
Any change to these rules requires synchronized updates to `Engine/EditorImGui/README.md` and the
owning RHI/Presentation README.

## 4. Ordered construction plan

An AI agent must execute the work packages in order. Each package ends with its own focused test
and a review of `git diff`; do not batch all packages into one unreviewable change. Check boxes
report repository truth, not intent.

### WP0 — Baseline and reproducibility audit

**Status: ✅ baseline exit gate passed (2026-10-05).**

[Validation record](../../Tools/Build/evidence/EditorEDM0-Linux-2026-10-05.md): feature OFF
71/71 and feature ON with Slang 115/115, no skips; Shipping engine build passed. The acceptance
map in §6 records the remaining target-host gaps. This closes WP0 only, not ED-M0.

1. Read `CLAUDE.md`, the Editor, EditorImGui, RHI, Window, and Presentation READMEs, ADR-0001, and
   the two related roadmaps. Record any contract conflict before editing code.
2. Configure/build/test `linux-development`; also run `linux-shipping` for any RHI ABI, module
   dependency, exported header, or link-boundary change.
3. Configure once with the graphical feature OFF and once ON. Verify OFF does not populate
   `nexora_imgui`; verify ON resolves the pinned tag. Capture the resolved revision in validation
   notes. Do not commit `_deps`, build trees, or `CMakeUserPresets.json`.
4. Inventory current tests (`editor.imgui_contract`, presentation contracts, module graph) and map
   every later acceptance criterion to a test or target-host checklist entry.

**Exit gate:** clean baseline results and an explicit gap list. If configure needs network and no
cache is available, report an environment limitation; never silently disable the feature.

✅ Context move lifetime hardening: `editor.imgui_context_lifetime` verifies destination context
release, source context transfer, self-move, preservation of another current context, and allocator
balance. This closes an ownership defect without changing target-host visual acceptance.

### WP1 — Make the public RHI sufficient for ImGui

**Status: implemented in source and validation contracts; native target-host validation remains.**

✅ Linux automated Vulkan validation slice passed: attachment load/blend synchronization and
SPIR-V feature negotiation corrected; exit-zero diagnostics now fail the display/native gate.
See the [validation record](../../Tools/Build/evidence/EditorEDM0-VulkanValidation-2026-10-06.md).
Physical-display and other target-host evidence remain open; WP1 is not yet accepted.

1. Compare `ImDrawVert`/`ImDrawIdx` and every `ImDrawCmd` field with public RHI capabilities.
   Required semantics are dynamic vertex/index upload, orthographic constants, alpha blending,
   no depth test/write, cull-none, scissor, sampled RGBA texture, and indexed base-vertex drawing.
2. Add only missing generic primitives to RHI. Do not add types named after ImGui. Define texture
   upload row pitch, sampler/filter/address mode, descriptor lifetime, shader visibility, and
   completion/fence ownership. Update `Engine/RHI/README.md` when these contracts change.
3. Implement and contract-test the generic primitive in the validation device first, then Vulkan.
   DX12/Metal implementations must compile on their target hosts before the shared API is treated
   as portable; leave their acceptance unchecked until actually run.
4. Add deterministic shader sources/reflection through the existing shader pipeline. Do not embed
   backend-only ad-hoc bytecode in `EditorImGui.cpp`.

**Exit gate:** validation-device test proves state transitions, bindings, scissor, indexed offsets,
and resource retirement; Vulkan validation reports no errors for an offscreen frame.

### WP2 — Implement the retained GPU renderer resources

**Status: implemented in source and validation contracts; native target-host validation remains.**

✅ Native surface replacement now invalidates the atlas upload acknowledgement using a
process-local resource-domain token; resize/move preserves it and teardown invalidates it.
The native lifetime gate covers DPI round trips and stable allocations ([record](../../Tools/Build/evidence/EditorEDM0-SurfaceLifetime-2026-10-06.md)).
Physical visual/lifetime and unavailable target-host rows remain open.

✅ Public-RHI user texture IDs now retain monotonic generations across renderer release and device
replacement. Regression coverage requires stale IDs to remain invalid and use the diagnostic
fallback after repeated cache resets; generation exhaustion cannot wrap to a previous ID.

✅ Native user images now have an owned RGBA8 registration entry point (64 live slots, 16 MiB,
1024x1024 per image). Generation checks reject stale/foreign IDs before backend binding; domain
replacement resends live images. Native tests cover copied pixels, fallback, limits and more than
4096 uploads. DX12 descriptor recycling waits for GPU completion; Vulkan resize retains textures.
✅ [Final-head hosted evidence](../../Tools/Build/evidence/EditorEDM0-NativeImages-2026-10-06.md):
Linux/Vulkan 140/140, Windows/DX12 123/123 and macOS/Metal 122/122; each native backend completed
4290 uploads. All 18 selected CI jobs passed, including sanitizers and Shipping packages.
Physical-display, installed-IME and visual-legibility/glyph coverage remain open.

✅ Renderer draw-command contracts now advertise base-vertex support for draw lists larger than
65,535 vertices. Reset-state callbacks restore public-RHI bindings; native packets own their state.
Unsupported application callbacks reject the complete packet before submission rather than being
silently dropped. Portable regressions exercise real split draw lists and callback rejection;
physical-display/backend visual acceptance remains open.
[Linux validation record](../../Tools/Build/evidence/EditorEDM0-DrawContracts-Linux-2026-10-22.md)
records the complete suite failure and unchanged-source rerun separately.

1. Introduce a renderer-owned state object beneath `EditorImGuiHost`: pipeline, sampler, font
   texture/view, descriptor bindings, and a bounded ring of per-frame vertex/index upload buffers.
   Create stable resources lazily after device/format is known; do not create/destroy pipeline and
   font texture for each frame.
2. Upload the real RGBA32 font atlas, assign its registry ID to `io.Fonts->TexID`, and rebuild it on
   context/font/DPI generation changes. Retire the old generation only after GPU completion.
3. Flatten or stream all draw lists without losing per-list base offsets. Compute the projection
   from `DisplayPos` and `DisplaySize`; support 16- and 32-bit `ImDrawIdx`.
4. For every command: honor reset-render-state callbacks, define a policy for application
   callbacks, transform/clamp the clip rectangle, skip empty/out-of-bounds clips, bind the
   generation-checked texture, and issue `DrawIndexed(ElemCount, ..., IdxOffset, VtxOffset)`.
5. Set premultiplied/non-premultiplied blending consistently with shader output and surface format;
   explicitly handle sRGB versus UNORM. Add pixel-readback golden cases for color, alpha, font UV,
   overlapping clips, non-zero display origin, and non-zero vertex offset.
6. Keep allocations bounded. Grow upload capacity geometrically when necessary, reuse it after a
   completion value, and expose metrics for vertices, indices, draw calls, reallocations, and
   rejected textures.

**Exit gate:** repeated offscreen frames produce stable pixels and allocation counts; resize and
font rebuild do not leak; sanitizer/validation runs find no stale-handle or out-of-bounds access.

### WP3 — Connect the renderer to the acquired presentation image

**Status: implemented in source for Vulkan, DX12, and Metal; target-host validation remains.**

1. Add the smallest public `RenderSurface` frame-target access needed by a renderer, preferably a
   callback/encoder or borrowed RHI target descriptor valid only between `BeginFrame` and
   `EndFrame`. Do not expose `VkImage`, `ID3D12Resource`, `MTLTexture`, or a permanent image handle.
2. Specify initial/final state, format, extent, generation, and invalidation on resize/recreate.
   Presentation remains the owner of acquisition, synchronization, and present.
3. Replace the production `Render(RenderSurface&)` CPU loop with shared WP2 command recording into
   that borrowed target. Keep at most one implementation of draw-list traversal.
4. Handle `OutOfDate`, `Suboptimal`, `Occluded`, `Suspended`, device loss, and close according to
   `RecoveryAction`. Do not spin while minimized and do not call `EndFrame` for a frame that was
   never acquired.
5. Update `Engine/Presentation/README.md`, `Engine/EditorImGui/README.md`, module dependencies, and
   exported API tests in the same change.

**Exit gate:** the graphical executable presents GPU-rendered ImGui through the public surface;
no per-frame full-screen CPU RGBA buffer or readback/upload round trip remains.

### WP4 — Input, docking, persistence, and command routing hardening

**Status: portable core and versioned project-owned layout round-trip are present; target-host proof
remains.**

1. Retain the full key mapping (navigation/editing, punctuation, keypad, F1-F12, alphanumeric, and
   left/right modifiers). Add table-driven tests for press/release and modifier snapshots.
2. Test pointer leave/focus loss so stuck buttons/keys cannot survive deactivation. Wheel values
   remain horizontal=`value0`, vertical=`value1`, normalized once and only once.
3. Keep the initial dock layout deterministic: Hierarchy left, Inspector right, Console bottom, center reserved.
   Build it only for a new workspace/layout schema; after that restore a versioned Editor-owned
   layout. Unknown/missing panel IDs are ignored with diagnostics, not crashes.
4. Route shortcuts through `ProductShell` command IDs before panel-specific behavior. Respect
   ImGui capture flags when deciding whether gameplay/scene tools receive pointer or keyboard
   input; do not use visible labels as command identity.
5. Keep `ViewportsEnable` disabled and add an assertion/test so an ImGui upgrade cannot silently
   create native platform windows.

**Exit gate:** automated synthetic-event tests pass, layout round-trips, and a real X11 session
proves typing, shortcuts, drag docking, wheel axes, focus loss, and close behavior.

The independent X11 held-key repair now requests detectable repeat per client, normalizes only
strict genuine adjacent release/press pairs already queued in Xlib for legacy clients, and clears
held-key state on focus loss/destruction. Split arrivals are forwarded without waiting; equal
server timestamps are a legacy heuristic, not a universal hardware classifier. A same-probe/shim
old-backend negative control and repaired-backend positive control preserve all 25 repeated text
commits while reducing physical transitions from 25 press/release pairs to one. A separate
focus-clear mutant fails the M-key oracle; restored source passes. The refined matcher/native
pair passes 2/2 in 1.92 s; Shipping compiles the changed X11 object and the fresh GUI-off server
build passes. The old X11-only 368-test attempt was intentionally interrupted after 282 passed
(SIGINT during test 283), with all 5,535 frozen hashes unchanged; it is not a complete pass.
Historical bc4 source result (before the detectable-repeat boundary correction):
<!-- combined-font-input-plan:start -->
✅ Independent X11 held-key repair and combined font/input validation pass **368/368, zero failures/skips, 1639.24 s**;
source hashes remain unchanged. Historical 366 and interrupted old 368 records stay separate;
manual CI for the tested commit is separate from target-host runtime/physical acceptance, which stays open (Editor milestone 0/8).
<!-- combined-font-input-plan:end -->

<!-- detectable-input-plan:start -->
✅ Detectable-repeat boundary repair and corrected-source integrated Linux gate pass **368/368, zero failures/skips, 1646.65 s**;
all 5,535 frozen hashes remain unchanged. Same-new-probe controls distinguish old-library 1/1
from repaired 20/20 physical tap pairs while retaining all 20 text commits and previous legacy/focus/lifecycle oracles.
Historical bc4 results stay separate; exact-head CI and target-host/physical acceptance remain
separate gates. Editor milestone remains 0/8.
<!-- detectable-input-plan:end -->
This is independent work,
not review/completion of the unavailable historical 05a5 candidate or attribution of all earlier
native stalls. [Scoped X11 evidence](../../Tools/Build/evidence/EditorEDM0-X11HeldKey-Linux-2026-10-22.md)
records the injected legacy capability limitation. Physical target-host, Windows/installed-IME
and broader WP4 acceptance remain open; the overall Editor milestone remains 0/8.

### WP5 — DPI, fonts, and theme

**Status: live extent/DPI forwarding, bucketed font rebuild, and production GPU atlas upload exist;
Windows proof remains.**

✅ Nonfinite display dimensions and frame deltas now use the existing safe lower bounds.
Multi-frame portable regressions reject NaN/infinity state poisoning while preserving finite inputs.

✅ Bounded host-font loading and atlas coverage are implemented and pass the full Linux gate.
Physical-host acceptance remains separate. The host now owns a
bounded scalable-font plan with a 7182-scalar fixed profile: 5401 Traditional common scalars,
pinned SimplifiedCommon, Bopomofo/punctuation and U+1F600/U+1F642, under a hard 8192 limit. Sources
use native Unicode reads, bounded Linux/macOS defaults, TC family/outline selection and explicit
missing/fallback diagnostics. Windows optionally probes `seguiemj.ttf` before Symbol through the
same outline policy; no Windows runtime or color-font acceptance is inferred. A 10-face TTC is
separate from the 4-admitted-face cap. Per-file 32 MiB/source 64 MiB and 4096²/RGBA 64 MiB atlas
limits are independent, not a total peak-memory guarantee. Trusted-source preflight is not a
general hostile-font sanitizer, and bitmap-only emoji data do not establish scalable coverage.

The implemented portable `editor.font_glyphs` passed in 0.21 s. A real Linux default-source
measurement selected Noto Sans CJK TC face 3 plus DejaVu Sans, with 54 of 7182 profile members
missing; A, 中 and U+1F600 had ink, while U+1F642 did not. This is an observed limitation, not full
profile/readability acceptance. An initial explicitly configured official monochrome Noto Emoji
run supplied U+1F642 ink with 53 raw misses remaining. Baseline-adjusted source repeats confirmed the same sample/missing results;
the complete Linux suite passes 366/366 with zero skips in 1570.09 s, and native preview
passes within its unchanged 45 s deadline. Windows CP950 parity and Windows/macOS runtime remain unverified.
[Glyph evidence](../../Tools/Build/evidence/EditorEDM0-GlyphCoverage-Linux-2026-10-22.md) retains
complete and focused results separately from open target-host checks. Shipping excludes Editor;
the additional Monolithic Development font build/test also passes, covering static ownership
without changing Shipping policy or CI. Physical Linux, Windows DPI/installed-IME and ED-M0 acceptance remain open;
the overall Editor milestone remains 0/8.

1. Define a small DPI bucket policy (for example, nearest supported scale with hysteresis) and an
   immutable base style. Recompute style from base whenever the bucket changes; never repeatedly
   scale the already-scaled style.
2. Rebuild the atlas at bucket pixel density while keeping logical widget sizes stable. Atomically
   switch font texture generation at a frame boundary and defer old GPU resource destruction.
3. Use `FrameInfo` after acquisition as the source of truth. Test same-frame resize+DPI events,
   monitor moves, minimize/restore, fractional scale, and rapid changes.
4. Ship one first-class high-contrast-enough dark theme. Per-user theme editing is not ED-M0 scope.

**Exit gate:** screenshot/checklist evidence at 100%, 125%, 150%, and 200% on Windows shows crisp
text, correct hit targets, no cumulative scaling, and no one-frame stale extent.

The historical PR699 366/366 Linux evidence remains distinct from the pending combined run.
Old revision `7c294` failed MSVC C4459 shadowing and C4996 CRT-environment compilation; the
applied repair renames the parameter and owns/frees secure CRT environment copies. Windows
compilation CI and target-host runtime/IME proof remain independent requirements.

### WP6 — IME and Unicode

**Status: event forwarding and candidate callback exist; target-host proof remains.**

Unicode scalar retention, actual atlas glyph coverage and installed-IME behavior are separate
oracles. The passing cloud glyph pipeline test does not observe native composition or candidate
windows; those target-host rows remain required independently of source/atlas validation.

1. Validate Unicode scalar handling, including supplementary-plane characters; reject invalid
   scalar values before `AddInputCharacter`. Key events must never duplicate text events.
2. Refresh the borrowed surface used by `Platform_SetImeDataFn` each active frame and clear it when
   the frame/surface ends so callbacks cannot dereference a destroyed surface.
3. Convert ImGui logical cursor coordinates through viewport origin and DPI to the client-pixel
   coordinate contract expected by `SetImeCandidatePosition`.
4. On Windows, test Microsoft Pinyin or another installed IME: start/update/commit composition,
   cancel composition, move the input cursor, switch DPI/monitor, and verify candidate placement.
   Unsupported X11 behavior must be reported honestly, not treated as Windows evidence.

**Exit gate:** Windows recording/screenshots plus a checklist demonstrate committed text exactly
once and correctly positioned candidates at more than one DPI.

### WP7 — Recovery UX and basic keyboard accessibility

**Status: modal/data-layer calls and automated X11 kill/relaunch coverage for both recover and
destructive discard exist; physical-display evidence remains.**

✅ Recovery UI now owns a copied project UUID/root scope. Replacement or detach cancels old
popup activation, errors and pending results; held or queued activation must drain through a neutral
frame before a new prompt accepts an action. Journal disappearance closes stale prompts while
preserving successful same-scope results exactly once. Portable actual pointer/keyboard tests cover
1x/2x, root/UUID replacement, detach, deferred input, failures and fresh actions. Physical-host
keyboard/recovery acceptance remains open.
[Linux validation](../../Tools/Build/evidence/EditorEDM0-RecoveryScope-Linux-2026-10-22.md)
records the new contracts and the separate native-fixture failure/rerun.

1. Detect a journal before normal editing becomes interactive. Recovery modal takes focus, traps
   keyboard navigation, and offers explicit Recover and Discard actions. Discard requires clear
   destructive wording; neither action runs merely because a default button receives focus.
2. Call only `ProjectWorkspace::RecoverWorkspace`/`DiscardRecovery`. While an operation runs,
   prevent duplicate submission. On failure retain the journal and modal, show the actionable
   error, and allow retry or safe exit.
3. Add data-driven tests for no journal, successful recover, successful discard, recover failure,
   discard failure, and exactly-once `TakeRecoveryChoice` semantics. Add a process-level test that
   kills after a journal is durable, relaunches, and verifies the choice.
4. Verify keyboard traversal and visible focus for the shell and modal. Record the exact semantic
   data still missing for ED-M7's secondary accessibility tree; do not inspect the ImGui widget
   tree from plugins.

**Exit gate:** automated failure paths pass and a real-display kill/relaunch session proves both
recover and discard without data loss outside the selected policy.

### WP8 — Target-host matrix, evidence, cleanup, and milestone update

**Status: automated Linux X11 smoke/recovery implemented; physical-display Linux and Windows
evidence remain.**

✅ Desktop CI now configures the graphical feature on Linux, Windows/DX12, and macOS/Metal,
requires the ImGui contract and Windows DPI/IME test to register, and retains verbose full-suite
logs. The Windows native candidate contract now repeats 100/125/150/200% scale round trips
and checks that hidden candidates and ended frames cannot update placement. Target-host run
results and physical-display/installed-IME evidence remain required.

✅ Synthetic input fixtures explicitly choose portable Ctrl semantics; undo/redo additionally runs
with native macOS Cmd/Super behavior enabled. Production keeps the platform's ImGui input policy.
Fixture cleanup runs after workspace/file owners are destroyed, canonical scene fixtures use
binary writes, and the Linux shortcut gate explicitly focuses the Scene canvas.
Shipping package verification mirrors failed native subprocess diagnostics to CI stderr, bounded
to 8192 characters per stream, and retains complete logs/artifacts and unchanged acceptance checks.
The supporting Showcase Lab gate waits for its queued export result instead of assuming completion
within 150 ms; input is sent once and all data/pixel assertions remain required.
The close gate also waits for changed, stable resized native pixels instead of a fixed 200 ms delay;
resize generation and final lifecycle counters remain mandatory.
Editor display shortcuts use 100 ms native key transitions, matching selector input, so ImGui
trickling and GPU frames can observe the original press/release sequence.

✅ The native prefab workflow now observes actual GUI focus/key/pointer phases and copied history
control positions/admission, checks both committed edits before full-property revert, and verifies
that one Undo/Redo gesture invokes history exactly once. Failed projects, baseline/Undo assets,
both process streams and timestamped input records are retained. This closes diagnostic and input
synchronization gaps; the earlier aggregate Undo failure lacked its original assets and its exact
root cause remains unproven. Existing data assertions and the 180-second whole-case deadline stay
required. See [prefab investigation evidence](../../Tools/Build/evidence/EditorEDM0-PrefabInput-Linux-2026-10-22.md).

✅ The Game View option observer also excludes ImGui's hidden popup sizing frame: temporary item
rectangles are not input readiness. A portable regression fails against the old library and passes
with the visible/enabled-only observer, using the same opening and selection gestures. Native
32-cycle and full-gate results are tracked in the investigation evidence above; unresolved Scene
Meshes shortcut failures remain in the shared native X11 investigation.


✅ Scene comparison/publication and center/mesh native fixtures also copy actual GUI shortcut
phases/admission and real scene Undo counts. A shared driver acknowledges each physical phase
and preserves the original result/whole-case deadlines, exact serialized data, archive and
pixel checks. Early-read results remain visible by capturing the output offset before the
gesture. Failed projects and both output streams are retained; historical request/Undo causes
remain unproven without their processed input records. Integration evidence is tracked above.

✅ The signed-package fixture also observes the actual source marker before its original pixel
check and single selection, retaining signature/lifecycle/read-only/source-integrity assertions.
It no longer assumes that the marker occupies a fixed startup pixel rectangle.

✅ The scene-file fixture also observes visible Content controls and committed rename text,
requires the intended dirty node edit before relocation, and retains separate filesystem
facts on failure. Native preview coverage observes the actual scale-axis hit and drag-preview
phases before applying the original exact transform, Undo and pixel assertions.

✅ The Game fixture separately observes reserved F5/F6/F10 phases and actual UI request counts,
keeping movement keys on their runtime path. Every reopen shares one binary reader and retains
failed project/input/output; Start and Game viewport checks share the original twelve-second
deadline. Runtime execution and existing pixel/source assertions remain separate requirements.

✅ The 32-cycle Play soak also establishes one exact stable Scene readback before Start,
within its existing startup bound, and retains reference/actual samples and difference
geometry on failure. Original pixel equality, lifecycle/input/RSS and output budgets remain.

✅ Additional native workflow observations cover one Ctrl+O request and the actual modal Path
focus/text, real Game canvas acquisition and the exact Build argv before a single Run. Soak
acquisition/seed/motion share the original three-second result deadline. Source inspection uses
the actual Scene marker/control and requires exactly one scoped report; pointer-button release
checks actual consumer neutral state and admitted draw poses before its original exact pixel
comparison. Queue admission does not prove physical scanout. Existing deadlines, source/history/
read-only and RSS/lifecycle assertions remain required, and failed inputs/streams/RGB are retained.
Marker observations exclude hidden/sizing frames, and named positions are rechecked after pointer
processing before one click. Rebase preserves original consent, Escape and Ctrl+Y/history paths.
The integrated complete Linux gate passes 365/365 with zero skips; exact results and retained
failed attempts are recorded in the evidence above. Manual validation and delivery of the exact commit are tracked separately.

✅ Target-host evidence tooling now provides a complete Linux/Windows operator checklist through
`Tools/Editor/EditorTargetEvidence.py` ([usage](../../Tools/Editor/README.md)). It retains exact
argv, binary hash, source/configuration/host/backend metadata and hashed artifact copies; validation
rechecks every required row and bounded native smoke logs. Separate Windows 100/125/150/200%
rows and installed-IME/caret/candidate observations are required. Missing or virtual-only records
remain incomplete. `COMPLETE_OPERATOR_RECORD` means a complete operator attestation, not automatic
ED-M0 approval. The older PowerShell interview is preliminary and cannot satisfy this new matrix.
Cyclic artifact symlinks are also rejected as incomplete, including smoke logs, without a traceback
or rewriting the submitted evidence on Python versions that report loops as `RuntimeError`.
Portable `build.editor_target_evidence` verifies evidence admission only; physical Linux and
Windows DPI/IME gates remain open until the artifacts are collected and reviewed.
See [Linux tooling validation](../../Tools/Build/evidence/EditorEDM0-EvidenceAdmission-Linux-2026-10-20.md).

1. Run the full Linux gate listed in §6 with a clean tree. Because WP1/WP3 alter linkage/API
   boundaries, run `linux-shipping` too.
2. Under a real X11 display, run a scripted/manual checklist covering launch, visible font/text,
   Hierarchy selection, docking, all input classes, resize/minimize/restore, and recovery. Capture
   command, commit, backend/device, result, and artifact location.
3. On Windows, build Development with the graphical feature, then execute the DPI and IME
   checklists. Validate Shipping separately as an engine build: current product policy forces
   `NEXORA_ENABLE_EDITOR=OFF` in Shipping, so Shipping plus graphical shell is rejected at configure.
   A Shipping Editor requires a separate product/build-policy decision; do not bypass that guard
   or report a Shipping engine build as graphical acceptance. Run DX12 only if the surface selects
   DX12; do not claim it from Vulkan results.
4. macOS/Metal is a required supported-backend parity item only when Editor support is declared for
   macOS. Until a macOS target host runs it, list it as unverified rather than passed.
5. Remove the production CPU compositor and dead scaffold code, update contract READMEs, synchronize
   both roadmap languages, inspect the final diff, and only then update ED-M0 status. Panel
   existence alone is not acceptance.

Preliminary Windows observations were recorded with `Tools/Editor/RecordEditorWindowsEvidence.ps1` (smoke automated; DPI/IME rows operator-attested, default `blocked`). **Status note (2026-10-10):** the script ran once on a single-monitor 100% Windows host. The
operator reported that Latin input worked but Chinese/Bopomofo composition and committed Chinese
text were not visible. Two causes were fixed afterwards: `WM_IME_COMPOSITION` was consumed without
reaching `DefWindowProc`, so the system composition/candidate UI never drew, and the Editor atlas
contained only the default Latin font, so committed CJK text had no glyphs (a system CJK font is
now merged on Windows). The recorded IME rows from that run predate the fix; an `ime.composition_cancel`
pass is vacuous when composition itself does not show. IME evidence must be re-recorded, and the
cross-monitor DPI row is still blocked because only one monitor scale was available.

**Exit gate:** every required evidence row has a link/result and no required row says "assumed".

## 5. Technical problem and solution register

| Problem | Required solution | Forbidden shortcut | Verification |
| --- | --- | --- | --- |
| RHI lacks a renderer operation | Add a backend-neutral RHI contract, validation implementation, then native implementations. | Include Vulkan/DX12/Metal headers in EditorImGui or downcast the device. | Validation trace plus native validation. |
| Swapchain image is Presentation-owned | Borrow a frame-scoped RHI target/encoder with generation and state contract. | Create another swapchain or expose permanent native image handles. | Resize/recreate stress and stale-generation rejection. |
| GPU/CPU lifetime mismatch | Completion-tracked ring buffers and deferred destruction. | Destroy upload/font resources immediately after `Submit` unless the contract guarantees completion. | Multi-frame stress with validation/sanitizers. |
| Font atlas currently placeholder-sized | Upload actual atlas pixels and retain a stable texture registration per generation. | Bind a 1x1 texture or recreate it every draw. | Font pixel golden and stable allocation metric. |
| Arbitrary `ImTextureID` | Generation-checked registry with fallback/error. | Cast pointers/raw handles. | Valid, stale, unknown, and destroyed texture tests. |
| Clip/offset bugs | Apply display origin and framebuffer scale, clamp, preserve both offsets and index width. | Assume origin zero or 16-bit indices. | Synthetic multi-list draw golden. |
| DPI blur/cumulative growth | Bucketed atlas rebuild; derive style from immutable base. | Rely only on `FontGlobalScale` or call `ScaleAllSizes` repeatedly. | Multi-DPI screenshot and numeric style tests. |
| Duplicate shortcuts/text | Keys route commands; text events alone add characters; respect capture/focus. | Derive text from virtual keys. | Unicode and shortcut collision tests. |
| IME use-after-free/wrong position | Frame-scoped surface binding and logical-to-client-pixel conversion. | Cache native handles or raw surface indefinitely. | Destroy/recreate and multi-DPI IME tests. |
| Corrupt recovery journal | Preserve journal, surface error, allow retry/discard under data-layer policy. | Auto-delete, auto-recover, or hide error. | Injected I/O/corruption tests. |
| Network unavailable during configure | OFF build remains independent; ON build fails clearly or uses an approved pre-populated cache. | Fetch an unpinned branch or silently compile a stub. | Clean configure OFF/ON. |
| Scope creep | Limit panels to shell/Hierarchy/Console/recovery; defer Content Browser, viewport gizmos, PIE, and profiler. | Mark later Editor milestones complete because a dock window exists. | Roadmap review. |
| Font atlas never built at the default 1.0 DPI bucket (`dpi_bucket` defaulted to `1.0F`, equal to `DpiBucket(1.0F)`, so the first `SetDisplay()` call was a no-op and `NewFrame()` later hit ImGui's `IsBuilt()` assertion) | Initialize `dpi_bucket` to a sentinel (`0.0F`) below every real bucket so the first `SetDisplay()` call always builds the atlas. | Special-case the first call, or build in the constructor without a real DPI scale. | `editor.imgui_contract` (fixed 2026-09-25); was previously masked because the test's first two `SetDisplay()` calls happened to cross a bucket boundary. |
| `~EditorImGuiHost()` never cleared `io.BackendPlatformUserData` before `DestroyContext`, tripping ImGui's `Shutdown()` "forgot to shutdown platform backend" assertion | Clear `BackendPlatformUserData` (after `Activate`) immediately before `DestroyContext`. | Suppress the assertion via a build define instead of clearing backend state. | `editor.imgui_contract`; unreached before the fonts/shortcut fixes below because the test aborted earlier. |
| `ImGui::Shortcut(..., ImGuiInputFlags_RouteGlobal)` never fired on the single frame it was first registered (Dear ImGui's routing arbitration is one frame deferred: `SetShortcutRouting()` writes `RoutingNext`, and `RoutingCurr` only adopts it at the *next* frame's `NewFrame()`), and a single `ProcessEvents()` batch mixing pointer/text/key events needed several frames to fully apply under `ConfigInputTrickleEventQueue` (Dear ImGui applies at most one input-type transition per frame by design) | Draw one warm-up frame with no key event to prime shortcut routing before simulating a keypress; disable `ConfigInputTrickleEventQueue` in tests that replay a synthetic event batch as a single deterministic unit rather than live per-tick input. | Switch the shortcut to `ImGuiInputFlags_RouteAlways` to dodge routing arbitration (masks real multi-window shortcut conflicts), or leave trickling on and hope a mixed-type batch drains in one frame. | `editor.imgui_contract` Ctrl+S routing assertion (fixed 2026-09-25). |

## 6. Validation commands and evidence schema

Run focused tests while implementing, then the complete gate before delivery:

```bash
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development

cmake --preset linux-shipping
cmake --build --preset linux-shipping
```

Also configure an explicit feature-off build if the preset enables the graphical shell, and run the
focused tests by name where available:

```bash
ctest --preset linux-development -R 'editor.imgui_contract|window_presentation.contracts|build.module_graph' --output-on-failure
```

Do not claim Windows/macOS validation from Linux. Each manual evidence record must contain:

```text
commit: <sha>
host/os: <exact version>
window backend / RHI backend / GPU / driver: <values>
configuration and command: <values>
scenario: <acceptance checklist id>
result: pass | fail | blocked
artifacts: <log/screenshot/video path>
notes: <validation messages or limitation>
```

Required automated coverage includes feature OFF/ON configure, module graph, context lifetime,
event/key tables, dock/layout IDs, recovery outcomes, draw-list conversion, texture generations,
clip/offset/index-width goldens, resize/recreate, resource retirement, and repeated frames with
bounded allocation. Required human evidence includes legible output, actual interaction, docking,
focus, DPI, IME, and crash recovery; screenshots alone cannot prove input or lifetime behavior.

### Local Windows baseline and separate 100k stress tier (2026-10-22)

✅ The scoped local Windows baseline completed: 303 passed, 6 skipped, zero failures
(309 selected), plus a passing fresh 240-frame hardware smoke. The original full-suite
303/3-timeout/6-skip result and blocked `nexora-wo1` remain unchanged.

The current developer PC is not required to complete the 100,000-node CPU/ImGui fixtures as
its basic ED-M0 host gate. These are a separate scale/stress tier, not a minimum hardware
specification or native GPU benchmark. The observed timeouts alone do not establish whether
hardware, configuration or implementation cost is responsible. No replacement node-count or
performance guarantee is accepted without measurement.

- **Local Windows baseline:** configure/build the graphical Development Editor, run every
  registered test except the exact stress set below, require `editor.imgui_contract` and
  `editor.windows_dpi_ime_contract` to register and pass, then run the 240-frame native smoke.
  Account for every skip. This snapshot registers 312 tests; the scoped baseline selects 309.
- **Separate 100k stress tier:** `editor.deep_hierarchy`, `editor.hierarchy_scale_lifecycle`,
  and `editor.overview_pose_snapshot`, tracked separately as blocked `nexora-wo1`.
  Retain these unchanged in the full suite/CI and verify
  them on a separately recorded capable host. On this PC their acceptance remains blocked.
  Do not increase deadlines, weaken assertions, or reduce fixture sizes to claim a pass.
- **Full-suite and product acceptance:** a scoped baseline pass is not a full CTest pass and
  can close `nexora-nqn.4.1` only against its explicitly revised local-baseline criteria,
  after the selected tests and smoke actually pass. It does not accept `nexora-wo1`. Keep the original
  303 passed / 3 timeouts / 6 skipped result and its raw evidence; ED-M0 and 0/8 milestone
  acceptance, physical DPI/IME, keyboard/docking/recovery and other platforms remain open.
  New baseline evidence is recorded separately in the [host report](../../Tools/Build/evidence/EditorEDM0-Windows-LocalBaseline-2026-10-22.md).

The explicit local-only selection is `ctest --preset windows-development -V -E '^(editor\.(deep_hierarchy|hierarchy_scale_lifecycle|overview_pose_snapshot))$'`.
Always archive the full/selected test lists, exact exclusion expression, commands, exit codes,
source/binary hashes and host metadata. The unfiltered `ctest --preset windows-development`
remains the repository full gate; this documentation does not change CMake/CTest/CI behavior.

### Acceptance map and target-host handoff

Keep automated results and observed interaction in separate evidence rows. A passing Xvfb test
does not close a physical-display row. The owner of each open row is the operator of the named
target host; record the exact commit, configuration, device, driver, command, result, and artifacts
using the schema above. A failed row stays open and blocks ED-M0 acceptance.

| Package | Automated evidence | Remaining target-host gate |
| --- | --- | --- |
| WP0 | Full Development OFF/ON gates; Shipping engine build; dependency revision and feature isolation | Explicit gap inventory, including unsupported host/configuration rows |
| WP1 | `window_presentation.contracts`, `renderer.contracts` | Native graphics validation and supported-backend parity; portable traces do not prove physical GPU behavior |
| WP2 | `editor.imgui_contract` draw conversion, texture generations, completion retirement, DPI rebuild and 512-frame soak; `editor.imgui_context_lifetime` allocation ownership; `editor.native_surface_lifetime` owner/resize reuse and 4290-upload native soak | Legible native output, resize/font rebuild and GPU resource lifetime |
| WP3 | `editor.linux_display_acceptance`; native Vulkan scene/PBR/upload tests | Linux physical-display render, resize, minimize/restore, close and recovery |
| WP4 | `editor.imgui_contract`, `editor.pointer_dpi`, Linux display acceptance | Real typing/shortcuts, drag docking and restored layout, both wheel axes, focus loss with held input |
| WP5 | DPI buckets and pointer tests | Windows 100/125/150/200% text and hit targets, repeated monitor moves, same-frame resize/DPI, minimize/restore |
| WP6 | Unicode Rename contracts; Windows-only `editor.windows_dpi_ime_contract` | Installed Windows IME composition/update/commit/cancel, candidate placement at multiple DPI values |
| WP7 | Recovery success/failure/exactly-once contracts and Linux durable-journal SIGKILL/relaunch | Physical-display keyboard-only Recover and Discard, visible focus and actionable failure/retry |
| WP8 | Complete gate logs and this inventory | Every required row passed with artifacts; macOS remains unverified unless exercised on a target host |

For Linux physical-display acceptance, use a disposable project and the normal
`NexoraEditor --graphical --project=<path>` on the real X11 desktop. Record typing and Hierarchy
selection, dock a panel and restart to verify its placement, exercise horizontal/vertical wheels,
hold a key/button while changing focus, then resize/minimize/restore and close. On copies of the
project, stage and fsync a valid workspace journal before SIGKILL, relaunch, and operate Recover and
Discard separately using only the keyboard. Compare the committed workspace and journal before
and after each choice; preserve corrupt-journal failure evidence. Never inject these drills into
the operator's working project. The existing Xvfb script supplies an automated reference drill,
not the physical-display observation.

For Windows, use a graphical Development build with the actual selected backend. At
100/125/150/200%, record readable text and matching pointer hit targets, repeated monitor moves,
resize/minimize/restore and non-cumulative style scaling. In Hierarchy Rename, use an installed
IME to start/update/commit and cancel composition, move the caret, then repeat on another DPI/
monitor. Verify that committed text appears exactly once and that candidates follow the caret.
Run `editor.windows_dpi_ime_contract` as supporting automation; its injected callback does not
prove a real IME composition or per-monitor move. Keep screenshots/recordings and the checklist
alongside the host metadata. Basic keyboard shell evidence does not close ED-M7 screen-reader work.

## 7. AI execution and change discipline

- Work on one WP and one architectural boundary at a time. Before editing, state the invariant,
  files, expected test, and rollback point in the change notes.
- Search for the existing public abstraction before adding one. Never infer an API from a roadmap;
  verify headers and tests. Do not edit generated build output or fetched dependency sources.
- Keep patches reviewable: RHI contract, backend implementation, Editor integration, and evidence
  updates should be separate conventional commits unless atomic compilation requires otherwise.
- Format only touched C++ files with the repository `.clang-format`. Keep English and Traditional
  Chinese roadmaps synchronized in the same commit.
- When ownership, lifetime, threading, error, or deferred-work behavior changes, update the owning
  README in the same patch. When dependencies change, update `Config/Modules/modules.json` and its
  tests.
- A failed gate is not completion. Record the exact failure and preserve the last buildable commit;
  revert the current WP rather than adding a private bypass.
- Do not check a status box based on source inspection alone. "Implemented" needs an automated
  result; "accepted" additionally needs the target-host evidence named above.

## 8. Explicit non-goals and follow-up handoff

ED-M0 does not deliver Content Browser/thumbnails, Scene View, gizmos, Game View/PIE, inspector
widgets, specialized tools, build/profile UI, detached OS-level ImGui viewports, user-authored
themes, or a screen-reader accessibility tree. WP2's texture registry is only the backend contract
those future panels can use; it does not authorize implementing them early.

✅ The concrete [ED-M0 to ED-M7 handoff](Editor_Accessibility_Handoff.md) now inventories existing
panel/command IDs, missing roles/actions/values, focus/failure/live-region requirements and platform
bridge candidates. This closes the documentation handoff only; no semantic tree or reader support
is implemented, and physical keyboard/accessibility acceptance remains open.

The ED-M7 handoff must list stable semantic IDs, labels, roles/actions/value gaps, focus order,
keyboard-only failures, live-region needs, and candidate platform bridge options. That document may
recommend a secondary accessibility library, but dependency adoption requires its own decision and
approval. Until then the honest claim is "basic keyboard-operable ED-M0 shell; screen-reader
support not implemented."
