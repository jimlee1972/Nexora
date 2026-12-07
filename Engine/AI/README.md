# V2-M7 AI / navigation contract

`NexoraAI` is the renderer-free V2 AI/navigation boundary. It depends only on Core and is safe to
include in headless simulation/training builds. The first V2-M7 vertical slice establishes the
contracts that keep expensive multi-agent work budgeted and keeps gameplay mutation outside AI.

`HierarchicalNavigationWorld` owns region and node topology and performs coarse region routing before
fine node search. `NavigationQueryScheduler` is the only public budgeted query path in this module:
requests are caller-owned data, one queued request per agent is coalesced by cancellation, work is
priority/age ordered, stale world generations are rejected, and `Process()` never executes more than
the configured per-tick budget. `Process()` remains synchronous. `Dispatch()` explicitly submits
bounded work to Core's `JobSystem`; `Collect(current_generation)` nonblockingly publishes terminal results on the caller
thread, and `DrainResults()` transfers those published results to gameplay. All scheduler methods
are caller-thread-only. Use one scheduler per world lifetime; replacing a world requires a new
scheduler, since generation numbers alone are not global world identities.

Each dispatched batch owns a copy of the navigation topology. Snapshot construction is synchronous
and proportional to topology size; callers must budget that allocation/copy separately. Workers never
access the source world or scheduler, so the source may change or be destroyed while jobs run. An optional shared cost
provider stays alive through execution and must support immutable concurrent reads. The job pool
must be running at dispatch; submission exceptions preserve the request for retry. Query exceptions
produce `Failed` without failing other queries. The owner must retire all jobs through its pool
before unloading the AI module. Scheduler destruction does not wait or stop the borrowed pool.

The configured budget bounds both outstanding jobs (including cancelled jobs until collection) and
new jobs per monotonically increasing dispatch tick, even across repeated dispatch/collect calls.
Queue priority/age determines dispatch order; worker completion order is unspecified. Cancellation
and per-agent coalescing cover queued and in-flight work. A running search may finish, but its result
is suppressed as `Cancelled`; cancellation is checked before search and before publication, not
inside the pathfinding algorithm. A changed generation becomes `Stale` at collection, with no path.
Cancellation takes precedence over staleness, then worker failure. `PendingCount()` includes active
uncancelled jobs. `Process()` rejects mixing with uncollected jobs; choose synchronous or async mode
for a simulation tick. The scheduler is noncopyable because job/result ownership must stay unique.

`GridCostField` is a generic non-negative spatial cost provider. Navigation can consume any
`INavigationCostProvider`, so danger, congestion, terrain preference, tactical influence, or other
game-specific fields remain outside the pathfinding contract. Construction rejects a `width`/`height`
pair whose product would overflow `size_t` (in addition to either dimension being individually zero)
by degrading to an empty field rather than undersizing the backing storage, so every subsequently
in-range `Set`/`Cost` call stays a bounds-checked no-op instead of an out-of-bounds access.

`CrowdSystem` consumes immutable agent snapshots and returns `CrowdResult` containing only
`CharacterIntent`. It never receives or mutates a character transform/controller. The reference
implementation uses an XZ spatial hash and local separation so the API is not defined around a
quadratic all-agents scan. A gameplay character layer remains responsible for applying intent.

The optional `NexoraAIIntegration` module projects AI locomotion into Runtime's horizontal
`CharacterIntent`. It is kept outside both modules to preserve AI's Core-only dependency and
Runtime's renderer-only dependency; invalid movement values, including finite inputs whose projected
velocity or planar magnitude overflows to infinity, are rejected, and the adapter never owns or
mutates a character.

`UtilityAI` emits the same `AIAction` type used by learned policies and supports deterministic
selection, cooldown eligibility, and hysteresis around the current action. `IPolicyRuntime` is
framework neutral, batch-oriented, versioned by policy ID/version, and emits `AIAction`; ONNX or
another ML backend is therefore an optional adapter rather than a second gameplay-control path.
`PolicyRuntimeDriver` accepts deferred inference, reuses a bounded-age cached batch, and falls back to
a caller-supplied common action when inference is unavailable, invalid, or too stale.
Cached results require the same ordered agent IDs, policy ID/version and epoch, preventing reuse by
another same-size batch or model. Ready results stage cache identities and actions before publication.

The optional [AIInference CPU backend](../AIInference/README.md) owns a real ONNX session and
maps validated float32 score batches to that same common action table. It requires an explicit SDK
only when enabled, and supports the renderer-free closure without adding an AI reverse dependency.
Its [actual inference/fallback/self-play validation](../../Tests/AI/onnx-policy-validation.md)
passed ✅ in all four selected Linux CPU profiles.


`SimulationLODPolicy` classifies full/reduced/far/dormant agents and exposes deterministic
agent-ID phase staggering. `AISimulationScheduler` turns those schedules into explicit perception,
decision, and navigation work items plus per-tick counters. Far agents therefore update at lower
frequencies instead of producing a same-frame spike, while dormant agents have zero scheduled work
until an external relevance change wakes them.

`SelfPlayBridge` is a synchronous tooling boundary over `ISelfPlayEnvironment`: reset, observations,
actions, fixed simulation step, rewards, and termination are explicit. It does not include an
engine-native trainer or ML framework dependency.

`SelfPlayBatchOrchestrator` is the first portable multi-world coordinator. It derives stable seeds
from a caller-supplied base seed and world ID (the base seed is SplitMix64-mixed before the world ID
is combined, so consecutive base seeds do not share world seeds), bounds registered worlds and worlds serviced per tick,
and uses round-robin scheduling so an active world is advanced at most once per call. Environments
and the shared policy runtime are borrowed; each world owns an independent bridge and policy-result
cache, preventing a deferred action batch from leaking between simulations. Reset/action/step
failures and callback exceptions fail only the affected world. Snapshots own their returned frame
data, and completed or failed worlds may be explicitly retired to release a slot. The coordinator is
synchronous, caller-thread-only, non-reentrant, and not thread-safe; it does not create workers,
batch inference across worlds, or provide a trainer/distributed service.

`ai.navigation_jobs` covers explicit job dispatch, queued/running cancellation and coalescing,
owned world snapshots, stopped-pool retries, nonblocking/stale/failure publication, budget and tick
invariants, independent world lifetimes, and 5,000 queries on four workers. See
[navigation jobs acceptance](../../Tests/AI/navigation-jobs-acceptance.md) for validation status.

AI objects and environments are caller-owned and not thread-safe. Returned vectors own their
storage. The portable contract test includes 5,000 navigation requests with a hard 32-query tick
budget, 5,000 far-agent phase staggering, stale-query rejection, crowd intent-only output,
deterministic Utility AI, learned-policy action compatibility, influence cost sampling, single-world
self-play lifecycle, bounded/fair multi-world service, deterministic world seeds, per-world deferred
policy isolation, and failure isolation. Production NavMesh streaming, model deployment/GPU inference, and large-scale/distributed multi-world training remain later V2-M7 work packages.

## Cooked triangle NavMesh streaming reference

