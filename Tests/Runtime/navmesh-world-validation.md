# Transactional NavMesh follower World validation

Status: implementation pending authorized manual cloud execution. No local configure/compiler/
build/CTest/codegen/native execution is used.

The optional AIIntegration/Large World follower adds one parentless World destination to its existing
actor/motor/cursor/tick transaction. It preserves root rotation/scale and publishes actual resolved
feet position through the existing World writer after all output preparation. Refusal and allocation
exceptions preserve the complete scene and follower state for a same-tick retry. See the
[contract](../../Engine/AIIntegration/README.md#transactional-navmesh-follower-world-publication).

## Planned native evidence

- Actual directory NXNM source, Runtime streaming demand, Core source/query jobs and owning surface
  corridors. A 2,048-scenario native control compares TickWorld with explicit legacy Tick plus manual
  World publication, complete frames/actors/scenes, root/child affine matrices and unrelated sibling
  components. A real L-shaped corridor verifies corner/cursor progress; exact arrival/deviation/
  desired-revision/generation holds supplement collision, idle, pause, readiness and cancel/re-adopt.
- Counted exhaustive allocation sweeps for ready and active held paths require positive actual legacy
  funnel preparation allocations and at least three later World failures per path. Full scene/actor/
  motor/cursor/tick preservation and complete same-tick retries include a face-crossing ready interval.
  Invalid destination/parent/TRS/input/tick guards run under immediate allocation poison; unloading,
  unloaded and idle-hold failure/recovery exercise real scene lifecycle and velocity retention.
- A separate-process producer calls only actual TickWorld. The Python oracle checks 1,024 inputs and
  10,240 observations against independent scalar flat-floor/tall-wall steps, hold/no-catch-up rules,
  actual velocity/feet/ticks and independent quaternion-to-matrix/root-child affine composition,
  including mirrored nonuniform parent scale, unchanged child local data/sentinel/hierarchy/components.

Manual Cloud Integration must preserve all existing tests/proofs and 13 selected jobs: 1,218 regular
(404 client + 205 headless per link mode), 398 focused regressions and 36 Monolithic allocation-fault
executions, total 1,652. Both Linux clients execute the three new navigation cases; Windows/macOS
focused CPU-animation/Metal and fault regressions retain their existing scope. Their success does
not certify this navigation API on those hosts. A source-bound receipt and four frozen-documentation
read-only source/job/registry/raw-log audits are required before acceptance documentation merges.
Physical/non-Linux navigation owner/production/full M7/GFX/parent acceptance remains open.
