# Native Recast cooking — validation pending

The optional [NavMeshCook module](../../Engine/NavMeshCook/README.md) executes actual system Recast
and emits the existing strict NXNM v1 triangle profile. AI remains Core-only.

`navmesh_cook.native_recast` requires actual SDK raster/filter/compact/erosion/regions/contours/
poly results: flat floor routing, radius-dependent boundary erosion, complete erosion, low ceiling
versus short/tall agents, slope cutoff, climb-dependent step connectivity, invalid/numeric/grid/
source profile resolution versus the unchanged45-degree output gate,
source/key caps, output quota refusal without truncation and repeated canonical byte equality.
Owning geometry is consumed after input release. A real Core worker cooks copied inputs, writes
canonical NXNM bytes, then actual directory/streamer Core jobs publish them. The existing budgeted
query scheduler runs a separate Core query that resolves to the actual surface funnel.

```text
RECAST_COOK raster=1 radius=1 height=1 climb=1 nxnm=1 core_jobs=1 streamed_query=1
```

`build.navmesh_cook_profiles` checks8 actual CMake File API/source/dependency graphs: default-OFF,
enabled Modular/Monolithic, explicit-OFF, Shipping Minimal/Full/Dedicated and enabled headless.
It additionally requires explicit missing-SDK refusal. Disabled profiles do not discover Recast;
AI gains no reverse dependency or SDK include. Configured profile tests are opt-in, so ordinary
SDK-free builds remain supported.

Native acceptance is pending. The authorized manual Cloud matrix requires70 client/31 headless
cases per link mode (202 total), retaining all earlier194 cases. All four execute the new native
SDK case and configured profiles; workflow artifacts retain actual Recast package/header/library
identities alongside existing SDK/JSON/JUnit and client optional-module stripping evidence.
No local configure/build/CTest/native execution was performed. Determinism refers to identical
input/order/profile on the same measured SDK/platform, not universal cross-platform cook bytes.
Multi-tile seams/borders, detail mesh/error guarantees, dynamic obstacles/Detour, production
world authoring/rollout, physical devices/non-Linux and full V2-M7 remain open.
