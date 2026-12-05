# Navigation traversal policies — selected Linux native acceptance ✅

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

Native acceptance passed ✅ at exact source `8d6dd242587ffc842f13988903f80a68a8e5661e` in manual
[Cloud Action 47308755697](https://github.com/jimlee1972/Nexora/actions/runs/47308755697): 67 client / 29 headless per link mode, 192 required executions,
zero skips/failures/errors. All four passed actual action/cost/metadata/snapshot/Core query cases;
both clients passed real Runtime file/residency exact-policy/cost handoffs. Downloaded JSON/JUnit
independently matched exact source/recipe/required names, traversal/Runtime and retained off-mesh/
AAC/mixer proof markers, actual ONNX/FFmpeg/ICU/font SDK identities and linked codec/ICU versions.
Unselected native GPU/2D matrices were not executed or claimed.
[PR883](https://github.com/jimlee1972/Nexora/pull/883) merged as `2933981aaae2242377675c007b8dc3af4d67a5e6` with the identical tested tree.
The [durable receipt](../Hardening/traversal-policy-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/SDK/evidence hashes. Manual strict Cloud requires 67 client / 29 headless cases per link mode,
192 executions, retaining the earlier 188 cases. No local configure/build/CTest/native execution.
Physical/non-Linux, character action execution/collision/animation, radius clearance, Recast/dynamic
obstacles, physical-duration cost models, production authoring and full V2-M7 remain open.
