# Runtime cell to NavMesh streaming — selected Linux acceptance

✅ The four selected Linux profiles passed in [manual Build 47156396622](https://github.com/jimlee1972/Nexora/actions/runs/47156396622)
at source `fb26d3b811f4eb7d89092f08e8670796a27ada26`: client28 × two link modes plus headless16 ×
two link modes, 88 executions with no skipped/failed/error cases. Downloaded artifact summaries,
exact JUnit sets, source/recipe digests and client stripping were checked independently; see the
[machine-readable receipt](../Hardening/navmesh-cell-native-acceptance-2026-12-04.json).
The new case actually ran in both client modes (Modular 0.0404s / Monolithic 0.0497s); those
observations are not a performance guarantee. General desktop/sanitizer regression also passed
in the same Build (23 selected jobs succeeded; one unused diagnostic branch skipped). The receipt
separately records the selected Linux matrix and the verified tree equality between tested source
and squash-merged main `f12dface`; it does not certify full V2-M7.

`runtime.v2_m7_navmesh_cell_streaming` is a CPU integration case enabled by the existing
AI Runtime bridge plus Large World feature. It links only AIIntegration (which already declares
Runtime and AI), and drives actual StreamingManager sources/budgets/character footprint pins,
Core worker jobs, directory-backed cooked triangle files and NavigationQueryScheduler snapshots.
See the [ownership and work-budget contract](../../Engine/AIIntegration/README.md).

Cases cover automatic demand load/retire, actual surface queries, unpublished query staleness,
immediate rejection of a still-physical retiring corridor, strictly increasing ticks, footprint
retention/release, cancellation of an in-flight read, transactional stopped-pool refusal, missing-file failure
latching and explicit retry, immutable/duplicate/wire-key catalog refusal, occupied-first/nearby
quota ordering, 34-cell pressure against a 32-tile limit, excessive-pin refusal, unknown manager
cells, and Runtime memory-budget admission changes. A cooperative read gate delays a real file
source for deterministic cancellation; it does not replace geometry or the actual Core scheduler.

The client recipe now requires this case plus the previous 27, explicitly checking both bridge
and Large World enabled. Headless remains 16 and does not gain Runtime or AIIntegration. The
source is conditionally compiled with Large World; the general feature-off/profile checks remain
applicable. Recast cooking, geometry/cell association validation, dynamic revisions/obstacles,
off-mesh links, funnel optimization, production movement and full V2-M7 remain open.

No local configure/build/CTest was run. The earlier
[86-case receipt](../Hardening/cloud-native-acceptance-2026-12-03.md) remains bound to its older
source; the new 88-case receipt above supplies separate evidence for this bridge. Neither receipt
claims continuous 24h, physical-device, full V2-M7 or production navigation acceptance.
