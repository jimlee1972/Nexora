# Combined cloud candidate: validation status

Assembled source and static checks only. No configure/build/CTest, native cross-component fixture,
combined Action, smoke or 24h run has been executed. Explicit manual execution remains required by
AGENTS.md; all component/production gates remain open.

The [candidate contract](../../Tools/Hardening/CloudIntegration.md) records the pinned PR831–836
sources, integration adjustments, new linked NavMesh/DTLS-diagnostics test and the manual acceptance
recipe. Existing source PRs are neither merged nor closed merely because this candidate exists.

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

A candidate-only bridge from the existing manual Build Action calls the same-commit reusable
acceptance before the new workflow is registered on main. The callee rejects nonmanual events;
existing Build regression jobs remain. The prepared combined gate selects 26 client / 16 headless tests
in both Modular and Monolithic modes. Registry/backend/source guards and exact no-skip JUnit results
are required, with real Slang/font/HTTP/FFmpeg/crypto dependencies. It also builds client Runtime
with both optional native modules OFF and checks their absence. Short smoke is not 24h and selected
Linux profiles do not replace applicable platform/regression checks or complete V2 acceptance.

The 24h profile still needs explicit manual execution and a confirmed persistent self-hosted cloud
runner. Previous read-only runner discovery returned HTTP403; no infrastructure was changed. Full
reference projects, device GPU/thermal, production hosting and component limitations remain open.
