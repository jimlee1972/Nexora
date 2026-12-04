# Native Recast to NXNM cooker

`Nexora::NavMeshCook` is a default-OFF optional higher-level consumer of AI. Set
`NEXORA_ENABLE_NAVMESH_COOK=ON` with a real system Recast SDK; CMake discovers Recast.h (including
recastnavigation include layouts) and libRecast, or accepts explicit NEXORA_RECAST_INCLUDE_DIR /
NEXORA_RECAST_LIBRARY paths. Missing SDK refuses configure. The source/target/SDK discovery are
absent when disabled; Shipping Minimal/Dedicated force OFF, Full supports Monolithic. Explicit
renderer-free Development/headless cooking is supported without Runtime, Renderer or RHI. AI
retains its Core-only dependency and no Recast/Detour header, object or wire ABI enters its API.
The SDK is the upstream [Recast project](https://github.com/recastnavigation/recastnavigation),
provided by the host/package manager under its zlib license; no SDK source or binary is vendored.

## Explicit bounded source and agent profile

`Cook(key, vertices, triangles, profile)` borrows caller-owned input only for this synchronous
call. It accepts 3–4096 finite XYZ vertices, 1–4096 indexed triangles and an existing valid NXNM
key (tile ID 1..2^22-1, revision nonzero). Coordinates are within ±100000 and the explicit profile
bounds. Indices must be valid; triangles collapsed after the actual SDK float narrowing reject.
Source winding determines Recast walkability: +Y-facing surfaces can be walkable; downward/vertical
faces still rasterize obstruction spans. The host supplies complete trusted static collision
geometry and consistent world units; arbitrary scene extraction, mesh repair or authenticity is
not inferred.

Profile bounds are finite, ordered, with at least 2 cells per axis. Cell size is 0.05..2 world units,
cell height 0.025..1; X/Z grids are at most 128×128 and vertical extent at most 256 height cells.
Partial cells round outward from the narrowed SDK minimum. Agent height is 0.1..10, radius 0..5,
maximum climb 0..4 and strictly below height; maximum slope 0..45 degrees. Height rounds upward
(3..255 voxels), radius upward (0..32), climb downward (0..64). Unsupported combinations refuse
before SDK allocation. The host must use a bake profile suitable for its actual character; this
is one static profile, not a runtime per-agent clearance solver.

The actual SDK pipeline marks slope areas, rasterizes all input, filters low obstacles/ledges/
headroom, builds a compact heightfield, erodes radius, performs monotone region partitioning,
traces contours with zero simplification error, and builds a triangle-only polygon mesh. No detail
mesh, Detour, border-padding or independently baked adjacent-tile seam contract is introduced.
Output heights and boundaries are voxel/poly approximations; they do not replace collision.
Coarse height voxels can make thin output triangles steeper than the source; coarse horizontal
cells can also split a ramp under Recast's conservative climb/ledge filtering. Choose adequate
resolution in both axes rather than relaxing the NXNM gradient gate or the actual agent's climb.
There is no region-size pruning, asynchronous cancellation inside SDK calls or automatic eviction.
Input/grid/height/output limits bound this reference domain; they are not a measured wall-time or
all-native-internal-allocation guarantee.

## Owning output and publication

Success returns CookError::None and one owning NavMeshTile. Coordinates use the SDK grid origin/
cell size; winding is converted to NXNM XZ-counterclockwise. Output must fit 1024 vertices / 512
triangles and pass existing Encode/Decode and actual StreamedNavMesh manifold/45-degree topology
admission. Invalid NXNM geometry returns IncompatibleSurface; otherwise rejected manifold topology
returns IncompatibleTopology, never a relaxed loader. Capacity
excess is refused without truncation. EmptySurface distinguishes no surviving walkable area from
NativeFailure; invalid input/profile errors publish no partial tile. Existing caller-owned tiles
remain independent. Standard C++ allocation exceptions propagate; SDK allocation/build refusal
returns NativeFailure. Separate calls use independent contexts and never change global SDK hooks.
The host must not mutate SDK global allocator hooks while any native operation is active.

The function performs no file I/O, hidden job submission, live publication, callbacks or waiting.
Calls can run on independent Core workers with owning input captures; cancellation may suppress
admission/publication between calls, but cannot interrupt an executing Recast call. The caller
owns task budgets, error handling, file/catalog identity and source-job retirement before unloading
module/native code. Once returned, ordinary NXNM bytes feed the existing directory source,
NavMeshStreamer and budgeted query/funnel APIs with their existing generation/residency authority.
There is no second Runtime navigation owner or character movement.

✅ [Native cooking/streamed query validation](../../Tests/NavMeshCook/recast-cook-validation.md)
passed all four selected Linux profiles at `3a52d93d` in
[manual Cloud Action 47317612351](https://github.com/jimlee1972/Nexora/actions/runs/47317612351), 202 required executions with zero skips/failures/errors.
Actual Recast SDK/header/library and strict source/recipe/test identities are retained in the
[source-bound receipt](../../Tests/Hardening/recast-cook-native-acceptance-2026-12-04.json).
Multi-tile border/seam production cooking, detail surfaces, dynamic obstacles, Detour,
agent/character action integration, production authoring/rollout, physical/non-Linux and full
V2-M7 remain open. No Editor, 2D or Showcase work is included.


## One-bake exact-seam tile atlas

`CookAtlas(keys,columns,rows,vertices,triangles,profile)` partitions one existing Cook result into
1–32 rectangular X/Z cells, row-major (X first), at most 8 columns/8 rows. Keys must be unique valid
NXNM tile IDs/revisions and match the cell count; configured native X/Z voxel counts must divide
exactly by the requested grid. Metadata/profile refusal precedes SDK execution. One cell returns
the exact ordinary Cook bytes. Source domain, agent clearance and native output quotas remain the
original 1024 vertices / 512 faces; this is bounded partitioning, not a larger-world cooker or
independently padded per-tile Recast bake.

The shared admission helper supplies the actual narrowed native origin, voxel size and grid.
Recovered integer lattice vertices must reconstruct the Cook output exactly before clipping.
Rectangular cuts use reduced, checked signed 64-bit fractions on original triangle edges and cell
corners. Heights come from the exact original lattice plane, with canonical rational-to-world
conversion. Independent child cells therefore use bit-identical shared 3D endpoints, including
fractional intersections; there is no epsilon snapping, seam widening or tolerance welding.
Overflow/unsupported numeric geometry refuses the complete batch.

Clipping preserves original surface coverage, checked by exact per-source-face area sums.
Deterministic convex ear triangulation retains collinear boundary subdivision points; an ear
cannot consume the remaining polygon's last area and leave a T-junction. Each output cell still
fits 1024 vertices / 512 faces, and every nonempty tile passes the unchanged NXNM wire/area/45-degree
and combined resident topology gates. Tiny or numerically incompatible child geometry rejects
without dropping slivers, relaxing the loader or returning partial output. Work is at most 512
source faces × 32 cells × 4 cuts of polygons with at most 7 vertices, plus ordinary bounded
serialization/topology checks; no latency or all-native-allocation guarantee is inferred.

Success owns nonempty tiles in supplied row-major order and separately identifies empty cell keys;
empty cells never become fake NXNM files. The caller omits empty geometry from navigation bindings
and owns manifest/catalog/file publication and identities. All-empty native input retains the
existing EmptySurface error. Any error returns both vectors empty and preserves older owning
results. C++ allocation exceptions propagate before a batch is returned. Existing synchronous/
external serialization, source lifetime, worker cancellation and code-retirement contracts apply.
No I/O, background submission, live-world transaction or character movement is added; later tile
admission remains the existing per-frame streaming/residency owner's responsibility.

✅ [Exact-seam/Core/file/query/Runtime validation](../../Tests/NavMeshCook/atlas-validation.md)
passed all four selected Linux profiles at `8524a9fe` in
[manual Cloud Action 47322878951](https://github.com/jimlee1972/Nexora/actions/runs/47322878951), 206 required executions with zero skips/failures/errors.
Both clients passed actual Runtime mapped-ready retirement cases. The
[source-bound receipt](../../Tests/Hardening/recast-atlas-native-acceptance-2026-12-04.json)
retains exact successful jobs and verified artifact/SDK identities. Independently padded or continent-scale tile cooking, mixed-cook seam compatibility,
detail/dynamic obstacles, production catalog/rollout and full V2-M7/device gates remain open.
