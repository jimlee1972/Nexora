# Editor target-host evidence

`EditorTargetEvidence.py` records ED-M0 observations on Linux/X11 and Windows Development hosts.
It requires Python 3.10 or newer and only uses the standard library. Use a disposable project copy,
never a working project: the manual recovery scenarios include explicit termination and discard.
The tool itself does not seed journals, inject crashes, perform manual scenarios or publish evidence.

Build the graphical Editor at the stated source commit with the normal native backend and shader
options. Record the actual backend/device/driver from native diagnostics, not the requested CMake
option. The binary SHA-256 is captured alongside the operator-supplied full source SHA. This ties
observations to a binary; it does not independently prove that binary was built from that source.

Run on the target host (use `python` on Windows if that is its installed command):

```bash
python3 Tools/Editor/EditorTargetEvidence.py record \
  --editor /path/to/NexoraEditor --project /path/to/disposable-project \
  --output /path/to/new-evidence-bundle --commit FULL_40_CHARACTER_SOURCE_SHA \
  --backend vulkan --gpu-driver 'actual GPU / driver version' \
  --monitors 'monitor models and observed scales' --display-kind physical
```

Use `--backend dx12` only when the Windows surface actually selected DX12. The output directory
must be new and outside the repository. The recorder first saves all rows as blocked, runs a
bounded 240-frame graphical smoke (60-second deadline), and preserves its stdout/stderr. A bundle-local recent-project list isolates the drill from the
operator's normal recent-project settings. Smoke
requires matching acquired/presented counts, nonzero native UI draws/uploads, no rejected textures,
and no recognized native validation diagnostics. It then prints the exact manual Editor argv.
Launch that binary separately and perform each prompted scenario. Press Enter for any unperformed
scenario. Record the observed DPI/IME, limitations, and the path to a screenshot, recording or log.
Artifacts are copied into the bundle under SHA-256 names; preserve the entire directory when sharing.
On Windows, the equivalent PowerShell invocation is:

```powershell
python Tools/Editor/EditorTargetEvidence.py record `
  --editor 'C:\Nexora\build\NexoraEditor.exe' --project 'C:\DisposableProject' `
  --output 'C:\Evidence\new-ed-m0-bundle' --commit FULL_40_CHARACTER_SOURCE_SHA `
  --backend dx12 --gpu-driver 'actual GPU / driver version' `
  --monitors 'monitor models and observed scales' --display-kind physical
```

Scenario notes should explain what the artifact proves. A screenshot alone cannot prove focus/input,
exactly-once text, resource lifetime, or recovery data preservation; use a recording and/or logs.

