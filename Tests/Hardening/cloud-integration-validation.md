# Combined cloud candidate: validation status

✅ Selected Linux matrix acceptance passed on merged main `6401bd55`: client27/headless16 in
both Modular/Monolithic modes, 86 case executions, no skips or failures. See
[actual evidence and scope](cloud-native-acceptance-2026-12-03.md). Full V2/24h/device/production
acceptance remains open. The notes below retain the earlier preflight/run history.

## Current-source acceptance follow-up (2026-12-03)

PR845 and PR847 were merged externally into main `9e893c71`. The user now explicitly requests
manual cloud acceptance, follow-up PR and merge. Read-only inspection found that the merge retained
the bilingual M12 post-merge note from PR845 while PR847's source manifest still recorded those
two documents before that note. The reviewed difference is documentation only; update both exact
snapshots without exemptions or changes to native code, test requirements or checker strictness.

The earlier [Build 47017651752](https://github.com/jimlee1972/Nexora/actions/runs/47017651752)
at PR845 source `e1aeace8` passed all four cloud matrix jobs; its overall failure was the Linux
desktop CTest job (and required result aggregate). That older run does not accept the new root
translation/warp source. Current-source matrix and applicable regression results remain pending
until the explicitly requested new manual Build completes; no local native command is run.

The first current-source Build [47045637618](https://github.com/jimlee1972/Nexora/actions/runs/47045637618)
at `0a3b2fbe` failed GitHub's workflow validation before creating any jobs. The nested diagnostic
workflow's optional `evidence-audit` job requests `actions: read`, but the Build → Cloud caller
chain capped it at `actions: none`. Propagate only `actions: read` through that call chain and
explicitly retain `contents: read` alone on the four cloud native matrix jobs. Preserve the optional
diagnostic mode, all manual-only triggers, every test and the required CI result aggregate.

PR839 was merged externally as `ada72d23`. The user-requested manual Build
[46892197675](https://github.com/jimlee1972/Nexora/actions/runs/46892197675) at `2dab7dd2` failed
before compilation: all four cloud jobs rejected changed root CMake snapshots, and documentation
routing rejected the missing changes dependency/guard on the cloud caller. No configure/build/CTest,
native cross-component fixture, smoke or 24h test executed. All native/production gates remain open.

This repair preserves the reviewed merged-main changes in three shared files, records exact blobs
and updates the four roadmap snapshots below. Build now gates cloud acceptance through `changes`
and includes it in `ci-result` on every full-build route. Existing routing tests and strict provenance
checks remain required. No automatic retry is dispatched; corrected-source native validation needs
an explicit manual run under AGENTS.md.

Repair verification: all 16 existing documentation-routing tests passed without changing their
assertions, the 60-file provenance check passed, and the merged 31-module graph is acyclic.
Changed Markdown/local targets, paired roadmaps, YAML/manual-only dispatch, aggregate dependencies
and whitespace checks passed. These are static/script checks, not compiled acceptance.

## Post-merge source inspection (2026-12-03)

PR844 was merged externally as `48c7e4fd`. Read-only inspection of that main source found two
additional snapshot mismatches introduced by the main integration: `Tools/Production/README.md`
documents numeric service binding without reverse DNS; `Tools/Production/TestSignedLiveOps.py`
uses `contextlib.closing` around four SQLite connections while retaining their transaction context.
The changes avoid resolver-dependent readiness and deterministic file-cleanup failures; the test's
fault, rollback and deduplication assertions remain unchanged. Both changes are preserved and their
exact reviewed blobs recorded. The V2-M12 language pair records this status too. No production
implementation or test is modified by this snapshot repair, and strict verification is retained.

Recent green Actions on source `6ebdeaa5` do **not** supply combined acceptance for main:

- [Cloud Action 46949549155](https://github.com/jimlee1972/Nexora/actions/runs/46949549155)
  ran only the opt-in Linux/Windows native 2D diagnostics; its `acceptance` job was skipped.
- [Build 46951690771](https://github.com/jimlee1972/Nexora/actions/runs/46951690771)
  passed its selected general regression jobs but contained no cloud-priorities matrix jobs.

These runs belong to an earlier source and separate scope. A new explicitly requested manual
Build at the repaired source, or direct Cloud Action with `native_2d_diagnostics=false`, must run
all four client/headless × Modular/Monolithic jobs with no required test skips. No new Action,
configure/build/CTest, native smoke or 24h execution is performed by this repair.

The [candidate contract](../../Tools/Hardening/CloudIntegration.md) records the pinned PR831–836
sources, integration adjustments, new linked NavMesh/DTLS-diagnostics test and the manual acceptance
recipe. Candidate assembly and external merging do not close the underlying acceptance tasks.

Static validation performed:

- Original PR metadata/heads/repositories matched the six recorded commits before assembly.
- All six commits replayed with provenance; additive CMake/module/docs conflicts retain every
  component and pending gate. Module graph: 30 modules, no cycles.
- Read-only provenance checker validates 60 component file snapshots plus explicit adjusted blobs,
  available replay markers and source-declared required test names. Its output says native_validation=not_run.
- Touched C++ clang-format dry run, Python AST, JSON/YAML/manual-only workflow checks and local
  documentation targets; git diff whitespace check; root README unchanged.

Authored, **not run**: `hardening.navmesh_remote_diagnostics` joins actual directory-cooked tiles,
Core read/query jobs, unload/reload staleness, surface corridor resolution, Linux process sampling,
actual DTLS RemoteSession delivery and bounded remote plugin attribution. It has no Runtime/renderer
link and skips only on an unconfigured DTLS backend; manual acceptance explicitly requires OPENSSL
and rejects any skip.

The existing manual Build Action calls the same-commit reusable
acceptance after successful change routing and aggregates its result. The callee rejects nonmanual events;
existing Build regression jobs remain. The prepared combined gate selects 26 client / 16 headless tests
in both Modular and Monolithic modes. A later authored CPU root translation case extends the
client set to 27, with no native execution claimed; see
[its validation status](../Animation/root-translation-validation.md). Registry/backend/source guards and exact no-skip JUnit results
are required, with real Slang/font/HTTP/FFmpeg/crypto dependencies. It also builds client Runtime
with both optional native modules OFF and checks their absence. Short smoke is not 24h and selected
Linux profiles do not replace applicable platform/regression checks or complete V2 acceptance.

The 24h profile still needs explicit manual execution and a confirmed persistent self-hosted cloud
runner. Previous read-only runner discovery returned HTTP403; no infrastructure was changed. Full
reference projects, device GPU/thermal, production hosting and component limitations remain open.
