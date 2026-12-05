# Native Recast cooking — selected Linux native acceptance ✅

The optional [NavMeshCook module](../../Engine/NavMeshCook/README.md) executes actual system Recast
and emits the existing strict NXNM v1 triangle profile. AI remains Core-only.

`navmesh_cook.native_recast` requires actual SDK raster/filter/compact/erosion/regions/contours/
poly results: flat floor routing, radius-dependent boundary erosion, complete erosion, low ceiling
versus short/tall agents, slope cutoff, coarse/fine voxel resolution under the unchanged 45-degree
output gate, climb-dependent step connectivity, invalid/numeric/grid/source/key caps, output quota refusal without truncation and repeated canonical byte equality.
Owning geometry is consumed after input release. A real Core worker cooks copied inputs, writes
canonical NXNM bytes, then actual directory/streamer Core jobs publish them. The existing budgeted
query scheduler runs a separate Core query that resolves to the actual surface funnel.

```text
RECAST_COOK raster=1 radius=1 height=1 climb=1 nxnm=1 core_jobs=1 streamed_query=1
```

`build.navmesh_cook_profiles` checks 8 actual CMake File API/source/dependency graphs: default-OFF,
enabled Modular/Monolithic, explicit-OFF, Shipping Minimal/Full/Dedicated and enabled headless.
It additionally requires explicit missing-SDK refusal. Disabled profiles do not discover Recast;
AI gains no reverse dependency or SDK include. Configured profile tests are opt-in, so ordinary
SDK-free builds remain supported.

Native acceptance passed ✅ at exact source `3a52d93d694cca6b612193859ec2d313563f6465` in
[manual Cloud Action 47317612351](https://github.com/jimlee1972/Nexora/actions/runs/47317612351): 70 client/31 headless per link mode,
202 required executions, zero skips/failures/errors. All four passed the actual Recast geometry/
agent/strict-wire/Core/file/streamed-query proof marker and eight configured graphs/missing-SDK
refusal. Downloaded JSON/JUnit independently verified exact source/recipe/names, actual Recast
package/header/library identities, retained ONNX/FFmpeg/ICU/font hashes and linked codec/ICU process
versions, earlier regression markers and both client optional-module stripping checks.
[PR887](https://github.com/jimlee1972/Nexora/pull/887) merged as `e70d66483fbd1380ec3e9388458c4f4c88e2483b` with the identical tested tree.
The [durable receipt](../Hardening/recast-cook-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/evidence/SDK hashes. Native GPU/2D matrices were
unselected and their historical acceptance scope is unchanged.

The authorized manual Cloud matrix requires 70 client/31 headless
cases per link mode (202 total), retaining all earlier 194 cases. All four execute the new native
SDK case and configured profiles; workflow artifacts retain actual Recast package/header/library
identities alongside existing SDK/JSON/JUnit and client optional-module stripping evidence.
No local configure/build/CTest/native execution was performed. Determinism refers to identical
input/order/profile on the same measured SDK/platform, not universal cross-platform cook bytes.
Multi-tile seams/borders, detail mesh/error guarantees, dynamic obstacles/Detour, production
world authoring/rollout, physical devices/non-Linux and full V2-M7 remain open.
