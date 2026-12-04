# Surface-preserving NavMesh funnel — native validation pending

The [AI contract](../../Engine/AI/README.md#surface-preserving-funnel-corridors) adds an explicit
ResolveFunnel over an existing scheduled simple corridor. The original centre/midpoint Resolve
remains available; the [Runtime cell owner](../../Engine/AIIntegration/README.md) now selects the
funnel after its existing demand, generation and retirement checks.

`ai.navmesh_funnel` requires actual triangle graph paths and checks:

- Straight strips at ordinary, large positive/negative offsets and different scales, independently
  known endpoints and shorter distance than the retained midpoint route; repeated and reverse paths.
- Analytic concave L/U obstacle corners and reverse traversal, without cutting missing cells.
- Piecewise affine terrain ridge retaining the exact crossing height; each output segment is sampled
  against an independent barycentric source-triangle/height oracle with no Locate snap allowance.
- Same-face, same-point, outer-boundary and collinear contact endpoints; hundreds of ordered portals
  through a near-capacity cooked tile; exact cross-tile seams.
- Empty/oversized/repeated/missing/nonadjacent/stale corridors and nonfinite/mismatched/unsnappable
  endpoints; refusal preserves live geometry and previously copied outputs; unload invalidates paths.

`runtime.v2_m7_navmesh_cell_streaming` additionally requires its real Core-job scheduled route to
produce the straight two-point funnel while the original midpoint route still has detours. Existing
streaming demand/pin/retirement and late-result oracles remain required. Existing navigation jobs,
NavMesh streaming and authenticated diagnostic regressions are retained in all applicable profiles.

Native acceptance is pending. The regular strict manual Cloud recipe requires62 client/27 headless
cases per link mode,178 executions, retaining the earlier174 cases. No local configure/build/CTest
or engine/native execution was performed. Physical validation is deferred. No off-mesh links,
clearance/cook/obstacle processing, globally shortest graph route, terrain geodesic, measured caller
latency, production partition/fleet or full V2-M7 acceptance is inferred.
