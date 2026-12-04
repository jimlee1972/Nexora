# Native Editor close during SDK compilation

Status: ✅ focused native close and original receipt inspection pass at source
`199d9fe8faab8ef44ce09f47cb176d87c70191ff`. Final-source full Build, reviews and PR858 delivery
remain pending. Synthetic guards alone do not certify a native run.

`editor.linux_script_compiler_close` starts the real configured Editor/ScriptProject fixture,
requires the initial admitted generation and its first dispatched Update, then saves generation1.
It observes the actual configured Zig `build-lib` process consuming the newer canonical snapshot:
PID/starttime/UID, executable, complete owning Editor ancestry, argv and source bytes are checked
again immediately before `WM_DELETE_WINDOW`. A progress message is not compiler liveness.

The case sends no F5 Stop before close. It requires `native-close`, Editor exit0 within15s,
unchanged admission records, no generation1 dispatch, unchanged expected authored/Scene bytes,
initial Stop/Destroy and the observed compiler's exit. A separate existing descendant supervisor
must report original0/leftovers0/survivors0/exit0 without rescuing a passing case.
The new whole-case bound is240s, covering the bounded initial compilation and close phases;
the original SDK33/interleaved/reimport/control cases retain
their inputs, oracles and deadlines.

Receipts use `artifacts/editor-native-compiler-close/` and the separate
`artifacts/editor-native-compiler-close-process-scope/`. They do not add a fifth record to the
original four-source-process directory. Both full Linux upload inventories retain these paths.
Failures retain the first error, streams, owning process context and regular project/state files.

Explicit authorized manual diagnostics select `native_suite=compiler-close` in
`twod-native-diagnostics.yml`; the default Editor and ray-input suites retain their prior tests.
The two selected cases are `editor.native_compiler_ownership` and the native close case.
After the original producer completes successfully, `editor-evidence-audit.yml` with
`evidence_artifact_kind=linux-compiler-close` reads only the exact source/run/attempt/job/artifact
and its two bounded JSON records. It verifies ZIP size/digest and the actual receipt fields,
without executing archive contents. Full Build plus current-source full Linux archive/log checks
and required reviews remain necessary for final delivery.

Local pure guards: `python3 Tests/EditorImGui/NativeCompilerOwnershipTests.py` passes10 tests;
`python3 Tools/Build/TestAuditEditorCompilerCloseEvidence.py` passes7 tests. Negative cases cover
foreign/reused/dead/stopped PIDs, broken ancestry, wrong executable/source, stale observations,
Stop/late admission, authored mutation, supervisor rescue, unsafe/partial/foreign archives and
digest-before-inspection. These are synthetic observations, not a native-close acceptance.

The baseline is merged main089846f4: PR853 delivers qualified source8c291 with identical tree,
full manual Build47213065641 and three current-source audits47229184884/47229331359/47229438324.
That baseline verifies the existing SDK33 Stop-then-close workflow; this new direct-close-while-
compiling case is a separate acceptance. Image/nativeOS2x/physical/clean-host/full ED-WF parents
and the original unclassified ray failure remain outside the accepted scope.


Actual focused evidence — 2026-12-04

✅ Manual [native run47238333063](https://github.com/jimlee1972/Nexora/actions/runs/47238333063),
attempt1/job144723283836, succeeds with the complete two-case inventory: ownership0.12s and
native close34.35s, total34.49s, zero failures/skips. The three unrelated diagnostic jobs are
expected skipped selectors. This is a focused native result, not a full Build qualification.

✅ Manual read-only [audit47239677960](https://github.com/jimlee1972/Nexora/actions/runs/47239677960),
attempt1/job144727753495 at the same source, passes55 pure guards and actually reads artifact
15790086120,17,348 bytes, SHA256
`9523cf026d986879c61db7c92d1dd46f68e9fb6537e4ff62121c9d5c2b8eba7e`.
It verifies the original two JSON members and exact producer/source/run/attempt/job identities.
Text artifact15790937091 is3315 bytes; API and upload SHA256 agree:
`fbb63aedd882b40254c8391d2e4023efae3956f1883230650e971fb1d6cebdd7`.
The collector executes no native/archive code and renders no images.

The actual owned chain has seven processes: Editor4435/start24452/UID1001 through CMake,
Ninja, shell and CMake wrappers to configured Zig4614/start27806/UID1001. Zig `build-lib`
consumes source1 SHA256 `79bde0a6bcd0ea0a34a4e1cb3dbb31bd2af97457dca2ddd2fa680c6aadeb6792`.
The rechecked sample precedes native close by0.329265ms, within the original500ms bound;
Editor exit follows close by131.563447ms, within the original15s bound. Actions are exactly
launch Play → save generation1 → `WM_DELETE_WINDOW`. No F5/Stop is sent first.
The initial code0/generation1 dispatch has ticks1; admissions stay exactly `[["1","1"]]`,
generation1 never dispatches, exit is0/reason `native-close`, and the observed compiler is gone.
All23 authored/Scene hashes match the expected post-save bytes; only `Scripts/game.zig` differs
from the pre-save inventory. The independent subreaper receipt has original0/leftovers0/
survivors0/exit0, no interruption/error and no supervisor rescue.

See [the source-bound JSON record](Native-Compiler-Close-2026-12-04.json) for exact original
receipt paths/hashes, actual observations and decoded-log hashes. Source199d's focused proof
does not qualify a later source automatically. Full final-source manual Build and fresh actual
Linux archive/log audits, then required reviews and expected-head delivery remain required.
Live project-switch, rendered-image review, nativeOS2x, physical/clean-host and full ED-WF
parents remain unaccepted; all original failures and other contributors' claims remain intact.
