# Shared installed-game build contract

## Shared script compilation

`PrepareGameScript` accepts an owning `GameScriptBuildRequest` with a dedicated relative manifest,
trusted host toolchain and physical temporary parent outside the authored project. It freezes the bounded source subtree and
materializes the canonical embedded SDK in a private operation; no scene capture/cooking or engine
checkout is required. Game Build uses this same entry with its remaining combined byte/file budget,
then carries the script baselines into its existing final publication guard and external records.
Installed Build and Editor Play share the CMake/Zig compiler path. Before each module build,
the adapter checks the selected compiler's `zig version` output against **0.17.1**. An unavailable
or incompatible compiler stops the operation before compiling scripts or publishing the module.
Game publication staging retains its output-filesystem ownership for atomic replacement. If that
staging is inside the authored project, its nested script compiler instead uses the canonical system
temporary directory and copies the verified library back; compiler sources/tools stay outside the project.

The move-only `PreparedGameScript` owns a uniquely named library and its operation. Retain it until
the loaded generation and library finalizers have unloaded. `Current` verifies exact authored bytes,
the complete source inventory, ordinary paths, and the compiled artifact's size/FNV fingerprint,
using the existing cooperative single-writer integrity model. This is not code signing or sandboxing.
The child Player admits the compiled V3 descriptor without creating gameplay. A prepared library
does not prove successful game initialization or authorize application to a stale project/Play epoch.

Preparation is synchronous worker work with owning progress/diagnostic values and no Editor borrows.
It uses the existing managed process runner and independent one-worker job pool, with cancellation
and drain before private cleanup. Ordinary filesystem/allocation/progress-observer exceptions retain
the existing propagation contract. Publication, source/project/Play epoch admission and strict Runtime
World/service transaction ownership remain the Editor's responsibility. The main LiveGameScript owner
now coordinates those boundaries; native workflow and immutable-head acceptance remain required.

