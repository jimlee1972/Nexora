# CPU motion feature baking and real character acceptance

Native acceptance is pending.

- `animation.v2_m8_motion_feature_bake` independently decodes NPS1 translation channels and compares
  hierarchical/rotated/nonuniform-scaled joint positions, backward velocities and clamped/unwrapped
  future roots. It checks canonical input/tag order, actual weighted search, independent observation
  root origins, source/layout/schema ownership, single-frame records, and float32 endpoint policy
  through actual MotionMatchingRuntime admission. Runs in both regular clients and all six focused
  Linux/Windows/macOS profiles; macOS executes CPU features, not a Metal GPU device.
- `animation.v2_m8_motion_feature_bake_limits` executes the complete65536-record table,32-clip,
  32-selected-joint/16-horizon layout, exact work budget, source/schema/rig/limit refusals, numeric
  velocity/matrix/root-cycle failures, old-view retention and owning move. It runs in the same eight
  selected client/focused profiles. Existing headless Animation/PoseSearch/Matching stripping stays.
- `runtime.v2_m8_motion_feature_character` compares a complete generated table with an independent
  NPS1-byte-derived table, then runs2048 actual matching/playback/motor/collision ticks against that
  independent source. It includes events/history, yaw, streamed invalid-query holds, source/baker
  teardown, wall blocking/no error replay, invalid-query and real motor overflow rollback/same-tick
  retry. This higher-level Runtime test runs in both regular Linux clients only.
- `build.motion_matching_profiles` retains ten actual configured optional/prerequisite/Shipping/
  headless graphs, now checking both MotionMatching implementation sources and no reverse edges.
  All four regular profiles require this proof;12 character-composition graphs also check both
  matching sources while preserving their own bridge source/lifetime/dependency policy.

The baker is allocating synchronous preparation with logical sample/full-rig endpoint work limits;
it adds no realtime deadline, production asset format, training/quality, heading normalization,
rotation/GPU feature profile, physical acceptance or full MotionMatching/V2-M8 gate closure.
No local configure/build/CTest. All native execution remains manually requested Actions only.
