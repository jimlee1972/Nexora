# Atomic raw NavMesh tile batch validation

✅ Status: selected Linux raw NavMesh batch accepted in authorized manual cloud acceptance.
Physical acceptance is deferred; full V2-M7 remains open. No local configure/compiler/build/CTest/code generation is executed.

See the [mesh/streamer ownership, atomicity, bounds and cancellation contract](../../Engine/AI/README.md#atomic-raw-navmesh-tile-batches).
The API is an explicit caller-budgeted final resident-set transaction, with32 updates/32 removals,
disjoint unique IDs, strict resident revisions and at most32 final tiles. Structural preflight is
nonallocating; geometry/copy/rebuild may allocate. One final topology and generation publish only
after complete validation. Failure preserves mesh and every old work flag. Successful streamer
publication then cancels affected loads regardless of their revision, retains actual work charges,
and preserves unaffected loads/history/clock/ID/two-dispatch-collect budgets. Runtime cell/pin/collision
batch adoption remains separate; raw Mesh does not bypass existing owner admission.

## Native cases

- `ai.navmesh_batch`:256 analytic two-tile cohorts compare complete node centres/regions/neighbours/
  resident revisions with old single-tile APIs and permuted batch inputs. A relocated shared seam
  demonstrates the real intermediate disconnection under sequential publication; a batch publishes
  the complete new graph in one generation. Actual Resolve/ResolveFunnel segment samples match the
  analytic flat resident surface. Old owning paths remain intact but fail generation adoption;
  mixed update/unload, persistent off-mesh traversal metadata, dormant endpoints and blocker catalogs
  are checked through actual queries/routes.
- `ai.navmesh_batch_limits`: poison allocation during structural bounds/duplicate/disjoint/key/
  revision/residency/capacity refusal; preserve full old topology/generation. Invalid second geometry
  and final nonmanifold seams reject the whole valid-prefix batch. Actual32-old/32-new capacity swap,
  empty final graph,1024-vertex/512-face/max-ID/MAX-revision tile and no revision wrap are exercised.
  An exhaustive counted small transaction allocation sweep reaches validation/copy/catalog/graph/
  topology failures, requires at least32 actual failures, compares complete old graph/active routes/
  catalog no-ops, preserves caller inputs, and retries the same batch with exactly one final generation.
- `ai.navmesh_batch_jobs`: actual directory NXNM files and Core jobs verify failed validation and a
  real publication allocation fault leave both requests dispatchable; successful batches cancel only
  affected queued/running/completed-uncollected work, including newer keys, without reads/submission/
  wait or eager charge release. Unaffected files still load, historical result copies survive, and
  dispatch tick/next request IDs persist. An actual queued scheduler snapshot becomes Stale after a
  batch while a new snapshot resolves current portals/funnel. Owner-first destruction retains the
  immutable source through the actual gated worker, with no live mesh/streamer borrow.
- `ai.navmesh_batch_process`:128 independent inputs ×16 update/remove/invalid/MAX/permutation
  operations compare2,048 complete native topology snapshots, including1,280 successful commits.
  The independent Python source-triangle/shared-edge oracle compares every resident revision,
  generation, node ID/region/neighbour and IEEE centre bit pattern, then independently finds the
  unique triangle chain and checks actual funnel endpoints/interior samples against the analytic
  resident plane. Native output comes only from the actual mesh APIs; no engine code is imported.

Eight actual configured navigation graphs require both raw batch APIs and the Core-only streamer
source/dependency/headless/optional Runtime boundaries. All old tests and proof dictionaries remain
required. All 13 selected manual jobs passed 1,754 executions: 1,320 regular (431 client + 229
headless per link mode), 398 retained focused and 36 retained Monolithic faults. New cases run only in
four Linux regular profiles; other host/GPU/offline Metal/fault scopes retain prior acceptance.
Source-bound receipt and four original-job/registry/raw-log audits gate accepted documentation.
Runtime prepared-batch adoption, world-partition/content/collision version coordination, production
navigation, non-Linux new API, physical devices and full V2-M7 remain separate gates.

## Source-bound acceptance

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

Four frozen read-only audit groups verify original successful source/run/jobs, exact required
registries and raw-log SHA256 digests for the final documentation revision. They do not rebuild or broaden
the original native scope.
