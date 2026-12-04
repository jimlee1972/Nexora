# Typed off-mesh routes — native validation pending

The [AI contract](../../Engine/AI/README.md#explicit-off-mesh-traversal-routes) adds an owning255-link
catalog and stable directed connector anchors above unchanged NXNM v1 geometry. ResolveRoute
returns separate surface-funnel legs and explicit action handoffs, preserving gameplay authority.
The [Runtime residency owner](../../Engine/AIIntegration/README.md#explicit-off-mesh-route-handoff)
also checks mapped/selected/ready tiles before resolving any graph node or action.

`ai.navmesh_offmesh_links` requires actual graph search and checks:

- Dormant catalog before loads, activation only with both endpoint surfaces, one-way reverse refusal,
  bidirectional traversal, canonical projected handoffs and independent surface/gap-height sampling.
- Surface-only APIs reject connector paths; typed actions retain IDs/direction/tile identity and
  adjacent leg endpoints. Identical catalogs are no-ops; replacement invalidates old generations.
- Unload removes both anchors; reload preserves stable IDs. Copied output survives mesh retirement.
- Invalid IDs/action/coordinates/tile IDs/snap/corridor patterns, same-face links, duplicate and
  oversized catalogs, atomic geometry refusal, forged reverse and stale/oversized/endpoint paths.
- All255 links, copied catalog ownership, deterministic equal-cost ties, maximum tile/link IDs,
  same-tile island links without region self-edges and ordinary same-point surface routes.
- Real gated Core snapshots: disabling a link suppresses old completion as Stale; a newly enabled
  current-generation query resolves into typed surface/action output.

`runtime.v2_m7_navmesh_cell_streaming` adds actual cooked files, Runtime demand, Core load/query
jobs and typed handoffs. Only mapped catalogs admit; unselected endpoint tiles still physically
resident after bounded earlier unloads cannot publish an action. Existing demand/pin/retry/late-
result and surface-funnel assertions remain required.

Native acceptance is pending. Manual strict Cloud requires66client/28headless cases per link mode,
188 executions, retaining the earlier184 cases. No local configure/build/CTest/engine execution was
performed. No physical/non-Linux, actual jump/climb/collision/animation, per-agent ability filtering,
authored cost/duration, radius clearance/Recast/dynamic obstacles, signed/serialized link catalog,
production authoring or full V2-M7 acceptance is inferred.
