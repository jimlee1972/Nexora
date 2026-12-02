# CPU character pose runtime acceptance

Scope: a Foundation-only CPU pose consumer plus an explicit Runtime reference. This is not
GPU skinning/upload, clip-root-curve extraction, authoring/cook/state-machine/event delivery,
Motion Matching, motion warping, or V2-M8 milestone acceptance.

`CharacterPoseRuntime` binds caller-authored skeleton identity, topological parents and affine
inverse-bind matrices. It evaluates complete TRS hierarchy/palettes, keeps the root in place,
estimates residual velocities from visible and caller-supplied target history, and handles active
transition interruption. Principal rotation-vector branch jumps greater than pi reset only the
rotational velocity estimate. Reset drops history/correction and suppresses the next displacement;
a zero-time bootstrap enables normal subsequent movement. Invalid updates/transitions preserve
live state. The caller owns state selection, synchronized target clocks, prior target sampling,
root-curve/loop interpretation and world-space displacement. No implicit Runtime dependency or
stable C ABI is added.

The explicit Runtime `CharacterRootMotionDriven` mode accepts authored displacement and external
velocity without feeding prior resolved velocity back into movement, applying gravity, or mixing
planar/jump commands. Collision/ground/step resolution remains in CharacterController. The mode
supports all three axes; gameplay owns vertical motion and mode-switch momentum policy. Default
motor behavior remains unchanged. This mode avoids the cumulative root-motion feedback exposed by
the reference integration test.

Tests:

- `animation.v2_m8_character_pose_runtime`: independently specified translation/rotation/log-scale
  residual velocities, active/repeated interruptions, finite deadlines, pi-branch reset, affine
  bind palettes and rotated joint pivots, source ownership, skeleton mismatch, invalid TRS/ticks,
  matrix/velocity overflow, pause, reset and failed-state preservation.
- `animation.v2_m8_character_motor_integration`: compressed animated Idle/Walk/Run clips,
  marker-aligned clocks, state changes and rapid interruptions, CPU SkinningPalette consumption,
  root displacement through the real motor/controller, teleport/reactivation bootstrap, all-axis
  authored/external motion, no drift on idle, and exact repeated fixed-input replay on one platform.
- `build.animation_profiles`: verifies all five implementation sources and Foundation-only linkage
  in Development, OFF, Shipping Minimal/Full/Dedicated and headless profiles.

Validation on 2026-12-02:

| Command | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `ctest --preset linux-development` with `CTEST_PARALLEL_LEVEL=4` | PASS: 289 registered, 271 passed, 18 skipped, 0 failed |
| `cmake --preset linux-shipping` | PASS |
| `cmake --build --preset linux-shipping` | PASS, including the changed motor |
| Shipping Full Monolithic `NexoraAnimation` target (command below) | PASS |
| `clang-format --dry-run --Werror` on touched C++ files | PASS |
| Changed Markdown link resolution and `git diff --check` | PASS |

```bash
cmake -S . -B build/animation-monolithic -G Ninja -DCMAKE_BUILD_TYPE=Shipping -DNEXORA_SHIPPING_PROFILE=Full -DNEXORA_LINK_MODE=Monolithic -DNEXORA_ENABLE_NATIVE_BACKENDS=OFF -DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF -DNEXORA_ENABLE_EDITOR=OFF -DBUILD_TESTING=OFF
cmake --build build/animation-monolithic --target NexoraAnimation
```

The 18 skips cover native Vulkan/display checks unavailable in this environment and the optional
font-bake tool. Monolithic validation above builds the Animation library, not the entire Full
application. No non-Linux or physical-device acceptance is claimed.

Environment: Linux Cloud, GCC 14.2, Clang 19.1.7, CMake 4.5.1, Ninja 1.13.2 and clang-format 23.1.5;
task-local X11/Vulkan/Clang sysroot and writable XDG_STATE_HOME, as in the navigation acceptance
setup. No tracked presets or CI workflow changes.
