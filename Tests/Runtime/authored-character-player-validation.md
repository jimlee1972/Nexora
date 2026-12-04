# Authored character player validation

Status: implementation and native tests prepared; exact-source manual acceptance pending.

The existing optional AnimationIntegration module now owns an immutable authored clip catalog and
independent mutable clock, CharacterPoseRuntime history, real motor and event packet transaction.
Gameplay selects the clip; no automatic state conditions or asset/event cook format are inferred.

`runtime.v2_m8_authored_character_player` exercises real compressed Idle/Walk/Run, independent
quintic position/velocity calculations through repeated interruption, full TRS/inverse-bind palette,
nonzero-origin root curves, yaw/external velocity, actual floor/wall collision, loop seams and
nonloop terminal events, explicit restart, streaming holds without queued selection/catch-up,
seek/reset/rebind bootstrap and strict accepted ticks. Palette failure, event quota and actual motor
overflow preserve live correction/actor/clock/events and allow same-tick retries. A1,024-tick paired
actual-motor replay checks independently enumerated state clocks, analytic world displacement and
exact event key ordering while comparing owning full TRS/palette results.

`runtime.v2_m8_authored_character_limits` checks actual64-clip,512-joint,1,048,576-sample and
65,536-event-key limits and one-past refusal, invalid catalog/track/config replacement, independent
source/clone ownership, moved-from safety and generation/tick retention. Eight actual configured
profile graphs require nine Foundation-only Animation sources and two bridge sources, no reverse
Runtime link and disabled/prerequisite/Shipping/headless stripping.

Manual `cloud-integration.yml` selects100 client and43 headless required cases per link mode,
286 total, with zero selected skips/failures/errors required. Both client modes execute the new
player/limits; all four execute actual configured graph checks. Exact source/recipe/JUnit, SDKs,
all existing integration regressions and nine selected source hashes must be independently verified.
No local native configure/build/CTest, physical or GPU execution is claimed.

This bounded Linux CPU reference does not close automatic state/graph/marker/additive/retarget
adapters, GPU history/clock integration, asset/event authoring/cook, non-Linux devices, performance
or complete V2-M8. Events remain caller-dispatched after a successfully returned packet.
