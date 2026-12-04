# Frozen warp to character motor — selected Linux native acceptance ✅

`runtime.v2_m8_warped_character_motor` drives actual quantized TRS storage/sampling,
RootTranslationTrack/Warp, CharacterPoseRuntime and Runtime PhysicsWorld/controller/motor through
the optional [AnimationIntegration owner](../../Engine/AnimationIntegration/README.md).

Accepted native cases cover explicit bootstrap and bound-curve ownership, independently expected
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

✅ Manual [Cloud Action 47249388487](https://github.com/jimlee1972/Nexora/actions/runs/47249388487)
passed at source `88e80674803ad3005cfedd562d995a85beba324b`: Linux Development client/headless ×
Modular/Monolithic, 31 + 31 + 16 + 16 = 94 required executions with zero skips, failures or errors.
The owner case, eight-profile graph check and existing Gameplay Simulation regression ran in both
client link modes, including flat-floor walking and supported low-step traversal. All four downloaded
JSON/JUnit sets were independently checked for exact source, recipe and test names; client stripping
retained Runtime and removed optional text/media targets. The unselected diagnostics job was skipped.

[PR859](https://github.com/jimlee1972/Nexora/pull/859) merged as `089595183e79b959dfd59551f1eb045994cf5b06`;
its tree equals the tested source tree. The [source-bound receipt](../Hardening/warped-character-native-acceptance-2026-12-04.json)
records profile counts, artifact IDs and evidence SHA256 digests. No local configure/build/CTest ran.
This selected Linux matrix does not establish full Build, Windows/macOS or device acceptance.
The earlier [88-execution navigation receipt](../Hardening/navmesh-cell-native-acceptance-2026-12-04.json)
retains its own source/recipe and cannot accept these new cases. This work leaves full V2-M8,
Recast/navigation, adaptive/root-rotation/GPU, production graph/cook and device/24h gates open.
