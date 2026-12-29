# Editor Dear ImGui host contract

The source pins Dear ImGui `v1.93.1-docking`. The renderer retains the supported prebuilt-atlas
path and does not advertise `RendererHasTextures`: DPI buckets, bounded atlas admission and
completion-based texture retirement remain engine-owned. Glyph coverage reads the baked font
at the configured pixel size; DPI scale uses `ImGuiStyle::FontScaleMain`. The bitmap default
font retains explicit single-sample rasterization and pixel-aligned advances, keeping coverage
planning, toolbar wrapping and rendered fallback consistent across buckets. The checked-checkbox
background uses the existing neutral frame palette. Glyph raster
inspection reads the renderer's RGBA format before borrowing baked glyph pointers, since changing
atlas format can rebuild pixels, glyphs and UV coordinates.

## Game compiler error presentation

`SetGameplayStatus` still owns the complete native status. Draw recognizes the existing
`Game build tool failed:` family and shows a fixed concise failure summary in Game; the existing
information action exposes the complete value in a scrolling eight-line section of Play diagnostics.
It creates no additional retained status, callbacks, worker requests or public API. Popup ownership,
Game input release, command/permission checks and current Play/module state retain their existing
paths. Console keeps its independent output and structured diagnostics. A large compiler transcript
therefore consumes bounded canvas height while remaining discoverable; other statuses keep their
current presentation. [Scoped Linux qualification](../../Tools/Build/evidence/EditorWorkflow/Game-Error-Linux.md)
passes the complete Linux gate, 566/566 (6567.74s).

## Unity-style Editor input (issue #759)

Implementation is in progress; full Cloud/native validation and delivery remain pending.

| Context | Input | Behavior |
| --- | --- | --- |
| Editor tools | Q / W / E / R | Hand / Move / Rotate / Scale |
| Editor tools | X / Z | Global-local axes / Pivot-center; P remains a pivot alias |
| Native Scene | Alt + left drag | Orbit the selection/view pivot |
| Scene | Middle drag; Space + left drag; Alt + Ctrl + left drag | Pan in the view plane |
| Native Scene | Right drag | Look around without moving the eye |
| Native Scene | Hold right + WASD / QE | Fly forward-back-left-right / down-up; Shift accelerates |
| Native Scene | Wheel while holding right | Adjust fly speed; release right to wheel zoom |
| Scene | Alt + right drag | Dolly zoom (overview zooms its orthographic scale) |
| Transform handle | Hold Ctrl while dragging | Incremental movement/rotation/scale snapping; ordinary Ctrl/Shift-click toggles selection |
| Scene | F / Shift + F / Home | Frame selected / follow selection / frame all (follow is native-preview only) |
| Overview | Q + left drag; right or middle drag | Pan the existing X/Z overview; wheel zooms |
| Editor | Ctrl + P / Ctrl + Shift + P / Ctrl + Alt + P | Play-stop / pause-resume / step |
| Editor | Ctrl + N / O / S / Shift + S | New scene / open / save / save as |
| Editor | Ctrl + Z / Y; Ctrl + Shift + Z | Undo / redo |
| Editor | Ctrl + Shift + N / Ctrl + D / Delete | Create object / duplicate / delete |
| Editor | Ctrl + 1 / 2 / 3 / 4 / 5 | Focus Scene / Game / Inspector / Hierarchy / Project |
| Editor | Ctrl + Shift + C / Ctrl + R | Focus Console / refresh Project files |
| Editor | Ctrl + Shift + B / Ctrl + B | Build Settings / Build & Run with current saved settings |

F5/F6/F10 remain compatible Play aliases. Prefab isolation moves to Ctrl+Alt+Shift+P so it no
longer intercepts Unity's Step chord. Existing Save/Discard/Cancel and build ownership still apply.
Tool shortcuts are global across Editor panels when no text/item edit or gesture owns input.
Ordinary global tool keys resolve in `EndFrame`, after auxiliary windows also establish ownership;
observe their tool state after that call. Scene initial-click keys still resolve before pick/drag.
Only a per-frame admission bit is retained, with no scene/document borrow or repeated-EndFrame action.
Camera navigation belongs to the Scene canvas. Commands retain application focus, text input,
modal and Game capture admission. Normal no-project interactive startup chooses the native 3D
Scene view, falling back to the overview when the backend reports Unsupported. Explicit native
preview requests keep their unavailable status; explicit project CLI workflows retain their preview
selection. The legacy overview edits positions with Move; it never translates through Rotate/Scale.
Navigation never changes selection, scene bytes, or undo history. Native picking cancels tentative
Ctrl/Shift drags that hit no transform handle through `CancelNativeSceneTransform` in the issuing GUI
frame; the application owns actual hit testing and scene mutations. Read-only camera navigation works.
Play chords remain available while Game captures input; unrelated authoring chords do not.
The native macOS shortcut policy uses Command for the primary action modifier. Captured
Ctrl/Command releases are forwarded even while P is held; a reserved Play press cannot also fire
a game action bound to P, including autorepeat after the modifier is released.
Legacy snapshots and the 2D services Input API share the same Editor-only filter. It remembers
reserved P consumption even in discarded capture-acquisition batches; F5/F6/F10 are also reserved,
while ordinary P after release and nonreserved function keys remain available to games.

This aligns supported commands and view navigation. Rect/combined Transform tools, vertex snapping,
Scene orientation widget, a new XY 2D authoring mode, and maximized-view layout are not implemented
by mapping keys. Existing orthographic overview remains X/Z; camera distance is bounded 2-100 world
units, pitch -1.55 to +1.55 radians and position +/-100,000. Fly speed is session-local (0.1-1000
units/sec); existing per-scene camera persistence keeps pose and framing, with no scene format change.