The original selected Linux profiles passed the [pinned 86-case matrix](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md).
The optional higher-level [AIIntegration cell owner](../AIIntegration/README.md) now connects actual
Runtime residency/occupied pins to these jobs with bounded retirement and demand-aware path
gates. Its native case passed both selected Linux client link modes; see the
[source-bound 88-case evidence](../../Tests/Runtime/navmesh-cell-streaming-validation.md).
Core AI still has no Runtime dependency.

`NavMeshStreaming.h` adds a bounded cooked-surface profile rather than treating the earlier node
or Runtime gameplay `NavPoint` graph as a polygon mesh. It stays in AI → Core; no Renderer,
Runtime, resource-manager dependency or new module/feature gate is introduced. Selected Linux
native streaming and current graph/query regressions have source-bound acceptance. See
[validation status](../../Tests/AI/navmesh-streaming-validation.md); production V2-M7 remains open.

`NavMeshTile` owns 1–1,024 finite vertices and 1–512 XZ-counterclockwise triangles. Coordinates are
absolute doubles bounded to ±1,000,000; XZ double-area must exceed 1e-8 and the surface gradient
must not exceed the explicit 45-degree walkability profile. Vertical/degenerate/wrong-winding faces,
duplicate index triples and invalid vertex indices are rejected. A trusted cooker must supply a
nonoverlapping manifold triangulation and already account for agent radius, steps and clearance;
this loader does not infer collision clearance or detect arbitrary overlapping triangle interiors.
No Recast/Detour ABI, raw pointers, runtime triangulation or dynamics backend is embedded.

The `NXNM` wire profile is strict little-endian: four-byte magic, uint16 version 1, uint16 zero
reserved flags, uint32 tile ID, uint64 revision, uint32 vertex count and uint32 triangle count
(28-byte header), then three IEEE754 float64 coordinates per vertex and three uint16 indices per
triangle. No trailing bytes or unchecked count allocations are accepted. Tiles are at most 32 KiB;
positive IDs are at most 2^22−1 and revisions are nonzero. Triangle slots 1..512 reserve ten low
node-ID bits: `(tile_id << 10) | slot`, retaining stable IDs across unload/reload. Revisions are
strictly increasing while a tile is resident. After explicit unload a requested older revision is
permitted by caller policy; this is not a signed anti-rollback ledger or remote-content format.

`StreamedNavMesh` owns at most 32 resident tiles (at most 32,768 vertices / 16,384 faces). Publication
copies and validates the bounded resident set, constructs a complete replacement graph/portal map
on the caller, then atomically swaps it in; failed geometry/seam/quota/revision checks preserve the
old mesh and generation. There is no automatic eviction or pinning policy. Equal 3D edge endpoints,
with opposite edge orientation, join adjacent triangles, including across tiles. Missing or even
slightly different endpoint coordinates leave closed boundaries. More than two incident faces or
same-facing coincident edges reject publication. Cookers must quantize seams consistently; the
loader does not heal cracks or add unvalidated off-mesh links. Resident limits bound rebuilding,
not its wall time; callers must budget copying, validation and graph construction separately.

`HierarchicalNavigationWorld::ReplaceTopology` owns and validates a complete graph, rejects dangling,
duplicate or self edges, and increments the *existing* world's generation once, even when topology
counts match. Its optional complete-region policy keeps all reachable resident regions for fine
search, allowing a same-tile island path to leave and re-enter that tile. The triangle streamer uses
this policy, so a coarse corridor cannot falsely rule out a valid local route. Existing incrementally
constructed worlds retain their original single-corridor mode. All mutators refuse generation wrap.
The bounded resident search is not a continental graph or globally shortest surface path; cost providers use
triangle-centre graph costs and retain the scheduler's immutable concurrent-read requirements.
Public C++ consumers must rebuild for the changed World layout; no stable C ABI is added.

`Locate` projects to an owning triangle ID with at most 0.5 vertical snap and deterministic
nearest-height/ascending-ID ties. `NavigationQueryScheduler` remains the budgeted path-search owner:
locate endpoints, submit/dispatch with `Mesh().World().Generation()`, collect against the current
generation, then pass a Completed `NavigationPath` to `Resolve`. Resolution performs no path search;
it rejects stale generations, missing nodes, mismatched endpoints or nonexistent portals and emits
projected start → face centre → shared-edge midpoint → next centre → projected goal. Convex face
segments stay on the supplied surface. New publication or unload invalidates prior graph/corridor
results; a copied `NavMeshSurfacePath` has a generation for caller checks before movement.
`Resolve`/`Locate` and synchronous topology preparation need their own caller budget. One scheduler
and streamer must retain one world lifetime; replacing the streamer also requires a new scheduler.
Gameplay alone applies intent/transforms and determines when an absent path should hold movement.

