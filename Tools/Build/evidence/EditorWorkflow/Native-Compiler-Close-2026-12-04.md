# Native Editor close during SDK compilation

Status: implementation and pure guards are present; focused/native/full-source acceptance is pending.
The synthetic guards do not certify a native run.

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
