# Runtime and AI integration

This optional module links AI and Runtime without adding a reverse dependency to either. The
existing IntentAdapter projects AI intent into the character motor. `NavMeshCellStreamer` also
requires `NEXORA_ENABLE_LARGE_WORLD`; its source/test are stripped when that feature is disabled.

## Bounded asynchronous goal coordination

With Large World enabled, `NavMeshCharacterNavigation` owns up to 64 registered agent goals and
followers, one NavigationQueryScheduler with a shared 1..32 dispatch/outstanding budget, and at
most 64 query tickets **including cancelled/orphaned tickets until terminal results are drained**.
Use one coordinator per navigation/world and one borrowed Core pool lifetime. The navigation/world
and pool must outlive the coordinator. Workers
own only existing scheduler snapshots/results, never this owner or borrowed character pointers.
Destruction requests cancellation without waiting; retire pool work before unloading module code.
AI remains Core-only, Runtime gains no reverse dependency, and the existing eight configured
source graphs also require this source only when bridge/Large World/Runtime are present.

`SetGoal` copies a finite world point within ±1,000,000 for a unique nonzero agent ID. Same goals
are no-ops. Changed goals cancel old work and movement but retain the old query ticket; latest
demand coalesces until that ticket actually terminates. `ClearGoal`, `Remove` and `Retry` preserve
this work accounting too. Remove/re-add cannot inherit a prior request identity. Retry explicitly
clears the unreachable/failed latch and cancels an active path/query; no setter moves an actor.

After host StreamingManager/streamer synchronization, call `Update` once per increasing tick with
at most 64 distinct registered IDs and distinct nonnull borrowed actor pointers, common immutable
physics/controller, running pool, seconds in (0,.25] and valid follower settings/finite bounded
actor position/velocity. Pool replacement, repeated/backward ticks or invalid/aliased batches
refuse before collection or actor/clock mutation. Missing batch agents cancel/suspend followers
while retaining their goals; host holds their actors while omitted. Input pointers are not retained.
Standard allocation exceptions retain ordinary C++ behavior, not whole-frame transactionality.

Update nonblockingly collects old jobs, checks request/goal/world identity, then follows or admits
fresh work from actual ready feet. All queries own a canonical deny-all action policy. Only that
exact policy may be projected to an untagged surface corridor, which the follower then fully
validates against actual faces/portals/demand; a connector cannot become a walk. There is no
synchronous path search, source synchronization/read, internal thread, callback or blocking wait.
Dispatch happens after actor processing; even fast jobs publish on a later accepted Update.

Idle/Planning/WaitingForNavigation/Unreachable/Failed frames hold position and clear velocity.
Planning includes queue backpressure and obsolete work awaiting collection. Unreachable/failed
results latch by actual start node, goal node/point and world generation; unchanged keys do not
submit every frame. A changed goal/node/generation or explicit Retry allows fresh work. Stale,
missing/demand-retired or deviated active paths hold and automatically request a fresh path.
Following exposes the existing follower's Arrived/Paused/WaitingForCollision/Blocked/movement
states. Collision readiness remains host-supplied and applies to actual following; planning holds
do not assert collision readiness. Per-agent motor math refusal is Rejected with no movement by
that actor; already accepted batch work/other agents are not rolled back. No root-motion, action,
avoidance or physics mutation is inferred; host owns occupied pins and movement authority.

Goal lookup, current geometry projection, graph snapshot/copy, result validation and follower
funnels are synchronous bounded caller work outside the streamer's work-count budget. These
counts do not promise milliseconds, allocations or production crowd scale. ✅
[Actual worker/goal/motor/backpressure validation](../../Tests/Runtime/navmesh-navigation-goals-validation.md)
passed both selected Linux client modes at `480a7f43` in [manual Cloud Action 47335750232](https://github.com/jimlee1972/Nexora/actions/runs/47335750232);
all four passed 218 required executions with zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/navmesh-goals-native-acceptance-2026-12-04.json)
retains actual successful jobs and verified artifact/SDK identities. Production movement quality,
root-motion/action orchestration, physical/non-Linux and full V2-M7 remain open.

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

