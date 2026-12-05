# Runtime NavMesh revision replacement

Selected Linux cloud reference accepted ✅ at `f72e2221dcb9e993a46f01e54d06b64d49e341f0` in
[manual Action 47523416720](https://github.com/jimlee1972/Nexora/actions/runs/47523416720): 412 regular plus 254 retained focused regressions, 666 required
executions, zero selected skips/failures/errors. Both Linux clients passed actual file/Core/Runtime/
follower/query-epoch revision replacement and atomic refusal/failure/demand/256-catalog/32-resident/
eight-work limits. All four regular profiles retained eight configured AI navigation/stripping
and no-reverse-edge graphs. Ten downloaded artifact identities and 167 canonical source hashes
(31 revision inputs) independently verified in the
[source-bound receipt](../Hardening/navmesh-revisions-native-acceptance-2026-12-05.json). The two new Runtime suites execute in both selected Linux client
link modes. Accepted 666 required executions: 412 regular (163 client/43 headless per link mode)
plus254 retained focused CPU/GPU/offline Metal regressions. Four regular profiles retain eight
actual configured AI navigation graphs. Focused Windows/macOS results do not exercise the new
Runtime revision owner. No local native configure/build/test is run. Physical/production/full
V2-M7 acceptance and automatic collision/content version coordination remain open.

## Admission and lifetime

NavMeshCellStreamer retains one fixed Runtime cell/tile-ID mapping per lifetime. UpdateRevisions
accepts1..256 replacements only after validating the complete batch: cells must be bound and
unique, tile IDs must match their existing mapping, and every revision must strictly increase.
Unknown/duplicate cells, remaps, equal/older/zero revisions or excessive counts refuse without
changing keys, failure state, topology, work or metrics. UINT64_MAX is a valid final revision;
there is no wraparound/downgrade path. DesiredTile(cell) returns the current owning catalog key,
independent of residency/selection, or nullopt for an unknown cell.

The metadata update uses bounded fixed scratch and scalar assignments, with no allocation, I/O,
job submission/cancellation, topology rebuild or tick advancement. It resets failure latches for
the accepted new keys. The cell's pending load retains its original requested key until terminal
collection. Multiple updates can coalesce to the latest desired key while old work retires.

IsReady requires selected resident geometry with the exact current desired key. Locate, Resolve,
both ResolveRoute overloads and the existing character follower therefore refuse superseded
geometry immediately, even before physical retirement changes world generation. Mesh exposes the
raw resident topology for diagnostics/lower-level work; it can still contain obsolete geometry
while retirement is bounded. Consumers must use the Runtime owner's demand/revision admission.
Metrics stays a snapshot of the last accepted Synchronize; the live getters reflect key updates.

## Budgeted replacement

The next Synchronize cancels unselected or obsolete-key pending loads, unloads unselected or
mismatched-key residents within the existing two-unload budget, collects at most two terminal
results, and admits at most two new requests/dispatches. A stale terminal result clears only its
own pending identity; its failure/cancellation cannot poison the newer failure cache or count as
a current publication. Existing Core cancellation checks suppress old completed/late bytes.
Queued/running/uncollected cancelled loads remain charged against the eight-work bound until
actual retirement. Current-key pending demand plus physical residents stays within32 mesh slots.

A replacement request waits until its same-ID old resident has physically retired. This prevents
overbooking and prevents old-resident unload from cancelling newly requested work for that ID.
No implicit wait/drain or synchronous source read is added. Existing per-tick synchronization,
failure/retry, topology generation and source/code-retirement contracts stay in force. Bad new
content remains unavailable; RetryFailed explicitly retries that key, while a strictly newer key
starts a new failure epoch. Unselected updates do not create source demand.

The fixed mapping and ordinary file source remain trusted host assertions. The caller supplies
new immutable numeric-key NXNM files and owns publication, coherent multi-tile rollout and matching
Runtime collision/resource readiness. A batch atomically changes desired keys, while geometry
loads publish independently within budgets; no global multi-tile swap is inferred. Off-mesh/link/
blocker catalogs retain their existing ownership/rebuild semantics. Geometry readiness does not
mean route reachability or collision readiness. All calls are externally serialized caller-thread
work. Existing NXNM format, AI/Core/Runtime/module graph, stable C ABI and worker ownership remain
unchanged; public C++ consumers rebuild. No new navigation/motor authority or SDK is introduced.

## Selected proofs

The model writes actual revision files and uses Core source/query jobs plus Runtime granted
streaming demand. An old resident and valid route are immediately masked without a topology or
metrics/tick change; an actual character follower holds before the next Synchronize. Bounded
retirement makes an already-computed old path snapshot Stale. New geometry with the same face
count is admitted, old coordinates/path stay invalid, and a newly queried corridor resumes real
motor movement. A whole-face blocker persists across another revision without changing geometry
readiness semantics.

A gated uncooperative old reader stays charged after cancellation; a later revision supersedes
an intermediate target, which must never be read. Late old bytes cannot resurrect geometry or
latch a new failure. A completed-but-uncollected old decode is cancelled before publication.

Limits check whole-batch validation and failed-cache preservation, fixed mapping/monotonic/MAX
revision, unbound/unknown inspection, missing new file/explicit retry/new failure epoch and
unselected update without source demand. Eight queued/running readers are saturated before
replacement; cancelled work remains charged until both gated workers actually retire. A256-cell
catalog with32 physical residents is updated while keeping two-unload/request/collect and eight-
work bounds; later old geometry remains masked, and the bounded wave admits only current keys.
All four regular profiles retain the eight configured source/prerequisite/Shipping/headless/no-
reverse-edge graphs. Retained lower-level/native GPU/offline Metal proofs have separate scope.