The bounded `Locate(point,candidates)` overload projects only supplied active surface IDs, with
the same 0.5 vertical snap, nearest-height/ascending-ID ties and a32×512 candidate cap. Empty or
oversized spans refuse; unknown, blocked and off-mesh anchor IDs cannot produce a surface. There
is no fallback to global location or automatic graph/path validation. The higher-level
[character follower](../AIIntegration/README.md#owning-surface-to-character-follower) uses this to
advance only through its admitted surface prefix; AI retains its Core-only closure.

### Conservative dynamic availability overlay

`StreamedNavMesh::SetBlockers` (also forwarded by `NavMeshStreamer`) owns a canonical catalog of
up to 64 unique nonzero uint32 IDs and finite closed world-space AABBs within ±1,000,000. Bounds
must be ordered; zero-extent planes/points are valid. Identical catalogs, including reordered input,
are no-ops. Invalid replacement leaves catalog, geometry, topology and generation unchanged.
Changed catalogs synchronously rebuild and advance the existing world generation once, even if
the boxes affect no resident face. Calls are caller-thread/non-reentrant, separately budgeted from
streaming dispatch/collection. The existing 16,384-face × 64-box bound is a work bound, not a
millisecond or allocation guarantee. Public C++ owners must rebuild for the changed layout; the
stable C ABI is unchanged.

Closed triangle/AABB overlap uses coordinate bounds, triangle normal and edge-cross-axis separation.
Outward dot-product intervals accept only proven strict separation; uncertain contact stays blocked.
Any intersecting **whole face** is unavailable. This preserves sloped and stacked 3D geometry rather
than flattening to XZ or merely comparing bounding boxes. The host supplies any agent-radius and
clearance expansion. This does not carve/retriangulate a mesh or implement collision/avoidance.
Original faces/edges still undergo all NXNM/manifold validation, including masked faces. Original
tile bytes, revisions, IDs and residency remain unchanged. Future streamed publication/reload uses
the current catalog without cancelling geometry reads.

Authored off-mesh endpoints are validated against original geometry before applying masks; blockers
cannot hide invalid endpoints or relocate an anchor to another face/floor. An affected endpoint face
or intersecting straight endpoint chord suspends the link until the catalog is cleared/changed.
The chord is an availability proxy, not the gameplay action trajectory. `Locate` and every surface/
typed-route consumer refuse absent blocked nodes, including a forged current-generation corridor.
Actual old Core snapshots collect as Stale after a changed catalog. Copied paths/routes still require
current-generation checks before movement, whose collision/height/transform authority remains the
host's. AI remains Core-only with no new SDK dependency.

✅ [Native overlay validation](../../Tests/AI/navmesh-blockers-validation.md) passed all four
selected Linux profiles at `550d3954` in [manual Cloud Action 47327603679](https://github.com/jimlee1972/Nexora/actions/runs/47327603679): 210 required
executions, zero skips/failures/errors. Both clients passed actual Runtime ready/stale/retirement
proof. The [source-bound receipt](../../Tests/Hardening/navmesh-blockers-native-acceptance-2026-12-04.json)
retains actual successful jobs and verified artifact/SDK identities. Production
dynamic carving, host motion integration, physical devices and the full V2-M7 gate remain open.

`INavMeshTileSource` is shared immutable/thread-safe source ownership. The directory factory
canonicalizes a trusted existing root and reads only numeric `<id>_<revision>.nxnav` files, rejects
symlinks/nonregular files, checks size before allocation, reads in cancellable 4-KiB chunks and
checks EOF. Files must identify the requested key. Missing/invalid files and source exceptions yield
Failed without publishing. Root/ancestors are trusted host storage; concurrent adversarial filesystem
mutation, signed content delivery and key provisioning are outside this source. Custom sources must
honor the read-size/threading contract; returning an oversized buffer cannot undo their own allocation.

`NavMeshStreamer` owns admission, source lifetime, mesh and results; all public methods are caller-thread
only and non-reentrant. At most eight queued/running/uncollected loads exist, including cancelled jobs
until terminal collection, and accepted loads reserve space in a 64-result bound. Full admission
returns ID zero without cancelling old work. A successful request coalesces earlier loads for the same
tile by cancellation; Unload removes its resident tile and cancels all its queued/in-flight loads.
Workers own only key, source, cancellation token and decoded result, never the live mesh/streamer.
A cancelled or superseded late completion therefore cannot resurrect a tile. Cancellation also wins
between completed decode and publication. Loaded means caller publication; Rejected means resident
revision/quota/topology refusal; Failed means read/decode/worker failure. Neither failure replaces a
known resident revision. Load IDs do not wrap and are local to one streamer lifetime.

`Dispatch` admits at most two new Core jobs per monotonically increasing tick across repeated calls.
A stopped/rejecting pool preserves requests for retry. `Collect` is nonblocking, retires at most two
terminal loads per call and performs any synchronous topology rebuild there; call it before draining
owning result values. Drain preserves the internal reserved result capacity. Destruction requests
cancellation but never waits; source/read jobs may still finish, so the host must retire pool work before
unloading AI code. There are no internal threads, blocking joins, production worker services or hidden
file reads on the caller. The older Runtime `NavigationWorld` remains an independent point-graph
foundation. The optional AIIntegration owner supplies bounded StreamingManager demand/pin
admission with selected Linux acceptance; Recast cook/import, dynamic catalog/obstacle processing,
production off-mesh authoring/action integration, general clearance/obstacle processing and
production/cross-host acceptance remain follow-up work.

The Linux [continuous headless harness](../../Tools/Hardening/README.md) additionally combines actual
query snapshots/cancellation with region unload/reload, native DTLS and process metrics. Its code
and manual smoke/24h entry points have static checks only; no long-run acceptance is claimed.

## Background policy inference and source time

`PolicyJobs.h` supplies `JobPolicyRuntime` over an exclusively owned synchronous `IPolicyRuntime`.
AI stays Core-only. The borrowed JobSystem must outlive owner calls; the host must drain/stop its
jobs before unloading provider/AI code. All owner APIs/getters are single-caller-thread-only,
non-reentrant and externally synchronized; evaluation/reset/bind on this pool's worker is refused.
Workers own the model envelope, immutable observations and result ticket, never the adapter.
Underlying providers must be synchronous and exclusively accessed after transfer. Nested asynchronous
providers are unsupported. Model construction/loading remains a caller operation.

`Bind(unique_ptr, epoch)` consumes the candidate even on refusal, preserving the current binding
if admission fails. Identity is frozen at binding and checked again by the worker. Binding/replacing
and `Reset(epoch)` require a strictly newer nonzero epoch; failed admission does not cancel live work.
Reset keeps the current session and invalidates its results/caches. Tick/dispatch budgets never rewind
on reset/rebind. Public C++ clients must rebuild for the new virtual method/result layout; no stable
C ABI changes. Use one adapter/driver per world lifetime and explicitly reset before reusing agent IDs.

`EvaluateAt(observations, tick, output)` requires nondecreasing ticks, distinct nonzero agents,
finite nonempty vectors, at most configured128 rows/256 values by default (hard maxima1024/256).
One active job, one latest pending snapshot and up to configured2 retired jobs (1–8) are retained.
At most one successful new submission occurs per tick. Submission to a stopped pool returns
Unavailable, preserving latest demand and same-tick retry budget. Active/pending counts are bounded
independently; cancelled work occupies its slot until terminal collection. Completed results are
published only for the current ordered agents/model/epoch and within the configured2-tick lag.
Inputs changing during running work coalesce without starvation; newer/different queued samples,
changed agents and expired running samples request cancellation. Running provider work may finish;
cancellation suppresses publication rather than interrupting the model graph. Old jobs retain their
model while running. Retired jobs for the current session prevent concurrent use after reset;
replacement sessions may run while old sessions retire within the bound. Full retirement refuses
reset/rebind until collection can free a slot. Empty batches cancel demand and publish an empty
current-tick result without provider work. Legacy unstamped Evaluate is Invalid for this adapter.

`PolicyEvaluation.source_tick` is observation capture time, never completion time. Ready results
must supply a nonfuture stamp within the driver's age budget; Deferred reuse keeps that stamp.
`epoch` additionally scopes the cache across reset/rebind. Existing synchronous providers inherit
EvaluateAt → Evaluate with the caller tick/epoch0, so their source behavior remains compatible.
Malformed actions, missing/future/old Ready stamps and unknown statuses use the common fallback.
Fallback has no source stamp. Job failures return Unavailable; invalid output/changed metadata returns
Invalid; output remains unchanged unless Ready. Standard allocation exceptions may propagate before
publication. No owner API waits for a job, including destruction. Snapshot copying, validation,
allocation, model admission/reclamation and short JobHandle synchronization still cost caller time;
this is not a lock-free or hard wall-time guarantee. Model CPU/memory cost remains trusted/model-dependent.

✅ [Portable and actual ONNX job cases](../../Tests/AI/policy-jobs-validation.md) passed in all four
selected Linux profiles at `b67594da` (122 required executions). GPU providers, production model rollout, distributed
training and full V2-M7 remain open.


## Surface-preserving funnel corridors

`ResolveFunnel(path,start,goal)` explicitly complements the original midpoint `Resolve` API.
It consumes an existing scheduled simple triangle corridor, validates the current generation,
projected endpoints, unique resident nodes and every oriented shared edge. It never searches for
another route, modifies the mesh, moves a character or changes the scheduler cost provider.
Publication retains both shared-edge endpoints with left/right orientation for each traversal;
NXNM wire bytes and exact 3D seam admission remain unchanged. Public C++ consumers must rebuild
for the changed StreamedNavMesh layout; no stable C ABI is introduced.

An XZ funnel removes centre/midpoint detours inside that corridor. Every crossed portal is then
intersected in corridor order and lifted to its actual 3D edge height. Collinear forward 3D points
are collapsed with a1e-12 relative chord-distance tolerance plus16 double-precision coordinate ULPs
for rounded large-origin intersections; terrain ridge/slope breaks beyond that rounding remain.
No0.5-height Locate allowance is used to flatten terrain. The existing endpoint snap/triangle
projection checks still apply. Dimensionless intersection parameters tolerate1e-10 rounding only;
this does not widen seams or supply agent-radius clearance. Exact edge topology still requires a
trusted consistently quantized manifold cooker and its existing 45-degree walkability profile.

Input is capped at32×512 nodes; duplicate nodes reject rather than process cyclic corridors.
The funnel allows at most8×(node count+1) restart scans and uses O(node count) temporary storage;
ordered crossing validation and stack compaction are linear afterward. Numerically unresolved
intersections, invalid inputs or exhausted scan budgets return no path, never partial output or a
hidden alternate search. Standard allocation exceptions may propagate. This is bounded caller work,
not a hard wall-clock or realtime guarantee. Methods remain externally serialized/caller-thread.
Copied owning output retains the mesh generation; callers must revalidate it before movement.

The optional NavMeshCellStreamer uses this funnel only after its existing demand/readiness and
retirement checks. The original StreamedNavMesh::Resolve remains available explicitly. The funnel
minimizes XZ detours within the selected corridor; centre-weighted graph search, terrain geodesics,
agent clearance, arbitrary overlaps, off-mesh links, Recast and dynamic obstacles remain separate.
✅ [Analytic/surface/Runtime validation](../../Tests/AI/navmesh-funnel-validation.md) passed all four
selected Linux link/profile combinations; both clients passed the actual Runtime consumer.
Physical/non-Linux and full production V2-M7 acceptance remain open.


## Explicit off-mesh traversal routes

`SetOffMeshLinks` copies an entire host-admitted catalog of at most255 globally unique IDs1..255.
Each link owns finite bounded from/to coordinates, explicit endpoint tile IDs, nonzero opaque action
and directed/bidirectional policy. NXNM v1 geometry bytes and triangle IDs remain unchanged. Default
catalogs are empty. Replacing an identical catalog is a no-op; changed catalogs rebuild synchronously
and advance the existing world generation once. Invalid input, quota, endpoint or topology refusal
preserves geometry/catalog/graph/generation. Standard allocation exceptions may propagate.

A link is dormant while either endpoint tile is absent. When both are resident, each endpoint is
projected only onto its authored tile using the existing≤0.5-height snap, nearest-height/ascending-
triangle ties. Both must resolve to different faces. Invalid loaded endpoints reject the whole
catalog or geometry publication; unloading a tile removes both anchors and leaves the catalog
available for later reload. The host must coordinate geometry/catalog revisions; no automatic gap
healing, signed catalog, radius/step/clearance validation or on-disk link schema is introduced.

Active links add two stable connector IDs in reserved slots513..1022: the from anchor uses
513+2×(linkID−1) in its endpoint tile, and the to anchor uses the following slot in its tile.
No triangle ID is reused. The bounded graph now contains at most16,384 faces plus510 anchors;
region/node edges preserve direction, including links between islands of the same tile without a
region self-edge. Graph costs remain sums of centre/anchor Euclidean distances plus existing cost
fields, not physical traversal durations or agent-ability policy. The host installs only admitted
links for the world and remains responsible for each agent's ability and action decisions.

Existing snapshot-based NavigationQueryScheduler jobs route the actual graph. Catalog/geometry
changes invalidate old results by generation. `ResolveRoute` consumes a current simple scheduled
corridor of at most16,894 nodes, validates every face/anchor pattern, and returns an owning sequence
of surface-funnel legs with an optional explicit next traversal. Each traversal retains link/action/
direction/tile IDs and canonical projected endpoints exactly matching adjacent leg endpoints. The
last leg has no action. Ordinary paths remain one surface leg. Surface-only Resolve/ResolveFunnel
refuse connector paths; callers must never flatten a traversal into walking interpolation.

Gameplay explicitly decides when/how to execute a jump/climb/action, then resumes the next leg.
The resolver does no search, physics, teleport, animation or transform mutation. It holds no live
mesh pointers. Results retain generation and require caller revalidation before use. At most256
legs and the bounded input-sized surface/corridor storage are produced; funnel scan/crossing bounds
remain per leg. All mutation/resolution is caller-thread, externally serialized/non-reentrant;
rebuild and route processing require caller budgets, not a hard realtime guarantee. C++ consumers
must rebuild for the changed StreamedNavMesh layout; no stable C ABI is added.

NavMeshStreamer delegates catalog replacement on the caller; workers still own only existing
immutable load/query snapshots. The optional Runtime owner admits only mapped endpoint tiles and
checks readiness for every face/anchor before resolving a typed route. Its source/catalog policy
cannot publish an action through an unselected tile awaiting bounded physical retirement.
✅ [Graph/worker/Runtime validation](../../Tests/AI/navmesh-offmesh-validation.md) passed all four
selected Linux profiles at `7a43a067`; both clients passed actual Runtime file/residency action
gates (188 total required executions, zero skips/failures/errors).
Recast/cook/import, clearance/dynamic obstacles, agent/action/character execution, traversal costs,
production authoring/serialization and full V2-M7 remain open.


## Per-query traversal abilities and costs

`NavigationTraversalPolicy` is a canonical owning value of at most64 unique nonzero action IDs
and finite additional costs0..1,000,000. Empty policies deny all action edges; allow_unlisted=true
explicitly permits unspecified actions at zero extra cost. Entries override that fallback. Invalid
IDs, duplicates, nonfinite/negative/over-budget costs or capacity throw invalid_argument. Construction
copies caller data. Equality compares complete canonical values, including fallback, independent of
entry order; no hash, global counter, clock or borrowed mutable policy is involved.

HierarchicalNavigationWorld::ReplaceTopology optionally owns at most512 directed action-edge
records. Each must name one actual neighbor edge and a valid action/cost. Invalid metadata preserves
the old topology/metadata/generation. RemoveRegion retires metadata attached to removed nodes, so
reused node IDs cannot inherit old abilities. Ordinary node/region IDs and geometry remain unchanged.
The off-mesh catalog adds traversal_cost (default0, same finite bound) and tags only each anchor-to-
anchor crossing in both admitted directions; costs are charged once, not on endpoint approach edges.

The policy-aware FindPath overload skips forbidden action edges during fine search. It can use
ordinary walking alternatives and retains all reachable coarse regions for filtered queries, so an
unfiltered single-region corridor cannot hide a valid detour. It combines Euclidean distance, existing spatial costs, authored
edge cost and per-agent action cost. These are generic graph cost units, not physical time or a
geodesic/traversal-duration model. Legacy queries omit a policy and retain the global host-admitted
catalog behavior, including new authored costs defaulting to zero.

The policy-aware Submit overload copies the value when accepting the request. Both synchronous
Process and actual Core Dispatch use that per-request snapshot; agents in one world may choose
different allowed actions/costs. Batch topology snapshots also own action metadata. Worker closures
borrow neither caller policy nor live topology. Existing coalescing, cancellation, world-generation,
per-tick/outstanding-job and caller-thread/lifetime rules remain. Copy/allocation work still needs
caller budgets; retaining pending requests/results outside existing bounds is host memory policy.

Completed NavigationPath values carry the exact optional policy used for search. Consume a filtered
path through ResolveRoute(path,start,goal,current_policy): it rejects missing/different snapshots
and rechecks actual traversal actions. An action-cost/ability change invalidates consumption even
when the world generation is unchanged; equivalent canonical policies remain valid. Resubmit or
Cancel on policy changes when old in-flight work should also be suppressed. Legacy surface and
route resolvers refuse policy-bearing paths rather than silently bypassing this gate; the explicit
resolver also handles filtered ordinary surface-only paths. Typed handoffs expose authored plus
per-agent additional_cost exactly once. The Runtime overload preserves mapped/selected/ready gates.

NavigationPath, HierarchicalNavigationWorld and NavigationQueryScheduler C++ layouts change;
consumers must rebuild. Stable C ABI and NXNM v1 bytes remain unchanged. No new module/SDK or
movement/transform/physics/animation authority is added. ✅ [Policy/worker/Runtime validation](../../Tests/AI/traversal-policy-validation.md)
passed all four selected Linux profiles at `8d6dd242`; both clients passed actual Runtime exact-policy/
residency gates (192 total required executions, zero skips/failures/errors). Actual character action
execution, agent clearance/collision/animation, Recast/obstacles,
production authoring and full V2-M7 remain open.


## Optional native source cooking

The higher-level [NavMeshCook](../NavMeshCook/README.md) module now supplies explicit bounded
Recast raster/filter/radius/height/climb cooking into this existing NXNM profile. AI retains its
Core-only boundary and validates returned geometry/topology exactly as before. The cooker owns
no live streamer/world, runtime agent policy or character movement. SDK/source stripping and
actual cook/file/Core/query/funnel validation
[passed ✅ all four selected Linux profiles](../../Tests/NavMeshCook/recast-cook-validation.md)
at `3a52d93d`; the 202-case matrix had zero skips/failures/errors.
Multi-tile seams, dynamic obstacles, production cooking/authoring and full V2-M7 remain open.


The higher-level [Runtime revision owner](../AIIntegration/README.md#explicit-runtime-tile-revision-replacement)
can explicitly advance fixed cell/tile-ID catalog revisions, immediately mask old geometry and
retire/cancel/load replacements through the existing work budgets. This does not change the
Core-only streamer, NXNM encoding, source cancellation or topology-generation APIs. Its
[file/job/Runtime validation](../../Tests/Runtime/navmesh-revisions-validation.md) passed ✅ 666 required executions
at `f72e2221` in [manual Action 47523416720](https://github.com/jimlee1972/Nexora/actions/runs/47523416720) (two actual Linux revision-owner profiles);
production/multi-tile rollout and full V2-M7 remain open.

## Background self-play environment execution

`SelfPlayEnvironmentJobs` (`Nexora/AI/SelfPlayJobs.h`) exclusively owns one
`ISelfPlayEnvironment` and submits reset/step calls to a borrowed Core `JobSystem`.
The pool must outlive calls. All public calls, including getters, are externally serialized on
one caller thread and are non-reentrant; mutating calls from that pool's workers are refused.
Construction consumes the candidate even on failure. Environment callbacks run only on workers;
workers capture an owned environment/bridge envelope, copied actions, result ticket and cancellation
state, never the adapter or caller buffers. Destruction requests cancellation without waiting.
The host drains its pool before unloading environment/AI code; environment destruction can occur
on either the caller or retiring worker and has no thread-affinity guarantee.

One slot includes queued, running and terminal-uncollected work, or an unconsumed ready result.
`Collect` is nonblocking and collects once; `Take` transfers owning observation/reward vectors.
There is no pending queue or automatic resubmission. Coordinate independent sessions and the shared
pool budget explicitly. `BeginReset(seed, epoch, source_tick)` copies the full64-bit seed and
requires a newer nonzero epoch. Every accepted submission has a strictly increasing tick; failed
admission or submission preserves the slot, epoch and tick so that the same tick can be retried.
`BeginStep` requires the exact current epoch, the last successful nonterminal frame's ordered
action count and finite common action fields (nonnegative speed and known movement mode).
The host owns action/agent/schema correspondence. Source ticks describe submission, never completion.

`NeedsReset` is true initially and while work is pending. A successful nonterminal collection
clears it unless the configured step limit has been reached. Cancelled, failed, malformed,
capacity-rejected, terminal or step-limited results require a fresh newer-epoch reset.
Cancellation wins over success and worker exceptions, including completed-before-collection and
ready-before-take data; active work remains charged until terminal collection. Cancellation cannot
roll back an environment mutation, interrupt a native callback or restore a prior simulation.
An idle cancellation also invalidates the prepared state. Errors carry no frame.

Bounds are1–1024 agents,1–256 values per observation,1–4MiB logical frame bytes and1–1,000,000
steps. Defaults are128 agents,256 dimensions,1MiB and100,000 steps. Logical bytes count agent IDs,
float values and double rewards, excluding containers/provider allocations. Successful frames have
expected step, unique nonzero agent IDs, nonempty finite observations and one finite reward per row;
only a terminal frame may have zero rows. Environment false returns become `Environment`, exceptions
become `WorkerFailed`, output violations become `InvalidOutput` or `Capacity`. Allocation failures
before submission propagate without advancing owner fences; callback/worker allocation failures
become failed results. Quotas validate returned data, not arbitrary provider work or allocation.
Trusted environments remain responsible for their own resource cost and thread/lifetime discipline.

The synchronous `SelfPlayBridge` and borrowed `SelfPlayBatchOrchestrator` retain their contracts.
This adapter provides environment execution, with no trainer, distributed transport, global service,
model deployment or world cloning. AI still depends only on Core. Optional actual ONNX integration
is in the test/host layer. See [validation scope](../../Tests/AI/self-play-jobs-validation.md);
Selected Linux native acceptance passed ✅ at `c5797d9baf11098a9c606f0f526436abfcac3749` in manual
[run 47710262206](https://github.com/jimlee1972/Nexora/actions/runs/47710262206):1,674 required executions
(1,240 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-jobs-native-acceptance-2026-12-06.json) retains460 canonical source hashes,24 domain inputs
and five acceptance controls. The four new cases passed in all four Linux regular profiles;
other host/GPU/fault scopes retain their existing boundaries. Physical/non-Linux new API/production/
distributed training/full V2-M7 remain open.


## Owning asynchronous self-play orchestration

`SelfPlayJobOrchestrator` (`Nexora/AI/SelfPlayOrchestration.h`) owns independent
worlds, initially one episode each. Each registration consumes a unique environment and a distinct synchronous policy provider;
it builds an owned `SelfPlayEnvironmentJobs` and `JobPolicyRuntime` on the borrowed Core pool.
All public calls, including Stats/getters, are externally serialized on one caller thread and
non-reentrant. Same-pool workers refuse construction/mutations/snapshot copies. Environment callbacks
and provider Evaluate run only on workers; immutable provider identity getters retain the existing
caller/worker binding contract. The pool outlives calls; drain it before unloading any provider,
environment or AI code. Destruction cancels adapters without waiting; retiring captures own callbacks.
Provider/environment destruction can occur on either caller or worker and has no affinity guarantee.

There are1–64 registered worlds,1–maximum_worlds nonterminal worlds serviced per strictly increasing
host tick, and1–maximum_worlds charged jobs across this coordinator. Defaults are32/4/4. A round-robin
cursor advances over scanned registrations; terminal worlds are skipped. Each serviced world makes
at most one phase transition/submission, so per-tick submissions also fit the service budget. Queued,
running and completed-uncollected jobs, including cancelled policy retirement, all retain charges.
These budgets cover this coordinator, not other users of the pool. All registrations and per-world
frame/action/observation storage also retain their independent capacity/ownership bounds; snapshots
copy owning data into caller storage. Neither per-world logical quotas nor job counts sandbox provider
internals, arbitrary retained caller copies, native allocation or execution time.

IDs increase without reuse after successful admission. Failed Add consumes candidates but preserves
registrations and the next ID. Seeds match the legacy SplitMix64 base/world derivation. Each world
starts at episode epoch1. Terminal worlds may be explicitly retired or, through the opt-in
[episode reuse API](#explicit-self-play-episode-reuse), restarted after quiescence and data consumption. No automatic reset, fallback, cached action replay, trainer, service transport or
model deployment is introduced. The existing borrowed synchronous coordinator remains available.

PendingReset → Resetting → AwaitingPolicy → Inferring → ReadyStep → Stepping phases make progress
without waiting. A policy observation retains its initial decision tick while polling; later host
service ticks cannot cancel a slow inference merely by advancing its clock. The last accepted policy
source tick describes the latest decision (which may still be awaiting its step). Frame source ticks
describe the environment's accepted reset/step submission; completion time never replaces either.
Ready actions are private owning vectors and cannot cross worlds, even with identical agent IDs and
model identities. Stopped environment submission retains pending reset/actions for a later host tick.
Stopped policy submission retries the same held observation/capture tick. A synchronous provider must
finish with Ready/Unavailable/Invalid: Deferred without an active job is a typed PolicyInvalid failure.
Native policy errors fail only that world, without fallback. Environment errors forward the original
typed error and suppress frame data. Done is Completed; the configured maximum step is Truncated with
the final valid nonterminal frame. Neither condition silently restarts simulation.

Cancel suppresses frames/actions immediately and requests both adapters' cancellation. Registration
and outstanding charges stay until actual terminal collection/reaping; Retire refuses active or
cancelling worlds. An idle cancellation also passes through Cancelling before terminal service.
`JobPolicyRuntime::ReapRetired()` releases only terminal cancelled/replaced tickets, returns the count,
and changes no epoch/tick/model or evaluation state. It refuses same-pool workers with zero.
This narrow observation method adds no fields or change to existing evaluation/reset algorithms.

Tick consumes its host clock and advances service/cursor bookkeeping before potentially allocating
work. Duplicate/backward ticks refuse before allocation/collection. An allocation exception can
leave earlier worlds' submissions or phase publications committed and charged: inspect snapshots/
Stats and continue at a later tick. There is no whole-tick rollback or same-tick retry contract.
Admission allocation failure separately preserves ID/registration state. User callbacks retain their
trusted-resource/exception contracts; cancellation cannot undo a simulation or force native return.

Selected Linux orchestration acceptance passed ✅ at `b815ea8a57e7b9cd37bc390b775b31b3084d667f` in manual
[run 47715332710](https://github.com/jimlee1972/Nexora/actions/runs/47715332710):1,690 required executions
(1,256 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-orchestration-native-acceptance-2026-12-06.json) retains464 canonical source hashes,28 domain inputs
and five controls, plus the prior environment-job receipt by exact hash. The four new cases passed
in all four Linux regular profiles. Retained other host/GPU/offline Metal/fault scopes are separate.
Physical/non-Linux new API/production/distributed training/full V2-M7 remain open. See
[validation and accepted evidence](../../Tests/AI/self-play-orchestration-validation.md).
AI remains Core-only; inference is optional host/test integration. Physical/non-Linux new API,
production deployment, distributed training and full V2-M7 remain open.


## Owning self-play experience delivery

`SelfPlayOrchestrationConfig::recording` appends an opt-in `SelfPlayRecordingConfig`; recording is
OFF by default. C++ consumers must rebuild for the expanded config. Existing snapshot/stats layouts,
phase/error ordinals and stable C ABI remain; RecordingCapacity appends an error value. The complete
accepted default phase/clock/action-clearing pipeline is retained. This keeps the existing AI module
availability/Core-only dependency; it does not add a trainer module or claim Shipping trainer stripping.

When enabled, each world retains at most one owning `SelfPlayExperience` until
`TakeExperience(world)` transfers it. Unconsumed data pauses that world before new work, including
policy evaluation. Other worlds retain independent round-robin service and actual Core work budgets.
A terminal world's Retire refuses until its final record is consumed. Taking data changes no host tick
or simulation state. Accepted nonterminal cancellation drops ready/staged records and snapshots while
actual outstanding jobs remain charged. Existing terminal Cancel refusal remains: take-and-discard a
final record before Retire when the consumer no longer needs it. Destruction drops owned data and
retains the existing no-wait callback/code-retirement contract. Take is caller-thread-only and refuses
same-pool workers before copying/consuming anything; returned vectors/strings survive all owners.

Reset records contain the actual initial resulting frame with no invented prior observation/action
or prior clocks. Step records retain ordered before observations, exact applied common AIAction values,
actual after observations/rewards/done and explicit truncation. Metadata includes per-owner world ID,
seed, episode epoch and cached immutable policy ID/version. Observation source tick is the accepted
environment submission that produced the prior frame, policy source tick is its held decision input
clock, and environment source tick is the accepted submission producing the new frame. These are
logical source clocks, not native completion time or a measured sensor/device timestamp. For steps,
observation < policy < environment; data delivery retries never rewrite those stamps.

Collection first moves the owning native result into private staging. All experience copies and
validation precede no-throw experience/snapshot publication. If allocation fails after collection,
that completed result and the applied actions remain owned; the old snapshot is preserved and the
consumed host tick cannot replay. A later tick retries delivery without recollecting or invoking
simulation/policy callbacks. Other worlds may already have advanced; no whole-tick rollback is added.
RecordingCapacity is an explicit failed-world outcome with no frame/record when encoded output is
invalid or exceeds the configured quota. Failure/cancellation does not undo an environment mutation.
Environment/policy failures retain their existing typed states and do not invent success records.

The published encoded-byte quota defaults to2MiB and, when enabled, must be1–8MiB. It is not a bound
on provider/native work, STL staging/allocator overhead, copies retained by callers or total process
memory. Record construction may allocate before discovering an over-quota result. One pending record
and one temporarily staged collected result remain bounded per registered world, and no new jobs or
queues are introduced. The host owns consumption cadence, memory budgets and trusted callbacks.

`SelfPlayExperienceEncodedSize`, EncodeSelfPlayExperience and DecodeSelfPlayExperience implement the
[canonical NXSP v1 tooling packet](../../Tests/AI/self-play-experience-validation.md#nxsp-v1-layout).
The synchronous decoder validates the complete bounded packet without output allocation, then builds
an owning result in a second pass. Invalid/over-limit data returns nullopt; standard allocation
exceptions propagate without partial caller publication. Input must remain immutable through the call.
Finite IEEE bits, opaque policy bytes and common action semantics are preserved; binary layouts never
serialize C++ padding or native endianness. CRC32 detects corruption and provides no authentication or
replay protection. No I/O, transport, global session identity, cross-record ordering/deduplication,
reward remapping, universal learner tensor layout or model deployment is supplied. Before/after agent
sets may differ; the host owns agent lifecycle/reward/session/schema meaning and authenticated transport.

Selected Linux experience acceptance passed ✅ at `0416c3d1460ce92f1fc380285b6d6fe7faf55ede` in manual
[run 47721889445](https://github.com/jimlee1972/Nexora/actions/runs/47721889445):1,706 required executions
(1,272 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-experience-native-acceptance-2026-12-07.json) retains468 canonical source hashes,32 domain inputs
and five controls, plus the prior orchestration receipt by exact hash. The four new cases passed in
all four Linux regular profiles. C++ consumers must rebuild for the appended config; the exact
default pipeline/snapshot-stats-phase layouts and stable C ABI remain as scoped above.
Retained other host/GPU/offline Metal/fault scopes, physical/non-Linux new API, production/distributed
training, Shipping trainer stripping and full V2-M7 remain separate gates. See [validation](../../Tests/AI/self-play-experience-validation.md).
Physical/non-Linux new API, production/distributed training and full V2-M7 remain open.


## Explicit self-play episode reuse

The three-argument `SelfPlayJobOrchestrator::BeginEpisode(world, seed, epoch)` reuses a terminal
world. Completed, Truncated, Failed or Cancelled is required, with no actual charged environment/
policy/retired work and no unconsumed experience or privately staged result. Running, pending and
Cancelling worlds refuse; collect/reap cancellation on a later host tick first. Take the final
experience even when discarding it before requesting reuse. No callbacks, allocations, native work
submission, model binding or new world ID occurs in BeginEpisode. Every refusal preserves snapshot,
registration, source fences, counters and buffered data. Same-pool workers refuse before mutation.
Calls retain the existing externally serialized caller-thread/non-reentrant contract.

The host supplies the exact next seed and an epoch strictly greater than both the current episode
and its policy invalidation fence. Terminal/failure/cancellation invalidates policy work with
episode+1, so epoch1 normally requires at least epoch3 next; skipping epochs is allowed. Epoch0 and
UINT64_MAX are refused: MAX is reserved for invalidation of the maximum usable episode MAX−1.
Exhausted epochs never wrap and the terminal world may still retire. The initial AddWorld seed and
epoch1 behavior are unchanged. The seed is copied as supplied for later episodes; no implicit seed
derivation, episode counter, auto-restart, fallback or policy action replay is added.

Admission invalidates common policy caches and clears old frame/action/error/source metadata, then
publishes PendingReset with the same world ID, owned environment and owned synchronous policy
provider. Tick subsequently submits its actual environment Reset under the existing fair service/
in-flight caps; a stopped pool leaves PendingReset until a later tick succeeds. Accepted coordinator,
environment and policy input/submission clocks are never rewound. Duplicate/backward host ticks
continue to refuse, and an owner whose accepted host clock has reached MAX refuses BeginEpisode.
Source ticks in new experiences therefore come from the new actual reset/decisions/steps while old
owning records remain valid. This adds no whole-tick transaction or rollback of provider mutation.

Environment Reset defines its new simulation state. Policy epoch invalidation does not call a
provider-private reset hook, recreate an ONNX session or erase arbitrary provider-private recurrent
state; the host must choose a provider whose reuse semantics fit its environment. Model replacement,
trainer/service transport, multi-process identity, cross-record ordering and learner policy remain
outside this method. No public data layout, old phase/error ordinal, NXSPv1 bytes, stable C ABI,
module edge or optional-inference boundary changes. Existing clients remain one-episode unless
they call BeginEpisode. No new Shipping trainer-stripping claim is made.

Selected Linux explicit episode reuse passed ✅ at `f1f43601eb71d59c5941d6cc59f4d8baca00d8b2` in manual
[run 47725709668](https://github.com/jimlee1972/Nexora/actions/runs/47725709668):1,722 required executions
(1,288 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and all old/new exact proofs
were independently verified. The [receipt](../../Tests/Hardening/self-play-episodes-native-acceptance-2026-12-07.json) retains470 canonical source hashes,34 domain
inputs and five controls, plus the prior experience receipt by exact hash. The four new cases passed
in all four Linux regular profiles, including48 actual CPU ONNX sessions each reused across four
episodes. Current public data layouts, old enum ordinals, NXSPv1 and stable C ABI are unchanged;
the default one-episode pipeline is preserved. Retained other host/GPU/offline Metal/fault scopes,
physical/non-Linux new API, production/distributed training, Shipping trainer stripping and full
V2-M7 remain separate gates. See [validation](../../Tests/AI/self-play-episodes-validation.md).
Physical/non-Linux new API, production/distributed training and full V2-M7 remain open.


## Episode-boundary policy replacement

The four-argument `BeginEpisode(world, seed, epoch, owned_policy)` explicitly replaces an owned
policy and begins the next episode together. It takes a host-prepared unique synchronous provider;
the candidate is consumed/destroyed on every refusal or exception, as in AddWorld/JobPolicyRuntime
Bind. Prepare expensive providers/ONNX sessions before admission and budget identity copying, model
ownership allocation and synchronous old/candidate destruction on the calling thread. This method
may allocate, unlike the existing three-argument retaining overload, which remains unchanged.

The exact existing episode gates apply before binding: known terminal world, no actual environment/
active/retired policy charges, no unconsumed experience or privately staged result, a nonzero epoch
strictly above both the episode and policy invalidation fence, no reserved epochMAX or exhausted
host clock. Same-pool workers refuse before candidate identity access. Premature/fence refusal does
not call candidate identity getters or evaluation and preserves all old data; candidate destruction
still runs. Provider getters and destruction retain their existing ownership/threading contracts.
All calls remain externally serialized/caller-thread-only and non-reentrant.

JobPolicyRuntime Bind stages the immutable policy ID/version and owned model before changing the
live binding. False admission or allocation exceptions leave the old provider, world snapshot,
seed/epoch, error/frame/source stamps, counters and buffered data unchanged. A failed candidate can
be followed by the existing nonallocating retaining overload at the same requested new epoch; the
old provider still executes. On successful Bind, old quiescent provider ownership retires and only
nonthrowing output clearing/metadata publication remains: same world/environment, exact host seed
and epoch, clean PendingReset. No Evaluate, environment Reset or job submission occurs at admission;
actual later Tick work keeps its fair service/cap, worker-only callbacks and stopped-pool retries.
Neither accepted host/environment/policy clocks nor world IDs are rewound/reused.
Binding validates provider identity/ownership; compatibility with an environment-specific observation/
action schema is checked by later jobs and can still produce the existing typed policy/environment
failure. No environment is evaluated speculatively during admission.

Cache isolation also applies when the host reuses a policy ID/version with different behavior:
the new bind serial and epoch isolate work/common caches, while recorded actions come from the newly bound
provider. Later distinct ID/version values are captured in reset/step experiences and NXSP packets.
Owning records already taken from old episodes retain their old identity/data through replacements
and teardown. The host remains responsible for mapping declared identities/epochs to actual models
and observation/action schemas. Replacing a provider does not change NXSPv1, layouts, old enum ordinals,
stable C ABI, the Core-only module graph or optional inference boundary. The retaining overload keeps
provider-private state; the replacement overload uses the caller's new provider state. Neither adds
automatic model lookup/signing/download/rollout, a universal recurrent-state reset, trainer/transport
or learner-quality guarantee. Trusted provider construction/execution/destruction costs are not
sandboxed by these admission gates. Production model deployment and Shipping trainer stripping
remain separate work.

Selected Linux episode-boundary policy replacement passed ✅ at `c0daaf0fd9c9b4b55b611409c08d9f0ff24bdf64` in manual
[run 47729426990](https://github.com/jimlee1972/Nexora/actions/runs/47729426990):1,738 required executions
(1,304 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and all old/new exact proofs
were independently verified. The [receipt](../../Tests/Hardening/self-play-policy-native-acceptance-2026-12-07.json) preserves472 canonical source hashes,36 domain
inputs and five controls, plus the prior episode-reuse receipt by exact hash. Four new cases passed
in all four Linux regular profiles, including144 actual CPU ONNX sessions using two distinct weight
models, same-ID/version replacement, retaining that replacement and later changed ID/version.
The old retaining API/pipeline, public data layouts/old enum ordinals/NXSPv1/stable C ABI remain
unchanged. Retained other host/GPU/offline Metal/fault scopes, physical/non-Linux new API, production
model provisioning/signing/deployment, distributed training, Shipping trainer stripping and full
V2-M7 remain separate gates. See [validation](../../Tests/AI/self-play-policy-validation.md).
Physical/non-Linux new API, production/distributed training and full V2-M7 remain open.


## Atomic raw NavMesh tile batches

`StreamedNavMesh::ApplyTiles(updates, removals)` explicitly composes a final resident set and publishes
its topology once. At most32 update tiles and32 removal IDs are accepted, with at least one operation.
Update IDs must be valid/unique and disjoint from removals. Existing resident updates require strictly
newer revisions; removal IDs must be unique existing residents. The final set must contain at most32
tiles. Removing and re-adding one ID within the same transaction is rejected, so this cannot bypass a
resident revision fence. An explicitly unloaded ID can later use the existing host-chosen reload policy;
this is not a signed anti-rollback history. MAX resident revision is final without wrapping.

The whole structural/key/revision/final-capacity preflight allocates nothing. Ordinary per-tile geometry
validation may allocate, as before. The caller then pays bounded tile copying and one full graph/
portal/active-link rebuild. Candidate removals precede insertions, allowing a32-old/32-new region swap
at full capacity. False geometry/seam/link-endpoint/topology/generation validation or allocation exceptions
preserve the complete old resident set, revisions, nodes, portals, catalogs and generation. Borrowed
update/removal spans remain immutable through the call and are never retained or partially moved.
The same inputs can retry after failure. A success advances the existing world generation exactly once,
even with equal counts. No intermediate per-tile graph is published. Existing off-mesh and blocker
catalogs persist and validate against the final set; unloaded link endpoints become dormant as before.

`NavMeshStreamer::ApplyTiles` first commits that mesh transaction, then uses only nonthrowing
cancellation to suppress every affected work key, including newer revisions and completed-uncollected
results. Explicit batch intent overrides those pending reads; unaffected IDs continue independently.
Failure leaves all cancellation/work/result/ID/clock state untouched. Cancelled work retains its
tracking slot until ordinary terminal Collect, including queued/running work. Existing eight-work,
64-result and two-dispatch/two-collect limits remain; no eager retirement, source read, job submission,
wait, auto-eviction or synthetic per-tile Loaded events are added. Historical owning results stay
historical; callers compare keys/current generation before using old reports. A batch removal requires
a resident ID; the existing Unload API still handles pending-only cancellation.

All calls remain externally serialized caller work. World object identity persists; successful topology
publication invalidates old node borrows and generation-stamped path adoption. Existing scheduler
workers keep their immutable old world snapshots and publish Stale against the new generation; new
queries resolve the updated exact portals/funnel. This adds no background batch preparation or runtime
cell/pin/collision coordination. The Runtime cell owner still loads/publishes its selected keys separately.
Legacy single-tile APIs, old algorithms/fields/layouts, NXNM v1, stable C ABI, Core-only dependency and
optional Runtime integration boundaries remain unchanged. Synchronous validation/copy/rebuild time and
retained caller copies remain host budgets, not a frame-time or process-memory guarantee.

Selected Linux raw NavMesh batch acceptance passed ✅ at `4bb379c979ef55ff2bd435c91ef715812e93209a` in manual
[run 47736183538](https://github.com/jimlee1972/Nexora/actions/runs/47736183538): 1,754 required executions
(1,320 regular + 398 retained focused + 36 retained Monolithic faults), 13 selected successful jobs.
All 13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and all old/new exact proofs
were independently verified. The [receipt](../../Tests/Hardening/navmesh-batch-native-acceptance-2026-12-07.json) retains 482 canonical source hashes, 27 domain
inputs and five controls, plus the prior policy-replacement receipt by exact hash. Four new cases
passed in all four Linux regular profiles: atomic seam/capacity changes, counted allocation rollback,
actual file/Core cancellation/snapshot/lifetime gates and an independent 2,048-snapshot topology oracle.
Old algorithms/data layouts/NXNM/stable C ABI and Runtime cell owner code remain unchanged. Retained
other host/GPU/offline Metal/fault scopes, Runtime prepared-batch adoption, coherent content/collision
rollout, production/non-Linux new API, physical devices and full V2-M7 remain separate gates. See [validation](../../Tests/AI/navmesh-batch-validation.md).
Runtime batch adoption, coherent content/collision rollout, production/non-Linux new API, physical
devices and full V2-M7 remain open.

The later optional Runtime owner now has an explicit admission-preserving `ApplyPreparedTiles`
entry point above this unchanged raw primitive. Its mapped/selected/current-key and pending-capacity
gates are described in the [integration contract](../AIIntegration/README.md#prepared-runtime-cell-tile-batches).
Implementation is authored, with [native acceptance pending](../../Tests/Runtime/navmesh-prepared-batch-validation.md).
The raw-batch receipt above remains bound to its historical source; it does not certify the new owner
API, coherent Runtime content/collision rollout or full V2-M7.
