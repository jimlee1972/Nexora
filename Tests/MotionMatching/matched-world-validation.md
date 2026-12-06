# Transactional Motion Matching World validation

Status: implementation pending explicitly authorized manual cloud execution. No local configure,
compiler/build, CTest, codegen, GPU/device execution or packaging has been performed for this change.

`MotionMatchingCharacterRuntime::TickWorld` stages the existing one oriented playback clone, actual
motor, actor/quaternion and owning outputs, then submits one parentless root Transform through the
existing strong World API as the final fallible gate. Both ready and hold branches publish owner/
actor/q/tick only after that gate succeeds. Unit/destination guards precede allocation; no World clone
or retained World/entity borrow is added. Collision-resolved position and host orientation are the
root authorities. Exact destination scale, child local TRS, hierarchy, sentinel components and scene
lifecycle are retained. World normalizes its stored quaternion separately from exact held host bits.

This additive C++ method changes no public object layout, stable C ABI, pure selector policy, math,
module graph, root CMake, NPS1/NXMF1 packet or source-stamp algorithm. The host owns serialized access
and object association/lifetimes; link a matching rebuilt bridge. General non-root publication,
observed oriented feature feedback, physical angular collision/SE(3), GPU/quality and full M8/GFX/
parent acceptance remain outside this scope. Existing scoped source122 acceptance is retained.

## Planned native evidence

- `runtime.v2_m8_matched_world`: 2,048 actual TickWorld versus explicit oriented-character/World
  publication controls. Full scene, root-child affine, local/sentinel/hierarchy/lifecycle, palette,
  selected intervals, tags, loops/clamps/endpoint-once, events, interrupted transitions, hold/zero,
  no catch-up, clone/output ownership, fences, external velocity and real collision are compared.
- `runtime.v2_m8_matched_world_limits`: counted exhaustive ready and held allocation sweeps with
  positive actual non-World core counts and at least three later World allocation failures each;
  whole scene/actor/q/owner/history/clock/tick preservation and full-frame same-tick retry. Includes
  invalid destination/unit/parent/TRS/query, late Unloading, unloaded destination, event quota and
  actual motor overflow. Select in both Linux clients and all three existing Monolithic fault hosts;
  no Windows/macOS DLL/dylib allocation interposition is inferred.
- `runtime.v2_m8_matched_world_process`: actual TickWorld-only producer, 1,024 inputs and 11,264
  observations. An independent raw NPS1 decoder, scalar tag/cost selection and rotation-matrix cycle
  oracle checks root intervals and quaternion consumption. All root/child palettes, selected events,
  actual motor/explicit yaw/external velocity, root and descendant affine matrices with mirrored
  nonuniform scale/shear, unchanged child/sibling locals/components and scene lifecycle are checked.
  There is no explicit host publication helper in the wire path.

Existing manual `cloud-integration.yml` with `gpu_skinning=true` retains13 selected jobs: four regular
profiles (398 client +205 headless per link mode:1,206), six focused profiles (74 each Linux/Windows
native software,45 each macOS C++/offline Metal:386), and three Monolithic fault profiles (11 each:33).
Total:1,625 required executions. All previous cases and exact proof maps remain. Source acceptance
requires one immutable source plus matching ZIP/recipes/JUnit/registry/log/compiler/SDK identities,
zero selected skips/failures/errors, and independent old/new proof verification before merge.
Subsequent source receipt, synchronized contracts/roadmaps and four read-only frozen-document audits
will record acceptance without adding native test executions. Physical acceptance remains skipped.
