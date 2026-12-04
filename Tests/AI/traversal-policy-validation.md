# Navigation traversal policies — native validation pending

The [AI contract](../../Engine/AI/README.md#per-query-traversal-abilities-and-costs) adds canonical
owning action policies, directed action metadata/costs and per-request scheduler snapshots. Typed
route consumers require the exact current policy and recheck actions. The
[Runtime owner](../../Engine/AIIntegration/README.md) preserves mapped/selected/ready tile gates.

`ai.navigation_traversal_policy` requires actual graph search and Core workers:

- Different abilities/costs in one world; forbidden actions choose a real ordinary walking
  alternative or Unreachable. Authored and per-agent costs independently change route selection.
- Copied canonical values, order-independent equality, explicit unlisted-action behavior, invalid
  IDs/duplicates/nonfinite/negative/oversized costs and all64 allowed action entries.
- Directed metadata binds only real edges, rejects invalid/duplicate/oversized records atomically,
  admits512 valid entries and retires old metadata before node IDs are reused.
- Actual off-mesh routes expose authored plus policy cost once in either direction. Changed
  ability/cost rejects consumption without world-generation change; forged forbidden-action paths
  reject. Legacy consumers refuse filtered paths; explicit ordinary same-face consumption works.
- Synchronous per-agent isolation, immutable Submit snapshots after host mutation, actual gated
  Core dispatch, old-policy consumption refusal and coalescing/cancellation of superseded work.

`runtime.v2_m7_navmesh_cell_streaming` adds a real policy-aware Core request and exact-policy
handoff over cooked files/Runtime demand. It checks planned cost, rejects legacy/changed-policy
consumption and denies filtered routes through unselected still-resident endpoint tiles. All prior
off-mesh, surface-funnel and residency assertions remain required.

Native acceptance is pending. Manual strict Cloud requires67client/29headless cases per link mode,
192 executions, retaining the earlier188 cases. No local configure/build/CTest/native execution.
Physical/non-Linux, character action execution/collision/animation, radius clearance, Recast/dynamic
obstacles, physical-duration cost models, production authoring and full V2-M7 remain open.
