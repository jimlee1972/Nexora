# Runtime and AI integration

This optional module links AI and Runtime without adding a reverse dependency to either. The
existing IntentAdapter projects AI intent into the character motor. `NavMeshCellStreamer` also
requires `NEXORA_ENABLE_LARGE_WORLD`; its source/test are stripped when that feature is disabled.

## Owning surface-to-character follower

With Large World enabled, `NavMeshCharacterFollower` binds to one `NavMeshCellStreamer` lifetime
and owns a copied, fully demand-validated surface corridor and a `StandardCharacterMotor`.
`Adopt(path,start,goal)` performs no search; the host obtains a Completed path from the existing
Core query scheduler. Invalid/stale/unselected, policy-bearing and off-mesh action paths refuse
without replacing the old corridor. The host must retain the navigation owner and module code
until the follower is destroyed. Actor, immutable physics and controller remain host-owned.

`Tick(actor,seconds,physics,controller,tick,settings,collision_ready)` is caller-thread and
non-reentrant. It accepts strictly increasing tick IDs, seconds in (0,.25], speed in [0,5] and
arrival distance in (0,1]. Position and velocity must be finite within ±1,000,000. Invalid input
or non-finite/bounded motor math returns nullopt with no actor, cursor, motor or clock mutation.
Adopt and Cancel never reset accepted tick identity; create a fresh owner for replay clock reset.

Every accepted tick revalidates the remaining corridor from the **actual feet position**, including
current generation and mapped/selected/ready admission, and recomputes its surface funnel. It
requests at most speed×seconds toward the first subsequent waypoint, stops at that waypoint and
spends no leftover distance around a corner. The normal motor retains gravity, ground snap, step
and collision resolution; there is no root-motion override, direct transform write or physics
mutation. Motor/controller settings must satisfy their existing contracts. Only actual resolved
position advances the face cursor, and only within the prefix reached by the planned surface
step. Collision correction cannot select an unrelated later overlapping floor/loop. External
teleports off the current face require a fresh valid Adopt; no automatic shortcut/search occurs.

Accepted holds clear actor velocity without displacement or physics queries: Idle after Cancel,
NeedsPath for stale/missing/deviated/unselected surfaces, Paused at zero speed, Arrived within the
3D arrival distance, or WaitingForCollision for explicit host collision unavailability (also marks
StreamingPending). Navigation geometry readiness never implies collision readiness. Blocked
reports an actual motor tick whose horizontal collision displacement is zero; retries resume from
actual position and never advance by requested distance. Arrived movement clears velocity to avoid
release drift. A movement result is present only for an actual motor tick; holds consume tick IDs.
Callers must not run another movement owner on the same actor/tick, and retain gameplay authority
over cancellation, replanning, action execution, occupied-cell pins and collision readiness.

Full corridor validation/funnel/copy and bounded candidate location run synchronously outside the
query scheduler and streamer's work-count budgets, up to32×512 faces. There is no millisecond or
allocation promise, internal thread, callback, job submission or I/O. AI remains Core-only and
Runtime gains no AI dependency. Source is stripped with Large World; all AIIntegration source is
stripped with the bridge or Runtime/headless closure. Eight actual configured source graphs verify
this (Shipping Dedicated content still retains the CPU bridge unless HEADLESS is selected);
the boundary is checked in manual native CI. ✅ [Follower validation](../../Tests/Runtime/navmesh-character-follower-validation.md)
passed both selected Linux client modes at `63ddb3d0` in [manual Cloud Action 47332033079](https://github.com/jimlee1972/Nexora/actions/runs/47332033079);
all four passed 216 required executions with zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/navmesh-follower-native-acceptance-2026-12-04.json)
retains actual successful jobs and verified artifact/SDK identities. Production locomotion quality/
avoidance, animation/root-motion/action handoff, physical devices and full V2-M7 remain open.

## Residency-driven cooked navigation

The owner supplies one immutable catalog of 1–256 unique nonzero Runtime cell IDs and cooked
tile keys. Tile IDs/revisions obey the existing NXNM profile. Cell-to-tile association, geometry
coordinates and trusted content ownership are caller/cook assertions; no automatic origin
conversion, authenticity, Recast import or dynamic catalog revision is inferred. Replacing the
owner requires retiring its source jobs and replacing its query scheduler/world lifetime too.

Call the real `large_world::StreamingManager::Update` first, then `Synchronize(manager,jobs,tick)`
once per strictly increasing tick with a running Core pool. Pool Start/Stop must not overlap
calls to this owner; a stopped pool refuses the frame before admission or mutation. Partial
Runtime budget refusal is valid: the adapter uses
actual granted residency, not rejected raw source demand. Occupied cells rank first, followed by
Full/Hlod residency, Runtime priority, distance to occupied-cell centres and ascending cell ID.
With no occupied cells the distance tie is zero. At most 32 tiles are selected; lower-ranked
demand is reported as deferred. More than 32 occupied mapped cells, missing registered cells,
an unbound catalog or repeated/backward ticks refuse the frame before mutation. A false return
retains the previous frame; the caller must hold new navigation until synchronization succeeds.

Successful frames can still be loading or failed. `IsReady` means selected navigation geometry,
not Full Runtime collision/resource readiness. The character motor retains movement, collision
and streaming-pending authority. Use the adapter's `Locate` and `Resolve`: both reject unselected
tiles immediately, including those still physically present during bounded retirement. Resolve
also checks the generation and at most 32×512 path nodes before delegating surface validation;
it then uses StreamedNavMesh::ResolveFunnel, retaining actual terrain slope breaks while removing
centre/midpoint detours. It starts no path search. The query scheduler retains its own snapshot/work
budget. ✅ [Funnel validation](../../Tests/AI/navmesh-funnel-validation.md) passed both selected Linux client
link modes; all four profiles passed the independent analytic/surface cases.

