# Transactional NavMesh follower World validation

Native cloud validation passed ✅ at `353b8241` in [manual Action 47698296235](https://github.com/jimlee1972/Nexora/actions/runs/47698296235): 1,652 required executions (1,218 regular + 398 retained focused + 36 retained Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. All thirteen ZIP/source/recipe/JUnit/registry/log/SDK/compiler identities and every old/new exact proof were independently verified, preserving 443 canonical code hashes (36 navigation-owner inputs). See the [source-bound receipt](../../Tests/Hardening/navmesh-world-native-acceptance-2026-12-06.json). No local configure/compiler/build/CTest/codegen/native execution was used.

The optional AIIntegration/Large World follower adds one parentless World destination to its existing
actor/motor/cursor/tick transaction. It preserves root rotation/scale and publishes actual resolved
feet position through the existing World writer after all output preparation. Refusal and allocation
exceptions preserve the complete scene and follower state for a same-tick retry. See the
[contract](../../Engine/AIIntegration/README.md#transactional-navmesh-follower-world-publication).

## Accepted native evidence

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

Manual Cloud Integration preserved all existing tests/proofs and 13 selected jobs: 1,218 regular
(404 client + 205 headless per link mode), 398 focused regressions and 36 Monolithic allocation-fault
executions, total 1,652. Both Linux clients execute the three new navigation cases; Windows/macOS
focused CPU-animation/Metal and fault regressions retain their existing scope. Their success does
not certify this navigation API on those hosts. The source-bound receipt retains exact native provenance. Four frozen-documentation read-only
source/job/registry/raw-log audits are required to accept the documented results.
Physical/non-Linux navigation owner/production/full M7/GFX/parent acceptance remains open.
