# Frozen warp to character motor — native validation pending

`runtime.v2_m8_warped_character_motor` drives actual quantized TRS storage/sampling,
RootTranslationTrack/Warp, CharacterPoseRuntime and Runtime PhysicsWorld/controller/motor through
the optional [AnimationIntegration owner](../../Engine/AnimationIntegration/README.md).

Authored cases cover explicit bootstrap and bound-curve ownership, independently expected
quarter-window displacement, fixed world yaw/target, finite in-place CPU matrices, streaming
hold/resume with large external velocity, duplicate/backward ticks, zero-time pause, completed
window continuation, actual tall-wall blocking/error and removal without replaying missed motion, continuous flat-floor
walking and low-step traversal without false support-boundary steps,
deterministic replay/partitioning, seek/rebind history and tick identity, invalid pose/bind/seek
transactionality and inertial consumer forwarding. Actual ground queries resolve a stationary
authored target to the floor and never feed that correction back into later locomotion. Motor
tests distinguish accepted zero movement from rejection, reject finite-input position overflow,
exercise legacy root-authority safety, and verify an unrepresentable ground velocity cannot
advance the owner's pose/clock/tick. Positive time lost to clock precision is refused too.

The client cloud recipe requires this case, `build.animation_profiles` and the existing
`runtime.v1_m8_gameplay_simulation` regression: 31 client cases per
link mode; headless remains 16. The profile verifier inspects actual CMake File API/source graphs
in eight configurations: Development, Animation OFF, bridge OFF, Gameplay Simulation OFF,
Shipping Minimal/Full/Dedicated and headless. Animation retains Foundation-only linkage; Runtime
acquires no reverse dependency. Disabled consumers lose both target and implementation source.

No local configure/build/CTest was run. Authored cases and static checks are not native acceptance;
the user-requested manual cloud Action must pass at the published source before acceptance.
The earlier [88-execution navigation receipt](../Hardening/navmesh-cell-native-acceptance-2026-12-04.json)
retains its own source/recipe and cannot accept these new cases. This work leaves full V2-M8,
Recast/navigation, adaptive/root-rotation/GPU, production graph/cook and device/24h gates open.