Each accepted frame cancels obsolete loads before collection, unloads at most two tiles, collects
at most two terminal publications, and admits/dispatches at most two new loads. There can be
four bounded topology rebuilds (two unloads plus two publications); these are work-count bounds,
not a measured millisecond guarantee. Physical residents plus selected pending publications fit
the 32-tile quota. Cancelled jobs continue counting toward the existing eight-work bound until
collected, so fast demand changes can defer admission without overbooking or resurrecting a tile.
There is no caller-thread tile read, internal thread, wait/join, callback or transform mutation.

Failed/rejected loads latch per cell; `RetryFailed(cell)` is an explicit content-ready retry.
Cancelled loads do not latch failure. This avoids per-tick missing-file retry storms. Metrics
describe the last accepted frame; `pending` includes cancelled/uncollected work, and `deferred`
counts quota-excluded demand. Validation refusal preserves the frame; standard allocation
exceptions retain ordinary C++ behavior rather than a whole-frame rollback guarantee.

All methods and borrowed metrics/mesh references are caller-thread and non-reentrant. Workers
own only the existing streamer's immutable source/key/result state. Destruction cancels without
waiting; stop/retire pool work before unloading module code. There is no HLOD-to-collision policy,
hot revision replacement, dynamic obstacle processing or production graph acceptance.

✅ Selected Linux native validation passed on both client link modes at source `fb26d3b8` in
[manual Build 47156396622](https://github.com/jimlee1972/Nexora/actions/runs/47156396622). See the
[actual Runtime/Core/file cases and source-bound receipt](../../Tests/Runtime/navmesh-cell-streaming-validation.md).
Full production V2-M7 and physical-device acceptance remain open.


## Explicit off-mesh route handoff

After BindCells, SetOffMeshLinks copies only catalogs whose endpoint tile IDs belong to that bound
Runtime catalog. It is an explicit caller-budgeted topology rebuild outside the existing Synchronize
work-count limits. No active load or query worker borrows the catalog/owner. Changing links advances
mesh generation; late old query results remain stale. Dormant links activate when both endpoint
surfaces load and retire when either unloads.

ResolveRoute checks current generation and at most16,894 actual graph nodes; each face and connector
must belong to a selected/ready tile before delegating the typed surface/action resolver. It rejects
unselected endpoints immediately even while their physical tiles remain resident. The existing
Resolve stays surface-only and refuses action paths. Gameplay alone decides whether/when/how to
execute the opaque traversal action; this owner never moves a character or flattens a gap into a
walk. [Native worker/file/residency route validation](../../Tests/AI/navmesh-offmesh-validation.md)
passed ✅ both selected Linux client link modes; all four profiles passed graph/action/snapshot
cases. Agent ability/collision/animation, clearance/cooking/obstacles and full V2-M7 remain open.


The policy-aware ResolveRoute overload additionally requires the exact canonical per-query action/
cost snapshot retained in NavigationPath, then delegates actual action rechecks. It still validates
every node's mapped/selected/ready tile, including connectors awaiting physical retirement. A changed
ability/cost cannot consume an old path even without a mesh generation change. Filtered queries must
use this explicit overload; the legacy overload refuses policy-bearing paths. The host copies a
NavigationTraversalPolicy into NavigationQueryScheduler::Submit and resubmits/cancels on ability
changes. No physics/action execution is implied. [Native Runtime policy validation](../../Tests/AI/traversal-policy-validation.md)
passed ✅ both selected Linux client link modes; all four profiles passed standalone policy/metadata/
Core cases. Full production V2-M7 remains open.


`NavMeshCellStreamer::SetBlockers` forwards the owning [conservative availability overlay](../AI/README.md#conservative-dynamic-availability-overlay)
only after `BindCells`. It can be set before file publication and persists across later loads. This
is a caller-budgeted synchronous graph rebuild outside `Synchronize` work-count limits; it leaves
the previous frame's metrics unchanged. `IsReady`/`Metrics().ready` describe selected resident
**geometry**, even when every face in a tile is blocked. Query/consumer admission independently
requires active faces and the current generation. Clearing blockers never bypasses mapped/selected/
ready demand during bounded physical retirement. Hosts provide clearance-expanded bounds and
actual movement/physics authority. ✅ [Overlay and real Runtime tests](../../Tests/AI/navmesh-blockers-validation.md)
passed both selected Linux client modes at `550d3954`; all four profiles passed the 210-case
matrix in [manual Action 47327603679](https://github.com/jimlee1972/Nexora/actions/runs/47327603679), zero skips/failures/errors.

The optional [one-bake NavMeshCook atlas](../NavMeshCook/README.md#one-bake-exact-seam-tile-atlas)
can supply matching NXNM files for an explicitly aligned Runtime cell catalog. This owner gains
no cooker/SDK dependency: the host supplies immutable keys and excludes reported empty cells.
Bit-identical cooked seams do not bypass mapped/selected/ready node admission or generation
checks. [Actual cooked atlas/Runtime retirement validation](../../Tests/NavMeshCook/atlas-validation.md)
passed ✅ both selected Linux client link modes at `8524a9fe`; all four profiles passed
standalone native/Core/streamer/query atlas cases (206 required executions total). Production world
catalog and full V2-M7 remain open.
