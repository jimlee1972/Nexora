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
