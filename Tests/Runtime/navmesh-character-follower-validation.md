# Streamed NavMesh character follower — selected Linux native acceptance ✅

The [optional owner contract](../../Engine/AIIntegration/README.md#owning-surface-to-character-follower)
consumes existing surface corridors through Runtime's actual StandardCharacterMotor and controller.
It does not search, execute typed actions or replace host collision/animation/movement authority.

`runtime.v2_m7_navmesh_character_follower` creates real NXNM directory files, StreamingManager
cells/grants, Core tile workers and scheduled query snapshots before adopting a copied corridor.
Cases verify:

- An L-shaped missing-geometry corner, bounded per-tick actual displacement, surface membership,
  exact turn visitation, owning caller-input release and arrival without overshoot/release drift.
- An actual PhysicsWorld floor and tall wall absent from nav geometry: requested versus blocked
  motion stays observable, repeated blocked ticks never advance planned-distance progress, and
  removing the wall resumes from actual feet position.
- Separate collision-readiness hold despite ready navigation, zero momentum/gravity drift, zero
  speed pause, cancellation/idle and monotonic tick identity retained across replacement/cancel.
- Generation-only overlay invalidation, a fresh real Core query, off-corridor teleport refusal,
  immediate Runtime retirement refusal for a current-generation path over still-resident tiles.
- Invalid math/settings and action/policy-bearing adoption refuse without destroying the previous
  walking corridor or publishing actor/clock changes.

```text
NAVMESH_FOLLOWER core_files=1 corner=1 actual_collision=1 readiness=1 epochs=1 retirement=1 owning=1 atomic=1
```

The existing `ai.navmesh_blockers` also verifies candidate-only surface location: seam ambiguity,
order-independent height/ID ties, empty/unrelated/unknown/anchor/blocked refusal, candidate work
quota and stacked floors. `build.ai_navigation_profiles` configures eight real source/target
graphs (Development, bridge off, Large World off, simulation off, Shipping Minimal/Full Monolithic/
Dedicated, headless). It verifies exact source stripping/library kinds and no reverse dependency.
Shipping Dedicated is a content profile and retains this CPU bridge; HEADLESS strips Runtime
and the adapter. The first candidate `66fa1c03` in manual Action `47331065544` incorrectly expected
Dedicated to imply headless and failed that new graph assertion. That candidate is not accepted;
its 212 passes/four failures and four verified artifact identities are retained in the receipt below.
It executes only in manually requested native CI, never as a local static check. Marker:

```text
AI_NAVIGATION_PROFILES graphs=8 source_stripping=1 no_reverse_dependencies=1
```

The selected manual Linux matrix requires 74 client/34 headless cases per link mode (216 total),
retaining all prior 210 requirements. Both clients require the actual follower marker; all four
require the new configured source graphs and retained SDK/JSON/JUnit/stripping evidence. Native
acceptance passed ✅ at exact source `63ddb3d0a5cb621c3c8e6bdcd593b0a12dab8769` in
[manual Cloud Action 47332033079](https://github.com/jimlee1972/Nexora/actions/runs/47332033079): 74 client/34 headless per link mode, 216 required executions,
zero skips/failures/errors. Both clients passed the actual follower proof marker; all four passed
candidate location and all eight configured graphs. Downloaded JSON/JUnit independently verified
exact source/recipe/test names, new and retained proof markers, actual Recast/header/library and
ONNX/FFmpeg/ICU/font identities, linked codec/ICU versions and client optional-module stripping.
[PR893](https://github.com/jimlee1972/Nexora/pull/893) merged as `78f73b7ef48a99a0198f53c4b52f08ad1a1c67f1` with the identical tested tree.
The [durable receipt](../Hardening/navmesh-follower-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/evidence/SDK hashes. Native GPU/2D matrices were
unselected; their historical acceptance scope remains unchanged. Static documentation/AST/format/module graph checks
are not native execution. No local native configure/build/CTest or fixtures are run. Full production
locomotion/avoidance, root-motion/action integration, physical/non-Linux and V2-M7 remain open.