The owner supplies one fixed mapping of 1–256 unique nonzero Runtime cell IDs and cooked
tile IDs, with copied initial revision keys. Explicit UpdateRevisions advances keys as described below. Tile IDs/revisions obey the existing NXNM profile. Cell-to-tile association, geometry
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
automatic content publication, dynamic carving or production graph acceptance. Explicit revision
replacement is scoped separately below.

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


## Explicit Runtime tile revision replacement

`UpdateRevisions(replacements)` validates the whole1..256-item batch before scalar publication:
bound unique cells, unchanged tile IDs and strictly increasing revisions. The cell/tile-ID mapping
remains fixed. Invalid/equal/older/remapped batches preserve desired keys and failure state. A new
accepted key resets that cell failure latch; `DesiredTile(cell)` returns its current catalog key
independent of selection/residency. UINT64_MAX is final, without wrapping. This metadata operation
allocates nothing, rebuilds no topology and starts/cancels/waits on no jobs or I/O; accepted tick
and Metrics remain unchanged. Live IsReady/Locate/Resolve/route admission immediately masks any
physical resident whose key no longer matches, including before generation advances at retirement.

Synchronize retains original pending keys to cancel obsolete work before terminal collection.
Old cancellation/failure cannot latch failure for a newer target. It unloads mismatched residents
within the two-unload budget and requests their replacements only after same-ID retirement. Current
selected pending keys reserve mesh slots; physical old residents stay charged until retired, and
all cancelled queued/running/uncollected jobs still charge the eight-work bound. Two request/
dispatch/collect budgets remain; no implicit wait, drain or caller source read is added. Rapid
updates coalesce to the latest target. Missing/invalid current files stay unavailable until explicit
RetryFailed or a strictly newer revision. Unselected updates do not trigger content reads.

