# Asynchronous navigation goals — native acceptance pending

The [bounded coordination contract](../../Engine/AIIntegration/README.md#bounded-asynchronous-goal-coordination)
composes actual streamed geometry, budgeted Core queries and existing collision-resolved followers.
`runtime.v2_m7_navmesh_navigation_goals` reuses the actual NXNM directory/Runtime/physics fixture
with its original follower cases, which remain a separate mandatory regression.

New native cases use two genuinely occupied Core workers to test late completion and retention:

- Twenty goal replacements hold the actual character and keep one cancelled ticket until terminal
  collection, then dispatch/follow only the latest goal. Changing world generation while walking
  holds the actor and automatically queries from actual feet before reaching the current goal.
- A real off-mesh action-only gap is unreachable under the canonical deny-all action policy;
  unchanged failure keys do not resubmit. Explicit retry and a reachable changed goal recover into
  actual motor movement. Runtime demand retirement holds without synchronous search fallback.
- 64 registered goals/retained queries,65th refusal, one shared dispatch budget, same-ID remove/
  re-add and repeated cancellation pressure keep all old tickets counted. Releasing actual workers
  lets all64 characters reach their final goals, without old request resurrection.
- Aliased actors, duplicate IDs, invalid ticks/time/goals and stopped pools refuse before mutation;
  omitted batches suspend; owner destruction completes while both gate jobs are still Running.
  Gate workers own shared test state so exceptional cleanup cannot borrow destroyed fixtures.

```text
NAVMESH_GOALS actual_core=1 latest=1 epochs=1 surface_only=1 failure_latch=1 quota64=1 actual_motor=1 teardown=1
```

The selected manual Linux matrix requires75 client/34 headless cases per mode (218 total),
retaining all prior216 requirements. Both clients must emit the new proof marker and retain the
original follower marker; all four run the updated eight configured AI navigation source graphs.
Exact source/recipe/test-name JSON+JUnit, zero skips/failures/errors, actual retained SDK identities
and client stripping remain mandatory. Native acceptance is pending at the current source.
Static checks are not native execution; no local native configure/build/CTest or fixtures run.
Production crowd/avoidance/locomotion, root-motion/action orchestration, physical/non-Linux and
full V2-M7 remain open.
