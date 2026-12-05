# Motion matching character owner — selected Linux native reference accepted ✅

The [optional owner](../../Engine/MotionMatchingIntegration/README.md) composes the actual owned
compressed MotionMatching playback with Runtime StandardCharacterMotor and CPU SkinningPalette.
It does not add a reverse Runtime/Animation/PoseSearch dependency or replace actor/collision authority.

`runtime.v2_m8_motion_matching_character` checks independent owning Clone snapshots of unbound/
playing/inertially interrupted state, strict tick retention, independent reset/selection/rebind and
survival after original assets/owner destruction. Actual compressed poses/root tracks drive the
integrated character through zero-time bootstrap, fractional palette output, grounded motion,
three unavailable-query streaming holds, resumed yaw and current-only displacement, forced clip
switch and interrupted visible inertia. Reset/host teleport/new generation preserve tick identity;
old outputs survive later updates and complete owner teardown and upload through Runtime.

A real wall shortens movement while advancing accepted authored time. No displacement error is
replayed. Invalid/no-match query, schema, time/step/yaw/velocity and an actual motor overflow refuse
transactionally; the same tick then retries successfully from unchanged playback and matches an
untouched independent owner's actual actor/palette/history exactly. Failed asset
replacement and duplicate tick also preserve existing actor, clock/selection and generation.

```text
MOTION_MATCHING_CHARACTER clone=1 owned=1 actual_selection=1 inertial=1 yaw=1 holds=1 actual_collision=1 transactional=1 reset=1 tick_fence=1
```

`runtime.v2_m8_motion_matching_replay` drives two independent real owners for1,000 ticks, with forced
clip tags, changing ±90-degree yaw, varying accepted steps and external velocity, loop roots,
frequent streaming holds and interrupted inertial corrections. At least10 actual loop seams and10
selection changes must occur. Per-tick actual actor/clock/palette
results must match exactly. An independent analytic constant-velocity root/yaw/external accumulator
checks both world coordinates through all1,000 ticks; it does not integrate the returned delta.

```text
MOTION_MATCHING_CHARACTER_REPLAY ticks=1000 analytic_root=1 yaw=1 external=1 holds=1 actual_motor=1 palette=1
```

`build.motion_matching_integration_profiles` configures12 real graphs in manual CI: default OFF,
explicit ON, Monolithic, bridge OFF, matching/Animation/PoseSearch/Gameplay Simulation OFF, Shipping
Minimal/Full/Dedicated and headless. It verifies source/target/cache stripping, configured library
kind, actual integration dependencies, unchanged Foundation-only lower boundaries and no reverse
Runtime/MotionMatching edges. This script configures native sources and is not a local static check.

```text
MOTION_MATCHING_CHARACTER_PROFILES graphs=12 source_stripping=1 no_reverse_dependencies=1
```

Manual regular client/headless × Modular/Monolithic profiles require88 client/42 headless cases
per mode (260 total) passed ✅ at exact source `2e42e95506ea4c3adad0fd7b7b019575a4218d30` in
[manual Cloud Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701), zero selected skips/failures/errors. Both clients produced the
actual owner and1,000-tick analytic-replay markers; all four profiles produced12 configured graph
proofs. Four downloaded ZIP digests matched GitHub metadata and source/recipe/JUnit/SDK/stripping
identities were independently checked alongside all previous requirements. [PR913](https://github.com/jimlee1972/Nexora/pull/913)
merged as `d449e27bbfe46b0a69792b24f26d0bce8a479718` with its identical tested tree. The [durable receipt](../Hardening/motion-matching-character-native-acceptance-2026-12-04.json)
retains all four successful jobs and actual proof/SDK/source identities. Physical devices,
production state/events/cook/catalogs, root orientation/warping, GPU, motion quality and full V2-M8
remain open; actor placement, collision/world readiness and event authority remain with the host.