Reference: [Unity Scene view navigation](https://docs.unity3d.com/6000.0/Documentation/Manual/SceneViewNavigation.html).

### Modifier-preserving input frames

Reproduction and focused validation are recorded in the
[Linux input evidence](../../Tools/Build/evidence/EditorWorkflow/Modifier-Chord-Linux.md);
the final Linux gate passed 562/562 for that revision. Review later changes against their own source.

The UI owner keeps the modifier state associated with a keyboard press when native polling batches
that press with a later modifier transition. With production input trickling enabled, `BeginFrame`
admits a queue prefix ending before that transition and leaves the untouched tail for the next
frame. Existing vendor leftovers precede that tail; event IDs and keyboard, text and mouse order
are preserved. The host adds no synthetic input and changes no third-party source or public ABI.
The temporary tail contains owning event values, not native/model borrows, and remains in the
existing context-owned input queue after `NewFrame`. Processing stays on the UI thread.

Both directions matter: releasing Ctrl/Alt after E must retain Ctrl+Alt+E, while pressing them
after an ordinary E must not retroactively turn that E into a global command. Focus loss retains
the existing cancellation path without extra chord deferral. Disabled keyboard input and
explicitly disabled trickling keep their original processing. Text-edit, modal, permission,
gesture and command-ownership gates continue to decide whether a preserved chord is admitted.
`editor.modifier_chord_frames` exercises production trickling at 1x/2x in writable/read-only
projects; the final native/full qualification passes 562/562 on Linux.

## Icon action buttons and local Transform presentation

The host uses editor-owned vector artwork for action buttons in toolbars, auxiliary panels,
dialogs and optional 2D Studio. Icons require no external texture or icon-font dependency. Main
menus and context menus retain text, as do ordinary options, checkboxes, field labels, tabs and
navigation content. Icon buttons retain the original scoped ImGui IDs, action admission,
keyboard navigation, disabled/selected state and caller-visible `LastItemData`. Hover tooltips
expose function names and available shortcuts, including on disabled controls; they preserve
item geometry/hover observations and do not introduce an accessibility semantic bridge.

Inspector local Transform presents Position, Rotation and Scale as three XYZ rows. Red X,
green Y and blue Z labels retain letter identification; narrow panels place each row name above
its three fields. Reset, Copy and Paste are icon actions beside the Transform heading. Rotation
remains degrees with Z-X-Y composition and authored Euler turns. Existing Enter-to-apply,
Escape-to-cancel, mixed-selection, finite/nonzero validation, numeric precision and atomic
Undo/Redo contracts remain; this presentation adds no drag-to-adjust behavior or storage/public
API change. Private Transform bounds report visible enabled fields by value; private Play Apply
centers exclude hidden/clipped controls, including scrollbar space, while retaining visible
disabled-control observations for permission checks. See [the scoped Linux validation record](../../Tools/Build/evidence/EditorIconsTransform-Linux-2026-10-27.md).

### Private native icon-control observations

`EditorImGuiTestAccess::ContentSearchText` borrows the current 128-byte UI search buffer only for
synchronous observation on the serialized UI thread. The native source observer copies its bytes
as bounded `search_hex` evidence; it neither changes the field nor invokes a browser action.
The source-reimport fixture acknowledges the exact processed query before reading the existing
rendered asset coordinates. Empty queries use one real Backspace after acknowledged Ctrl+A;
typing an empty string does not clear selected text. A stable old row alone cannot acknowledge queued typing. It adds an
eight-second text acknowledgement while preserving existing key/button/coordinate/popup/SDK and
whole-case deadlines, single Reimport gestures, native pixels, exact publication counts and saved
authored bytes. No production UI, input routing, compiler, watcher or publication behavior changes.
Linux SDK source fixtures also run under `NativeProcessScope.py`, a local child subreaper. The
actual fixture inherits its arguments, environment, directory, process group and output streams;
existing deadlines and assertions remain intact. After exit or handled SIGINT/SIGTERM, the
supervisor reaps and terminates only its own descendant PID/starttime/UID identities, including
detached compiler groups. Original nonzero exits remain failures; a nominal zero exit leaving a
live descendant also fails. Cleanup does not retry or manufacture an accepted outcome. Four actual
kernel integration tests cover abrupt exit, nested detached descendants, signals, zombie reaping
and an unrelated same-name sibling. This contains failures without claiming to fix their causes.
The native display-acceptance fixture also observes its explicit-project startup only after the
original 15-second visible-window wait fails. Before teardown, the existing private evidence helper
records the owning process identity/state, pipe byte counts and bounded X11 mapped/unmapped window
context in the retained user-state directory. The callback cannot accept a late window or replace
the original error; existing stream retention and cleanup remain unchanged. This is diagnostic
retention, not a startup-cause fix. Current-source native validation requires a user-requested
manual GitHub Action under the [manual build policy](../../AGENTS.md#manual-build-policy-2026-12-02).
The CMake display fixture supplies `--evidence-dir` for failure-only artifact staging after
existing teardown completes. A unique gzip tar archive retains regular project/user-state files,
including hidden authoring state and drained streams. Archive link entries and special files are omitted and
listed in `retention.json`; incomplete archives never receive a completed manifest. Staging and
diagnostic errors cannot replace the fixture failure. Both existing Linux-capable CI upload
inventories collect this directory. Actual current-source native/upload verification remains
pending; see [the retention scope](../../Tools/Build/evidence/EditorWorkflow/Display-Failure-Artifacts-Linux.md).
The separate `editor.linux_display_failure_artifacts` native case denies only the third launch's
window searches after both real selector flows. It requires the original exit/error, a live owning
PID, an after-failure mapped X11 window, hidden/raw archive data and process-scope cleanup. Its
90s child bound preserves the original fixture limit; the new 120s case also covers verification
and containment. This case is registered, not yet validated by current-source manual CI.
The Scene observer also copies the exact tool/local/center values used by a successful native
authoring draw, then emits their changed signature after successful surface `EndFrame`. Late UI
shortcuts can update a newer state than the already drawn gizmo, so this observes the draw's inputs
instead of inferring presentation from current UI mode. This proves queue admission, not scanout.
The center/mesh fixtures keep their single W/X inputs and await the requested presented Move basis
plus two stable readings from the unchanged plane-pixel predicate within a three-second observation
bound. Existing 45-second whole-case limits, geometry/preview/release/bytes/one-Undo/Escape checks
remain intact; no tool setter, rendering policy or authoring action is added.
[Scoped Linux qualification](../../Tools/Build/evidence/EditorWorkflow/Game-Build-Console-Linux.md)
passes the complete combined Linux gate, 569/569 (6375.85s).

Prefab isolation conflict-option centers are published only for visible popup items outside
hidden sizing frames, with their center inside the popup clip rectangle. Fast acknowledged
native input must not target provisional auto-fit geometry. Widget choices and rebase/consent/
read-only admission are unchanged; these observations invoke no authoring action.

Private test access copies close-modal Save/Discard/Cancel centers only when the current item
is visible, enabled, outside hidden sizing frames and its center lies within the current window
clip rectangle. Each frame clears old close points. Diagnostic, Scene Select All, reflected
property/array and prefab review/rebase observations reuse their existing widget geometry and
admission paths. Test streams serialize these owning numeric points and copied input/state;
they retain no ImGui/model pointer and neither execute actions nor grant authoring/filesystem
authority. Native fixtures still send real X11 input and check independent pixels, values, files
and access rejection. See the [application observer contract](../../Apps/Editor/README.md#native-project-and-asset-workflow-acceptance).

## Main Sprite source creation

An imported Atlas's Content context menu opens **Create Sprite source**. The modal owns only copied
project/root/version, folder, Atlas label and up to 1024 region records, plus name, original size,
top-left trim origin, bottom-left pixel Pivot and PPU drafts. Trim size follows the selected stable
region ID; borders default to zero. It retains no model/Atlas-pixel borrow and performs no file IO.
One explicit Create emits an owning request; the application repeats authority and publishes the
new file/import outside Draw. Failure keeps the draft; a created file dismisses it with Content
feedback even when later import fails. Cancel has no authoring effect. Existing sources use the
separate editing action below; Atlas slicing remains separate work.

Creation requires the current writable, focused, idle project/Content and stopped Play. Scope
loss discards the draft; revision changes disable it until reopened. Recovery, concurrent file or
build work, unsafe names and invalid geometry reject. The modal blocks global Scene/Play shortcuts.
Success never resets the Content view/history.
Names still retained by Content Undo reject before any new file is created. The authoring owner
reconciles cached asset paths from current Content, so released names import immediately after
rename/move. Native acceptance exercises actual renames, reserved-name rejection and name reuse.
Private test access copies visible widget bounds,
including disabled controls, and status text; it supplies no queue-injection or write capability.
`editor.sprite_source_creation_ui` drives actual 1x/2x controls; the native X11 flow creates,
immediately assigns, inspects, saves and reopens the generated UUID in a byte-identical read-only
project. See the [file/import contract](../Editor/README.md#new-main-project-sprite-source-files).

## Main Sprite source editing

An imported source's Content context menu opens **Edit Sprite source** using the owning source
dialog. It captures a bounded copy of the exact imported baseline, path, artifact, Content version
and same-Atlas regions; it retains no model or pixel borrow. Original size, top-left Trim,
bottom-left pixel Pivot, PPU, stable region and L/R/T/B border metadata are editable. Filename,
UUID and Atlas identity are preserved. Border values obey the existing full-canvas-only rule;
this does not add sliced rendering.

Save emits a distinct owning one-shot edit request. The authoring owner repeats current authority
and calls the staged file/import service outside Draw. Invalid/no-change values disable Save.
Rejection preserves the draft and diagnostic; successful publication dismisses it and reports
Content status. Cancel writes nothing. Focus loss, project/Content replacement, read-only,
recovery/file work, running Play or Build/Run activity revoke or disable requests. The modal
uses the same Scene/Play shortcut exclusion as creation. A changed revision requires reopening
the draft; GUI rendering never reads or writes files.

File and Scene Undo remain separate: the edit updates every reference to the shared source but
does not add a Scene-history step. Existing file-move Undo remains usable and retains the newly
imported owner. The private test accessor only copies current visible menu/control geometry and
status; it cannot open a dialog, queue a save or bypass authority. The actual 1x/2x controls cover
editing and creation; native acceptance independently inspects saved codec bytes, stable identity,
Inspector metadata and read-only reopening. See the
[file contract](../Editor/README.md#existing-main-project-sprite-source-edits).

The separate `editor.sprite_source_feedback_ui` case uses the Inspector fixture's
`--feedback-layout` mode for writable/read-only/Play at150/280/1000 logical widths and1x/2x.
Existing visible control centers and font measurement verify the full blocked-feedback row
reservation, conserving Scene/World/project bytes and restoring layout. The default fixture,
native producer and original90s case retain their behavior; the new case has its own90s bound.
✅ Source18857030 passes all18 Linux observations in1.21s; its focused Linux registry passes7/7.
The measurement runs inside the actual Inspector's balanced Begin/End before EndFrame, keeping
the prebuilt atlas intact. Full current-head CI and native/image gates remain separate; see
[the source-specific feedback scope](../../Tools/Build/evidence/EditorWorkflow/Narrow-Sprite-Feedback-Linux.md).

## Main Atlas and Clip authoring controls

✅ Integrated main6401 Build47047103906 now succeeds: Linux611/one font skip/612 and dedicated
Editor300/300, plus successful Mac/Windows and four cloud profiles with86 required tests.
Both Linux jobs pass SDK33/seven rejects/Stop, reimport70, interleaved5/13, native Atlas/Clip and
GUI save/read-only/Build/source-free relocation. Corrected read-only audit47064388741 records
their exact source/timing/hash data. Manual validation of the current commit and native 2x, image
and physical checks remain separate. The receipt below preserves the earlier failures.

✅ Original sourcee1 hosted cases pass native Atlas/Clip authoring, GUI save/read-only reopen,
Build and a source-free relocated Player. SDK reload33/rejections7, services five phases,
reimport70 and interleaved5/13 pass separately. Editor299/299 succeeds, while full Linux610 still
has one cooked-product failure and one font skip. See [the ordered source-bound results](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md);
full current-head CI, ED-WF parents and platform/physical gates remain open.

✅ Separately recovered published main48c logs confirm the same original native scopes:
Editor299/299, full Linux609 passed/one font skip/610, zero failures. The linked receipt distinguishes
this earlier source's cloud provenance failures from the later e1 cooked-product native failure;
both full builds failed. Neither qualifies a later revision.

`editor.linux_twod_asset_controls` is a separately contained real-X11 acceptance case for compact
controls, Help dismissal, narrow toolbars and preview pixels. It records authored-byte
conservation and screenshots under the existing Atlas/Clip artifact root. Its 120s registration
does not change the original native authoring/Build cases. ✅ The native 1x case passes at hosted
source `291a7101`, with ten captures and ten conserved authored hashes. Artifact inspection and
full applicable CI remain pending; see [the exact-source result](../../Tools/Build/evidence/EditorWorkflow/Compact-Atlas-Clip-Hosted-2026-12-03.md).

The manual 2D diagnostics entry requires this case, the existing five Linux regressions and the
separate Sprite feedback layout case, retaining Atlas/Clip evidence. Focused results do not
substitute for full applicable CI.

Read-only log analysis uses the separate manual **Editor Evidence Audit** entry. Its `actions: read`
grant must stay outside reusable native workflows; skipped jobs still participate in GitHub's
permission validation. See [the integrated startup failure and repair](../../Tools/Build/evidence/EditorWorkflow/Audit-Permissions-2026-12-03.md).

The Atlas/Clip modal uses compact named icon actions and wrapping rows. Shared-save scope,
Scene Undo limits, Cancel and gutter guidance live in an information popup; errors stay visible.
A compact changed marker compares the encoded proposal with its baseline. Clip source captions
use owning draft labels and expose IDs on hover. Draft/history, permission, request publication
and independent preview semantics retain their existing contract.

The information popup restores its owning item and leaves the editing modal active on dismissal.
A reserved scrollbar width stabilizes aspect-ratio previews. Original control indices 0..15 are
unchanged; copied private observations 16..20 cover information, preview actions and rectangles.
They add no mutation capability. The existing 1x/2x UI test gains narrow, help-dismissal,
preview-stability and byte-conservation checks; the fixture-producing target compiled in the
focused job, but its standalone 1x/2x test was not selected. See
the separately recorded main `48c7e4fd` macOS widget pass (same UI source bytes) and
[scope and historical evidence](../../Tools/Build/evidence/EditorWorkflow/Compact-Atlas-Clip-Controls-Linux.md).

## Main Sprite source Inspector

With `NEXORA_HAS_2D`, the main Inspector selects imported Sprite source UUIDs and clears supported
references through `AssignSpriteSources`/`ClearSpriteSources`. A complete selection is one bounded
metadata transaction with existing Undo/Redo and wrapped Save/Reload. The popup captures owning
source/Atlas metadata, display paths, live NodeKeys, Content generation/revision and project scope
once when opened. It never retains a model borrow or reads files. Subsequent frames require the
same scope/version/selection and consecutive visible frames; context loss or draft cancellation
releases it. Assignment rechecks exact imported owners through the model. Idle presentation reuses
the ordinary Inspector's owning component previews and, when supported references exist, indexes
typed source/Atlas rows once per frame. Referenced metadata/dependency checks add no per-target
linear document/Content scans or complete Atlas validation.

None, Mixed, missing source/Atlas and unsupported reserved components remain distinct. Missing
supported references can clear without a resolvable catalog; unsupported versions/type/name/data
disable the whole edit and remain in unavailable-component inspection. Valid references use the
dedicated Inspector instead of appearing as unavailable plugin data. More than 4096 targets skip
this section's reference parsing/indexing. Controls require the current project writer and writable
Content, stopped Play, focus and ordinary scene/recovery/modal permission. Source editing does not
change Runtime components, transforms, C/Zig tables or any scene/asset wire. Existing material,
mesh and reflected Inspector contracts remain independent; Scene View/Build consumers are separate.
The existing disabled writable-project/stopped-Play hint wraps at the current content edge, so a
narrow dock can show both conditions. Wording, color, permission gates and input behavior remain
the same. Current-source native/layout validation is pending; see
[the scoped feedback record](../../Tools/Build/evidence/EditorWorkflow/Narrow-Sprite-Feedback-Linux.md).

For a complete selection sharing one available source, the initially collapsed **Source details**
shows source/Atlas UUIDs, original pixel dimensions, top-left trim and Atlas region coordinates,
bottom-left Pivot, pixels per unit, L/R/T/B borders and source-local bounds before entity transforms.
It reads the current imported immutable metadata during this serialized frame, with no file IO,
asset changes, retained model borrow or GPU texture registration. Only expanded details invoke
the shared `ResolveSpriteAsset` validator/geometry resolver; collapsed idle presentation keeps
its existing indexing cost. Inspection remains available in read-only projects and during Play.
Mixed, unavailable, unsupported or absent references hide details. Assignment/Clear suppress the
old component preview for that frame; the next draw resolves fresh metadata. No displayed numeric
snapshot survives project/selection/content replacement. The private test accessor observes only
the current expanded text and visible header center, granting no mutation capability.

Private test access returns copied visible centers (including disabled controls) and a label;
it clears observations every shell frame and grants no authoring authority. The real Linux
X11 fixture observes stable presented geometry and then sends normal input, verifies exact scene
bytes/history and read-only project hashes, and retains full screenshots/input/logs/receipts under
`artifacts/editor-sprite-sources/inspector-*`. See the
[scoped evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceInspector-Linux-2026-11-13.md).

## Project Build Settings

Build > Project Build Settings edits a separate owning draft of the game's startup scene and
enabled scene list. Add Current requires a saved clean Scene; Add Scene Path uses a project-relative
locator. Set Startup enables its scene; the startup checkbox/removal is protected until another
startup is chosen. Explicit path repair keeps identity. Save and Reload emit one-shot project/root
scoped requests; the host owns enrollment, bounded file IO, catalog reconciliation and guarded
publication. `SetProjectBuildSettings` transfers an owning observation, never a workspace borrow.
The observation also carries up to 4096 immutable animation Clip roots. Oversized handoffs leave
the previous ready draft untouched. Existing controls and Save/Reload/Build requests preserve that
list. Animation assets opens an explicit Clip picker after the existing Build/Run/Stop controls.
Only that user action captures up to 4096 ready typed Clip UUIDs and bounded display paths from
the current Content session on the authoring thread. It owns no payload/model borrow and performs
no filesystem IO. Separate virtualized included/available lists retain missing saved UUIDs visibly
until deliberate removal; rename changes display paths without changing root identity. Paths are
drawn literally, including ImGui label markers. The picker changes only the owning settings draft;
Save/Reload/Build use the existing scoped requests and final source/settings guard.

The open snapshot requires the same Content owner/root/generation/revision and consecutive visible
frames. Stale/foreign/detached Content, incoming settings or hidden windows discard it; no popup can
silently capture replacement context without another explicit open. Read-only projects can inspect.
Mutation additionally requires ready settings, writer and Content access, focus, stopped Play,
resolved recovery, idle reimport/Build/Run and existing modal/export admission. The TwoD-OFF shell
retains missing-root inspection with selection unavailable. Oversized choices and root-limit
addition reject without replacing the draft. Existing Build/Run/Stop positions and zero-root
settings/package formats stay unchanged. This selects packaged assets, not gameplay playback.

Private test access copies visible control centers/UUIDs and draft roots; it grants no filesystem
or authoring authority. Actual native input selects roots, saves/reloads/reopens the project and
builds both SceneOnly and canonical SDK ScriptProject games before source deletion/relocation.
`ProjectBuildSettingsSnapshot` additionally returns owning copies of the raw build draft, displayed
mode/manifest/output buffers, open/ready state and status on the authoring thread. It neither
consumes requests nor validates, normalizes or saves those strings. The application emits changed
snapshots only in its opt-in test-build evidence stream; no public or stable ABI is added.
See the [scoped execution record](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-BuildClipPicker-Linux-2026-11-14.md).
Read-only projects expose inspection/Reload but disable writes. Recovery, Play and export block
mutation. Project changes close the settings window and discard pending requests; while open,
scene/play shortcuts are blocked. Settings do not change the single editable Scene or the Editor's
last-scene metadata. Build Game emits a one-shot scene-only/script request with a project-relative
output and manifest; the application owns source capture, tool execution and guarded publication.
The UI receives copied busy/status and bounded stage/diagnostic observations. Build mode, output
and manifest belong to the draft, are included in Save requests and are restored from the incoming
project settings. Legacy settings provide the default scene-only choice. Build & Run adds an
owning continuation flag; Stop Game is a one-shot intent. The UI neither launches nor owns processes.
The application disables replacement builds while its published game is running, owns the process
group and drains it on Stop/project change/shutdown. Diagnostics retain severity, project-relative
script file and line/column where available, plus a bounded sanitized output view. Old-project
observations must be discarded by the application before calling the UI setters.
Project changes replace output/script drafts from saved settings, clear progress and saved-scene decisions. Dirty Play/Build decisions
are one-shot Save/Use Saved/Cancel intents. Scene file dialog pending state is an owner-thread
observation used to continue Save As only for the still-matching original project/document.
Packaged Play cannot apply remapped transforms to authoring. Full integrated acceptance remains
part of the scene delivery goal.

## Project file tree and single-scene application

`SetProjectFiles` transfers an owning, bounded depth-first snapshot of project-relative entries,
the captured project root and a diagnostic. Calls and UI consumption are serialized on the
authoring thread. The application reads directories in one background job with no document,
workspace or UI borrow, rejects old-project results, and joins the job before shutdown.
The Project panel renders only a matching-root snapshot and preserves path-keyed selection and
expansion across refreshes. Entries include non-assets and empty directories; symbolic links are
listed as leaves and never traversed or opened as scenes. Error/limit states stay visible.
Root rows stay at the child-window content origin; each descendant level adds 16 logical pixels.
The renderer skips `Indent`/`Unindent` at depth zero because ImGui interprets a zero argument as
its default spacing. The depth-first rows place parents above descendants, and collapsing a
folder hides only its contiguous descendants. Actual row geometry and collapse/expand behavior
are covered at 1x/2x alongside scene double-click/save protection.
Root and file identities hash raw path bytes rather than ImGui's label-marker syntax, so legal
`###` filename suffixes do not merge distinct rows into one control identity.

Window > Project / Ctrl+Alt+J reveals the panel. A left double-click on another `.scene` emits
the existing token-scoped Open continuation; single click only selects. Play, recovery, modal,
focus and pending-request gates apply. Dirty scenes use the existing Save/Discard/Cancel modal.
The main application no longer installs scene tabs or restores additive compositions; it replaces
one document through SceneFileSession. Supporting tab/Core APIs and their contract tests remain
available for other hosts. Scene serialization and the existing save/overwrite rules do not change.

## Project location selection

`SetProjectLocationPicker` installs an application-owned dialog adapter. The host retains an owning
copy of the callable and invokes it synchronously on the UI/authoring thread for Open or Create.
The provider returns an owning absolute project directory, or no directory on cancellation;
an optional owning error is shown in the browser. The application must keep any state borrowed
by its callable alive until the adapter is replaced or the host is destroyed. Replacement clears
pending selection, upgrade observation and the creation dialog. No callback is run by a worker.

With an adapter, the browser has Open/Create buttons and a read-only option, without a raw root
field, startup name field or standalone upgrade-preview button/shortcut. Open emits a one-shot
request for the chosen directory. Create opens a name confirmation after folder selection and
uses exactly that folder, without appending the name. Cancelling either step writes no project
files. Read-only Create and all new chooser requests during a pending import are rejected.
The selected UTF-8 path retains the existing 1,023-byte UI limit. The adapter performs selection
only; the owning application still revalidates the workspace, access, import and upgrade operation.
The Windows application supplies a native file/folder chooser. The no-adapter portable text-path
fallback and programmatic upgrade observations retain their existing contracts.

## 2D Studio panel

✅ The optional DrawTwoDPanel consumes TwoDDocument and caller-owned session state inside the
existing host frame. Scene/Atlas/Animation/Tilemap tabs provide editing, orthographic Sprite and
collision preview, region selection, frame/event playback, painting and chunk loading. A native
atlas handle must be registered with this host before preview and unregistered between frames.
RegisterNativeTexture now accepts default-false nearest sampling; its existing 1024-pixel, 64-slot,
16 MiB budget is unchanged. Studio downsamples larger previews without changing cooked/runtime data.

Mutation buttons require both current caller authorization and a writable document. IO buttons emit
requests; the owning project application must revalidate path/access/revision before publication.
No UI widget writes a project file or acquires a lease. TwoDPanelState borrows no World/asset pointer;
replace/reset it when changing document scope to clear selection, playback and pending requests.
Sprite source import follows the same owner-request boundary. New/current Sprite source combos
select immutable catalog UUIDs; source geometry replaces Size/Pivot controls while tint, transforms,
flips and sorting remain editable. Preview uses the document source resolver. Unknown stale source
selections cannot add a Sprite, and source aliases/catalog views retain the document's lifetime rules.
Animation can append the selected Sprite's source to a source Clip, while region and source append
actions prevent mixed binding modes. Source frame labels display UUIDs; duration/events, reordering,
looping and pause reuse the existing document transaction and Animator. The frame image swatch
selects the source's validated Atlas region; scene extraction retains its full source geometry.
Camera preview fields are kept finite and within supported preview bounds; collider projection
follows the same rotated orthographic camera as Sprite extraction. Graphical control tests exercise
Undo/Redo, invalid preview-camera admission and permission rejection; Linux native Studio acceptance
covers actual previews plus save/reopen. Windows physical DPI/input and full main Editor acceptance
remain separate. See [tools](../../Tools/TwoD/README.md) and [contracts](../TwoD/README.md).


## Project Play 2D canvas

The main Game panel can select 2D when its application supplies an attached gameplay bridge.
3D remains the default. `SetGameTwoDAvailable` is supplied before BeginFrame; the current-frame
`GameTwoDViewport` reports the visible physical canvas. `DrawGameTwoDSprites` is called after
Play commands/ticks and before EndFrame. It admits one validated packet of up to4096 indexed
uniform-tint quads with live native texture IDs, copies geometry to the owning Game window draw
list and retains no caller spans. Malformed ranges/coordinates/textures/clips reject before
appending; calls after EndFrame or duplicate submission reject. Physical coordinates and clip
rectangles convert through framebuffer DPI. A disjoint native Scene is independent of multi-3D
support; overlap suppresses native Scene submission to preserve GUI stacking. This is an indexed
GUI preview, not the separate instanced Sprite path. See the [application contract](../../Apps/Editor/README.md#bounded-2d-game-view)
and [Linux evidence](../../Tools/Build/evidence/EditorEDM3-GameTwoDPreview-Linux-2026-10-16.md).

This Sprite-only translation rejects every nonzero `SceneTextureReference`, including partial
references paired with ordinary texture IDs, before appending any geometry. Scene image bindings
use the separate `DrawGameScene` owning integration below; this Sprite-only path cannot silently
discard their tags.

The private View-option position observer publishes only visible, enabled items in a nonhidden
popup. ImGui's first size-measurement frame is excluded because its coordinates are not interactive
and can change before display. The portable preview test checks exclusion on every actual opening,
then clicks the visible option; this does not establish physical-host input acceptance.

## External Chrome duration inspection

The existing Profiler > Inspect Chrome trace controls now admit synchronous `B/E` duration
scopes, nestable async `b/e` and non-nestable legacy `S/F` alongside `X` complete events
through the selected project file.
Async selection uses the begin process/thread/name. Process-local `id2.local` permits
cross-thread ends; global `id`/`id2.global` share one namespace and permit cross-process ends.
Typed IDs, category and scope participate in bounded pairing. Legacy intervals additionally pair
by name in a separate domain, rejecting duplicate live starts; T/p steps remain metadata.
The host retains the same owning static interval view, external clock/unit labels,
process/begin-thread/event selection,
read-only admission and scope revocation. Nested intervals are displayed by start order;
duration is inclusive elapsed time. Rows also show optional self elapsed time excluding observed
synchronous children, with explicit unavailable for async/ambiguous intervals and available zero
for measured zero. A label explains the external elapsed scope; CPU execution, GPU and memory
remain unmeasured. Context sorting and original B/E order define availability in the Core contract.
Malformed/unbalanced scopes leave the prior static view and live profile intact. The Core
contract documents pairing, chronological and capacity requirements.

## Editor appearance

Use **Settings > Appearance > Dark / Light** for Unity-inspired neutral gray palettes with blue
selection and focus accents. Dark is the default. The application applies requests between frames,
so the complete next frame uses one palette; changing theme never rescales fonts or panel geometry.
Icons follow text color, while Transform axes and semantic error/warning/success text use colors
chosen for each theme. Before each frame, the owner calls `SetUiOutputSrgb` with the actual
surface attachment encoding. Display-referred palette swatches are decoded only when that
attachment performs sRGB output encoding; legacy UNORM targets retain display-referred values.
The per-context setting belongs to the host and changes colors without rebuilding fonts or
rescaling layout. Normal and secondary text retain at least 4.5:1 contrast against WindowBg.
The Scene/Game render
background and authored materials retain their colors.

`SetColorTheme` / `GetColorTheme` expose the current presentation choice;
`TakeColorThemeRequest` consumes the menu's owning request once. UI code performs no settings IO.
The application loads a user-level `appearance` record beside the recent-project store at startup
and atomically saves explicit selections, including in read-only projects. Project switching and
layout loading cannot replace this user choice. Missing records select Dark without writes;
invalid records are retained and reported under Appearance until an explicit selection replaces them.
Failed saves retain the selected session palette and show a persistence warning; choosing it again
retries the save. No scene format, gameplay ABI or project-owned file changes.

`NexoraEditorImGui` is an optional UI-host module. It owns the Dear ImGui context, translates
public `Nexora::Window` events, applies the Editor theme and DPI scale, creates the root dockspace,
and presents panels using the stable IDs owned by `NexoraEditorCore`. On the first frame it builds
the default workspace with Project and Hierarchy on the left, Inspector on the right, Console and Content along the bottom,
and Scene and Game tabs in the center, with Scene selected initially. Hierarchy and Content are selected
deterministically after their dock nodes settle, so adding a sibling tab cannot hide the primary
authoring views on first launch.

Synthetic contract fixtures explicitly choose Ctrl shortcut semantics and disable event trickling.
The input adapter converts Window's right-positive horizontal wheel axis to ImGui's left-positive
axis and preserves vertical deltas. A real scrollable-child contract checks right/left and down/up
movement through public Window events; physical desktop wheel acceptance remains a separate gate.
The shared undo/redo contract also runs with macOS behaviors and physical Cmd/Super events;
production retains ImGui's native platform defaults.

## Local build process console

`DrawBuildProcess` borrows the real BuildProcess only for its serialized frame call. The host
owns session-only executable/cwd fields and at most 256 discrete argument fields (2,047 bytes
each); the runner independently enforces its aggregate 32 KiB command budget. No shell command
is assembled. The visible escaped-byte preview describes the exact argv and working directory,
with clipped argument/preview rows; it is not a shell command to paste. The application supplies
current project scope and permission. Read-only, missing, recovery/external-change, Play and
failed-composition states disable Run. Scope replacement clears configuration/display and cancels
old work. Revoked permission cancels active work. No document/world pointer reaches workers.

Build > Process console and Ctrl+Alt+B open the panel. Within the focused panel Ctrl+Enter runs
and Ctrl+Shift+Enter cancels; disabled widgets and keyboard use the same admission gates.
Execution uses the user's program, scripts and inherited environment, not a sandbox. Configuration,
argv and logs are never persisted or sent to diagnostics. The built-in capture retains a 16 KiB raw
merged stdout/stderr tail and a dropped-byte counter. Display escapes non-ASCII, NUL and control
bytes to valid ASCII, preventing malformed UTF-8/terminal controls from reaching widget text.

Snapshots distinguish queued/running/finalizing, actual unsigned exit code, failed/cancelled/stale
and unsupported. Exit zero explicitly leaves artifacts unverified; this panel never reports build
or deployment success. Artifact validation, serialized target profiles and authenticated remote
workflows are separate. The application cancels the process before draining other models on the
shared JobSystem, then calls Shutdown before model/job destruction. Public C++ consumers rebuild;
existing module dependencies and stable C ABI are unchanged.

## Hierarchy scale and lifecycle measurements

`editor.hierarchy_scale_lifecycle` runs the real product-shell draw path over 100,000 flat roots
and an expanded 99,998-node chain, at 1280x900 logical pixels and 1x/2x DPI. Each of two lifecycle
cycles creates a fresh project, World, SceneDocument and ImGui host, settles six frames and measures
twelve complete CPU shell frames. Schema-1 JSON lines retain sorted milliseconds, nearest-rank
p50/p95/max, rendered hierarchy widget/vertex counts and ImGui allocator payload peak/retention.
Every frame requires all 100k logical rows with fewer than 128 submitted hierarchy widgets;
source bytes, clean saved state and empty Undo/Redo must survive. Every teardown requires zero
ImGui allocations and no current context. CTest runs this gate serially with a 300-second aggregate
deadline, or 600 seconds on Windows based on hosted MSVC measurements. It also runs directly with
`NexoraDeepHierarchyTests --benchmark`.

The measurement excludes fixture loading, native GPU submission, asset residency and presentation.
ImGui payload bytes exclude allocation headers and World/document/STL/process memory. Frame
percentiles are observations, not a cross-machine production frame-time budget; no calibrated GPU,
long-duration soak or physical-host acceptance follows from this test.

SceneDocument hierarchy snapshots now reuse a self-validated owned ID/metadata-slot index;
current Runtime ordering/parents and metadata names/generations are read fresh. Returned name views
retain their document borrow lifetime and are consumed synchronously by hierarchy drawing. Existing
100k flat/deep scale/source/history/teardown assertions are unchanged. A separate31-sample Nodes CPU
measurement and before/after shell results identify scope; shell p95 can vary and no whole-frame/
process-memory/GPU/physical acceptance is inferred. C++ SceneDocument consumers must rebuild.

Unfiltered hierarchy row projection builds one current ID-to-snapshot-slot lookup and a
contiguous array of first-child/next-sibling indices. Reverse input traversal preserves exact
Runtime root/sibling order even when children precede parents; missing metadata parents still
produce roots. Iterative frame-local work preserves expansion, depth and child flags, while
filtering keeps its existing flat input order. Returned rows borrow the caller-owned Nodes
snapshot only while that snapshot and its document name views remain valid. No links, names,
topology or World pointers are retained between calls. Per-parent hash entries and child vectors
are removed; lookup/link buffers, snapshots and other shell work still scale with input.
This is an internal UI implementation change with no public layout, module or wire-format change.
Scoped before/after CPU shell evidence belongs in
[the hierarchy child-link record](../../Tools/Build/evidence/EditorEDM7-HierarchyChildLinks-Linux-2026-10-13.md);
it does not establish total process-memory, native GPU or physical-host budgets.

Expansion membership is resolved through that same current slot lookup, with exact entity and
document generation checks. Call-local link flags and copied row decisions replace the second
expanded-key hash set and each submitted widget's repeated linear membership scan. Keyboard
expansion changes rebuild the row projection before clipping; actual arrow collapse retains a
guarded event-time erase lookup. Filtering stays flat, and read-only projects may still change
view expansion without authoring or IO. Link flags are call-local and returned row flags belong
to the caller's frame-local projection; no persistent projection cache is added. Authoritative
expansion-key view state keeps its existing lifetime; branch storage is scoped as described below. Remaining
lookup/pruning, selection and other shell work still scale with input. Private test-only
accessors observe actual rendered branch outcomes and root-arrow positions; matching test consumers
rebuild, with no public host layout, stable C/Gameplay ABI, module or wire-format change.

`NexoraDeepHierarchyTests --benchmark-end` is an additional manual CPU diagnostic over the expanded
chain's end viewport, without changing selection. Each of four fresh 1x/2x, two-cycle cases settles
six initial frames to establish scrolling, then six post-scroll warmups and twelve timed draws.
The final root must remain submitted, all100k logical rows stay available with fewer than128 widgets,
source/history stay unchanged and each teardown releases all ImGui payload. The standard eight-case
CTest scale gate and deadlines remain unchanged. This supplements its start-viewport samples;
ImGui payload excludes STL/World/document/process memory, native GPU and physical-host budgets.

Hierarchy branch widgets use a dedicated per-draw `ImGuiStorage` only during each synchronous
`TreeNodeEx` call. A scoped guard captures the original window's storage slot, selects the local
store and restores the captured pointer on normal return or unwinding. Other header/window widget
storage stays intact. The temporary tree table grows only with submitted branch widgets and is
released before drawing returns, so obsolete generation-qualified IDs do not accumulate through
reload/replacement cycles. Authoritative full NodeKey expansion state still owns view behavior.

Actual `TreeNodeEx` results are copied alongside rendered row keys/positions for inspection;
this oracle does not recompute the projection. Observations own scalar keys/coordinates/optional
booleans only, reset on each shell draw and never retain document/name/World/native borrows.
Their vector may retain the peak submitted-row capacity until host destruction; this differs
from accumulating obsolete generation entries. Fixed-input reload/replacement tests also preserve
an unrelated window-storage marker and require the original storage pointer after drawing.
These are scoped UI storage/lifecycle guarantees, not total process-memory or physical-soak budgets.
[Regression and scale evidence](../../Tools/Build/evidence/EditorEDM7-HierarchyWidgetStorage-Linux-2026-10-14.md).

## Ownership and lifetime

`Review newer source` in a bound scene Inspector explicitly requests an owning three-way Core
source-rebase review. The application retains the immutable review and publishes a bounded copied
report with a session serial. Rendering performs no source IO. Rows display exact scoped retained,
local and published complete property groups, with stable identity tooltips and escaped/clipped
values. Source-only/local-only rows are automatic; each actual conflict requires Local or Source.
Read-only scopes can inspect and choose for inspection but cannot request a write.

`Rebase instance properties` remains disabled until every conflict has a choice. Opening its
separate confirmation freezes owning choices and exact project/document/placement/source scope
and review serial. Cancel/Escape, refresh, blur, immediate permission revocation, hidden Inspector,
scope replacement and unrelated close/file/tab/rename/Play modals discard pending consent. The
application repeats selection, current document key/token and placement mapping, stopped Play,
writer/export/recovery/external-change policy before pure Core Resolve and fully revalidated Apply.
Stale content or missing/tampered/advanced sources reject instead of overwriting later authoring;
rejection clears the report and consent. One Undo/Redo restores complete properties and retained
revision together. Source files never change; explicit Scene Save persists the result. Reports
fit 32,768 groups/16 MiB logical data with 64 KiB values; this is not a process-memory budget. Structural
reconciliation and apply-to-source remain separate. Public C++ consumers rebuild; module dependencies
and stable C/Gameplay ABI remain unchanged.

`Review overrides` in a bound scene Inspector emits an owning project/document/selection/source
scope. The application explicitly prepares and retains an immutable `PrefabPlacementOverrideReview`
and publishes only a bounded copied row report with a session review serial. Drawing performs no
source IO and does not authorize writes. Clipped rows show scoped retained/local property values and
source revision; tooltips expose stable node/field UUIDs and every nested instance scope. Control
bytes are escaped; long values visibly indicate display truncation while the owning report remains
complete. Captured values and published revision are observations that require explicit refresh.

`Revert instance properties` requires writable current authoring scope and an explicit modal
confirmation; Cancel or Escape leaves the review and document untouched. Structural rows disable
the action. The application repeats current document, selected key, placement identity, stopped
Play, export/recovery/external-change and writer policy, checks the exact retained review serial,
then delegates complete source/target revalidation to Core Revert. Stale/missing/changed inputs
reject and clear the old report instead of applying stale displayed values. Read-only scopes may
review, but do not emit Revert. Scope replacement, hidden Inspector, focus/permission revocation
and unrelated file/tab/close/rename modals cancel pending intents and consent. All work is serialized
on the authoring thread. UI and application own copied data; no World/document pointer escapes a
frame call. Successful Revert is one Core Undo/Redo and does not write source or scene files;
ordinary Scene Save persists it. The immutable review retains no authoring authority.

`Revert selected properties` freezes owning row indices and the exact captured scope/review
serial when opening confirmation. Each selected lane restores its complete stable scoped property
group; unselected groups and unknown components remain intact. Checkboxes are clipped and available
for read-only inspection, while empty or structural selections cannot authorize writes. Report
refresh resets selection and consent. Blur or permission loss clears consent immediately, including
loss/regain without an intervening frame. The application rechecks the same current policy and
calls Core `RevertSelected` with the owning frozen indices; Core rejects stale/duplicate/out-of-range
rows and revalidates the full retained closure. One Undo/Redo covers the selected groups together;
no files change until ordinary Scene Save. Public C++ consumers rebuild, with stable C ABI and
module dependencies unchanged. Structural reconciliation and apply-to-source remain separate;
newer-source rebase uses its independent owning review above.

`DrawDiagnosticPrivacy` borrows the actual `TelemetryConsent` only for its serialized frame call.
Settings > Privacy diagnostics or Ctrl+Alt+T opens session-only opt-in, safe event inspection and
Clear retained events. Initial/project UUID/nil-scope changes revoke consent and release the queue;
no project disables opt-in. Opt-out releases retained records immediately and re-enable starts empty.
Clear forgets records while preserving an existing opt-in. The application emits only the fixed
`frame.presented` label at bounded cadence, after successfully presented frames. No paths, source,
commands, user/project names or credentials enter that production queue. The owning Editor primitive
now admits only fixed event codes; the legacy string entry point rejects every nonmatching label
before retention. This panel additionally displays only exact allowlisted labels and counts
excluded records without rendering, logging, tooltip or snapshot exposure of their contents. It
submits at most 128 safe rows while reporting the bounded queue/excluded counts. Consent and the
panel are not serialized in project/layout data; no persistence or network adapter is installed.
Read-only projects may use these local controls without obtaining source-write authority. The
application revokes on shutdown; restart creates a default-off empty model. This is local diagnostic
privacy, not an extension signature verifier or a telemetry transport implementation.


- `SetSceneTabs` copies at most sixteen current document identities/tokens, labels, destinations,
  ownership and dirty indicators. Invalid or mixed-project metadata preserves the previous copy.
  Tab source/target replacement cancels pending gestures, Inspector drafts and stale requests.
  `TakeSceneTabRequest` transfers one owning Select/New/Open/Close/Save All intent; widgets perform
  no scene IO or membership changes. The application rechecks both source and target tokens, stops
  Play and drains export readers before changing document owners. Reference tabs disable source
  editing, Save and Play Apply; the application's source mutation paths independently enforce this.
  Dirty Close offers Save All, explicit Discard and Cancel. Unnamed owned documents require Save As
  before Save All. Export/recovery and other modal operations block tab actions. Controls wrap in
  narrow panels and use logical coordinates at both 1x and 2x DPI.
  Ctrl+Alt+N adds a scene, Ctrl+Alt+O opens an owned scene, Ctrl+Alt+Shift+O opens a reference,
  Ctrl+Alt+S saves all owned scenes, Ctrl+Alt+W closes the current additive scene, and
  Ctrl+Alt+PageUp/PageDown selects the previous/next document. Enter submits the focused path chooser.
  These shortcuts obey the same busy, permission, modal and text-input gates as the buttons.
  A host may freeze owned source editing with the copied `read_only` field when the saved scene
  set cannot be restored. The application starts from the persisted load-order bootstrap, restores
  all named memberships/roles and active selection, and preserves invalid metadata/source versions.
  Metadata is saved after Play/export shutdown, with exact source/metadata baseline checks; unnamed
  or unresolved sets preserve the previous saved composition and report the reason.
  A composition record starts when multiple documents coexist. Once present it also remembers a
  later single-document set. Ordinary single-scene sessions retain the legacy startup/fallback
  contract; bootstrap still validates legacy settings so later Open can remember its destination.
- `EditorImGuiHost` owns one ImGui context and destroys it with the host.
  State ownership also releases the previous context on move assignment, clearing backend/IME
  borrows before destruction and preserving another current context. Move between frames;
  a moved-from host supports only destruction or assignment. Before replacing a destination that
  used the public-RHI renderer, call `ReleaseRenderer` while its borrowed device remains alive.
  `editor.imgui_context_lifetime` verifies move assignment/construction, self-move, current-context
  restoration, and zero outstanding ImGui allocations after all owners are destroyed.
- Modular builds expose Dear ImGui as one shared dependency so `NexoraEditorImGui` and each
  host/test executable observe the same process-global context; Monolithic builds keep it as one
  statically linked dependency inside the executable.
- Draw data and frame metrics are valid only for the frame in which `EndFrame` returns them.
- `DrawProjectSelector` owns only editable UTF-8 fields, the displayed error, and at most one
  `ProjectSelectorRequest`. `TakeProjectSelectorRequest` transfers that request once. The host never
  creates directories, acquires a writer lease, indexes content, or replaces the active project;
  the application performs those steps and reports a failed activation back to the selector.
- `ProductShell` and `SceneDocument` remain borrowed Editor Core models and outlive calls that
  present them. The Hierarchy owns only presentation state: its filter, generation-keyed expansion
  and selection anchor/cursor, rename buffer/modal, and pending one-frame UI requests. It builds
  parent-aware visible rows and clips their submission with `ImGuiListClipper`. Hierarchy
  traversal uses an explicit work vector, preserving parent-first and sibling order without native
  recursion even for a deep expanded chain. Expansion pruning indexes the current generation-keyed
  nodes once instead of performing a complete document lookup per expanded row. These changes do
  not introduce a cached authoring snapshot or certify a per-frame performance budget.
  Real 100,000-node fixtures exercise a 99,998-node expanded chain at 1x/2x and a flat hierarchy,
  exact order/depth, clipped widgets, Home/End, collapse, filtering and document replacement in the
  3D-preview layout. Native GPU submission and top-down overview pose traversal are separate gates.
  Plain/Ctrl/Shift selection routes through `SceneDocument::Select`, rename routes through
  `SceneDocument::Rename`,
  and sibling reorder or drag/drop reparenting routes through `SceneDocument::Move`. Stale entity or
  document generations, cycle rejection, and undo remain in Editor Core. The application owns the
  document and its `World`.
  Create root/child queues a name and optional generation-keyed parent; the authoring thread
  applies the request even if the dock tab is hidden on the next frame. Success selects the new
  entity, expands its parent, and clears a filter that would hide it. Invalid names or stale parents
  leave the document unchanged and show an error. Ctrl+Shift+N queues a root with the current
  creation name outside text input and recovery.
  Copy and Paste buttons, plus Ctrl+C and Ctrl+V outside text inputs, route to the scene document's
  snapshot clipboard. Paste selects and reveals the new roots; failures appear in the Hierarchy.
  Shortcuts are disabled while a recovery journal awaits a choice.
  Delete selected and the Delete key in the focused Hierarchy or hovered native 3D canvas remove selected subtrees through the
  document. The action is disabled during recovery; Undo restores deleted entities and names.
  Duplicate and Ctrl+D outside text inputs copy the current selection without changing the scene
  clipboard. Paste and Duplicate run before Hierarchy rows borrow node names for the frame.
  The Scene panel has a top-down X/Z overview with a world grid, composed entity positions,
  middle-button pan, wheel zoom, and click selection synchronized with Hierarchy. It is an
  authoring overview; native OBJ geometry submission is application-owned and full Scene View acceptance remains open.
  Overview markers resolve one owning `SceneDocument::WorldPoses` snapshot per draw, rather than
  performing a complete parent-chain lookup per node. Frame all/multiple-selection framing uses
  the same bulk observation. Prospective drag ancestry is memoized once across tracked nodes;
  untracked ancestors still affect committed poses, but do not become selectable document nodes.
  Corrupt/non-finite scene poses publish no markers. No pose snapshot or Runtime pointer persists
  across frames; draw geometry and dirty-state serialization still scale with authored input.
  `SceneCanvasViewport()` exposes its visible, clipped canvas rectangle in framebuffer pixels
  after each frame's dock layout and DPI scale. It is empty when the panel is not drawn and is
  reset at `BeginFrame`. The 3D Preview toggle publishes this rectangle to the application for
  a bounded direct native scene draw after UI; the X/Z overview remains available for editing. Backends
  without native scene geometry support show an unavailable message.
  In 3D Preview, Alt+left drag orbits, middle drag pans in the camera plane, right drag
  looks around with WASD/QE flight, and the wheel zooms (or adjusts speed during flight). F or Frame selected centers the target on
  selected forests in X/Y/Z from the union of exact world-transformed CPU mesh bounds and rotated
  proxy bounds, including descendants once. Both inputs use the current clipped framebuffer aspect
  and the narrower horizontal/vertical FOV, with distance clamped to 2–100 world units.
  Generation-checked catalog snapshots are borrowed only during the action; framing does not read
  source files or consume the native upload budget. Source geometry can be framed even when its
  GPU upload falls back to a proxy; submission budgets remain application-owned. Invalid world
  bounds or centers outside +/-100,000 preserve the previous camera. Read-only navigation retains
  scene content, dirty state and history. Close/recovery/gesture gates block the action. Orbit angle,
  distance, and target height are validated state; the target shares the overview's persisted X/Z center. The application saves the orbit angle, distance, and target height per scene through
  Editor Core `CameraPersistence`.
  A left click sends a framebuffer-pixel pick request to the application. The application tests
  the same proxy boxes it draws and updates the shared Hierarchy selection; Ctrl-click toggles a
  proxy and an empty click clears the selection.
  Dragging a selected proxy emits start and release positions in framebuffer pixels. The
  application projects both onto the selected node's horizontal plane for X/Z movement, or
  along the picked world Y handle. Ctrl/Shift-click on an entity toggles selection. It draws selected proxies and their
  descendants at the prospective position and commits one undoable world move on release.
  Selected proxies show colored X/Y/Z handles at the first selected node. The Local axes option in Scene view settings
  rotates them with that node's world rotation; otherwise they follow world axes. Their
  hit bounds enclose the rendered boxes, and a click captures the same axis for the whole drag. The application reserves
  six instance slots for Move's three axes and three plane handles in the native draw. The Rotate tool (E over the canvas;
  W returns to Move) shows X/Y/Z ring handles and commits a selected-root turn on release as one
  Undo step. Selected roots and descendants visibly rotate during the drag; Escape cancels the
  preview. The Scale tool (R over the canvas) draws local X/Y/Z cubes and commits an axis's scale
  as one Undo step on release. Selected roots and descendants visibly scale during the drag; Escape cancels the preview. A camera-facing white cube previews and commits uniform scaling across all three local components; upward drags enlarge and downward drags shrink. Shift held at drag start snaps rotation to 15-degree steps and scale changes to 0.25-factor steps. Optional 0.25–4
  world-unit snap steps apply to movement preview and commit.
  Ctrl-click toggles a marker in the selection, Shift-click selects a visible range using the
  Hierarchy anchor, and Frame selected or F centers the overview on the selected world bounds.
  Dragging a selected marker previews an X/Z move and commits one document transform transaction
  on release. Red X and blue Z handles constrain a drag to one world axis. Escape cancels the
  preview without changing the scene. Snap movement optionally rounds the whole drag delta to
  0.25, 0.5, 1, 2, or 4 world units; the preview and committed move use the same snapped delta.
  The host exposes the overview center and zoom as a validated, backend-neutral camera state.
  The application loads and saves it per scene through Editor Core `CameraPersistence`; the UI
  never chooses a project file path.
  The Scene panel uses compact wrapping document/view toolbars. The scene filename carries a
  `*` for `SceneDocument::Dirty`, with a highlighted Save icon retaining the indicator when the
  filename is truncated. These clear only when live serializable content matches the last
  successful save or reload. The Save tooltip separates current state from last-action feedback. Routine
  Save/Undo/Redo feedback is available in the Save tooltip; save failures remain visible and wrapped.
  A lock icon explains read-only access. Scene view settings groups Local/Global, Pivot/Center and
  movement snapping, while navigation help keeps shortcut guidance out of the canvas. With TwoD
  enabled, native Sprite preview guidance shares that popup; healthy previews add no permanent
  text row. Unavailable-source/native-render warnings remain visible with Console guidance.
  Rendering and warning ownership stay in the application; no public API, event admission or
  source/picking semantics change. Settings and view-mode changes are blocked during active
  gestures or external interaction blocks; read-only
  projects retain navigation. Tooltips preserve action names and shortcuts.
- `ProjectContentSession` is also borrowed for each `DrawProductShell` call. The Content panel reads
  virtualized ranges from its UUID-keyed model, emits generation-tagged POD drag payloads, and routes
  rename/move/delete/undo/reimport back through the session. Reimport submits to the borrowed
  `AssetImportQueue`, shows bounded progress and structured diagnostics, offers cancellation, and
  polls authoring-thread publication once per frame. It never writes the filesystem itself.
  Breadcrumb and folder drop targets validate the payload, project generation, destination, and
  write permission before the session mutates anything. Dependency rows and cycle diagnostics
  resolve IDs only while the panel is drawing. Dirty external changes open one blocking conflict
  dialog at a time: Compare exposes the retained editor/disk hashes without resolving the conflict,
  while Reload or Keep records the terminal authoring-thread decision. The host never reads or
  overwrites the source file while presenting that choice.
- `ProjectWorkspace` and `RecentProjectStore` are borrowed for the frame. The Project panel exposes
  project name, stable UUID, canonical root, descriptor schema, read-write/read-only access,
  applied/required upgrade state, and the bounded recent-project list. It never acquires a lock,
  upgrades a descriptor, or writes recent state; the application completes those operations before
  drawing.
- The application polls the real bounded Core async producer into RuntimeConsole before drawing.
  Core rejection and unread-eviction counts join the visible Console drop counter once; workers
  never call UI and Pause/filter/Clear do not stop producer traffic or change its cursor.
- `RuntimeConsole` is borrowed for the frame. The Console panel takes an owning, bounded snapshot,
  filters severity and text, clips visible rows, and reports the producer's dropped-record count.
  It does not retain record references after drawing. The application owns ingress and timestamps.
  Pause display captures one owning snapshot; producers continue admitting/evicting records and
  filters operate on that frozen copy. Resume display releases the copy and reads current ingress.
  Clear view hides all sequences present at its click, including records hidden by filters or
  received while paused. It never removes producer records or resets cumulative drops; newer
  records appear after resume. Visible/captured-or-retained counts distinguish display state from
  ingress. These diagnostic controls do not write projects or consume authoring history.
  Pause/clear scope follows ingress address identity and resets on a different/null binding; detach
  with a null binding before reusing the same ingress storage for a new instance. No record storage
  or ingress pointer is dereferenced between drawing calls. The captured copy is bounded by that
  ingress's configured capacity and is replaced, not appended to, on the next pause.
- `PlaySession` is borrowed for the frame. The docked Game panel reads an owning inspection
  snapshot and emits one-shot Start, Pause, Resume, Step, or Stop commands. F5 toggles Start/Stop,
  F6 toggles Pause/Resume, and F10 steps a paused session. The application owns the cloned World,
  fixed tick schedule, and discard policy; the UI never mutates the Play World directly. A bounded
  top-down X/Z map draws copied world poses, including entities under parents. It is an inspection
  preview. While Play is running, the Game tab publishes `NativeGameViewport()` in clipped
  framebuffer pixels for a camera-driven native OBJ draw owned by the application. Start focuses
  the Game tab. The application builds owning geometry/instance/matrix data after Play commands and
  fixed ticks, using the preview camera choice (Automatic selects Runtime's first valid active camera)
  and CPU mesh/material snapshots frozen at Start; editor reimport/deletion/reassignment cannot
  change Play assets. Stop releases those snapshots and discards the
  clone. No World borrow survives frame preparation. Missing cameras/geometry show an actionable
  status. Unsupported backends retain the X/Z map. The caller supplies the bounded concurrent-view
  capability each frame; disjoint native Scene/Game rectangles can both be published. Overlap
  suppresses both native rectangles and shows the Game inspection map with an actionable message,
  preserving UI pixels. Without the capability, visible native Scene keeps precedence. BeginFrame
  clears prior Game/overlap observations; clipping/DPI, Pause/Step/Stop and input ownership remain
  scoped to current panels. See [ADR-0009](../../Roadmap/en/ADR-0009-Editor-Concurrent-Canvases.md).
  The Game panel's file icon opens the optional UTF-8 gameplay-library field. It emits a
  project-relative path and is disabled during Play. The application restores the project setting
  with its generation; otherwise project generation changes reset the field. The application
  validates the canonical library remains inside the project, loads its V3 module into the clone,
  runs optional FixedUpdate on ticks/Step and Update once per playing frame, and routes bounded
  module messages to Console. Failure pauses Play or rejects Start with status. It unloads before
  destroying the clone, including on window shutdown. Blank paths provide inspection-only Play.
  The application-owned host supports shared component wires, bounded owner-checked allocation
  and bounded Scene API load/activate/spawn/despawn in the isolated Play World. Optional gameplay
  simulation provides bounded owning CPU AABB collider spawn and copied real raycast results from
  current exact affine World poses; its slot is null when stripped. The V3 diagnostics callback
  publishes copied Play Update/active-entity/result-error counters with explicit application scope.
  Mesh UUID resolution shares native Game View's immutable owning CPU catalog, frozen before module
  Create/Start. Bounded opaque V3 debug lines are copied into frame-owned, depth-tested Game View
  ribbons in the existing native scene pass; the queue ages only before playing-frame ticks, never
  paused rendering/Step. Debug counts describe retained requests rather than rendered pixels.
  See the [application contract](../../Apps/Editor/README.md#bounded-play-debug-lines).
  UI receives copied values, never World storage.
  Clicking a playing Game canvas captures keyboard input; Escape, pointer exit, hiding Game,
  Pause/Stop, recovery/close prompts, and native focus loss release it. Captured keys/text do not
  reach authoring shortcuts; F5/F6/F10 remain Editor controls. Acquisition discards that frame's
  input batch and clears ImGui keyboard state, preventing the capture click or old held keys from
  becoming gameplay actions. The application applies the UI focus snapshot to PlaySession, then
  publishes an owning, held `NexoraInputSnapshot` before fixed ticks. The default profile maps WASD/arrows to
  [-1,1] move_x/move_y and buttons to Space=1, left mouse=2, right mouse=4, Shift=8, Ctrl=16;
  sequence advances once per processed frame and reserved is zero. Repeated capture_input calls
  return the same copied frame value. Pause/hide/blur clears held controls, including before Step.
  The application forwards release/focus events into the owning gameplay snapshot even when
  rendering is deferred or the client extent is zero; these batches do not tick Play or need an
  ImGui frame. A session-only User0–3 selector routes that single keyboard/mouse owner; selection releases
  capture and project changes reset it. Other users receive neutral copied frames through the
  existing host callback. Binding choices include left/right/middle/back/forward pointer buttons,
  while movement remains keyboard-only. New buttons are unbound by default and share the same
  capture, release and profile-replacement rules. Simultaneous device owners, gamepad and pointer
  motion/look remain open.
  Game uses bounded native scalar PBR slots when authored materials resolve, Renderer tangents and
  exact affine world matrices, without editor proxies or gizmos. Missing/budget-rejected materials
  use neutral slots; no resolved authored material retains Lambert shading. The application owns
  this preparation and publishes fallback status; the UI does not edit Play material values.
  Texture/shader graphs, dynamic material references and simultaneous 3D views remain open.
- The Scene panel emits a one-shot save request from its button or Ctrl+S. The application consumes
  it after drawing, checks project write access and scene load state, and calls `SceneDocument::Save`.
  The host retains result text and emits owning file requests; it never writes scene files.
- `RequestCloseConfirmation` opens one modal for an unsaved scene after a cancelable native close.
  `TakeCloseChoice` transfers Save and Exit, Discard and Exit, or Cancel once to the application.
  The application owns the final save and exit decision; a failed save leaves the modal visible.
- The Scene panel's Undo button and Ctrl+Z call `SceneDocument::Undo` on the authoring thread.
  Redo, Ctrl+Y, and Ctrl+Shift+Z call `SceneDocument::Redo`. Shortcuts leave an active text input's
  own history alone. A successful document replay clears the retained Hierarchy selection anchor;
  empty histories are reported in the Scene panel. Save and history actions are disabled while a
  recovery journal awaits a choice.
- The docked Profiler reads an application-owned bounded `ProfileSession`. It can pause and clear
  capture, plots retained Editor frame processing times, and reports the latest, average, peak, and
  evicted-frame count. It also copies the owner's optional current process resident bytes and
  observed peak; widgets perform no OS reads. Capture pauses observations, Clear resets the peak
  and sample window, and a failed latest read displays unavailable while retaining the prior peak.
  Memory scope is process-wide RSS / working set including shared resident pages, across project
  changes; it is not GPU/allocator accounting. Native GPU intervals are shown separately. Schema-1
  wall-time exports/imports do not include the live memory observation.
- Profiler Import CSV emits an independent one-shot request; the application reads the current
  project's `.nexora/frame-processing.csv` on the authoring thread and transfers a validated owning
  wall-time snapshot to the host. The imported static trace is displayed separately from live
  history; Clear imported changes only that snapshot. Read-only import is allowed, while modal,
  recovery, close and no-project gates block requests. Failed reads/publication preserve the prior
  snapshot. Root/UUID changes or project detachment clear imported data, status and pending requests.
  Publication requires 1-600 ordered nonzero frames, finite nonnegative CPU wall times and zero
  unavailable GPU/memory fields. No retained workspace/sample borrow or live-session mutation is
  introduced. Statistics use an incremental mean so finite large samples do not overflow a sum.
  CSV has no project/device provenance and is labelled accordingly; JSON import verifies project identity.
- The project selector provides Preview upgrade and Ctrl+Alt+M in both read-write and read-only
  browser modes. Intake is owning and one-shot; busy import blocks preview and Create/Open.
  The application calls the read-only Core preview, then publishes only an owning summary bound
  to the typed requested root. UUID/schema, bounded descriptor/workspace counts, canonical root
  and printable UTF-8 labels are checked before replacing the previous accepted summary.
  Root edits, a new selection and busy status clear captured results and stale requests.
  The panel displays the captured schema/identity and backup/report locations; inspection acquires
  no writer lease and writes no project files. Explicit Open rechecks the source and access through
  the ordinary workspace activation path. The summary neither authorizes writes nor certifies a
  completed upgrade. Existing Create name validation and read-only gates remain enforced.
- The project selector displays background content-index progress and exposes a one-shot cancel
  request. The application owns the candidate workspace and import operation, consumes the staged
  `AssetWorkspace` on the window/authoring thread, and keeps the selector open after cancellation or
  failure.
- Content labels, selected paths and drag/context labels convert native paths explicitly to UTF-8;
  the host never uses the Windows system code page for asset names. Asset/folder rows and breadcrumb
  buttons render the complete literal name, including `##`, `###` and `%`. Their IDs hash canonical
  project-root bytes, Content generation, role and UUID/relative-path bytes independently of text;
  user marker sequences cannot reset hashing. Folder and selected-scene Enter routing uses those
  same row IDs. Folder/root/generation changes mark retired navigation for reinitialization on a
  subsequent focused Tab, allowing nested/parent traversal without moving the pointer or scrolling
  before the next click. Surviving breadcrumb/search controls and focused current-view rows clear
  that pending state. Navigation remains inspection-only;
  source/sidecar bytes, revision and pending
  Content Undo are preserved. These are ImGui control identities, not persistent asset identities
  or a semantic accessibility bridge.
- The host does not own a native window or swapchain. The application supplies events exposed by
  `RenderSurface::Events`; the native `Render` overload flattens ImGui draw lists into the public
  backend-neutral `UiDrawData` contract. `RenderSurface` records those indexed draws directly into
  its acquired native GPU image. The application retains target ownership. The public-RHI overload
  remains the deterministic headless draw-contract path.
- The public-RHI `Render` path lazily retains one pipeline, an atlas-sized validation font-texture
  allocation, and geometrically grown vertex/index upload buffers. Repeated frames reuse those
  resources.
  `ReleaseRenderer` waits for the device before destroying them and must run before that device is
  destroyed. The path applies framebuffer-scaled clip rectangles and preserves ImGui index and
  vertex offsets. The native `RenderSurface` path owns an equivalent completion-protected cache.
  The host tracks its last native UI resource domain as a value, never as a retained surface pointer.
  Changing owners invalidates the upload acknowledgement and sends the atlas to the new domain even
  at unchanged DPI. Resize/move within a domain retains the upload; dead domains reject rendering.
  `editor.native_surface_lifetime` covers native replacement, move, DPI round trips, steady-buffer
  reuse, resize, and teardown. Linux runs it on Xvfb with strict validation; Windows/DX12 and
  macOS/Metal use the native host when available. An unsupported Metal runner is explicitly skipped
  and cannot supply native/physical acceptance evidence.
- Both renderers advertise and preserve base-vertex offsets, allowing a 16-bit-index draw list
  to exceed 65,535 vertices through ImGui's command-local index ranges. The public-RHI renderer
  restores pipeline and current-list buffer bindings on reset-render-state callbacks; subsequent
  draws restore their texture and scissor. Reset callbacks are no-ops in the native flattened
  packet because RenderUi owns all encoder state and no external callback can modify it.
  Application draw callbacks have no backend-neutral encoder contract and are unsupported.
  Both paths preflight every list, including lists containing only callbacks, and reject the
  complete packet before resource/metric/encoder changes or callback invocation. Public-RHI
  Render returns zero; native Render returns InvalidDescriptor. Callback payloads are never run.
- The public RHI upload ring skips buffers undergoing relocation and prefers completed slots.
  Render returns zero if the target or a required texture belongs to a moving allocation. Poll GPU maintenance
  before retrying. Buffer growth first allocates a replacement. Under budget pressure it
  retries at the exact size, then releases completed spare slots before a final attempt.
  A failed allocation preserves the selected buffer and its capacity. The ring advances
  only after submission. A new font atlas replaces the old one only after successful upload.
  Retirement follows the last submission using the previous atlas. Failed cleanup retains
  unreleased handles for retry. The native RenderSurface owns separate upload storage.
- Public-RHI user texture registrations borrow the caller's texture/device. Unregister prevents
  future bindings; wait for the last GPU use before destroying that texture. Release the renderer
  before destroying its device. IDs are scoped to
  the host State, with monotonically assigned 32-bit generations that survive renderer release
  and device replacement. Exhaustion returns zero instead of reusing an old generation. Renderer
  release invalidates every registration; stale IDs keep the diagnostic font fallback and cannot
  unregister a later texture. `editor.imgui_contract` covers release, repeated cache reset,
  device replacement, stale draw fallback, and rejection metrics.
- `RegisterNativeTexture` copies tightly packed linear RGBA8 pixels for the native `RenderSurface`
  renderer, without exposing its device. Each image is at most 1024x1024; the host permits 64 live
  images and 16 MiB of retained pixels. The font has a separate upload: a full resend after a
  DPI/domain change can submit 65 images, including on Metal. Invalid sizes, exhausted
  slots/bytes/generations return zero.
  IDs share the host's monotonic generation namespace with public-RHI registrations, but each
  renderer accepts only its own registrations. Stale/foreign IDs use the diagnostic font fallback
  and increment host rejection metrics. Register on the owner thread before native Render,
  including during frame assembly. Unregister after prior submission and before the next BeginFrame,
  or after drawing is stopped/discarded. It must not invalidate a pending draw packet.
  Unregister frees the CPU copy immediately and prevents future bindings. A bounded GPU cache slot
  remains until reuse or surface drain; replacing it retires the old resource behind completion.
  One host drives a surface's UI namespace. New domains resend all live images; resize/move and
  font DPI changes preserve immutable image uploads. Uploads are acknowledged only on successful
  recording. Public-RHI renderer release does not invalidate native registrations.
  `editor.native_surface_lifetime` covers copied caller data, stale fallback, owner/DPI/resize,
  byte/slot limits, and over 4096 native uploads with no rejected backend texture bindings.
- DPI is quantized to 100%, 125%, 150%, or 200%. Crossing a bucket rebuilds the font atlas at that
  pixel density, publishes the framebuffer scale, and derives the theme anew rather than
  cumulatively scaling an existing style.
- `UpdateImeCandidate` borrows the active `RenderSurface` only for the current ImGui frame;
  `EndFrame` clears that borrow. The platform callback converts logical cursor coordinates to
  rounded client pixels with the current DPI scale and ignores hidden candidates.
- Dear ImGui's global ini file remains disabled. `SaveLayout` and `LoadLayout` provide an explicit
  in-memory round trip. `ProjectWorkspace` stores that payload with an explicit schema under the
  project `.nexora` directory. The legacy schema 0 payload is read and rewritten as schema 1 on the
  next save; malformed or unsupported payloads are rejected and replaced only by a normal save.
  After a layout is loaded, persistent shell panels use `NoFocusOnAppearing`: their first submission
  does not replace its dock selection, and pending default Scene/Content selection is cleared.
  New layouts retain normal appearing-panel focus. Explicit pointer, keyboard, menu and Play focus
  requests still work.
  `editor.layout_restart` destroys and recreates the context, verifies Hierarchy/Project and
  Scene/Game selections, exact floating Content geometry and byte-identical saves over three restarts
  at 100/125/150/200% DPI, then checks explicit tab focus. This is portable UI evidence; physical
  docking/input acceptance remains separate. Test-only observation definitions are consistently
  guarded, and the desktop CI matrix rebuilds the real graphical Editor with `BUILD_TESTING=OFF`.
- Recovery is prompted once per discovered journal. Failed recover/discard operations keep the
  modal open and expose the data-layer error instead of silently dismissing it.
  The host owns a copied project UUID/root identity for this UI. Drawing or directly applying a
  choice against another scope cancels the old popup, activation, error and unconsumed result.
  Held mouse/keyboard activation and queued activation events must drain through a neutral frame
  before the new prompt accepts an action. Missing journals close stale prompts; a successful
  same-scope result remains available exactly once through `TakeRecoveryChoice`.

## Bounded host-font coverage

The host merges supported scalable outlines from bounded installed or configured sources into
its DPI atlas. The pinned Dear ImGui draw implementation is compiled once; no Fontconfig,
subprocess font lookup, FreeType, OTS, new OS font framework or third-party bundled font is used.
The fixed profile unions pinned SimplifiedCommon, 5401 generated Traditional common scalars,
Bopomofo/punctuation and U+1F600/U+1F642: 7182 unique scalars, below a hard 8192 limit. Profile
inclusion requests coverage; actual missing members are retained from `FindGlyphNoFallback`.
The generated Traditional set still requires its conditional Windows CP950 exact-set comparison.

`NEXORA_EDITOR_FONT_PATHS` precedes bounded host defaults (colon-separated on POSIX;
semicolon-separated on Windows). Native Unicode filesystem reads own the source data. Windows
host-default system fonts use owned read-only file mappings instead of eagerly copying each
whole TTC before inspection. The opened file's size must match the bounded admission size;
in-place writes/truncation are excluded for the mapping lifetime. Delete sharing permits atomic
replacement/retirement while the old mapped object remains valid. The plan retains the file,
mapping and view through every DPI rebuild, and releases them together. A mapping/open/size failure
rejects that candidate through the existing fallback policy. Explicit configured/test sources
retain owning byte copies by default, including their existing source-removal behavior; POSIX
reads are unchanged. The pinned ImGui still makes its own admitted per-atlas input copies.
The 64 MiB source cap counts logical mapped bytes as well as copied bytes, not just heap storage. The
ordinary process plan is cached on first use; restart to change configuration. Linux/macOS use
finite installed-font locations. Noto CJK TTC selection checks the TC family name and actual
outline coverage, instead of assuming face 0 or treating an index as evidence. A TTC's 10 faces
are distinct from the cap of 4 admitted faces. Windows optionally tries `seguiemj.ttf` before
`seguisym.ttf` through the same outline policy; Windows runtime and sample availability remain
unverified. Color tables alone do not add color-glyph support.

Supported source paths use TrueType `glyf` or CFF1/Type2. Bitmap/color/SVG-only sources without
usable scalable outlines are rejected. Container/table/cmap, simple and compound glyph payloads,
compound depth, CFF index/dictionary/private subroutines and selected charstring bounds are
checked before the pinned rasterizer. This compatibility preflight assumes trusted host or
configured sources; it is not a general hostile-font sanitizer or universal OpenType support.
Mapped blanks may have positive advance without ink. Visible emoji samples require actual
outline/raster coverage, and their absence is reported rather than inferred from stored Unicode.

Limits are independent: 16 candidate paths, 4 admitted faces, 32 MiB per file, 64 MiB admitted
source bytes and 8192 requested scalars. Conservative packing admission precedes Build; the
completed atlas must fit 4096×4096 and one RGBA upload at most 64 MiB. A failed or oversized atlas
is replaced with the ordinary Latin-only fallback before native upload. The source cache,
per-atlas ImGui font-data copies, temporary work, Alpha8/RGBA pixels, GPU and retired resources
can coexist: **64 MiB is not a total peak-memory guarantee**. Plans retain owned data/ranges
across DPI builds, and the existing generation, upload-domain and completion-retirement paths
remain in use.

`NEXORA_EDITOR_FONT_DIAGNOSTICS=1` enables ordinary-host stderr profile/missing counts,
U+1F600/U+1F642 availability, fallback, source bytes, atlas extent and separate probe/build
microseconds. Private getters add copied family/face identities and actual raster observations;
there is no new GUI font-selection/status flow.

Coverage subtraction uses actual `FindGlyphNoFallback` results from a process-once independent
default atlas; it does not assume every scalar in U+0020–U+00FF exists. Reported probe timing
includes the first baseline-atlas build.

With `NEXORA_EDITOR_FONT_DIAGNOSTICS` enabled, font preparation also flushes bounded stage
checkpoints for profile/default coverage, the installed-plan cache lock, candidate reads,
face inspection, outline probes and atlas construction. They contain candidate/face indices
and monotonic timestamps, never font paths or family names. The Windows startup integration
gate enables these diagnostics to retain the last reached stage on its original deadline;
the diagnostic does not change glyph admission, fallback, atlas limits or readiness policy.

`editor.font_glyphs` passed in 0.21 s after baseline correction. Its original geometric
TrueType/CFF fixtures exercise real non-fallback lookup, ink/UV, missing glyphs, DPI round trips,
owned memory and Unicode paths, TC face selection, recognized-invalid/bitmap rejection and
bounds. A synthetic U+0080 alias checks a baseline coverage hole, and actual cropped ASCII raster
hashes remain unchanged at every tested DPI; this control-code fixture promises no general
control-font support. This is pipeline evidence, not readable Chinese/emoji typography. A fresh Linux default
source run selected Noto Sans CJK TC face 3 and DejaVu Sans: profile 7182, missing 54, with actual
ink for A, 中 and U+1F600; U+1F642 remains missing. Bitmap-only Noto Color Emoji does not close
that gap. An initial diagnostic with explicitly configured official OFL Noto Emoji observed
U+1F642 ink and 53 remaining profile misses; this adds neither a bundled font nor color-glyph
support. Baseline-corrected diagnostics repeated these sample/missing results; the complete Linux gate passes 366/366 with zero skips in 1570.09 s.
The complete missing categories, provenance, timings, source hashes and native results are recorded in [glyph evidence](../../Tools/Build/evidence/EditorEDM0-GlyphCoverage-Linux-2026-10-22.md).
Windows/macOS runtime, real readability and installed-IME/physical-display acceptance remain open.
Shipping excludes Editor and cannot verify font linkage; the additional Monolithic Development
font build/test passes and verifies static Dear ImGui ownership. Native preview passes in 43.14 s
under its unchanged 45 s deadline; physical display and installed IME acceptance remain open.

## Threading and errors

All methods are serialized and run on the Window owner thread. Project access/upgrade state is a
snapshot borrowed from Editor Core; read-only state disables project-owned writes in the data layer,
not merely in widgets. Content mutation errors remain on the session and are shown in the panel; the
UI does not optimistically update around a failed filesystem transaction. Display dimensions are
clamped to at least one logical unit and frame deltas to at least 0.0001 seconds; nonfinite inputs
use those same lower bounds, keeping NaN/infinity out of ImGui frame state. The Window abstraction
owns native IME
candidate-window positioning; unsupported hosts report that result explicitly. Target-host visual
acceptance remains a release-runner responsibility. The Xvfb acceptance launches without a project,
drives create and read-only open through keyboard navigation, and verifies the resulting descriptor
and active access mode in a real process. Physical-display and Windows workflow acceptance remain
ED-M1 work.

Window backends normalize navigation, editing, punctuation, keypad, function, alphanumeric, and
left/right modifier keys before events reach the host. Each key event carries the complete
Control/Shift/Alt/Super snapshot, which the host publishes through Dear ImGui's modifier events.
Dear ImGui keyboard navigation is enabled so the recovery modal and shell remain operable without
a pointer; OS-level multi-viewport creation stays disabled.

## Accessibility direction

The stable `ProductShell` panel and command IDs are the semantic source for a future secondary
accessibility tree. Widget labels use those stable IDs and never become the data-model identity.
Dear ImGui does not provide a native accessibility tree, so keyboard traversal and screen-reader
bridges remain ED-M7 work; plugins must not inspect the ImGui widget tree to supply semantics.
The concrete [ED-M0 to ED-M7 handoff](../../Roadmap/en/Editor_Accessibility_Handoff.md) inventories
current identities and the missing roles/actions/values, scope, focus, failures, live regions and
platform options. It introduces no semantic API, adapter or dependency and does not certify access.

## Hierarchy keyboard navigation

Focused Up/Down and Home/End select the complete visible tree or filtered flat row set, with
held-key repeat and endpoint clamping. Shift extends/shrinks an inclusive range around the
selection anchor; Shift pointer selection shares that anchor and moves the keyboard cursor.
Collapsed descendants are skipped. Without a visible selection, Down/Home start at the first row
and Up/End at the last. Empty rows preserve selection. The clipper includes and scrolls the chosen
endpoint even when it was previously clipped.

In the unfiltered tree, plain Right expands a closed parent, then enters its first child on a
subsequent press. Left collapses an expanded parent, otherwise selects its visible parent; roots
and leaves clamp. Filtering presents a flat list and disables these tree actions. Ctrl/Alt/Super
navigation variants and Shift Left/Right do not change the owning selection through these routes.
Read-only projects retain selection and expansion; neither authors the World or consumes history.

Text input, another panel, application blur, Game capture, active/pending scene gestures, a held
pointer, drag payloads, Rename and blocking modals prevent these commands. Selection changes
cancel abandoned Inspector drafts. State owns generation-keyed values, never retained node/name
borrows. Document/filter changes clear cursor/anchor; every operation rechecks visible membership
and the cursor's current selection. Invalid/hidden anchors rebase to the initial visible cursor.
Clearing selection or Ctrl/Cmd+A clears the cursor. Expansion updates the same frame's row snapshot.
Real 1x/2x and macOS-modifier event tests cover ranges, clipped reveal, nested traversal, repeat,
read-only history, filter/reload/detach boundaries, Rename and ownership gates, including a real
Hierarchy drag and a same-frame native Scene release. Screen-reader bridging and physical-host accessibility acceptance remain open.

## Scene and Hierarchy authoring access

An attached workspace must be writable before Scene/Hierarchy authoring. Read-only projects retain
filtering, selection, Copy, camera navigation and isolated Play; create, rename, reparent/reorder,
delete, Cut/Paste/Duplicate, Undo/Redo, Save requests and gizmo/overview drag commits are blocked.
Recovery, Play review and close confirmation share the same mutation gate. Queued Hierarchy writes
and rename targets are discarded while blocked; interrupted overview/native gestures cancel before
synthetic or physical release and cannot revive when access returns. The Scene panel identifies
read-only projects. Hosts without an attached workspace keep their portable authoring behavior.
Escape explicitly reports Cancel and closes the unsaved-scene modal; subsequent editing and Save
resume through the normal gate instead of bypassing an open modal.

## Camera and Light Inspector

Camera and Light sections support single and mixed multi-selection. Camera edits vertical field of
view and clipping planes; Light edits finite, nonnegative intensity. Enter commits through one
`SceneDocument::SetCameras` or `SetLights` batch; rejected input leaves the scene unchanged.
Controls disable during read-only, recovery, Play review and close confirmation. Both active drafts
and pending requests are abandoned on these gates, application focus loss, empty selection, Inspector
collapse and Play inspection. Widget IDs include a shared cancellation generation, so returning to
the same selection cannot revive ImGui's old input buffer. Requests recheck the current selection and
cancel prospective Scene gestures before mutation. Numeric formatting is locale independent; mixed
values, Undo/Redo and committed-only scene persistence retain the existing contract.

## Inspector component values and reset

The Editor Inspector exposes Copy values / Paste values / Reset through one gear menu on each
Transform, Camera and Light heading. Matching copied values highlight that heading's gear; feedback
lives in its tooltip and popup rather than a permanent Inspector row. Popup identity follows the
document selection independently of draft cancellation generations. Opening a menu cancels drafts
and prospective Scene gestures before subsequent fields render; dismissal preserves scene/history.
Focus/access/modal gates close a previously open menu before its actions can run.
Copy requires one live selected entity with that component and snapshots committed numeric values,
including authored Euler turns; it discards unsubmitted drafts and works in read-only workspaces.
One host-owned typed payload survives selection, source edits/deletion and document/workspace
changes until replaced by another successful Copy or host destruction. It retains no source keys
or borrowed World storage, and does not replace entity Copy/Cut/Paste or the OS text clipboard.
Paste requires matching copied type, normal authoring interaction and workspace write access.
Transform Paste applies local TRS/Euler to the whole selection; Camera/Light Paste updates existing
components only. An all-absent selection disables Paste. Every changed batch is one atomic Undo;
no-ops retain Redo. Copy and Paste cancel Inspector drafts and prospective Scene gestures and clear
active input before acting, so Enter cannot submit abandoned text. Multi-selection/absent Copy is
disabled and leaves the previous payload intact. Play inspection has no component-value controls.
The host does not persist this clipboard or perform source IO while copying/pasting values.

Reset Transform restores local identity position/rotation/scale and zero authored Euler revolutions
for the displayed selection, including hidden stale hints. Reset Camera and Reset Light restore existing components to their
Runtime defaults without adding missing components; controls disable when all targets lack that
component. Each changed selection resets atomically as one Undo/Redo step; already-default clicks
retain Redo. Parent, selection, names, opaque payloads and unrelated components remain intact.
Reset abandons active/pending Inspector drafts and prospective Scene gestures before mutation.
Read-only/recovery/Play-review/close gates apply. Committed defaults survive Save/Reload; 1x/2x real
pointer/keyboard tests cover multi-selection, mixed presence, abandoned drafts, Undo and access gates.
Complete reflected component editing remains open.

## Inspector Position and Scale input

Position/Scale fields keep bounded text drafts; typing never writes SceneDocument or Undo history.
Mixed values show an empty field with a Mixed hint. Enter parses one finite double and applies only
that field to fresh per-entity transforms in one generation-checked `SetTransforms` transaction.
Rotation and unrelated fields, including changes made while typing, remain intact. Zero scale rejects
the batch; negative scale is valid. Full-precision, locale-independent formatting and scientific input
avoid silent decimal truncation. Equal-value Enter produces no request and preserves Redo.

Escape or leaving the field abandons unsubmitted input. Selection/document changes, application focus
loss, leaving Editor inspection for Play, and hiding the Inspector invalidate drafts; a later Enter
cannot revive them. Read-only/recovery/Play-review/close confirmation disable Position/Scale/Euler
controls and discard pending transform/rotation requests. Close-modal state is queried in the root
scope that opens it, so its later frames retain the same gate. Accepted Transform/Euler requests check
current selection and access, then cancel prospective Scene gestures before mutation. UI drafts never
participate in scene persistence; Save stores committed values.

## Inspector rotation

Local rotation is presented in degrees using extrinsic Z-X-Y composition (`qY * qX * qZ`).
Typing does not mutate the document; Enter validates a finite angle and commits one generation-safe
`SceneDocument::SetEulerField` transaction. Multi-selection applies only that axis, retaining each
target's other angles, position and scale. Invalid or stale input rejects the complete batch.

Euler hints belong to `SceneDocument`; the host retains only current-selection display samples and
active text buffers. Hints retain authored revolutions (for example, 450 degrees), treat `q` and `-q`
as the same rotation, survive selection changes and document save/reload, and participate in undo
including edits that produce the same quaternion. External rotation changes use canonical angles
and stale hints are omitted from saves. Scene format version 2 stores hints in the Editor layer;
version 1 remains readable. At gimbal lock the
canonical display sets Z to zero and folds the combined rotation into Y. Partial numeric text is
retained only while its field is active; Escape or leaving the field abandons unsubmitted input.

The application now obtains prospective world poses from `SceneDocument::PreviewSelectionGizmo`
for Move, Rotate, and Scale. Preview and release share the validated root edits and Runtime hierarchy
composition, so transformed descendants match the committed poses. Escape drops the snapshot without
writing the document or changing Undo/Redo history.

The native canvas offers Center pivot (Z; P alias). Pivot rotates/scales each selected root in place;
Center places handles at the mean selected-root origin and rotates/scales root offsets around that
point. Selected descendants do not weight the center twice, and local axes follow the first selected
root rotation. Tool, axes, pivot, and camera controls stay fixed during a left-button gesture.

Scene gestures cancel before focus loss synthesizes input releases, before Undo/Redo, root creation,
Paste or Duplicate shortcuts, and when the document generation changes, the canvas is hidden,
recovery is active, or preview mode changes. These cancellation paths drop prospective state; a later
mouse release cannot commit the abandoned gesture. The X/Z overview shares the focus/history
cancellation behavior. Save during a drag waits for the gesture to commit or cancel, then serializes committed scene content.
This retains the request when ImGui processes a queued release in a later frame than Ctrl+S.

The Xvfb workflows issue Undo once per gesture and retry only Save until the expected committed
scene bytes appear, with a bounded deadline. This accommodates queued event delivery on a loaded
host while retaining the one-step Undo assertion; failures report both actual and expected bytes.

### Mesh asset assignment

The Inspector offers imported OBJ assets from the current project in its Mesh Renderer selector
for single or multiple selections and can remove components from the whole selection. Different mesh
IDs or mixed component presence show Mixed; differing materials do not mix the mesh label. It borrows
the application-owned MeshAssetCatalog and ProjectContentSession for the frame; a queued edit owns
all entity/document keys, the asset UUID and project generation. Selection changes reject abandoned requests; every target validates before
a single atomic Undo transaction. Publication checks both the live content item and catalog, preserving
each existing material reference when replacing meshes and adding a default component only where
absent. Read-only projects and recovery disable edits.
Missing/unresolved mesh references are retained and displayed honestly. Each accepted edit uses
SceneDocument Undo/Redo and cancels prospective scene gestures before mutation. The application
publishes the CPU catalog after project activation. The application now submits resolved OBJ
geometry through native Presentation batches; OBJ geometry reimport publishes atomically through the live content model.

OBJ reimport now publishes an owning geometry payload together with the artifact hash, after its
source/project/dependency revisions and live geometry budget pass validation. The application
refreshes its CPU catalog when the live Content Browser revision changes, before drawing native
geometry. Failed/cancelled/stale results keep the prior mesh; rename/move Undo keeps a newer
published geometry and delete/Undo removes/restores live resolution. UI borrows snapshots for the
frame and performs no mesh source IO while rendering or picking.

Play inspection uses one owning Runtime snapshot per UI frame. Selecting a Game entity switches
Inspector to read-only Play mode: local/world transforms, parent/scene state, Camera/Light payloads,
and full 64-bit mesh/material shader IDs are displayed as text. Editor mode remains available;
Play selection never changes the scene document's selection. Missing entities clear the inspected ID,
and Stop returns Inspector to Editor mode. Pause reasons and callback failure counts are visible in
Game. Fixed and per-frame gameplay callback failures share RuntimeFailure pause/input-release policy;
native debugger attachment and generic reflected component inspection remain open.

The application loads the bounded project gameplay setting without loading the module. Explicit
`--gameplay-library` values, including an empty value, override it. Normal shutdown saves only for a
writable project without a recovery journal; unchanged invalid settings are preserved. The UI setter
accepts the project generation so a restored setting survives that generation's first draw.

The initial Profiler Export CSV action saves `.nexora/frame-processing.csv` through ProjectWorkspace's
writer lease and atomic replacement. The application passes completed Editor frame samples after UI
commands and before adding the current frame; the call borrows them synchronously, retaining only
serialized CSV data. `cpu_ms` at this call is Editor frame processing wall time after BeginFrame and
before Present, not whole-frame CPU utilization. CSV uses locale-independent full double precision,
columns `frame,frame_processing_wall_ms,older_frames_dropped,gpu_ms,memory_bytes`, and empty GPU/memory
cells because this wall-time format excludes live RSS observations. Export requires 1-600 strictly increasing nonzero
frame IDs with finite nonnegative wall times. Empty/invalid/read-only/recovery exports fail without
replacing the last good file. UI emits a one-shot request, disables export without samples/write
access or during recovery/close confirmation, and shows the application's result; UI never writes a
file itself. Arbitrary capture import remains open; native GPU and process-memory traces use separate schemas.

Export JSON emits an independent one-shot request consumed through `TakeProfileJsonExportRequest`;
the CSV request API retains its behavior. Both buttons share empty-sample, write-access and modal
gates. The application writes schema-1 `.nexora/frame-processing.json` through ProjectWorkspace and
reports success/failure in the same status area. JSON identifies measurement source/scope, project,
units and sample count; uint64 frame/drop values are decimal strings and unmeasured GPU/memory are
explicitly unavailable/null. The UI does not serialize/write files or retain sample borrows.

Game Apply Changes is an explicit transform-only review. Opening it emits Pause when needed and
releases Game input. The modal owns original/Editor/Play transforms and session/document/entity
generations, clips visible diff rows, blocks authoring/Play shortcuts, and supports Cancel/Escape
while retaining paused Play. Confirm emits an owning one-shot request. Application write/recovery
checks precede `ApplyReviewedPlayTransforms`, which requires paused Play and exact current review
identity/values. Reparenting, Editor edits, reload, new Play sessions, missing/recreated entities,
and entities outside the current SceneDocument reject the entire batch. Success is one atomic,
undoable `SceneDocument::SetTransforms` operation, preserving metadata/selection. Only then does the
application unload the gameplay module before Stop(Discard); component and entity changes remain
isolated. Failure leaves Play paused and reports the reason. Default Stop/F5 always discards.
Portable PlaySession's own Stop(Transforms)/applied_transforms counters are a separate Runtime path;
graphical apply uses document Undo ownership and Console diagnostics instead.

The Play review modal constrains its dimensions to the logical main viewport and scales its child
region to available space, keeping confirmation reachable in a 640x360 logical viewport at 200% DPI.
Pose values use full double precision with horizontal scrolling. UI tests exercise layout and
client-pixel button routing; target-host native DPI evidence remains a separate acceptance gate.

Pointer events arrive in native client pixels. `SetDisplay` supplies logical dimensions and the
actual frame scale before `ProcessEvents`; conversion uses that scale once, independently of the
font DPI bucket. The host retains an owning integer coordinate pair and reprojects it when scale
changes, even without a mouse-move event. Focus loss clears the pair. Scale changes cancel pending
Scene gestures before synthetic pointer motion can commit a source edit. Invalid nonfinite scales
fall back to 100%, finite scales clamp to the existing 25% minimum. DpiChanged events update the
same path in event order. ImGui floors its consumed logical mouse position during NewFrame.
No scene input normalization changes Window/RenderSurface's native coordinate snapshots.

The Inspector groups missing-plugin components in a clipped read-only child region with horizontal
scrolling. Each row names its entity, component name, full-width type ID, exact byte count and up to
64 hex preview bytes; empty/truncated payloads are explicit. It never interprets bytes as editable
properties and exposes no remove/write controls. Multi-selection shows per-entity rows; snapshots
are owning and bounded, cleared when selection/Inspector mode changes. Missing plugins preserve data
through SceneDocument save/reload and Undo. Restoring/loading a plugin and reflected editing remain
separate work; the UI does not execute preserved bytes.

Camera and Light Inspector controls support mixed multi-selection presence and values. The first
click on mixed presence enables the component for all selected entities, preserving present values
and adding defaults only where missing; disabling removes all in one undoable transaction. Fields
require presence on the whole selection. Camera FOV/near/far and Light intensity use generation-keyed
owning text drafts and commit only on Enter. Typing, Escape, focus loss or selection changes do not
write a partially parsed value. The entered field applies to every selected entity while retaining
its unrelated fields. Finite/clip/intensity and stale/duplicate validation is all-or-nothing; UI
requests also check project write/recovery access. InputText drafts avoid unsupported EnterReturnsTrue
flags on ImGui numeric widgets. Full generic reflected component editors remain separate work.

## Game preview camera selection

Game camera selection is preview-only and stores an entity ID scoped to the PlaySession generation.
The clipped chooser offers Automatic and renderable cameras in active scenes, using owning snapshot
IDs and a temporary Runtime CameraView validation on the serialized authoring thread. Read-only
projects can choose previews; recovery/Play-review/close modals disable the chooser. It does not
change World components, SceneDocument selection, Undo history or project persistence. Missing,
inactive or unrenderable choices return to Automatic, and Stop/new Start clear the choice and popup.
`GameCameraSelection()` returns zero for Automatic. The application passes that value into frame
preparation after commands/ticks, where current scene lifecycle and CameraView are rechecked; stale
snapshots cannot retain a removed camera or draw an unloading scene. Automatic remains ordered by
entity ID. No borrowed World data survives frame preparation.

## Scene Select all

Focused Scene Ctrl+A and Select all change selection without changing World, dirty state,
clipboard or authoring history. Overview selects its scene nodes through current NodeKeys in
node order; empty scenes clear selection. Native input emits one owning project/document token.
`TakeNativeSceneSelectAllRequest` consumes it once in its issuing GUI frame and rejects changed
scope, unavailable preview, focus loss and newly blocking dialogs. BeginFrame and gesture
cancellation discard unapplied requests. No source IO or GPU ownership is added.

After widgets the application revalidates the current SceneFileSession token and selects the same
bounded candidates used by drawing/picking, including mesh upload/proxy fallback. It borrows those
numeric records only during the synchronous selection call. Hidden/locked candidates are omitted;
current NodeKeys validate every remaining target before one selection update. Stale, malformed,
duplicate or oversized packets preserve selection. An empty eligible set clears it. The existing
3,999-candidate budget means invisible submission tails are not selected by native Ctrl+A.

Read-only selection works. Other panels/text input, blocking modals, unavailable native preview,
held mouse buttons and active/pending drag commits cannot invoke the action. Native same-frame
framing waits for a later input rather than using pre-selection bounds. Buttons do not poll Nodes()
every idle frame. Real 1x/2x tests cover native/overview and button/key parity, one-shot/stale packets,
4,001-node limits, unknown bytes, clipboard and Redo retention. Linux Xvfb verifies both submitted
proxy/OBJ roots become selected after Ctrl+A and remain pickable. Full Scene View and target-host
acceptance remain open.

## Native Move planes

Move draws paired-color XY, XZ and YZ plane handles beside the existing single-axis handles.
`SceneMovePlanes.h` builds owning numeric boxes for the same native drawing and exact/padded picking.
Global planes follow world axes; Local planes follow the first selected node's world rotation.
Pivot/Center uses the existing selection frame. A plane hit keeps selection and captures its two
orthonormal axes as numeric values; Ctrl picking cannot start a plane gesture. Shift on an explicit
plane keeps that plane rather than switching the free drag to Y. Scale and Rotate keep their own handles.

Start/current rays intersect the captured plane at the gizmo origin; both preview and release call
the same `MovePlaneDelta`, snapping each plane coordinate in world-unit steps before forming one
world delta. Nonfinite/degenerate/parallel/behind/distant rays reject the move. The existing bounded
candidate submission, one selected-root transaction, parent conversion and descendant preview stay
in use. Escape/focus/modal cancellation leaves committed World untouched. The private helper retains
no World, document, plugin or GPU borrow and performs no IO. No Runtime or public GUI ABI changes.

Contract tests cover every Global/rotated Local plane, shared drawn/pick boxes, snapping, invalid rays,
nonuniform/mirrored parents, selected descendants, opaque bytes, preview/Redo retention and one-step Undo.
Linux Xvfb drives all six plane gestures on proxy/OBJ roots, including Shift, Escape and saved transforms,
after Scale/Rotate regression checks. Complete gizmo and physical target-host acceptance remain open.

## Native gizmo mode shortcuts

X toggles the native Scene's existing Global/Local axes; Scale always retains Local axes. Z/P toggles
Pivot/Center. These host-owned settings and Q/W/E/R work across Editor panels with application focus
when no text/item edit, modifier, modal, Game capture or gesture owns input. Initial Scene-click
keys resolve before picking/drag setup; ordinary global keys resolve at EndFrame after auxiliary
windows establish ownership. Home requires Scene navigation ownership; P after Home needs no
pointer movement. Read-only projects retain mode navigation.
World, selection, dirty state and Undo/Redo are unchanged; no IO, plugin or GPU contract changes.
Real 1x/2x input tests cover same-frame mode/click, modifier/focus/text/modal gates, Scale constraints
and retained Redo. Linux Xvfb verifies Home/P followed by center scale/rotate/move on proxy and OBJ
roots, with one-step Undo and saved transforms. Complete gizmo and target-host acceptance remain open.

## Native Scene selection tool

Select (toolbar) retains ordinary and Ctrl/Shift-toggle native picking without creating a transform drag,
preview or release request. Move/Rotate/Scale remain W/E/R; existing enum values are retained and
Select (3) and Hand (4) are appended. The application submits and picks no transform handles for Select, so handles
cannot intercept an entity hit. Tool changes only affect the host-owned view state, preserving
selection, World, dirty state and authoring history. Read-only projects can choose tools and pick.

Keyboard tool selection is global across Editor panels with application focus, no active
text/item edit, no Game capture and no blocking modal or gesture. Same-frame tool/canvas clicks
also resolve from Scene hover without ImGui navigation masking, including after Home. Keyboard requests
resolve before click/drag setup in the same frame. Active and pending native drag commits block tool
changes; toolbar buttons share these guards. No plugin callbacks, IO or GPU ownership is added.
Real 1x/2x input tests cover Q/click batching, Ctrl picking, toolbar parity, Home/navigation, active
and released gestures, read-only, panel/focus/modal/text gates and retained Redo. Linux Xvfb covers
proxy and authored OBJ picking, hidden handles, unchanged saved bytes after a Select drag, and
switching back to transform gestures. Complete Scene View and target-hardware acceptance remain open.

## Frame all Scene view

Focused Scene Home and Frame all navigate without changing selection, World, dirty state, clipboard
or document history. Native input emits one owning project/document token. The application consumes
`TakeNativeSceneFrameAllRequest` after widgets, revalidates its current session, and supplies the same
bounded candidates used by native drawing/picking to `ApplyNativeSceneFrameAll`. Drawing and framing
share the 3,999-candidate budget, transform eligibility and actual upload/proxy fallback. Invisible
budget tails cannot pull the camera away. The GUI borrows only numeric bounds during that call;
application geometry remains CPU-owned. Intent applies once in its issuing GUI frame and is discarded
on BeginFrame, focus loss or gesture cancellation. Stale scope, empty/oversized/malformed packets and
invalid/out-of-range world bounds preserve every camera field. No source IO or GPU publication occurs.
The current clipped framebuffer aspect and narrower FOV retain the 2–100 distance limits. Overview
centers all entity world origins and fits the logical canvas with 24-pixel margins and 4–256 zoom.
Read-only navigation works. Other panels/text input, blocking modals and active or pending native drag
commits cannot invoke framing. The empty-scene button safely no-ops without polling `Nodes()` merely
to enable it. Real 1x/2x tests cover affine unions, empty selection/scene, parity, gates, release/Home,
retained World/Redo and one-shot/stale packets. A 4,001-node fixture excludes an invalid transform and
an invisible distant tail using the shared submission builder. Linux Xvfb verifies Home/pan/Home pixel
restoration for proxy and authored OBJ scenes. Full graphical Scene View acceptance remains open.

## Camera alignment from Scene view

With one enabled Camera selected, Use Scene view pose copies the stored native Scene orbit's eye
and right-handed -Z orientation (using the same +/-100,000 clamped X/Z center as the native preview) through `SceneDocument::AlignCameraToWorldPose`. Scene 3D must be
enabled and available. Lens/FOV/clipping, local scale and parent are retained; this is pose alignment,
so a different camera FOV still produces a different framing. Draft Inspector inputs and Scene
motions cancel before the one-step Undo transaction. Read-only/recovery/review/close gates disable
it, and multiple selections require choosing one camera. The core inverts every ancestor's local
TRS for exact positions under shear/mirrors; it rejects invalid/stale targets and preserves Redo
for equivalent world poses. Real UI clicks, Runtime camera matrices and save/reload verify the path.

## Add a content mesh to the Scene

Add mesh to Scene resolves exactly one selected content asset against the current project-generation
CPU mesh catalog. A writable workspace/content session with no recovery, review or close modal is
required. Missing/unresolved assets, non-mesh/multiple selections and stale catalogs disable the
operation. The action cancels Scene gestures/Inspector drafts, creates a named root at the overview
X/Z center (Y=0) or the enabled/available Scene 3D target (the same +/-100,000 X/Z clamp as preview), and selects it. It changes the Editor Scene,
not the isolated Play clone. `SceneDocument::CreateMesh` and Runtime's initialized creation record
one Undo, retaining the pose, component and stable identity on Redo. No source IO or GPU allocation
occurs inside the UI action. Save/Reload retains the existing mesh resource reference and metadata.

## Content mesh drag placement

Content rows publish an owning typed UUID/project-generation payload once at drag start; switching
projects cannot refresh an old drag into a new operation. Only the Scene canvas accepts placement.
The overview maps the logical pointer to X/Z with Y=0. Native Scene converts the pointer once to
its published physical viewport, builds a ray from the preview's clamped float orbit camera, and
intersects Y=0. Parallel/behind-camera, out-of-budget and out-of-projection ground points reject.
A tooltip reports the prospective point; hover performs no document mutation or source IO.
Delivery rechecks the current browser/catalog, workspace/content access and modal state, then shares
Add mesh to Scene's initialized creation/selection and one-step Undo path. Escape, focus loss,
blocking prompts or write-access loss discard the asset drag and active source, so a later held-button
release cannot revive it. Rejected deliveries retain Redo. Native geometry ghosts and mesh-surface
placement are deferred; the tooltip is the current placement preview.

## Multi-selection deletion

Hierarchy Delete and the hovered native Scene shortcut use the document's atomic selected-subtree
batch. All selected roots are one Undo entry, with descendant filtering, exact component/metadata
retention and prior selection restoration. Existing workspace/modal gates and gesture cancellation
apply to the whole selection; the UI retains no Runtime entity borrow across deletion or replay.

## Complete clipboard forests

The Hierarchy Copy/Paste/Duplicate controls and Ctrl+C/Ctrl+V/Ctrl+D shortcuts now share owning
complete-subtree capture and one initialized creation transaction. Copies retain component data,
child local poses, Euler hints and opaque bytes; one Undo restores prior selection, and Redo retains
initialized values and stable IDs. Existing read-only/modal/input-focus gates apply. The UI never
borrows live entity data across the operation, and Duplicate leaves the previous clipboard intact.


## Graphical Cut

The Hierarchy Cut button and Ctrl+X outside text input share the owning CutSelection workflow.
Writable workspace and recovery/Play-review/close-modal gates apply before clipboard mutation.
Cut cancels Scene gestures and Inspector drafts, clears selection, and shows a Paste/Undo status.
Paste and Duplicate also cancel pending drafts and show the Editor Inspector after successful
creation. One Cut Undo restores all selected subtrees; first successful Cut Paste keeps root names
with new IDs, and later Paste uses Copy naming. Clipboard state itself is not document history.
Fresh layouts dock Inspector on the right so a default floating Inspector cannot cover Hierarchy
buttons. Existing saved layouts retain their placement. Real key/pointer tests cover 1x/2x input,
workspace/modal/text-input rejection, replay, retained clipboard state and save/reload.

Game Apply Changes wraps to another row when its button does not fit, keeping the Play review
action reachable in a narrow dock after a DPI/extent change.


## Content mesh assignment by drag

The closed Inspector Mesh field accepts the owning Content UUID/project-generation payload.
Hover only shows an assignment tooltip; release captures the currently displayed generation-keyed
selection into the existing owning mesh request. The authoring thread rechecks selection, writable
workspace/content, modal/focus gates, browser membership and the current CPU mesh catalog before
one SetMeshRenderers batch. Existing material shader references survive; missing components are
added with default material data. Invalid/non-mesh/stale/canceled drops preserve history. Successful
delivery cancels Inspector drafts and Scene gestures. No source IO or GPU upload occurs in the drop
handler. The asset chooser remains available alongside drag assignment.


## Hierarchy Select All

Ctrl+A in the focused Hierarchy, outside text input and recovery/Play-review/close modals, selects
its complete visible row set through generation-keyed SceneDocument selection. The row set includes
clipped rows, follows the current filter and expansion, and excludes collapsed descendants when
unfiltered. An empty result clears selection. Read-only projects retain the action. It cancels
prospective Scene gestures and resets the range anchor to the first selected row; no World edit,
clipboard replacement or Undo/Redo consumption occurs. Inspector/text-input and other-panel focus
keep their own Ctrl+A behavior. Large-scene scale/soak acceptance remains open.


## Keyboard Rename and Unicode text

F2 in the focused Hierarchy starts Rename for one current selected entity outside text input. The
Rename button and double click share the same generation-keyed action. Opening cancels Scene
and Inspector drafts, focuses/selects the name, and routes editor.scene.rename. Enter commits one
metadata Undo; Escape cancels without consuming history. Rename is a blocking authoring modal:
Scene/Inspector writes, clipboard/Undo/Save/Play shortcuts and queued Hierarchy writes wait or are
discarded until it closes. Its own input/submit remains writable; external recovery/Play-review/close
modals and workspace write loss clear the target. Focus loss or stale entity/document generation
also cancels the draft, which cannot revive on restored access. Empty names remain retryable.

Dear ImGui and direct consumers share the PUBLIC IMGUI_USE_WCHAR32 definition. WindowEvent text
contains Unicode scalar values, so InputText must retain supplementary characters instead of
replacing values above U+FFFF. The host asserts the 32-bit text profile; UTF-8 Rename tests retain
CJK and U+1F642 through real input, metadata Undo/Redo and save/reload. Default font glyph coverage
and physical Windows IME acceptance are separate requirements and remain open. No public Window,
Editor or plugin wire ABI changes.

## Hierarchy Camera/Light creation

The Hierarchy plus icon opens contextual name and Empty/Camera/Light controls. Create root / Create child and
Ctrl+Shift+N capture the selected type and name in an owning request; the next frame rechecks
workspace/modal gates and the original scene generation / parent NodeKey before creating anything. Child creation starts at
identity local TRS under the current single selection; the new entity is selected and its parent
expanded. One Undo removes the fully initialized entity, and Redo retains its stable ID/name/defaults.
Selecting a type does not mutate the scene or history. Default names follow type changes; custom
names are preserved. Read-only/recovery/close and stale-parent requests cannot create entities.
Requests borrow no World/entity storage and perform no source IO. Complete reflected component
creation and target-host graphical acceptance remain open.

## Content asset Rename

Focused Content F2 opens Rename for one selected asset outside text input. Context Rename uses the
same owning UUID/project-generation/root/path draft, focuses/selects the complete UTF-8 filename,
and accepts Enter or Apply. Escape/Cancel abandons it; unchanged names close without consuming
Content Undo. Invalid names retain the modal, show the error and restore input focus for retry.
The 1024-byte buffer retains supplementary Unicode input without truncating a portable basename.
Rename blocks Scene/Inspector, File/Undo/clipboard/Play commands even with an inactive name field.
Application focus loss, write loss, hidden Content, external blocking modals, stale project generation,
root, missing asset or changed captured path cancels the draft. Access restoration cannot revive it.
Focus loss cancels immediately in event processing, including loss/regain without a renderable frame;
submitting the unchanged filename clears prior errors while preserving Content Undo.
Successful `ProjectContentSession::Rename` transacts source and sidecar with one Content Undo and
retains document history. Widgets keep no ContentItem/World borrows across frames. Real 1x/2x tests
cover Unicode, retry, cancellation, unchanged names, File/authoring gates and stale scopes; Linux
Xvfb drives F2/Enter followed by scene Save/Undo and restart. Physical IME/font coverage remains open.

## Scene file requests

The File menu and Ctrl+N/Ctrl+O/Ctrl+Shift+S drive New Scene/Open Scene/Save As outside text input;
Ctrl+S retains the ordinary save request. `SetSceneFileContext` copies a project/document token and
optional current relative path. Filename and dirty status appear in the menu bar. One modal collects
a project-relative UTF-8 path, Save/Discard/Cancel for unsaved content, or explicit Replace for an
existing destination. Untitled Save before New/Open collects a nested Save As path while retaining
the original intent. Untitled Save and Exit carries `close_after_save`; the application exits only
after successful persistence. A failed close save reopens Save As with the attempted path and error;
replacement approval resets when retrying a different filename. Bounded dialog width keeps wrapped
diagnostics and the path field usable on reopen. Cancel closes the file modal without mutating the
document.

Requests own all values and are consumed once with `TakeSceneFileRequest`; the application calls
`SceneFileSession` and may return a request through `RequestSceneOverwrite` or
`RequestSceneUnsavedChoice`. Opening the workflow cancels authoring gestures and uncommitted
Inspector drafts. File modals block authoring, clipboard/history, Play commands, and Game input.
Project/document token changes cancel both pending dialogs and emitted requests. Read-only projects
permit Open but disable New/Save/Save As; running Play disables New/Open. Recovery/close/apply dialogs
block new file actions. The application independently rechecks policy and token before I/O. These
operate on the active document; additive membership uses the separate copied tab requests. A native
OS picker remains open.

Ordinary Ctrl+S, Save before New/Open, and Save and Exit route an externally changed managed scene
through the same Replace/Cancel modal and show the owning conflict reason. Requests retain the
session's scalar overwrite confirmation; the application passes it back for exact disk revision
revalidation. A disk change while the modal is open reopens confirmation, retaining the New/Open
destination or close-after-save continuation. Cancel keeps both scene versions; successful persistence
alone permits continuation/exit. Replacement dialogs cancel gestures/Inspector drafts and obey the
existing project/document, read-only and recovery gates. The UI performs no source reads or writes.
Real ImGui control tests cover these continuations and stale/read-only rejection at 1x and 2x;
physical desktop crash/source-control-provider acceptance remains open.

The Content panel's Open scene button, focused Enter, scene-row double-click and context Open scene
copy the native asset path into that same owning file request. A single click only selects. Button/
Enter require one selected `.scene`; non-scene or multiple selections do not activate. Content Open
permits read-only access and follows the project/document, focus, Play and modal gates. It cancels
drafts/gestures and retains the selected destination through Save/Discard/Cancel without requesting
path text again. UI code performs no source IO or World replacement; the application consumes the
request after all panels and revalidates it through `SceneFileSession`.

Recovery presence means any occupied or uninspectable `.nexora/workspace.recovery` path, including
directories and valid/dangling leaf symlinks. Only verified absence permits existing recovery-gated
authoring/export/shutdown actions. Recovery rejects unsafe inputs without mutation. Explicit writer
discard removes one directory entry (never recursively); alias targets remain untouched, and a
nonempty directory remains pending after discard fails. Read-only observers cannot discard.

Profiler Import JSON emits `TakeProfileJsonImportRequest` independently of CSV and export requests.
The application owns synchronous workspace IO and publishes a validated owning static snapshot.
CSV/JSON share the imported plot and Clear imported; failed loads preserve it and live capture.
Project change/detach clears both import requests and the previous snapshot. Read-only projects may
import; recovery/close/modal/no-project states disable both controls. JSON validates current project
identity before publication; CSV carries no project provenance. GPU/memory remain unavailable.

Focused Content Ctrl+A (Cmd+A with macOS behavior) selects the complete current-folder query/type
results, including clipped rows; an empty result clears selection. Read-only projects may select.
Unmodified Delete submits the selected UUID batch to the existing project-local trash transaction,
with one Content Undo restoring sources, sidecars and selection. Prospective Scene/Inspector drafts
are cancelled before deletion. Text inputs, another panel, focus loss, drags, context/rename/file/
recovery/Play-review/close modals and Game capture block keyboard commands. Write controls, including
context Delete/Reimport and Content Undo, also respect workspace write/modal gates.

Focused Content Up/Down and Home/End select matching assets in sorted row order, with held-key
repeat and endpoint clamping. Shift extends or shrinks the inclusive interval around the retained
anchor; Shift-click shares the same model operation. Without a visible selection, Down/Home start
at the first row and Up/End at the last. Empty results leave selection unchanged. Navigation asks
the clipper to submit its endpoint and scrolls it into view. Read-only projects retain these
selection-only operations. Ctrl/Alt/Super variants are not claimed by these routes. Existing text,
focus, drag, Game capture and modal gates apply. Plain selection resets the anchor; Ctrl+A clears
cursor/anchor, and project/root/folder/revision or UI-filter changes invalidate retained navigation
state. Every use rechecks visible membership, including externally changed filters/selections.
State retains owning UUIDs and scope values; no ContentItem borrow crosses frames. Rename and
Delete continue to act on the resulting owning selection.

The existing asset clipper's Count and range queries now share the model's lazy immutable
visibility indices. An unchanged folder/query/type and asset path set avoids repeated full scans
and filename/type folding on each frame/range. Queries still resolve current model-owned items,
so artifact updates remain visible and copied models retain no foreign item pointers. Path/item
publication, Undo and actual view changes invalidate the projection; view selection and artifact-only
publication do not. Keyboard ranges, counts, ordering, drag payloads, selection and source/history
rules are unchanged. Cold projection, activation/other lookups and complete frame/memory/GPU budgets
remain separate; this is not constant-time acceptance for the entire Content panel.

Content folder rows contain only immediate children derived from indexed descendants of the
current folder; unrelated assets do not manufacture parent rows. Breadcrumbs and Alt+Up retain
explicit parent navigation. Folder rows use a separate fixed-height ImGui clipper before asset
rows: only visible and navigation-required ranges submit controls and drop targets, while the
logical folder count and full scroll extent remain intact. IDs still use project root, generation,
role and raw path bytes; a clipped row retains no path-position observation. The frame retains an
immutable `ChildFolderSnapshot`, so folder derivation/deduplication/sorting run only after model
path publication or folder change. Drag/drop may replace the model inside the row loop; the owning
snapshot keeps all remaining row paths valid. Activation lookup and other full-collection work
remain; this does not make the complete Content frame constant-time. Content folder rows participate
in Dear ImGui Tab navigation. Enter activates the focused folder,
while a single pointer click retains the existing inspection behavior and double-click opens it.
Focused Alt+Up moves to the preceding breadcrumb once per press, stopping at the Content root.
These operations work read-only, preserve asset selection/filter and mutation history, and reset
scroll on navigation. Folder entry suppresses the competing selected-scene Enter route. Keyboard
folder activation and parent navigation share text/focus/drag/modal/Game-capture gates; the folder
list is an owning frame snapshot and navigation is deferred until its iteration completes.
Real Tab/Enter and Alt+Up tests cover 1x/2x, macOS modifier behavior, root clamping, read-only,
text input, another panel, blur and a blocking close modal. A semantic screen-reader bridge and
full accessibility acceptance remain open.

## Game input binding drafts

The stopped Game panel opens an Editor-session input binding modal. Each action exposes Primary
and Alternate choices from the portable profile; movement choices exclude mouse buttons. Apply
validates and publishes the entire owning value, while duplicate controls retain the draft with
an error and preserve the applied profile. Cancel/Escape discards edits; Reset defaults edits only
the draft until Apply. Read-only projects permit these session-only settings. Changing/detaching
the project root/UUID resets the applied profile before the owner restores saved settings; scene
replacement and new Play sessions retain it.

The modal blocks authoring, File and Play requests and cancels Scene gestures/Inspector drafts.
Native blur, recovery, close/file/rename/Play-review prompts and externally started Play cancel
the draft; loss/regain without an intervening frame cannot revive it. Playing and Paused disable
editing. Fixed modal bounds and equal-width columns retain stable hit geometry at 1x/2x.
`GameInputBindings()` returns a copied profile; the application publishes it alongside each native
input batch, including deferred/zero-extent frames. No widgets read/write project settings or
retain World/input borrows. There is no OS key-capture dialog, device-specific persistence, gamepad/pointer
look/multiple-user rebinding or full target-host accessibility acceptance in this slice.

## Project input save requests

Apply remains session-only. Apply and save validates/publishes the draft as the current session
profile, then emits one owning `GameInputBindingsSaveRequest` with project UUID, native root and
profile; `TakeGameInputBindingsSaveRequest` consumes it once. Save is disabled without a writable
project or during recovery. Pending requests cancel on scope/focus/close/conflicting gates. A
failed owner save retains the applied session profile and reports its error; only explicit save
retries can replace project settings. Session Apply clears a previous save-success message.

`SetGameInputBindings` accepts an already validated owning profile and copies workspace scope
during activation, cancelling old drafts/requests. The application loads project settings, uses
defaults for missing state and reports preserved corrupt settings. If startup recovery blocks
loading, it retries once after recovery resolution. `SetGameInputBindingsStatus` reports save/load
results. Widgets perform no IO and do not persist during ordinary shutdown.

## Scalar material assignment

`DrawProductShell` borrows an application-owned `MaterialAssetCatalog` for the current frame.
Selected Mesh Renderers offer valid typed `.nmaterial` assets; equal references show their material
and differing references/presence show Mixed. Any missing Mesh Renderer disables assignment. UI
requests own the complete vector of entity/document generation keys, asset UUID and project
generation and pass through `AssignMaterialAssets` on the authoring thread. Live permissions,
selection, component presence, generations and Content/catalog payload identity are rechecked
before one atomic add/replace metadata Undo. Unsupported references on any target reject the entire
batch; equal batches preserve pending Redo. The host does not perform filesystem/GPU work or retain
borrowed asset pointers.
Missing or unsupported UUID references remain visible and saved; unknown versions cannot be
replaced by this host. Focus loss, hidden Inspector, read-only/modal gates discard queued material
drafts; reopening a gate cannot revive an abandoned request. Inspector reads owning bounded opaque
metadata instead of copying unrelated plugin payloads. Valid Editor-owned schema-1 references are excluded from missing-plugin
inspection, while unknown payloads remain inspectable. Legacy shader IDs stay unchanged. Texture,
graph and Game View material editing remain open.

The Material dropdown also offers Unassigned for one or multiple selected Mesh Renderers. A clear
request owns the complete selected-key vector and project generation; it invokes ClearMaterialAssets
without borrowing a catalog or accessing files/GPU objects. Supported missing-source references can
be cleared even when the catalog is unavailable. Unsupported reserved payloads disable the dropdown
and remain protected by the authoring validation; one invalid target prevents all removal. Clearing
uses one metadata Undo/Redo, saves/reopens as absent data and preserves unrelated opaque types and
legacy mesh/shader values. Already-absent clearing preserves unrelated Redo. The label reflects a
deferred publication on the next widget frame; blur/hidden/read-only/modal gates abandon clear drafts.

Profiler Export memory and Import memory emit independent one-shot requests consumed by the
application through `TakeMemoryExportRequest` / `TakeMemoryImportRequest`. Widgets perform no IO or
OS sampling. `SetImportedMemoryCapture` validates an owning 1–600 sample snapshot; rejection preserves
the previous import. The imported process trace and wall-time import are separate, and live Clear
preserves both. Clear memory import touches only the static process trace. Project root/UUID changes
and detachment clear imported memory and pending requests while live process history remains.
Writable/resolved projects with a nonempty memory history may export; read-only projects may import;
no-project, modal, recovery and close gates block the corresponding requests. Resident-memory plots
use elapsed milliseconds horizontally and MiB vertically, including pause gaps and breaking lines
at failed reads. Import denotes the export destination project, not per-project allocation ownership.
The host consumes live spans during drawing and retains only owning imported vectors between frames.

The Profiler consumes copied `GpuProfileObservation` values from the application-owned session and
plots the bounded native completion history without native queries/handles, IO or retained live
borrows. It names Vulkan timestamp queries, DX12 timestamp queries or Metal command-buffer timing,
marks software rasterization, and labels native command-buffer scope and delayed completion. Missing
results are unavailable; valid zero remains measured. Capture/Clear share the live-history controls,
with pause and Clear semantics enforced by the owner. Source/domain changes clear only the GPU
stream; project changes/detachment retain its process-surface history. Detaching the profile owner
clears copied display values. CPU plotting remains ahead of the separate GPU/memory sections, and
wall-time file imports retain their explicit unavailable GPU fields. The GUI never polls the device.

Export GPU / Import GPU / Clear GPU import act on a separate owning `GpuTimingCapture`. The first
two emit independent one-shot requests and perform no IO in widgets. Publication validates the
source and 1–600 ordered copied optional timings, retaining the prior static capture on rejection.
Static plots label backend/software status, command-buffer scope, milliseconds, native submission
axis, retained peak and dropped samples. Null breaks the plot and an all-null capture displays
unavailable; zero remains measured. Static clear and live Clear are independent, as are wall/RSS
imports. Project root/UUID changes and detachment clear static state and pending requests while
live surface history remains. Export requires a writable/resolved project and nonempty live GPU
history; read-only import is permitted. Modal/recovery/close/no-project gates suppress requests.

## Linux native saved-byte observation

The native center-gesture acceptance helper repeats only Save while observing committed bytes
within the existing five-second deadline. Gestures and Undo are not replayed, and exact saved-byte
and one-step Undo assertions are retained. The helper performs no production input change and
does not certify physical display/input or every synthetic-input timing path.

## Semantic scene source-conflict view

File > Compare scene revisions and Ctrl+Alt+D emit one owning document-token request. The
application captures saved base/local/disk versions; widgets perform no IO or background work.
The existing external-save modal offers comparison and a return to its retained Replace/Cancel
decision without authorizing replacement. Comparison Cancel stops inspection only. The bounded
read-only table shows stable field paths, absent versus empty Base/Local/Disk values, unresolved
conflicts and inspection hints. Large values use UTF-8-safe previews and bounded tooltips; clipped
rows avoid rendering the full retained result each frame. Results explicitly describe a captured
disk snapshot, not current overwrite authority.

Owning observation publication validates enum, token/path, UTF-8/display safety, row/value/byte
budgets and exact conflict count before retaining data. A changed document/path clears results
and pending requests. Live read-only/reference scopes may inspect while source authoring remains
disabled. Busy, stopped-Play, recovery and modal policy apply independently in the host. Failed,
cancelled or stale jobs show their actual state without a partial result, source writes or later
request resurrection. Keyboard and 1x/2x real controls are covered by
[Linux evidence](../../Tools/Build/evidence/EditorEDM4-GraphicalSceneConflicts-Linux-2026-10-10.md).
Automatic semantic merge, source-control authentication and physical screen-reader acceptance
remain open.

## Graphical captured merge candidate review

An owning ready comparison review enables explicit Hint/Local/Disk choices in the actual clipped
table. The fixed left choice column stays reachable when high DPI or narrow windows require
horizontal scrolling. Unresolved conflict counts update incrementally; per-frame control geometry
retains visible rows only. Full choice copying occurs on explicit Validate, not every frame. Each
row and button ID includes the complete immutable review and draft generation, so a held release
cannot retarget a replacement review. An exhausted draft generation disables further validation.

Validate emits one owning file-token/comparison-operation/review/schema1/draft request. It performs
no IO, background parsing or authoring mutation. The application repeats current scope/policy/local
source checks before submitting to SceneMergeCandidateJob and before presenting successful output.
Changing a choice or scope revokes earlier requests/results; an old same-review response with a
different draft cannot resurrect. Play, recovery, close/file/tab/input modals and export work block
interaction independently of writer permission. Read-only/reference captured-data validation stays
available. Cancel stops the actual pending job; errors and an explicit absent candidate remain
distinct from successful present bytes. No source Replace/Delete/Save action is added here.

Published observations validate review/result aliasing, enum/message/byte limits and immutable
draft identity. Unknown opaque bytes remain owning source data and are never loaded as a plugin.
New-review choice storage is staged before publishing identity/draft changes, so allocation failure
cannot combine an old selection vector with a new review.
Native test geometry exists only in test-enabled builds behind an explicit fixture environment
flag; it reports control locations and scalar state without scene payloads or write bypasses.
Matching C++ consumers rebuild; module dependencies, stable C ABI and stored schemas are unchanged.
Atomic reviewed file/document publication, complete M4-05 and physical accessibility remain open.

## Reflected component Inspector

`SetReflectedInspector` copies a validated owning Editor catalog. The Inspector renders compatible
opaque component fields before built-in Transform controls, retaining unknown/incompatible data in
the read-only section. Actual Boolean, enum and flag controls and typed scalar/vector/color/reference
inputs support mixed multi-selection. Numeric text stays in an owning draft until Enter; activation
freezes exact source observations, and commit rechecks current selection, catalog and source bytes.
Generation/catalog/draft IDs and existing focus/authority cancellation prevent stale input revival.
Read-only, recovery, Play and close gates disable authoring. Each successful field edit records one
atomic document Undo/Redo entry, preserving padding and unrelated values.
Flags checkbox clicks submit a bit operation, preserving each selected entity's other flags.

Reload property metadata emits a one-shot request; the native application performs the bounded read
after the UI frame and replaces the catalog. Project detachment clears interpretation. GUI code owns
no native plugin objects and performs no metadata writes or native code loading. Fixed arrays and
flattened nested paths are supported; version-two counted arrays use the controls below. Native
plugin object restoration remains separate work. Test-only control
observations are private to test builds and expose no ImGui type across the public module boundary.

## Counted reflected-array controls

The Inspector consumes the owning version-two counted-tail contract from Editor Core. Each array
shows its current length or mixed minimum/maximum, with explicit Add and Clear buttons. Common
editable element rows expose Insert, Remove, Up and Down on a separate control line, keeping the
clipper's row extent fixed. Multiple tails retain their own source-dependent offsets. No retained
index, native vector address, callback or document pointer is added to UI state; private test
geometry owns only type/path/action labels and frame positions.

Add appends to each selected target's own length. Insert/Remove/reorder apply the same valid common
index to all targets, with boundary/capacity controls disabled for the whole batch. A capacity
hover hint explains why Add is unavailable. Defaults are false/zero/empty references and vectors,
black with alpha1 for color, or the first declared enum value; no invalid enum zero is fabricated.
Every action rechecks the complete current observation and the existing writer/Play/recovery/modal
policy through one Core authoring transaction. Failure preserves source/history and displays a
rejection. Structural actions revoke active property drafts; typing still commits only on Enter.

Actual pointer/key/text-event tests at1x/2x cover all structural buttons, mixed counts/values,
whole-batch keyboard Undo/Redo, denied capacity/indices, partial candidate allocation, Escape/invalid
values, metadata replacement and read-only controls. Explicit Ctrl+S goes through the scoped native
owner's SceneFileSession; a fresh World, file session and UI reopen the exact saved unknown/prefix/
multiple-tail bytes. Typed Add defaults are exercised through real widgets for every supported
kind. A separate `editor.linux_reflected_arrays` workflow drives actual native buttons and numeric
input through X11, observes hovered/held/released button presentations and the numeric caret/draft
before Return, and verifies exact saved array and
unavailable-component bytes through Undo/Redo and fresh writable/read-only process reopen. Its
fixture seeds version-two opaque bytes only before launch; every edit uses Window input. It is
registered under the existing Linux/Xvfb/xdotool graphical condition with a 120-second test bound.
Software-display execution does not certify physical GPU/DPI/IME, glyph or screen-reader quality.
Core remains the authoritative versioned wire/ownership/budget contract.

## Persistent prefab instance source inspection

The Inspector shows source identity and retained revision only for a single selected bound scene
node. `Inspect source` emits an owning project/root/file/node/placement/scoped-source request;
drawing performs no file IO or scene mutation. Read-only/reference scenes can inspect. The host
rechecks current scope and stopped Play/modal/export/recovery policy before resolving the exact
retained source closure. The UI keeps only a small owning display report, never a source/document
borrow or write capability. Available/unresolved and current publication are explicitly labeled
as captured facts; the user requests inspection again to refresh filesystem observations.

Changed project/file/document/node/binding selection clears pending request and prior report.
Blocked interaction clears pending inspection; hidden/Play Inspector frames cannot consume an
old click. Scope-invalid, over-budget or inconsistent reports reject without replacing the prior
display. Local ordinary property changes do not fabricate source values or imply live source
validity. Instance override/revert/apply/rebase remain separate authoring operations.

## Live prefab selected source publication

The instance review exposes Apply selected to source only for a current, non-nested source
with supported existing property groups. `can_apply_to_source` is a default-false observation,
never authority. The UI independently checks row/source/document generations, retained/current
revision equality, revision exhaustion, structural rows and unsupported opaque field additions
or removals. Checkbox identities include review and node generations, so a held release cannot
select a replacement review. Public C++ UI consumers must rebuild; stable C ABI/formats are unchanged.

The explicit confirmation names the destination source and explains new-revision publication,
the instance's retained binding and independent source history versus Scene Undo. Cancel, focus
or authoring/read permission loss, scope replacement and fresh source inspection revoke consent.
An owning one-shot request copies the exact scope, review serial and selected row indices. Drawing
does no IO. The native authoring thread repeats project writer, Scene ownership, stopped Play,
modal/recovery, immutable review and compatible selection checks before calling Core publication.
No module callback, source/document borrow or pending IO survives in the widget state.

Success refreshes the observed source revision and clears old override/rebase decisions; it leaves
the live Scene, retained binding, saved baseline and Undo history unchanged. Rebase and Scene Save
remain explicit separate operations. Any failed or unconfirmed attempt clears captured consent
and requires fresh inspection. A post-replacement publisher/readback failure may leave the new
source installed; inspect the current source and retained archive before retrying. This interface
does not promise rollback of an unconfirmed filesystem publication. Nested/structural source
application and power-loss recovery remain separate work.

Actual 1x/2x widget tests verify consent, owning requests and successful/failed production asset
operations, including explicit separate rebase/Undo/Redo/Save/fresh World reopen. The conditional
`editor.linux_prefab_instance_source_apply` workflow additionally drives real X11 controls, compares
the complete selected source container against an independent byte oracle, preserves archive/Scene
bytes and reopens a separate read-only process. It uses the existing Xvfb/xdotool graphical gate;
software-display results remain separate from physical acceptance.

## Build process interaction guards

Build-process Run also independently checks current focus, queued Play/close decisions and
recovery/file/tab/rename/input modals. Caller authorization alone cannot launch through a close
confirmation; blocked authority cancels running work while retaining actual terminal diagnostics.

## Prefab isolation controls

Settings > Prefab isolation and Ctrl+Alt+Shift+P open a dedicated window. The native application owns
a project-scoped `PrefabDocumentSession` with a separate World/document; drawing borrows it only
for the frame. The active scene remains independent. Create from scene, Open, Create variant,
Save prefab and Close prefab emit owning one-shot requests, rechecked against project scope,
owner/document generation, asset identity and active scene token before native dispatch.
The GUI performs no filesystem publication. Core save repeats writer, recovery and source checks.

The clipped hierarchy selects generation keys. Name and position text commit on Enter as one
document Undo step; numeric input must be finite and within the displayed supported bounds.
Unknown component bytes are retained without interpretation. Save preserves Undo/Redo and stable
identities. Project/document changes clear pending confirmations and active input. Read-only
projects can inspect/open but cannot create, modify, save or create variants. Focus, Play,
recovery, external changes, build/close/file/tab/rename/input dialogs block authoring.

Dirty replacement/close requires an explicit discard decision; Keep editing preserves the owner.
Hiding the window retains the session. Application close includes dirty prefab work in its prompt.
Save and Exit requires the user to save the prefab explicitly before retrying; it does not combine
prefab publication with ordinary scene saves. Cancel keeps the owner available. Forced termination
has no prefab recovery journal in this slice. Variants require an exact clean published base.
Nested materialization, override diff/revert/apply/rebase, reflected prefab properties and complete
transform/component editing remain separate work. Public C++ consumers rebuild; stable C ABI and
module dependencies are unchanged.

Prefab isolation additionally presents an explicit owning property comparison and full revert
confirmation. Source/edit values use clipped table rows and bounded previews; stable paths remain
available in tooltips. Presentation data carries no write authority: the native session retains
the actual immutable review and revalidates it at execution. Read-only inspection remains available
while Revert requires current authoring permission. Edits, Undo/Redo, source actions and scope
replacement revoke presented review/confirmation. Targeted field/source apply and rebase remain open.

## Graphical variant source application

The isolation toolbar exposes Apply to source only for an owning reviewed saved variant candidate.
Checkbox changes revoke prior source/full-revert consent; Review selected prepares a new capability.
Source application requires a separate confirmation and explains that the variant retains its base
until explicit Rebase. Cancel/scope replacement/local edits/Undo/Redo revoke pending confirmation.
The native host and owner independently recheck project/modal/export/close/stopped-Play/current-source
conditions. Read-only review remains available; source publication is disabled. No file IO occurs
in widgets, no automatic local Save/acknowledgement/rebase follows, and all owning source checks are
repeated before canonical publication.


## Three-way prefab source rebase controls

The isolation panel also exposes `Instantiate in scene` for a clean published prefab and a
currently writable active scene. Its owning request includes project/owner/document/source-file
scope and destination role; changing scope or role revokes pending requests. Drawing performs no
source IO or live import. The application prepares/rechecks the published exact source closure and
target content, generates a placement identity, then requests one bound scene import. Read-only,
reference-document, dirty prefab, Play/modal/recovery and stale publication guards apply. Original
scene history owns the single Undo/Redo; isolation content/history and prefab source files stay
independent. Ordinary explicit Scene Save publishes the placement metadata. Structural instance
override/rebase and automatic reconciliation remain separate work.

The isolated variant exposes retained source revision, Review rebase, a clipped five-column
old-base/local/current-source comparison and explicit Keep local/Take source choices for each
conflicting complete stable field group. Prepare forwards owning choices to the authoring owner;
changing a choice revokes any prepared candidate and consent. Source-only changes need no choices.
Rebase opens separate confirmation; confirmation forwards one current observation, and only the
owner's private reviewed capability can apply. UI snapshots confer no write authority or perform IO.

Project/source-document/owner/document/asset/base scope changes clear review and confirmation.
Local edits, Undo/Redo, hidden windows and blocked authoring revoke consent; re-enabling interaction
does not revive it. Read-only sessions can review/prepare choices but cannot confirm or mutate.
The application repeats project/writer/recovery/Play/modal and exact-current-source checks.
Successful rebase changes properties and retained reference as one document Undo/Redo. Publication
remains explicit Save, which archives the previous exact variant and permits clean reopen. Source
apply retains its separate confirmation and publication boundary. Structural identity reconciliation,
persistent live instances and complete nested authoring remain separate work.

## Scoped Play host memory inspection

The Game panel's Host memory control opens a nonmodal, read-only window; it does not emit a Play,
authoring, file or capture command. Opening releases Game input. An already open inspection stays
visible across Play/Pause/Stop. The window is not saved in layout settings. No native/allocator/OS
read or workspace borrow enters its text rendering; the application supplies copied observations.

`SetPlayHostMemory` atomically copies project UUID/root, Content generation, Play generation and
optional current/last-teardown counters. Nil identities, nonabsolute/oversized roots, zero project
generation and inconsistent live/peak/reclaimed count/byte pairs reject without replacing the
prior observation. Rejection counts may reach UINT64_MAX and render losslessly. Current data cannot
contain reclaimed payload, and a completed teardown cannot contain live payload. Draw rechecks all
scope fields against the active workspace/Content/Play owner and excludes stale or detached data.
Explicit clear closes the window and clears copied text. Project UUID/root/Content-generation
replacement closes the window and cancels its active press, preventing release against a new scope.
Read-only projects can inspect; opening does not grant writer access.

The view labels bytes as tracked Play host allocation payload, with current live/peak/rejection
counts and last completed recovery separated. Missing modules and unavailable teardown/observations
are explicit; it does not infer process RSS, total allocator/native/GPU usage or leak freedom.
C++ UI consumers rebuild; the C/Zig and persisted scene/capture formats remain unchanged. The
[embedding contract](../../Apps/Editor/README.md#host-allocation-ownership-observations) defines
the owner publication phase and teardown freshness policy. Full production/physical budgets remain
separate acceptance work.

## Retained native mesh memory Profiler

The application supplies copied native allocation/CPU-key byte observations through ProfileSession.
Widgets never query Presentation or retain a native owner. The live mesh section copies latest/peak
values, plots bounded history in native-allocation and CPU-key series and names byte/elapsed-time
units. Gaps break both lines; zero is available. Source is retained geometry owned by the current
native surface, excluding textures/frame uploads, total device VRAM and process resident memory.
Capture/Clear apply to observations; a new surface domain cannot retain another owner's latest/peak.
Clear does not release renderer resources or static imported captures. Independent Export mesh memory,
Import mesh memory and Clear mesh import controls use explicit schema-1 interchange; existing
wall/RSS/GPU controls retain their original source/scope. C++ ProfileSession
layout/storage changes require rebuilds, while stable C/scene schemas and module dependencies remain.


Mesh file actions own a copied `MeshMemoryCaptureRequest` project UUID/root, consumed once on the
window owner thread. The application rechecks both values before core IO; widgets do no IO/native
reads and retain no workspace or history borrow. Export requires writable/open/current/unblocked
scope and nonempty live history. Import permits read-only projects and empty live streams.
Focus loss immediately revokes pending requests; modal/recovery/close gates revoke them on Draw or
Take. Read-only transitions revoke queued writer actions. Project UUID/root replacement, closure
or detachment clear pending requests and the owning static mesh import. Active mesh-button gestures
are canceled on scope/gate changes, so a held press cannot complete against a new project. Focus/modals preserve safe
static data. `SetImportedMeshMemoryCapture` checks captured/current scope and shared bounded sample
validation before replacement; failed publication/load leaves prior imports intact. Static Clear
leaves live CPU/GPU/RSS/mesh and other imports untouched; live Clear leaves static imports intact.
The historical two-series plot labels byte scale, exact last saved values/unavailability, elapsed
milliseconds, independent drops and surface geometry/CPU-key scope; destination project is export
provenance rather than allocation ownership. No field becomes total VRAM/RSS. Control placement
preserves original GPU/RSS actions; bounded viewport scrolling precedes real1x/2x pointer tests.
Additive C++ APIs/types require matching consumer rebuilds; public host layout, stable C/Zig/scene
formats and module dependencies are unchanged. Physical calibration and broader device metrics
remain open.


The native `Render(surface, width, height, overlay)` overload can append an application-owned
indexed overlay to the same acquired-frame upload/recording packet. Overlay coordinates and clips
are already physical surface pixels; its texture identities must not collide with Editor IDs.
The caller retains buffers/immutable resource owners through the call and owns texture retirement
between acquired frames. An empty overlay preserves ordinary native ImGui rendering. The main
Editor uses this for bounded 2D Game View sprites/HUD; it does not submit a second RenderUi packet
or claim instancing for arbitrary Editor triangles. Public C++ consumers rebuild; no C/Zig ABI
or serialized format changes.


## Explicit project-scoped Git status view

Settings → Source control (`Ctrl+Alt+G`) opens a local status observation. The user supplies an
absolute trusted Git executable and explicitly presses Refresh; project/window opening never
executes Git. This uses the selected Git installation, inherited environment and repository
configuration under the cooperating-local-process contract of `GitStatusProvider`. No executable
choice or credentials are persisted. The view does not fetch, stage, commit, checkout or merge.

`DrawGitStatus` borrows its provider and canonical project root only during the serialized UI
frame. The caller gives every project lifetime a fresh nonzero scope. Polling continues while
hidden; loss of permission/focus, Play/modal transitions and scope replacement cancel pending
work. Scope/root changes clear old executable text, active/deactivated text buffers and local
errors before another project can use them. The native owner tracks project UUID/root transitions,
handles identity exhaustion explicitly and shuts down the provider before draining shared jobs.
The JobSystem and Editor/Core libraries outlive all providers and retained SDK objects. This is
an additive C++ UI entry point; consumers rebuild. No document format, C ABI or module dependency
changes.

The view retains no cross-frame capture borrow. A complete immutable capture is obtained for the
current scope/root each frame, with clipped rows and both index/working-tree status lanes. Valid
UTF-8 stays readable; control characters, backslashes and invalid filename bytes are escaped for
single-line display without changing owning path identities. Failed/malformed/cancelled refreshes
retain and label the last complete snapshot, while absent tools/repositories never appear clean.
Only validated empty output reports “Clean at last successful refresh.” Raw process diagnostics
are not copied into UI/log output. Display-allocation failure leaves the capture intact. Read-only
projects may inspect status without modifying authoring files or the Git index.

`editor.git_status_ui_1x` and `_2x` drive actual product widgets with pointer/keyboard/text events
and actual Git in disposable Unicode-path repositories. Negative native process fixtures cover
malformed results, cancellation, stale scope and shutdown; an allocation fault covers rejected
capture publication. The tests check clean/changed/renamed/Unicode filenames, POSIX controls, Linux raw names, source/index preservation,
read-only inspection, clipped complete data and clearing an active executable draft on project
replacement. These are headless widget tests, not physical DPI/IME/display acceptance. Nested
repository discovery, graphical merge and full source-control acceptance remain open.

### Selected-path Git output

The `DrawGitStatus(status, diff, scope, root, allowed)` overload adds explicit working-tree/staged
queries for a selected tracked UTF-8 path or rename pair. The original status-only overload remains
available. Opening the window, entering a tool path or selecting a row performs no diff query.
Read-only projects can inspect; the caller authorizes execution independently of authoring access.
Repository configuration/environment and other configured helpers (such as attribute clean filters)
remain trusted under the SDK contract. The view provides inspection and no patch-application action.

Both provider references are frame-only. Selection owns its exact immutable status capture and
ordinal; interactive row IDs include the capture's full operation generation, so releasing a held
press after status replacement cannot select the replacement row. Pending publication requires the
same capture, exact selected paths, project scope/root, target and diff operation. Selection,
status-generation, tool or root changes revoke old output. Focus/Play/modal/recovery permission
loss cancels and revokes pending UI publication; hidden views still poll/drain. The native owner
shuts down both providers before draining shared jobs. Retained SDK objects must be released before
Editor/Core library unload; snapshots grant no lifetime lease or authoring authority.

The UI owns one last-good raw capture, escaped text and line offsets. It stages a complete new
display before moving all owning storage into place. Logical storage is bounded by the SDK's
256 KiB raw output, at most four times that many escaped text bytes and at most 262145 u32 line
starts; vector/string capacity and allocator overhead are additional. Old and candidate storage
can coexist during staging. Escape controls, NUL, backslashes and invalid UTF-8 before rendering;
preserve newlines as explicit line boundaries. Cache construction runs once per accepted result;
vertical clipping renders visible complete lines, and horizontal scrolling supports long lines.

Failures/overflow/cancellation retain the previous complete result only within the same selection
context. Its original paths and staged/working-tree target remain labeled, including when a newer
different target failed. A separate display-allocation failure also preserves the old view. A
successful empty query is labeled as that exact request's result, not repository cleanliness.
Captured Git output includes possible warnings and binary/conflict notices; it is not a parsed
patch, atomic filesystem snapshot or semantic-merge candidate. No raw output/tool choice is saved
or forwarded to Console/telemetry. New C++ exports require consumer rebuilds; formats, module
dependencies and stable C ABI remain unchanged.

Actual `editor.git_diff_ui_1x`/`_2x` controls cover staged/working output, rename labels containing
format/ID characters, raw/NUL and maximum output, complete clipped 1000-line data, backend/display
allocation failure, cancellation, focus/permission/scope changes, read-only inspection and teardown
with unchanged index/source bytes. A held-press regression fails against the actual prior GUI
library and passes with generation-qualified IDs. The corrected complete Linux gate passes
306 registered/294 actual passes/12 environment skips with zero failures. Hosted acceptance
requires separate results for the same commit. These widget results do not
establish physical DPI/IME/display or complete source-control acceptance.

## Hierarchy request projection work

Hierarchy request processing stages a full node observation only for expansion pruning, queued
selection, sibling reordering or hidden-window row statistics. A complete row/key projection is
built for queued range selection and hidden counts. A visible Hierarchy takes its own fresh
observation after authoring buttons, so ordinary visible frames avoid the duplicate request pass.
Expansion pruning still validates every generation against the current World/document. All node,
name and row borrows remain frame-local; the optimization introduces no retained scene cache.

Hidden windows still apply queued selection/reparent operations and publish complete current row
counts without emitting row widgets. The hidden-window regression covers 1x/2x, Undo, stale reload
requests, document removal and visible recovery; existing keyboard, expansion, storage and 100k
assertions and deadlines stay intact. Production performance and CI timing variance remain separate
acceptance goals.

## Cloud authoring and process reopen verification

`editor.authoring_reopen_ui_1x` and `editor.authoring_reopen_ui_2x` run the real ImGui product
shell with synthetic physical-pointer/keyboard events, then launch a separate read process with
a fresh World, UI context and project writer lease. Hierarchy clicks/Ctrl multi-selection, mixed
Inspector typing/Enter, keyboard Undo/Redo and Save requests use production widgets and authoring
services. Fixture setup alone seeds via normal APIs; success interactions do not queue direct
transform mutations. Keyboard chords include actual modifier key down/up events.

Save goes through the same scoped `SceneFileSession` used by the native owner. Reopen verifies
both transforms, unchanged nonedited lanes and exact unknown component identities/raw bytes.
Cancelled text edits, read-only Delete/Save controls and service authority, stale file tokens and
corrupt-file Open preserve source bytes and the last-good document. Unicode project paths use
native wide entry on Windows. The existing
`editor.selection_delete_transaction` independently replays 1,000 batch cycles; its implementation
is reused rather than duplicated by this integration test.

`editor.authoring_mixed_replay_1000_1x`/`_2x` add a distinct mixed authoring history regression.
The first command uses actual multi-selection/Inspector typing; the remaining 999 use normal
serialized `SceneDocument` authoring APIs to record a deterministic command log. There are 667
Runtime transform and 333 opaque-metadata batch transactions, each covering both selected nodes.
An independent value oracle checks every recorded state, all 1000 actual keyboard Undo operations
and all 1000 Redo operations, including original negative scales and exact unknown component bytes.
No-op history edges, the saved/unsaved distinction after Save, and fresh-process data/empty history
are checked through actual controls and production `SceneFileSession` publication.

These cases retain the existing generic counter/delete replay tests and the shorter authoring
workflow without changing their budgets or deadlines. Dedicated replay processes are bounded to
120 seconds each, and each new CTest case has a 300-second bound and runs serially to avoid CPU
contention with performance gates. The full product gate passes 305 registered cases with 293
actual passes, 12 environment skips and zero failures; all four frozen test/CMake source hashes
remain unchanged. Both replay scales and the unchanged short workflows pass. This is headless widget/process coverage, not OS-window or physical-device acceptance.

This is headless actual ImGui/control and process-lifetime coverage. It does not launch the
NexoraEditor OS-window process or accept physical display/DPI/IME, glyph quality or screen-reader
behavior. Those native/target-host gates and complete scene-authoring acceptance remain open.

### Explicit file-only semantic merge publication

The comparison panel's Review file publication action is separate from candidate validation.
An owning schema1 preview binds a nonzero monotonic confirmation identity, full file token,
comparison operation, immutable review/draft identities, managed source path and bounded candidate
size. The host prepares the real SceneMergePublisher capability and requires its resolved bytes to
match the validated candidate before showing a separate Publish file / Cancel modal. Review from
an overwrite comparison explicitly discards the original overwrite intent and returns to the
standalone comparison workflow; it cannot emit an ordinary Save behind the new confirmation.

The UI checks its last drawn writable/owned/reference policy as well as current host permission.
Read-only/reference scenes retain candidate inspection but cannot request/accept publication.
Scope/draft/file/review changes, Play/export/recovery/close blocks and permission revocation drop
pending previews and decisions. Full confirmation IDs scope the actual buttons; a held mouse press
cannot retarget a replacement confirmation. Inputs and decisions own ordinary values, expire on
scope changes and retain no project/session/plugin borrow. All calls remain serialized on the
UI/authoring owner; returned requests do not grant filesystem authority.

The application independently rechecks the active owned writable document, stopped Play, current
file/comparison/draft, recovery/export/close and exact source observations. Confirm invokes the
synchronous SDK publisher, which repeats baseline/local/disk/root/session checks before its single
native replacement. The UI tells users that both versions are backed up and that their open
document/local edits remain unchanged. Publication or native uncertainty requires a fresh
comparison; result messages retain the relative backup location. There is no automatic live reload,
Undo replacement, whole-scene deletion or bypass of project/reference reconciliation.

Preview validation finishes before state publication. UI allocation failure grants no write
permission. The application catches SDK preparation/precommit exceptions separately from later
result rendering so a display allocation cannot relabel a committed file as retained original data.
Owning pending capabilities are dropped on scope change/teardown and retain no native callback;
existing candidate/comparison jobs still drain before JobSystem/Core unload. These are new C++
interfaces requiring client rebuilds, with no stable C/Gameplay ABI or scene format change. Unknown
preview versions reject; ephemeral confirmation tokens are never persisted or migrated as authority.

### Private native workflow observations

The private test-only `ContentWorkflowPosition` getter returns the last drawn Undo Content or
Reimport item center by value. Each Content draw clears both; a missing context item has no position.
The native workflow uses these observations with actual X11 input, including disabled read-only
Reimport admission. They expose no action request, model mutation, retained ImGui pointer or
production SDK contract. See the [application workflow](../../Apps/Editor/README.md#native-project-and-asset-workflow-acceptance).

Prefab test observations likewise copy control positions/admission, processed GUI focus/key/
pointer state and actual Undo/Redo attempt/success counters. They retain no document or ImGui
pointer and do not invoke history. Test-only counters advance only when the real button invokes
the document operation; a disabled control cannot acknowledge a successful gesture. The native
fixture uses those observations to distinguish input admission from serialized-data checks and
retains failed project bytes and both output streams. The opt-in application observer and its
privacy/lifetime boundary are documented in the application workflow linked above.

Scene shortcut observations copy processed modifier/key, focus/text-input and pointer/button
state across the same private test boundary. Comparison and history admission values share
the actual handler predicates; they are neither execution acknowledgements nor extra permission
gates. Scene Undo counters advance around the actual existing core call, once per invocation,
including Scene toolbar Undo, and accumulate for this host lifetime. The owning values retain
no ImGui/document borrow, and observations never invoke history or comparison. Portable 1x/2x
regressions cover processed phases, busy/text-input admission and one actual Undo application.

The source-marker test observer reuses `SceneMarkerPosition` copied geometry and selection,
without a new SDK action or retained model reference. Native signed-package coverage still
requires actual marker pixels and one native selection; copied geometry alone is not rendering
acceptance or permission to load native code.

Private Content context-menu and rename-modal coordinates follow the visible/enabled-only
contract, including exclusion of hidden sizing frames. The existing Project Asset workflow
stream copies these owning values and rename text without issuing any command. Portable
1x/2x tests exercise hidden and visible frames and retain a real rename/UUID assertion.

Play shortcut observations separately copy F5/F6/F10 and the exact existing Play admission
predicate. A host-lifetime sequence/last-command value advances only where the keyboard handler
actually assigns a Play request; toolbar actions are outside this counter. Neither observing
nor issuing that request executes Runtime Play. Portable 1x/2x coverage checks actual phases,
one request, key-release stability, stopped/missing-owner/text-modal blocking and recovery.

The opt-in native workflow test stream also copies the actual Open Scene key/request, modal Path
visibility/focus/text, Game canvas hover/click/admission/focus and admitted acquisition count.
Observers never open a dialog, focus a field, capture input or execute Runtime commands. Path text
is copied by value and actionable Path geometry excludes hidden, clipped and disabled widgets.
Build command getters borrow null-terminated session buffers only for serialized, immediate test
observation; the application consumes them synchronously after DrawBuildProcess. No borrowed view
survives a frame. Hex command/path output exists only when the explicit test geometry flag is set.
Native source-inspection selection uses the actual Scene marker, preserving its original UI path.
Scene marker test getters additionally require a currently submitted, active, visible and
non-skipped Scene window, so hidden sizing or previous-frame markers are not actionable points.
The source-rebase test keys are copied separately; they do not alter the existing scene/file/
Play key formats, routing, or command ownership.


## Owning Game Scene images and source quads

`DrawGameScene(reference, sprites)` targets the current physical native Game canvas before
`EndFrame`. It prevalidates the same 4096 indexed uniform-tint Sprite limits and native texture
generations as `DrawGameTwoDSprites`; nonzero Scene tags inside the Sprite packet still reject.
A complete typed reference supplies the Scene image before those quads. An empty reference gives
a Sprite-only background. Duplicate/post-EndFrame calls or invalid partial references reject.

The host records the image's owning draw-list/index range, not a new public integer texture ID.
Native flattening preserves ImGui window order and splits any merged command around that range,
emitting its explicit `sceneTexture` and ordinary Sprite/font commands separately. An absent or
partial image range rejects before native submission. The surface validates frame/domain/view
identity and owns fenced sampling resources. The legacy headless RHI overload does not reinterpret
Scene images as font textures. All per-frame image metadata clears at `BeginFrame`.

The application owns source admission, GUI completion/submission and World publication; the host
retains no gameplay, source or renderer pointer. See [configured Play ownership](../../Apps/Editor/README.md#configured-packaged-sprite-play)
and [native acceptance](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ConfiguredSpritePlay-Linux-2026-11-14.md).

## Owning authoring Scene images

`DrawSceneImage(reference)` adds one typed native image to the current Scene canvas before
`EndFrame`. Scene and Game independently retain their owning draw-list/index/clip ranges for the
current frame; flattening splits merged commands around up to two ordered image ranges and
preserves floating Inspector/window order. Missing, overlapping, duplicate or partial ranges
reject before native submission. Hidden first-use sizing windows provide no native viewport.
The headless RHI overload rejects either typed image instead of treating it as a font texture.
`SetSceneSpriteStatus` copies an application caption; it retains no asset/model pointers.
The host owns no source or GPU texture lifecycle. Existing Scene/Game overlap suppression remains;
this supports two disjoint canvases and floating auxiliary-window occlusion, not arbitrary native
Scene/Game overlap. See [authoring source ownership](../../Apps/Editor/README.md#native-scene-sprite-sources).

## Editor UI presentation contract

The [Editor interface standard](../../Apps/Editor/README.md#editor-interface-standard) and root
[agent instructions](../../AGENTS.md#editor-interface-conventions) apply to this layer. Prefer
compact icon toolbars, named shortcut tooltips and contextual settings/help over permanent
viewport instructions. Retain compact state indicators and visible actionable errors/warnings;
route diagnostics to dedicated views. Preserve command/permission/input ownership and check
actual rendered narrow docks plus representative 1x/2x interaction when changing viewport UI.


## Compact Game presentation

The [Game controls](../../Apps/Editor/README.md#compact-game-controls) follow the shared Editor
interface standard. Common playback/input/view actions wrap within the dock. The information
button highlights captured input and opens contextual diagnostics/help; the file button opens
library settings. Both release input when opened. Live counters and copied Play entity selection
remain available in diagnostics, and host memory retains its separate read-only window. Runtime
and input status plus rendering failures remain visible. This changes presentation without
expanding the bounded native Game rendering or Runtime ownership contract.

The application also composes ordinary native camera/OBJ and pure 3D packaged Game images through
`DrawGameScene` before `EndFrame`, using the existing typed acquired-frame reference and an empty
Sprite packet.
It renders the same frozen Play frame offscreen and appends that owning image to the Game draw
list, preserving popup/window order. Packaged Sprite owners retain their separate existing path;
UI completion/submission remains single-owner, and no Runtime or renderer borrow survives it.
Pure 3D packaged candidates publish only after successful UI submission, including empty geometry;
a failed or ended UI frame cannot be replayed during retained-World fallback.


## Compact Hierarchy presentation

The [Hierarchy controls](../../Apps/Editor/README.md#compact-hierarchy-controls) follow the shared
Editor interface standard. The plus icon opens a contextual creation form; ten common toolbar
actions wrap within narrow panels. Routine confirmations remain in toolbar tooltips while errors
stay visible above the tree. Popup/tooltip drawing restores the owning toolbar item before layout
continues. The existing generation-owned creation request, model/clipboard/history, permissions,
keyboard and root/child initialization contracts remain unchanged. UI preferences perform no IO.


## Hierarchy object context actions

Right-clicking a rendered entity row opens Copy/Cut/Paste/Duplicate/Rename/Delete through the
existing scene commands. An unselected row uses normal single selection; clicking a selected row
retains the whole selection. Opening cancels prospective Scene gestures and Inspector drafts.
The popup owns only generation-checked selection keys, with no borrowed entity or NodeView.
Before drawing actions it revalidates exact selection and current keys, application focus and
modal access. Invalid contexts close without acting; focus loss also abandons the owning keys.
Read-only access permits Copy and selection; authoring actions use the normal editable gate.
Commands execute after all clipped tree rows and root drag targets finish borrowing NodeViews.
Rename opens the existing generation-owned modal. Toolbar/shortcut paths, typed model operations,
scene formats and complete subtree history retain their existing contracts.

## Compact Content controls

Content search uses the current dock width, with wrapping type-filter, Undo, asset-information,
help and import-details controls. Asset information follows the current browser selection; its
UUID/path/artifact and dependency rows are resolved from the current root/generation during the
frame. It retains no ContentItem borrow across frames. Reveal is consumed only after all borrowed
rows have been drawn, closes information and uses the existing generation/revision/root/folder
checked deferred scroll. Read-only inspection does not acquire authoring permission.
The same current-frame popup ownership snapshot excludes navigation, scene Enter and asset F2
from underlying Content handlers; closing inspection restores their existing availability gates.

The host takes one owning reimport snapshot after authoring-thread polling for that GUI frame.
Active progress/cancellation and warning/error diagnostics remain in the panel; routine operation
identifiers, completed progress and bounded history details appear on demand. Selected-asset import
failures, dependency cycles and dirty conflicts retain their direct feedback/decision paths.
Actual 1x/2x widgets, narrow docks and native interaction pass; full Linux qualification passes
562/562 (6046.70 s), with no failures/skips/retries.
See the [Content evidence](../../Tools/Build/evidence/EditorWorkflow/Content-Controls-Linux.md).

## Advanced 2D Inspector and Studio controls

The main Inspector exposes Sprite Renderer Simple/Sliced/Tiled target size and explicit
SortingGroup attachment, an independent Sorting Group component, Tilemap Atlas/geometry/cell
painting/chunk controls, Animator 2D, Sprite Mask writers/receivers and Rigidbody 2D when enabled.
Each mutation uses current project/content authority and a document Undo transaction. Unsupported
opaque versions remain visible/preserved. Mixed draw/group selections cannot overwrite differing
values; graph, mask, Tilemap and body controls require a single selection. Removing a Sprite
source rejects while a dependent renderer/animator/receiver still requires it.

Animator states select imported Clips and speed. Parameter controls support Boolean/Integer/Float/
Trigger defaults; transition controls expose source/target, priority, normalized exit time,
non-loop completion and typed conditions. Removing a state or parameter retires its known
transition references in the same edit. Mask controls select an independent source, alpha cutoff,
opacity, soft/exclude/enabled/flips, and None/Inside/Outside with hierarchy or explicit scope.
Rigidbody controls expose body type, motion/material/fixture settings and CCD. Tilemap edits
validate Atlas regions before publication. Read-only projects preserve all values and history.

2D Studio uses the same animation graph field editor and scene transactions for advanced draw,
sorting, mask and rigid-body controls. Saved NX2S metadata restores through the shared authoring
codec. Native Game/Studio packets preserve per-slice sampling bounds and independent mask texture
capabilities through private owning metadata; flattening does not execute arbitrary callbacks.
See [the integrated contract](../TwoD/AdvancedIntegration.md) for limits and lifecycle.

Reflected properties reserve a bounded label column and fit the input into the remaining dock
width. Inputs stay clickable when component sections introduce a vertical scrollbar, including
narrow 1280×720 layouts at 1x/2x DPI. Existing label and checkbox placement is preserved.

### ✅ Later source-bound diagnostic and Editor evidence

Source7e85dbcc manual diagnostics47079432532 passes Linux7/7 Editor cases plus unchanged
product1/1 (4.20s), and Windows2/2. Actual feedback18 rows pass0.84s and controls71.27s;
native process receipt0/0/0/0. Product observations now expose resize1 and entity_x0.7
matching the acknowledged SAVE with all900 presented frames,800×600 and SAVE/OPEN intact.
Original b17 dedicated Editor301/301 also passes, including feedback1.49s/controls93.22s;
its whole Build remains failed due the separate original product3.67s assertion. Source7e
read-only audit47083043732 passes ten tests and preserves those exact original conclusions.
✅ Full7e Build47079959707 succeeds:23 jobs/one expected optional skip; native2x/images/physical/full parents
stay unaccepted. See [the ordered source-bound evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md) and its JSON receipt for identities,
original hashes and separate scopes.