The graphical native owner consumes current-key `GameBuildProgress` diagnostic values into
the existing Runtime Console through a separate private adapter. It retains owning bounded
identities only, with project/Play/source labels and optional reported locations. The worker,
source admission, prepared artifact and Runtime transaction remain unchanged. Existing sanitized
Info output is retained; upstream truncation is surfaced without inventing missing byte/record
counts. The adapter's lifetime, deduplication, validation and retry contracts are documented in
[Apps/Editor](../../Apps/Editor/README.md#scoped-scriptproject-compiler-diagnostics).

Standalone graphical Game Build also consumes owning coordinator diagnostics through the same private
projection. Its independent context consists of project generation and native build operation;
`GameBuildDiagnostic` severity/location records and `GameBuildStatus` feedback supplement the existing
terminal `Game Build` output. The host consumes both ordinary progress and the retained final snapshot
after draining the worker, with scope filtering and bounded deduplication before publication/UI moves.
This consumer creates no worker callbacks or artifact authority and changes no coordinator/compiler,
publication, cancellation or Run outcome. See the [standalone contract](../../Apps/Editor/README.md#standalone-game-build-diagnostics).

After successful publication and an authorized Build & Run, the native host also projects the
directly launched game's owning raw process output into the local Console. Its project generation
and real process scope/operation are independent of build-operation and Play/source identities.
Bounded ordinary/final/shutdown consumption supplements unchanged `Game Run` statuses; it adds
no publication authority, process callback or compiler/coordinator behavior. See the
[published-game output contract](../../Apps/Editor/README.md#published-game-run-output).

`ObserveGameScriptSources` is an owning read-only worker API using the same canonical subtree
selector as compilation. It detects same-size/time edits, additions, removals and renames by sorted
relative paths, size and FNV content fingerprints. It also observes the project descriptor and saved
build settings (including absence for SDK-only callers). Script files are bounded by the request
file/byte limits (at most 16384 files and 256 MiB); the two descriptor observations share the byte
budget and have individual 256 KiB limits. Recursive enumeration admits at most 32768 visited
entries, including directories, so empty directory trees cannot grow unbounded. Zig/cache/Git
subtrees remain excluded. Enumeration and per-file reads check cooperative cancellation between
entries. Inventory is checked again after observation. Concurrent edit snapshots are not publication
capabilities: the main owner must still recheck prepared bytes/artifact and project/Play/source keys.
No compiler, workspace borrow, source write or World access occurs in observation.

## Game capture and publication

`GameBuildCapture.h` captures saved enabled scenes and owning imported geometry/material inputs
on the authoring thread. It retains exact descriptor/settings/scene/source/sidecar bytes, including
observed missing sidecars. It rejects changed/unreimported imported sources and identity changes.
The capture owns no workspace, SceneDocument or catalog borrow. Independent scene readers have
distinct ephemeral document generations; replay compares their serialized runtime data and stable
authored node identities instead. Limits: 16384 baselines, 256 MiB combined bytes, 1024 UTF-8 path
bytes, plus the narrower existing scene/import/package limits. Aliases/reparse points reject.

`PrepareGameBuild` consumes an owning request synchronously on a worker or CLI thread. It creates
a private operation directory under an explicitly supplied physical temporary parent. It cooks the
same game catalog, writes fixed-name launcher metadata, copies an explicit trusted native Player
and runtime inventory, and runs that consumer's CPU native-data admission over **every** enabled
scene. This verifies conversion/camera/upload admission, not device creation, GPU success or pixels.

Modes are explicit: SceneOnly excludes gameplay; ScriptProject requires a saved manifest in a
dedicated project-relative script source directory. No configured script is silently ignored.
The entire bounded source subtree is frozen, excluding `.git`, `.zig-cache` and `zig-out`; file
additions/removals and byte changes reject final publication. Compilation consumes that snapshot
through the canonical `nexora_add_game_module` CMake/Zig adapter and runs its entry/authored tests.
On Windows/Linux this invokes Zig's compiler directly on the canonical SDK roots, avoiding
per-snapshot build-runner bootstrap. Library modules keep ReleaseSafe, entry/authored tests
keep Debug, the Windows target remains MSVC and compiler-rt remains bundled. A failing authored
test rejects preparation even if library compilation succeeded. SDK/caches remain private and
owned exactly as before; no cross-project compiler state or authored build glue is introduced.
The Windows/Linux Ninja command remains short and runs a private generated CMake script, rather
than joining expanded compiler/test commands into a code-page-sensitive Windows batch file.
Delimiter-safe bracket literals preserve native argv data (including Unicode and shell characters)
without variable/shell reinterpretation. `execute_process` runs library, entry tests and authored
tests in order; a nonzero or launch error stops before the original stdout success marker.
Each step has the original private cache/CWD, and descendants remain inside the existing managed
process cancellation/drain boundary. The generated script is private binary-directory state,
outside authored input and published game inventories. The macOS host-linker branch is unchanged.
SDK glue is embedded as data in EditorCore from canonical configure dependencies, materialized
only in the private build operation. No engine checkout is required at runtime or in a game output.
Configured CMake/Ninja/Zig executables and authored script tests are authorized code, not sandboxed;
arbitrary external/dynamic inputs are not a hermetic-build guarantee. Root-level legacy script
manifests retain their original adapter workflow; this new snapshot producer currently requires
the dedicated source directory and reports an error otherwise.

The compiled library must negotiate the same required V3 table as `GameplayModuleHost::Load`.
Inspection opens the library/executes its loader, but calls no create/start/update/stop/destroy.
It proves neither actual gameplay initialization nor device/input/audio acceptance. Actual native
startup/transitions remain integrated runtime gates. Engine target dependencies generate the host
`GameRuntime.profile`; Windows additionally supplies the configured MSVC redistributable DLLs.
The profile and compiler paths are host configuration, never selected by authored project files.
Generated development profiles record actual target DSO paths because POSIX libraries can live
in a sibling lib directory; installed profiles can instead list the flat adjacent filenames.

BuildProcess launches each tool directly with owning UTF-8 argv and an independent one-worker
process pool; no shell, GUI borrow or outer-pool deadlock. Cancellation is checked between CPU
phases and while waiting for tools; managed process groups drain before operation cleanup. Cooking
itself is synchronous and cannot be interrupted internally. Logs are bounded; failed tool diagnostics
include up to 4096 valid UTF-8 output bytes. Ordinary allocation/filesystem exceptions propagate to
the embedding host. Private-directory cleanup is best effort and refuses aliases.

An optional owning `GameBuildProgressSink` receives actual cooking/runtime/source/configure/
compile-and-test/verification/readiness phases on that worker. It must not borrow UI, workspace
or document state; exceptions unwind the managed child and operation before reaching the host.
The pure progress observer bounds displayed output to the latest 16 KiB, removes terminal controls,
rejects invalid UTF-8 display bytes and extracts at most 32 diagnostics with 1024-byte fields.
Script locations under the frozen source directory are displayed project-relative. Raw log bytes
remain separate. The Editor coordinator transfers owning snapshots through a mutex mailbox,
retaining bounded diagnostics; only the authoring thread updates widgets and publishes output.
The CLI supplies no sink and preserves its existing JSON stdout and explicit mode flags.

SDK data is embedded in bounded byte chunks, avoiding MSVC literal-size limits and preserving
canonical file bytes, including non-ASCII and line endings. No SDK strings allocate at module
startup; workers assemble owning bytes on demand. The Editor's Ninja discovery is independent of
the generator used to compile the Editor, including Visual Studio/MSBuild. Installed tools and
the native runtime profile still resolve from the trusted Editor installation, not project files.

`PreparedGameBuild` owns the staged artifact and private operation; it is move-only. The owner
thread calls Publish with its current workspace/lease/recovery/document/content guard. Publication
also rereads every exact source baseline and script file inventory. A CLI uses a read-only workspace,
writing the explicitly requested output and separate engine-user-data build records, never authored files. The graphical host must additionally resolve dirty
authoring decisions and cancellation before invoking this publication step.

The native Windows profile supplies a GUI-subsystem Unicode-entry Player. Its exact bytes become
`Game.exe`, rather than a generated launcher or shell wrapper. Verification modes continue using
redirected streams and native UTF-16 paths. The Windows delivery admission checks both copies and
uses ordinary process flags/no arguments to run the source-free result and close its real window.

Output is flat and runtime-only: renamed Game executable, `Game.nxgame`, `Game.launch`, optional
Game module, configured runtime libraries and LICENSE. No `Build.commands`, `Build.sources`,
`Build.tools`, `Game.inventory`, compiler/SDK/cache, authored scene/Zig sources or Editor DLL enters
the game directory. Moving the game to another directory/computer does not require a build receipt.

`GameBuildRequest::records_parent` is a trusted embedding-host override, not an authored setting.
The default is `build-records` beside the Editor's recent-project store in engine user data
(Windows LocalAppData/Nexora/Editor, macOS Application Support/Nexora/Editor, Linux XDG config
nexora/editor). The no-home fallback uses a namespaced temporary Editor directory. Storage must be
normalized, physical and outside authored projects, private operations and runtime output in both
directions. Missing parent components are created one at a time while refusing aliases/reparse
points. CLI hosts may explicitly choose `--build-records=PATH`; graphical settings add no extra root.

After successful Publish, `PreparedGameBuild::Receipt()` holds an owning `GameBuildReceipt` with
the external current-record directory and `Publication.receipt` path. The locator values survive the
prepared object; a later successful publication replaces current records and retains the previous
directory as history, so callers archive bytes before another publication when retaining a snapshot.
Preparation and failed/cancelled publication
have no successful receipt. The CLI preserves its existing JSON status/source-required fields and
adds UTF-8 JSON-escaped `receipt` and `records` locators. Private staging metadata is frozen alongside
the runtime package, with independent exact inventories. Record storage retains `Build.commands`,
`Build.sources`, `Build.tools`, runtime `Game.inventory`, a complete `Records.inventory` and a
versioned receipt bound to project UUID, full output path and runtime inventory. The path-derived
record key is checked against the complete binding, so a hash collision cannot select another output.
Commands retain exact direct argv/CWD; tools retain compiler/SDK sizes/fingerprints. No child
environment or raw tool output is published. Size/FNV-1a-64 records detect accidental changes;
they are not signatures or adversarial authenticity guarantees. Delivery evidence uses SHA-256.
Runtime admission remains 512 MiB/256 files; each inventory/receipt read is bounded to 64 KiB.

An existing clean output requires its unmodified matching external records and complete runtime
inventory. Foreign/changed runtime or record files reject; a missing clean-output receipt does not
silently claim an arbitrary directory. A legacy output is admitted only when no current external
record exists and its complete colocated `Game.inventory` verifies the same project and all old
files. Successful migration copies old development metadata into `Legacy.*` external records,
then replaces the game with the clean runtime package. A damaged/foreign legacy output remains
untouched. Prior successful external receipts are retained as history, without old runtime binaries.

Publish stages runtime and records independently on their destination filesystems, rechecks exact
prepared bytes, existing record/output snapshots, source/cancellation/owner guard, then replaces
both directories. Any normal record-commit failure rolls the game back; record replacement failure
also restores prior metadata. The transaction guard performs recovery on unexpected exceptions.
Failed rollback retains old backup directories and normal error results identify their paths.
Cancellation linearizes at the final owner/source guard. This is recoverable for serialized
cooperative writers, **not** power-loss atomicity across directories/filesystems or isolation from
hostile concurrent filesystem replacement. Private cleanup refuses aliases and is best effort.

The Editor executable's `--build-game=...` command and graphical Build worker use this same
producer/publisher. ✅ Configured Play, native Linux pixels/GUI script Build, full Linux/Windows/
macOS gates and the relocated Windows Editor/game delivery are accepted in PR #721. See the
[acceptance record](../../Tools/Build/evidence/ProjectSceneDelivery-Acceptance-2026-10-26.md).
This does not accept every platform's independent installation or complete Editor milestones.

## Main-scene Sprite source export

With TwoD enabled, saved enabled scenes may contain the supported version-1 Sprite source UUID
reference. Capture owns its deduplicated imported source/Atlas NXAB closure across all scenes;
4096 unique assets, 4096 references per scene and 64 MiB aggregate Sprite payloads are checked
before publication (and before accumulating unbounded cooked copies). Imported typed identities,
canonical raw bytes, artifact hashes and mandatory source/Atlas sidecars must agree. Exact raw
source/sidecar baselines join the existing final `GameBuildSourcesCurrent` guard. Source edits,
missing identities, stale imports, unsupported records, missing regions and conflicting closure
reject; no authored file is written. Pure cooking keeps no Content/document borrow.

The same producer is used by SceneOnly, ScriptProject, CLI and graphical Build workers. It emits
source capability 3 and copies the existing optional TwoD runtime inventory. The canonical Player
performs typed/native-data admission before publication and loads source-free game output after
Unicode relocation and source deletion. Sprite metadata augments remapped live World transforms;
3D content remains underneath a default-camera 2D overlay. The source-free capability-2 wire is
byte-for-byte unchanged against the prior producer.

Build/relocated Player acceptance remains independent of the
[configured Editor Play owner](../../Apps/Editor/README.md#configured-packaged-sprite-play), which
now admits this owning catalog through its single-pass Scene/Sprite/GUI compositor.
Scene View authoring rendering, source animation/pool services, live source publication and reload
are separate acceptance. See [executed Build evidence](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-Linux-2026-11-13.md).

## Explicit animation Clip roots

Schema-3 `project.build.json` adds an explicit `animation_clips` UUID array to the schema-2 fields.
Both SceneOnly and ScriptProject capture these roots through the same producer; scene references
still authorize their own source roots. Capture never selects unrelated Content Clips implicitly.
Every selected root must be an imported ready `.nx2clip` with matching typed identity. Source Clips
capture their unique source UUIDs and each source's Atlas; legacy Clips capture their one Atlas.
The common 4096-asset/64 MiB payload limits include the combined scene and animation closure.
Missing/wrong-type/incompatible dependencies, invalid regions, stale imports and missing or changed
mandatory Clip/source/Atlas sidecars reject. Their exact raw bytes join the final publication guard.

`GameProjectExportInput::animation_clips` owns the explicit roots; pure cooking validates the typed
closure before emitting game capability 4. Runtime structurally validates the graph independently
of optional TwoD, whose `GameSpriteAssets` performs payload admission and returns immutable Clip
owners. The catalog and Clips survive source removal/relocation. Unrooted Clips and any other extra
asset reject. No-root settings/package writers retain their exact prior schema-1/2 and capability-2/3
bytes. The C/Zig ABI and Clip/Atlas/source codecs are unchanged; C++ consumers rebuild.

This producer captures and admits assets without starting animation. The main native Player consumes
the immutable catalog through [GameSpriteSession](../TwoD/GameSpriteSession.md), exposing the
existing optional 2D/source/animation/pool APIs on its same live Runtime World. Configured Editor
adoption, live source publication and completed strict Editor reload acceptance remain open.

The graphical Build Settings Animation assets popup edits these same roots. Its bounded owning
UUID/path snapshot comes from typed ready Content metadata; it reads no source files. Save/Reload
and SceneOnly/ScriptProject Build retain the existing exact settings/source publication guards.
Missing roots remain visible, and Content rename keeps UUID identity. Selection alone neither
writes settings nor starts playback; the GUI ownership contract is in [EditorImGui](../EditorImGui/README.md#project-build-settings).
