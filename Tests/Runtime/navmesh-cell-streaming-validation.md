# Runtime cell to NavMesh streaming — native validation pending

`runtime.v2_m7_navmesh_cell_streaming` is an authored CPU integration case enabled by the existing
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

No native result is claimed before the explicitly requested manual Actions complete. No local
configure/build/CTest runs. The earlier [86-case receipt](../Hardening/cloud-native-acceptance-2026-12-03.md)
applies to its pinned source and cannot accept this new bridge case.
