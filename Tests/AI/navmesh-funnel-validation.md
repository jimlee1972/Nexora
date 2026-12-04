# Surface-preserving NavMesh funnel — selected Linux native acceptance ✅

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

Native acceptance passed ✅ at exact source `287bb8f95cddc253cae7cc57acd57b7ace6991fe` in manual
[Cloud Action 47296966739](https://github.com/jimlee1972/Nexora/actions/runs/47296966739):62client/27headless per link mode,178 required executions,
zero skips/failures/errors. All four profiles passed analytic funnel/height/bounds/generation cases;
both clients passed the actual Runtime residency consumer. Downloaded JSON/JUnit matched exact
source/recipe/required names and preserved actual ONNX/FFmpeg/ICU/font SDK identities plus actual
codec/ICU process versions. The unselected native GPU/2D matrices were not executed or claimed.
[PR877](https://github.com/jimlee1972/Nexora/pull/877) merged as `5524a5718a187a509aa9ff36a98e4edc00092ebc` with the identical tested tree.
The [durable receipt](../Hardening/navmesh-funnel-native-acceptance-2026-12-04.json) retains four
actual successful job identities, artifact hashes and independently verified evidence hashes. The regular strict manual Cloud recipe requires62 client/27 headless
cases per link mode,178 executions, retaining the earlier174 cases. No local configure/build/CTest
or engine/native execution was performed. Physical validation is deferred. No off-mesh links,
clearance/cook/obstacle processing, globally shortest graph route, terrain geodesic, measured caller
latency, production partition/fleet or full V2-M7 acceptance is inferred.