Metadata batches change desired keys atomically; source loads still publish independently, so the
host owns coherent multi-tile/content/collision version coordination. Mesh is the raw physical view,
while gameplay must use this owner's admission gates. Metrics describes the last accepted Sync,
not a rewritten count after metadata changes. Existing overlay/link catalogs and geometry-vs-
collision readiness keep their contracts. All APIs remain externally serialized caller-thread work,
with no SDK/module/format/stable C ABI change or new movement authority.
[Actual file/Core/Runtime/follower and bounded revision validation](../../Tests/Runtime/navmesh-revisions-validation.md)
passed ✅ 666 required executions at `f72e2221` in [manual Action 47523416720](https://github.com/jimlee1972/Nexora/actions/runs/47523416720)
(412 regular + 254 retained focused; zero selected skips/failures/errors). Both Linux clients passed
actual revision replacement and bounded failure/retirement limits; four regular profiles retained
eight configured navigation graphs. Ten artifact identities and 167 canonical source hashes
(31 revision inputs) independently verified in the [source-bound receipt](../../Tests/Hardening/navmesh-revisions-native-acceptance-2026-12-05.json).
Focused Windows/macOS regressions do not execute this owner; production/multi-tile atomic rollout/physical/full V2-M7 remain open.


## Transactional NavMesh follower World publication

`NavMeshCharacterFollower::TickWorld(world, root_entity, actor, seconds, physics, controller,
tick, settings, collision_ready)` adds one parentless World root to the existing surface follower
transaction. The destination must exist and have a valid TRS before any allocating navigation or
motor work. It retains destination rotation and scale and writes the collision-resolved feet
position, including a valid hold. The host owns the actor/entity association, coordinate agreement,
scene lifetime and serialized access to navigation, actor, owner and World. No entity/World borrow
is retained; no orientation/yaw/root-motion authority is inferred.

Legacy Tick and TickWorld share the exact corridor/funnel/step/motor decisions. Candidate actor,
motor, face cursor, accepted tick and owning optional frame prepare before the existing strong
World.SetTransforms call, the last fallible gate. Refusal or allocation exception keeps the entire
scene, actor (including old velocity), motor, corridor cursor and tick unchanged; the same tick can
be retried. Successful publication is followed only by nonthrowing assignments/return. This applies
to Idle, NeedsPath, Arrived, Paused, WaitingForCollision and Blocked as well as normal following.
Holds retain existing velocity/streaming rules and do not accumulate skipped motion. Destination
rotation/nonuniform or mirrored scale, children, unrelated siblings and components keep the existing
World transform contract, including full inherited affine matrices.

This is synchronous caller-thread work with the existing bounded navigation allocations plus one
ordinary World publication. No World clone, added module/source edge, worker, callback, I/O, physics
mutation or persistent actor/destination borrow is added. The legacy coordinator Update retains per-agent Tick; opt-in UpdateWorld associations and
publication are scoped separately below. Batch atomicity and automatic entity mapping remain open. Existing
actor/World-origin, model/root-pivot and movement authority conventions remain host responsibilities.
Public owner/frame data layouts, C ABI and NXNM/source formats remain unchanged.

Native cloud validation passed ✅ at `353b8241` in [manual Action 47698296235](https://github.com/jimlee1972/Nexora/actions/runs/47698296235): 1,652 required executions (1,218 regular + 398 retained focused + 36 retained Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. All thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities and every old/new exact proof were independently verified, preserving 443 canonical code hashes (36 navigation-owner inputs). See the [source-bound receipt](../../Tests/Hardening/navmesh-world-native-acceptance-2026-12-06.json). See
[validation](../../Tests/Runtime/navmesh-world-validation.md). The new owner cases run on the two
selected Linux client link modes; retained Windows/macOS CPU-animation regressions do not execute
this navigation API. Production navigation/avoidance/action/root-motion orchestration, non-Linux
navigation-owner/device acceptance, physical performance and full V2-M7/parent remain open.


## Navigation goal coordinator World associations

`NavMeshCharacterNavigation::UpdateWorld(world, span<NavMeshWorldAgentInput>, seconds, jobs,
physics, controller, tick)` explicitly pairs each registered agent/borrowed character with one
parentless World root for this call. The new input contains agent, character, root_entity, settings
and collision_ready; legacy input/frame/owner layouts remain unchanged. Root IDs are not derived
from agent IDs and no association/World/actor borrow is retained. The host owns matching units,
feet/root pivots, association continuity, lifetimes and serialized navigation/actor/World access.

At most64 inputs project into fixed stack arrays. After ordinary tick/time/pool guards, World mode
checks the complete batch before allocating map/set/frame storage or collecting old jobs: registered
valid agents, finite/bounded actor/settings, distinct agents/actors/nonzero root IDs, existing
parentless roots and valid TRS. Invalid admission returns nullopt without collection, omitted-agent
cancellation, actor/World or coordinator-clock mutation. The root/actor duplicate scan is bounded
quadratic work; World lookup and existing navigation work retain their own caller costs.

The existing nonblocking Update pipeline then runs unchanged: missing agents suspend, old snapshots
collect, latest goals coalesce, only deny-all-action surface paths adopt, failure latches and query/
retained-ticket budgets remain, and dispatch follows actor processing. Each included follower uses
TickWorld, including planning/idle/navigation/readiness holds, preserving root rotation/scale and
full child affine/unrelated scene data. A late per-agent World refusal reports Rejected and preserves
that actor/root/follower movement state. Other agents and shared query collection/adoption/cancellation
may already have advanced; an accepted frame consumes the coordinator tick even when one agent is
Rejected. Retry that refused interval on a later coordinator tick with valid host association.

This is per-agent publication, not a whole-batch transaction. Ordinary allocation exceptions retain
existing partial-batch semantics: earlier actors/roots or query state can already be committed even
without a returned frame or advanced coordinator LastTick. The host reconciles actual per-agent work
and attempted ticks; there is no general same-frame allocation retry guarantee. The exhaustive
single-agent prepared-following tests below specifically have no new/retained requests, so all counted
allocations precede follower publication; their retry result does not expand the general contract.

No World/owner clone, internal wait/thread, callback, source I/O, physics mutation, new module edge,
action/root-motion authority or automatic entity lifecycle is added. Workers own existing immutable
query snapshots/results only. Calls remain synchronous and externally serialized; the pool/nav owner
and module code keep their existing retirement contracts. C ABI/NXNM and AI/Runtime/Core/follower
algorithms stay unchanged.

Native cloud validation passed ✅ at `f6fd85be` in [manual Action 47704062129](https://github.com/jimlee1972/Nexora/actions/runs/47704062129): 1,658 required executions (1,224 regular + 398 retained focused + 36 retained Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. All thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities and every old/new exact proof independently verified, preserving 445 canonical code hashes (38 goal/World inputs). See the [source-bound receipt](../../Tests/Hardening/navigation-goals-world-native-acceptance-2026-12-06.json). See
[validation](../../Tests/Runtime/navigation-goals-world-validation.md). New navigation-owner cases
execute only in selected Linux client Modular/Monolithic profiles. Retained Windows/macOS CPU-
animation/GPU/offlineMetal/fault profiles keep their own scopes. Physical/non-Linux navigation-owner/
production/action-root-motion orchestration/full V2-M7/GFX/parent remain open.


## Raw mesh batch boundary

Core AI now has an explicit [raw multi-tile transaction](../AI/README.md#atomic-raw-navmesh-tile-batches)
for a host-owned StreamedNavMesh/NavMeshStreamer. It publishes an already prepared final tile set once
and cancels affected old reads only after success. This cell owner continues to use its existing
desired-key/residency/pin/mapped/selected/ready gates and independent bounded publications; no batch
adoption API or new mutable Mesh escape is introduced here. Raw batch acceptance does not certify
atomic Runtime content/collision versions or permit bypassing cell admission. The current UpdateRevisions,
Synchronize, follower and World association contracts remain unchanged. See
[validation scope](../../Tests/AI/navmesh-batch-validation.md); production cell-batch rollout/full M7
remain open.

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
rollout, production/non-Linux new API, physical devices and full V2-M7 remain separate gates.

## Prepared Runtime cell tile batches

`ApplyPreparedTiles(updates)` now provides explicit atomic adoption of 1–32 already prepared tiles
through this owner's admission gates. Every ID must map to a bound cell selected by the last accepted
Synchronize, and every key must equal that cell's current desired key. Before invoking it, the host
synchronizes actual Runtime residency/occupied pins and explicitly updates desired revisions when
needed. Selection is the last accepted snapshot; changed manager demand requires another successful
Synchronize. Inputs are borrowed immutable values only for the call and are not retained.
The raw resident revision fence still applies: an equal/newer resident revision rejects the whole
batch. Exclude unchanged ready tiles rather than replacing geometry under an unchanged key.

Physical residents plus other selected current-key pending reservations must still fit 32 tiles.
Affected pending reservations count only once; obsolete physical residents remain charged until
bounded retirement. Structural admission allocates nothing. Existing raw geometry/copy/rebuild may
allocate; false or an exception preserves mesh/generation, desired/requested keys, failure latches,
read cancellation, tracking, tick and Metrics. Success commits one topology, cancels affected reads
through the existing streamer, then clears affected failure latches using only scalar assignments.
Original pending identities/charges remain until ordinary terminal collection, including uncooperative
late workers. Unaffected requests remain live. IsReady/IsFailed update immediately; Metrics remains
the last accepted Synchronize snapshot. The next normal frame reconciles those observations.

This is caller-budgeted synchronous work outside Synchronize's two-publication limit. There is no
implicit revision/catalog change, removal, source read, job submission, wait, callback or collision
publication. Use UpdateRevisions explicitly before prepared replacement; until successful adoption,
its desired-key gates mask old physical residents. Success advances one generation, invalidating old
paths, follower corridors and query results. Existing blocker/off-mesh catalogs and core-only AI /
Runtime dependency boundaries persist. No data member, NXNM format or stable C ABI changes.

Implementation and [manual regression cases](../../Tests/Runtime/navmesh-prepared-batch-validation.md)
are authored; compiled/native acceptance is pending explicit manual validation. The earlier raw-batch
section and receipt describe the historical source before this API. Compilation success alone cannot
accept the new tests or Runtime content/collision coordination. Coherent content/collision rollout,
production/non-Linux new API, physical-device and full V2-M7 acceptance remain open.