Every Linux record requires backend validation, glyph readability, Hierarchy selection, docking
and restart, typing/shortcuts, both wheel axes, held-input focus loss, resize/minimize/restore/close,
keyboard-only Recover and Discard after durable-journal termination, and failure/retry observations.
Windows additionally requires separate 100/125/150/200% observations, repeated moves between
monitors with different DPI, installed-IME start/update/commit, cancel, caret movement and candidate
placement at two explicitly recorded different scales. Follow the detailed procedure in
[the integration plan](../../Roadmap/en/Editor_ImGui_Integration_Plan.md#6-validation-commands-and-evidence-format).
The operator must build Development and explicitly attest to having performed the passed rows.

Validate a retained bundle with:

```bash
python3 Tools/Editor/EditorTargetEvidence.py validate /path/to/bundle/evidence.json
```

Validation recomputes status, scenario coverage, artifact hashes and smoke results; it does not
trust a saved `status`. Failed observations return `FAIL`. Missing/duplicate/unknown rows, missing
metadata/artifacts, changed files, cyclic artifact symlinks, virtual-display records and absent
attestation remain `INCOMPLETE`.
Both return exit 1. A complete operator record returns `COMPLETE_OPERATOR_RECORD` and exit 0.
This is evidence completeness, not independent verification of visual claims or milestone approval.
A reviewer must inspect the actual observations/artifacts against the plan before accepting ED-M0.
The tool cannot detect whether a person incorrectly labels a virtual display as physical.

`RecordEditorWindowsEvidence.ps1` remains a legacy bounded Windows smoke and preliminary interview.
Its v1 `PASS` does not cover the full DPI/scenario matrix and is not accepted by the new validator.
Re-record target-host acceptance with the Python recorder. Historical records must not be relabeled.

`build.editor_target_evidence` runs portable admission regressions without a window or GPU. Passing
it proves neither actual Windows IME/DPI behavior nor physical Linux rendering. Linux Xvfb tests
remain separate automation. No target-host acceptance is inferred from cloud execution.

## Editor Release download

Run **Actions > Editor Release > Run workflow** and choose `windows-x64`. Leave `release_tag`
empty to build a downloadable Actions artifact. To prepare a versioned GitHub Release, first
create an `editor-vMAJOR.MINOR.PATCH[-suffix]` tag, manually run **Build** at its SHA, and wait
for it to succeed. Creating a tag does not start a build. Select that tag in the workflow's branch/tag selector and enter the same `release_tag`.
The workflow requires the tag to identify the run's exact commit and the latest manually initiated Build
at that commit to have succeeded. Existing releases are never overwritten.

The workflow calls the existing Windows packaging workflow, including its 32-cycle extracted
Editor script-reload gate. A passing release run creates a **draft** with the exact verified ZIP,
SHA-256 sidecar and extracted-package verification logs. Publish the reviewed draft to make it
available from GitHub Releases. Artifact-only runs never create a release.

Download the `NexoraEditor-Windows-x64-<source SHA prefix>.zip`, extract the **entire** folder,
and double-click `NexoraEditor.exe`; no command arguments or engine checkout are required.
Keep its DLLs, `Runtime/`, `Tools/` and licenses together. The installed private Player and
CMake/Ninja/Zig resources support Build/Play without a separate compiler installation.

This is a versioned **Development/Modular** Editor distribution, with testing enabled;
Nexora's game `Shipping` configuration intentionally disables Editor targets. Release is the
GitHub distribution mechanism, not a claim of completed Editor milestones. Only Windows x64
DX12 currently has this complete package/extracted-startup gate. Linux/macOS Editor releases
need their own dependency closure, launcher and relocated native acceptance before being offered.
Hosted verification does not establish independent clean-host, physical GPU, DPI or IME acceptance.

## Windows Editor-only download

The packager requires a Windows GUI PE subsystem and rejects old console-subsystem Editors.
Relocated startup/CLI verification explicitly checks console_attached=0 through an opt-in process
diagnostic while still validating redirected output, exit codes and Unicode project arguments.

The **Windows Editor package** Actions workflow builds the current Development Editor with DX12.
Download its `NexoraEditor-Windows-x64-<full source SHA>` artifact from a successful run. The artifact
contains a ZIP, its SHA-256 sidecar and hosted Windows verification logs. Extract the ZIP into a new
folder; keep the EXE, DLLs and licenses together. This replaces neither an existing package nor a
project. `build-info.json` records the source commit; `inventory.json` hashes every shipped file
except itself. Verify the ZIP with PowerShell `Get-FileHash -Algorithm SHA256` against the sidecar.

Double-click `NexoraEditor.exe` for the project browser; no arguments are required. `Run.cmd`
also forwards arguments unchanged. Explicit project/create CLI commands remain available:

```powershell
.\NexoraEditor.exe --help
.\NexoraEditor.exe --create-project=G:\proj\NewOnmyoji "--project-name=Onmyoji Survivors" --graphical
.\NexoraEditor.exe --project=G:\proj\OnmyojiSurvivors --graphical
```

Creation requires a new project descriptor and rejects an existing one. Open an existing Nexora
project with `--project`; do not recreate it. This package contains no Player, AssetCompiler,
Studio, source or Zig toolchain. Separately compiled gameplay modules and their requirements are
outside this Editor startup package.

`PackageWindowsEditor.py` requires Windows, MSVC `dumpbin`, an explicitly selected x64 CRT redist
folder and the fetched Dear ImGui license. OpenSSL-linked builds also require the matching explicit
OpenSSL installation and its license. It copies the recursive import closure, rejects missing
or unclassified dependencies, and refuses an existing output directory. Before producing a ZIP,
it relocates the package to a Unicode path, restricts PATH to Windows system directories, checks
CLI help/create/reopen/duplicate rejection and runs 120-frame open plus eight-frame creation DX12
smokes. Logs survive failure; a failed verification does not produce a delivery ZIP. Its portable
synthetic tests run with `python -m unittest discover -s Tools/Editor/tests -v`.

Hosted Windows rendering checks do not establish physical DPI/IME, game integration or clean
Windows installation acceptance. Existing Editor milestone acceptance requirements remain open.

The packaging task cleans up superseded `Build` runs only on its exact
`build/editor-windows-package` branch and only for the repository owner's runs. Both events at the
current branch head remain required; other branches and actors are excluded.

Windows camera persistence retains native filesystem paths when creating its temporary file,
so opening and closing an Editor project under a Unicode directory does not narrow its camera
metadata path through the active ANSI code page. The relocated graphical package check exercises
this shutdown path as well as initial rendering.


The packaging command optionally accepts `--game-runtime-profile`, `--cmake-root`, `--ninja`,
`--zig-root` and `--ninja-license` together to include game-building support. This stages the
native game host and flat dependency profile privately under Runtime, and executable-relative
CMake/Ninja/Zig under Tools. Compiler standard libraries and CMake modules are required tool data;
no Nexora or game source checkout, examples, or extra 2D applications are copied. Each distribution's
licenses remain included. The packager checks the staged compiler with `zig version` and records
`game_build_tools.zig_version` in `build-info.json`. Only Zig 0.17.1 is accepted.
The Windows delivery workflow supplies all five paths, pins Zig 0.17.1,
CMake 3.31.6 and Ninja 1.12.1, and builds the native ProjectPlayer. Editor-only mode remains an
optional packaging utility; it is not the complete Editor delivery contract.
The graphical and CLI build paths resolve the same installed profile/tools; a CLI build may omit
all runtime/tool options to use that installation. ✅ Actual relocated Editor/script-game
verification, ZIP extraction and all 41 source-head CI checks pass in PR #721. See the
[acceptance record](../Build/evidence/ProjectSceneDelivery-Acceptance-2026-10-26.md);
this does not claim independent clean-host or complete Editor milestone acceptance.

A packaged `build-info.json` marker makes game-build dependency lookup installation-only: a missing
private Runtime/profile or tool cannot silently use a build-PC path. Unmarked development Editors
may use CMake's actual configured Player profile path, including POSIX per-target output layouts.

Complete delivery additionally extracts the actual ZIP, admits every inventory hash and the single
public Editor executable, then repeats relocated startup and shipped-tool script Build/native game
verification. That extracted Editor enters the same Play command with the newly built module for
1,200 presented frames, three scene commits, native draws and unchanged authored-source hashes.
Failure removes the archive instead of publishing a partially verified delivery. These hosted DX12
process receipts do not claim physical input, Windows pixel readback or clean-host acceptance.

Native Windows game admission additionally rejects console PE subsystem for the private player
and exported Game.exe, verifies their identical bytes and Unicode/redirected CLI, and launches
Game.exe directly with no arguments and ordinary flags. It monitors one responsive native window,
no console or child process, waits for real successful native presents, sends WM_CLOSE, then checks
actual frames/gameplay updates, drain and exit 0. Staged and extracted installations repeat this
check alongside the unchanged 100-frame/three-commit game and 1,200-frame Editor Play admissions.

## Windows Build workflow diagnostics

`editor.windows_build_workflow` retains its private fixture evidence under
`Tests/Editor/windows-build-workflow/` in the desktop Build artifacts, including failed runs.
Each owned Editor captures `*.diagnostics.json`, compatible `*.inputs.json` and the raw bounded
`*.project.build.json` before normal close or failure termination. Startup-window failures also
capture and drain the process they launched. Capture errors cannot skip failure termination.
Repeated cleanup after process exit preserves the successful pre-termination capture.

The diagnostic JSON records intended control/text input, posted UTF-16 message units and results,
owned-window geometry/DPI/focus, numeric foreground ownership, changed draft/display-buffer
observations, delivered requests and save results. It reads only this fixture's project and logs;
it collects no foreign window titles or screenshots. Saved bytes are capped at 256 KiB, stderr
inspection at its last 4 MiB, input/native events at 2048/8192, and parsed observations at 128 per
kind. Missing/unreadable/truncated data, byte offsets, captured-byte hashes and before/after file
metadata are explicit. A hash describes captured bytes, not an atomic filesystem transaction.

The native fixture checks exact Unicode/mode/save observations on success and deliberately aborts
a third idle owned Editor to exercise real pre-termination capture. Portable tests change saved
bytes during process drain to prove ordering, check startup/capture failures and bounded malformed
data, and preserve the three-click/UTF-16 input protocol. All original native Build/Run/rollback/
cancel assertions, input sleeps, operation deadlines and the 360-second CTest limit remain.
Diagnostic timing can affect symptom frequency; passing these checks does not establish or fix
the intermittent settings-save cause (`nexora-gu7.38.11`) or accept physical/clean-host workflows.

## Extracted Editor source-edit reload gate

`PackageWindowsEditor.py --script-reload-cycles=32` adds the actual Windows Editor source-edit
workflow after existing real-ZIP extraction/relocation admission. It requires the complete private
SDK/toolchain. The Windows Editor package workflow enables this gate automatically on the active
`build/editor-logo-splash` implementation branch and for explicit workflow_dispatch runs (90-minute
job limit). Other explicitly invoked packaging retains its existing35-minute job limit and passes0 cycles. The full gate must be run and pass before accepting the script-reload delivery.

The native harness uses the real Ctrl+P command, preserves source timestamps while changing Zig
bytes and requires32 consecutive accepted replacements in the same Play session. Counter and
Scene/entity handles must survive; the old code keeps dispatching during compilation. Stop occurs
while an observed owned compiler process is active; retained process handles and Windows Job
accounting prove the tree drained. The harness owns a kill-on-close Job for only its Editor/SDK
children, including abnormal helper termination. Ordinary Editor close/input behavior is unchanged.

The per-candidate120-second, startup35-second, responsiveness500-ms and normal-close10-second
limits remain. An aggregate one-hour harness bound leaves room for cleanup before its70-minute
packager bound. The packager rejects a nonzero/timeout child, incomplete32-cycle receipt, reset
state/handles or residual owned processes, and verifies installation inventory again afterward.
Any failure removes the ZIP rather than publishing it. Wrapper stdout/stderr and native logs
remain under `verification/extracted/script-reload*`. Hosted Windows evidence remains separate
from Linux gates and from physical-device/clean-host acceptance.

Startup pixel tests use an owned small foreground launcher as a controlled interactive-parent
precondition. It is not an Editor HWND, has no taskbar entry and is never counted as Editor pixel/input
acceptance. The real Editor child retains its PID/class, hidden-first-frame, pixels, response and
shutdown checks; the splash constructor/preparation must still avoid stealing focus. Foreign
application content/topmost state and desktop/display configuration are not changed. The hidden
Editor itself now fits its outer bounds to the monitor work area before its first real draw.

The extracted-ZIP script gate also requires four production failures (compile, state restore, candidate initialization, and candidate start after a private World write). Each rejection must retain the active module generation, strictly advancing counter and Scene/entity handles; old updates check World state before writing. A subsequent valid source must commit and dispatch without reset, before the existing compilation-cancellation and process-drain checks. Partial checkpoints survive runner interruption but cannot admit a package or replace the final PASS receipt.

The existing input-desktop selector is shared by startup and script acceptance. Isolated native commands require explicit `NEXORA_NATIVE_TEST_INPUT_DESKTOP=1`; this changes only the calling thread/children, never the user's desktop. Each actual Editor process starts immediately from its owned foreground launcher, after any fixture CLI preparation. Foreground ownership is checked before every key chord; absent ownership fails without sending keys to other applications.

The Windows launcher uses a32×32 Button inside the primary work area, with thread-local physical
coordinates. It pumps a bounded foreground acknowledgement. If direct activation is denied, it
clicks only its hit-tested owned interior, after rejecting capture/menu modes or held mouse buttons.
It acknowledges the actual owned mouse-up before restoring the pointer. Product focus/topmost
behavior and Editor deadlines are unchanged. The workflow runs three native launcher-only trials
after the original startup gate and retains their records separately from Editor acceptance.
See the Windows [foreground contract](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow)
and [point ownership contract](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-windowfrompoint).

## Read-only hosted package receipt audit

The manual **Editor Evidence Audit** entry optionally accepts `evidence_artifact_id`. Supply
the original package run, exact40-character source SHA, one completed package job in
`evidence_job_ids`, and its matching artifact ID. Without the artifact input, the original log
audit path stays selected. Both paths use read-only repository/Actions permissions and never
execute archive contents, rerun native tests or alter the original producer's conclusion.

The package reader requires the successfully completed manual Windows Editor package workflow,
same repository/source/run/attempt/job/artifact identity, and an unexpired artifact. It checks
the downloaded outer digest/size, actual inner Editor ZIP/sidecar (LF or Windows CRLF), packaged source/build identity
and every inventory hash. Only allowlisted staged/extracted/native-game/reload JSON receipts
are reported;32 replacements, four rejection classes, valid recovery, preserved counters/handles
and clean owned-process teardown must remain complete. A failed reader does not reclassify the
original native result. Initial CLI control-sequence refusal is retained before its explicit raw
file retry; unrelated failures do not enable that option. Token/signed-URL diagnostics are redacted.

The reader rejects unsafe paths, symlinks, duplicate Windows names, encrypted/unexpected compression,
duplicate/non-finite JSON, partial receipts and mismatched hashes. Bounds are2GiB per compressed
archive,6GiB declared expansion,50000 entries and8MiB per JSON member. Archives are read only in
owned temporary storage and removed; the audit uploads text receipts/hashes rather than binary
or image data. Console JSON is capped at512KiB. Original and collector source SHAs stay distinct.
This is artifact-byte/evidence inspection, not new native execution, rendered-image review,
physical/clean-host/native2x acceptance or a substitute for applicable current-head full CI.
✅ Hosted byte/receipt inspection passes at collector96154740 in audit47091479909; original producer7e85dbcc and collector sources remain distinct.

The first hosted reader47090836317 at818102c9 failed sidecar framing after its synthetic guards
passed; original7e85dbcc package47086192366 remains successful. The parser now accepts exact LF
or CRLF framing while preserving sidecar bytes, digest and filename checks; extra lines/carriage
returns still fail. This collector failure is retained separately from the original native result.

## ✅ Source7e Windows Editor ZIP and native reload (2026-12-03)

Manual [Windows Editor package47086192366](https://github.com/jimlee1972/Nexora/actions/runs/47086192366),
job144182784552, succeeds at exact source `7e85dbcc7969e86b4b976c519400821525130fc3`.
The actual archive is extracted/relocated before native Editor/installed-tool Build/game checks.
Branding/startup registry5/5 passes, zero skips. The [delivery artifact15708584821](https://github.com/jimlee1972/Nexora/actions/runs/47086192366/artifacts/15708584821)
contains the Editor ZIP, sidecar and original verification records; no Release was published.

✅ Read-only collector `961547401a2e26b9cc6e895f98e91b6d9f86e2fd`,
[audit47091479909](https://github.com/jimlee1972/Nexora/actions/runs/47091479909)/job144201309605,
passes8 original parser plus13 package guards and reads the original artifact bytes. Outer
129255309bytes match SHA256 `62223feeacab0c2d09c06f4bda48c71b09891863a2b34e863fde5962ec44faed`.
Actual `NexoraEditor-Windows-x64-7e85dbcc7969.zip` is135852764bytes, SHA256
`9b1977bc5eafd6e0b13f4313e5b8ab9115c50109c14901c2c313482ddf9f3886`.
All27550 inventory hashes match; packaged source/build identity and the original CRLF sidecar
are preserved. The initial818102c9 collector47090836317 remains failed for LF-only framing;
accepting exact LF/CRLF fixes the reader without changing the original successful producer.

Actual original JSON contains33 observations0..32 and32 accepted replacements, real Ctrl+P,
preserved source mtime, stable Scene/entity handles and strictly increasing counters. All four
compile/restore/initialize/start failures reject while old dispatch continues; valid recovery40
commits. Stop cancels observed owned compilation and leaves0 owned processes. Original scope is
**Windows native Editor configured3D Play; Sprite/device acceptance remains separate**. The
collector executes no binaries or native tests. Rendered-image/native2x/physical/clean-host/full
parent gates remain unaccepted; source7e full Build47079959707 succeeds:23 jobs/one expected optional skip.

For original Linux Build artifacts, select `evidence_artifact_kind=linux-workflow` and supply one
matching Linux desktop or dedicated Editor job plus its artifact. This additional read-only mode
inspects interleaved/source-process JSON and verifies original capture byte hashes; it does not
render images or extend Windows ZIP/native3D receipts into Sprite/device acceptance. The default
Windows package and empty-artifact log routes remain available. See the
[Linux artifact contract](../Build/README.md#read-only-linux-workflow-artifact-receipts).

✅ Linux byte/receipt audits47108621065 and47108804080 at reader8d inspect both original source7e
archives with four clean source-process receipts, interleaved5/13 and11 capture hashes each.
This adds original artifact retrieval evidence alongside the separate Windows configured3D ZIP
receipts. The initial c1 collector failures remain recorded; no image/native2x/physical/full-parent
acceptance follows. See [exact source-bound observations](../Build/evidence/EditorWorkflow/Linux-Artifact-Receipts-2026-12-03.md).

Optional `evidence_artifact_kind=linux-source-workflows` extends the read-only Linux contract to
the original SDK33/services/reimport70 receipts. It preserves the existing package/log/interleaved
routes and requires the scenario's own fields; reopen belongs only to reimport. ✅ Actual hosted
verification passes in reader4fac audits47123039273/47123616509 at original7e, covering SDK33/
seven rejects/Stop and reimport70/Build/reopen. See [source identities and exact observations](../Build/evidence/EditorWorkflow/SDK33-Reimport70-Artifact-Receipts-2026-12-03.md). Native/image/device/parent acceptance remains separate.

The separate `linux-compiler-close` evidence mode can inspect the successful original full Linux
or opt-in compiler-close artifact and its real compiler ancestry/native-close/zero-cleanup
receipts. [This scope](../Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md) is
✅ accepted for focused source199d9fe: run47238333063 passes2/2 and audit47239677960 verifies
the original archive/two JSON receipts. ✅ Later source3ab3 full Build47240155497 and five
actual audits verify both full Linux receipt sets and clean close scopes. Source3ab3 was not merged
after main52713653 advanced; latest integrated-source CI/delivery remain pending. Original SDK33
Stop-then-close is retained as a separate workflow.
Reader PR853 itself is delivered as089846f4 after full source8c291 CI and actual archive/log reads.
