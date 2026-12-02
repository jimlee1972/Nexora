# Headless integration and 24h soak: validation status

Code and static checks only. No configure/build/CTest, native executable, supervisor, evidence test,
smoke, 24h run or Action dispatch was executed. AGENTS.md requires explicit manual execution.
No native/24h acceptance artifact exists and V2-M12 remains open.

The [contract](../../Tools/Hardening/README.md) describes the actual AI/Core/Network workload,
Linux measurements, independent process/clock identity checks, bounded evidence and exact thresholds.
The [manual Action](../../.github/workflows/headless-soak.yml) provides hosted short smoke,
long-lived self-hosted 24h execution and separate immutable-source artifact collection with fresh
credentials. Prepared entry points are not evidence that a runner exists or any job succeeded.

Authored, **not executed**:

- `hardening.headless_integration_smoke`: actual navigation jobs/cancel/stale graph snapshots,
  DTLS request/echo/reconnect, 32-mapping lifecycle, bounded diagnostics and real process metrics;
  parent identity/time/source/binary validation and post-warmup envelopes.
- `hardening.soak_evidence_contract`: synthetic parser-contract inputs reject altered source,
  duplicate/reordered checkpoints, booleans, wrong work counters, clock/gap tampering, missing end,
  mapping/trace/RSS/FD/thread growth and RSS trends. A short synthetic smoke never becomes 24h.
- Manual prerequisite gate: existing AI navigation jobs, independent-process native DTLS, all three
  session-epoch backends, synthetic evidence contract, headless dependency closure, cooked NavMesh
  and its linked diagnostics case; exact nine tests with no skips.
- Manual actual 60s or 86,400s continuous supervisor process; local terminal evidence revalidation;
  explicit later collector revalidation/upload for a real 24h run. No staged short-job summation.

Static checks performed:

- `clang-format --dry-run --Werror Tests/Hardening/HeadlessSoak.cpp`.
- Python AST parsing of five new scripts/tests and the embedded Action check; YAML manual-only input,
  job/collection paths and shell argument inspection; no Python module/fixture was executed.
- `git diff --check` and changed local Markdown targets; root README unchanged.

Read-only runner discovery via `gh api repos/jimlee1972/Nexora/actions/runners` returned HTTP 403,
so no eligible runner availability was established. No remote runner, infrastructure, authorization
setting or build was modified. Pending actual manual tests and a confirmed persistent cloud runner
must remain explicit blockers; one short result or a native unavailable skip cannot close this task.

This harness uses navigation/transport foundations in the combined candidate; the new cooked
NavMesh/diagnostics integration is a separate prerequisite. It is not the five complete reference
projects, new cooked NavMesh/remote diagnostics integration, signed LiveOps/DDC/text/media long soak,
GPU streaming or real mobile thermal acceptance. Those gates require their own current-source
integration and evidence. Keep the goal/task open until their applicable acceptance is satisfied.
