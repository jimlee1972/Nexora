# CPU motion matching playback — selected Linux native acceptance ✅

The optional [MotionMatching module](../../Engine/MotionMatching/README.md) connects the actual
canonical weighted PoseDatabase to owned compressed TRS clips, playback clocks, CharacterPoseRuntime
inertial correction, CPU palettes and independent clip-space RootTranslationTrack displacement.

`animation.v2_m8_motion_matching` authors independent expected clip/time/cost, reordered exact ties,
cadence/hold/improvement/forced-tag behavior, actual fractional compressed poses and skinning matrices,
nonzero-origin loop and nonloop root intervals, input/output ownership, quintic midpoint/deadline and
interrupted visible-pose continuity. Invalid/no-match/tick/schema/config/asset references and actual
matrix overflow must preserve playback/history/generation and allow corrected same-tick retry.
Reset/rebind retain accepted tick guards and require explicit zero-time bootstrap; separate owners
must not leak selections or clocks.

`runtime.v2_m8_motion_matching_motor` explicitly consumes these packets with real SkinningPalette,
PhysicsWorld, CharacterController and StandardCharacterMotor. A blocking wall/floor controls actual
movement while the clip produces deterministic intervals across loops. Pose output has no actor
side effect; a new selected clip cannot replay collision-rejected distance or an absolute root jump.
This is an explicit test/host consumer, not an automatic streaming/gameplay authority adapter.

`build.motion_matching_profiles` configures ten actual File API/source graphs in manual native CI:
default OFF, ON Modular/Monolithic, explicit OFF, each prerequisite OFF, Shipping Minimal/Full/
Dedicated and headless. It requires feature/cache/source/target stripping, expected linkage,
Animation/PoseSearch Foundation-only dependencies, no Runtime reverse link and renderer-free headless.
The existing65,536-sample independent `animation.v2_m8_pose_search` regression is also required.

The strict cloud recipe is44 client/22 headless cases per link mode (132 required executions).
✅ Manual [Cloud Action 47270731272](https://github.com/jimlee1972/Nexora/actions/runs/47270731272) passed at source `43180c5834d5cd8d51699eefd9de52dd00e67379`:
Linux Development client/headless × Modular/Monolithic,44 +44 +22 +22 =132 required executions,
zero skips/failures/errors. Actual compressed matching/playback/history/root and Runtime motor/palette
cases passed in both client link modes; all four profiles passed ten configured optional graphs.
Independently downloaded JSON/JUnit sets matched exact source, recipe and required names; SDK
receipts matched pinned official archive/files and client text/media stripping retained Runtime.
The unselected 2D diagnostics job was skipped. [PR867](https://github.com/jimlee1972/Nexora/pull/867)
merged as `a07126bb59f87fb926ae967f442c79361bb6d826`, with the identical native-tested tree.
The [durable source-bound receipt](../Hardening/motion-matching-native-acceptance-2026-12-04.json)
retains artifacts and evidence hashes. The earlier [122-case policy-job receipt](../Hardening/policy-jobs-native-acceptance-2026-12-04.json)
retains its original source/recipe and does not accept these new requirements. No local configure,
build, CTest or inference is run. Physical/GPU/quality, production cook/streaming/event/state-graph
adapters, full Motion Matching and full V2-M8 remain open.
