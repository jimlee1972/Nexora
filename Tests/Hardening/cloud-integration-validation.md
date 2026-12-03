# Combined cloud candidate: validation status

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
