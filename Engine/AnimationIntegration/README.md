# Authored warp and character motor integration

`NexoraAnimationIntegration` is an optional higher-level consumer of Animation and Runtime.
Enable `NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE` with Animation V2 and Gameplay Simulation.
Disabling either prerequisite forces the bridge OFF; headless and Shipping Minimal/Dedicated
strip its target/source. Shipping Full supports Monolithic linkage. Neither Runtime nor
Foundation-only Animation gains a reverse dependency. External plugins retain the existing C ABI.

## Frozen world trajectory with one motor authority

`animation::integration::WarpedCharacterRuntime::Bind` copies a validated frozen
`RootTranslationWarp`, skeleton, parents/inverse binds and initial unwrapped clip time. It owns
visual pose history and a StandardCharacterMotor; CharacterState, immutable PhysicsWorld and
CharacterController remain host-owned. World endpoints, yaw, units, curve/pose correspondence,
initial actor placement and controller configuration remain caller assertions. Bind never
teleports the actor. Invalid binds preserve the previous owner; allocations use C++ exceptions.

Bootstrap with a zero-second Tick before advancing, including after Seek/rebind. Positive-time
bootstrap is refused rather than consuming and suppressing an authored interval. Accepted tick
IDs strictly increase across Seek and Bind, so a duplicate/backward call cannot apply motion
again. Seek changes the curve clock and drops pose/motor history, preserving the accepted tick;
teleport/reactivation world placement belongs to the host/controller. A refused call does not
consume its tick and can be retried with valid inputs.

The host supplies sampled local TRS at the proposed accepted clip time. Root displacement is
extracted from the frozen warp, passed through CharacterPoseRuntime once and submitted once to
`StandardCharacterMotor::TickRootMotion`. Returned pose/root-motion values are owning diagnostic
outputs: the movement has already been applied to CharacterState. Consumers must use the
resolved movement rather than apply that root delta again. In-place CPU matrices remain ordinary
pose output; no GPU upload, state selection, event authority or transform mutation is inferred.

When collision streaming is unavailable, an accepted tick reports StreamingPending and clears
motor velocity while preserving position, curve time and visible pose/history. Finite incoming
poses still validate. No gravity, external motion or catch-up interval accrues during the hold.
A zero-time pending tick can also project this hold without sampling collision. Zero-time ready
updates validate visual pose at the same clip time and leave actor state untouched. Lost positive
increments at double-clock precision are refused, as are invalid/out-of-range curve intervals.

On ready ticks, collision/ground results remain authoritative. A wall may shorten movement and
ground snap may change height; the owning result reports requested/actual/error displacement.
Authored time still advances after a valid collision result. Error is never replayed, teleported
or used to retarget the frozen window. `BeginTransition` delegates visible-pose interruption to
the existing pose consumer; root motion stays independent of inertial pose offsets.

The additive optional-result Motor entry distinguishes valid zero movement from invalid math.
It stages actor motion and rejects nonfinite requested/resulting positions, errors and velocities
before publishing actor/motor state. The existing flag-driven Tick delegates its root-authority
branch to this path and retains its return convention. The owner stages pose, motor, actor,
clock and owning output allocations before publication. Validation refusal is transactional;
allocation exceptions likewise occur before actor/clock publication. All methods are caller-thread,
externally synchronized, with no jobs, callbacks, I/O, borrowed actor ownership or hidden waiting.

✅ Selected Linux native acceptance passed in both client link modes; the four-profile matrix completed 94 required executions. See [the source-bound compressed-pose/physics evidence](../../Tests/Runtime/warped-character-runtime-validation.md).
This is a frozen translation-window CPU reference. Rotation curves, moving-target/collision-adaptive
warping, compressed root extraction, production graph/event/cook, physical devices and full V2-M8
remain open.


## Explicit continuous translation retargeting

`WarpedCharacterRuntime::Retarget(state, world_target)` copies the host's actual double-precision
CharacterState position and target at the current accepted clip time. The host must supply the
same actor that Tick controls and call before recording the next interval. The remaining window
uses the Animation Hermite retarget contract, preserving requested correction velocity and its
original deadline. No actor placement, tick identity, clock, motor or visible/inertial history is
mutated by Retarget. Invalid/unbound/expired/retrograde or overflowing requests return false and
retain the old target. Allocation failures propagate before publication. Calls borrow no actor
or target storage and share the existing caller-thread/non-reentrant ownership contract.

Retarget may replace the target while StreamingPending; time and placement stay frozen and the
latest copied target applies on resume, with no elapsed hold time or queued target corrections.
Following collision-limited movement, the host may explicitly rebase from the resolved actual
position; future movement still passes once through the same motor/controller. Collision can
prevent reaching the new target and never extends the deadline or teleports. The host owns
retarget cadence and character speed/acceleration policy. This is an explicit adaptation point,
not an automatic tracker, physics controller, root-rotation warp or navigation action executor.

Earlier seeks than the latest successful retarget are refused. Rebind the original source warp
for a new traversal/seek epoch; accepted tick identity still cannot reopen. A seek inside the
remaining interval retains the existing zero-time-bootstrap requirement. Local roots remain in
place and corrected visual pose history stays independent of the authored displacement.
[Retarget/actual motor validation](../../Tests/Runtime/retargeted-character-runtime-validation.md)
passed ✅ both selected Linux client link modes at `d2ed047e` in
[manual Cloud Action 47311977574](https://github.com/jimlee1972/Nexora/actions/runs/47311977574); all four profiles passed 194 required
executions with zero skips/failures/errors. See the
[source-bound receipt](../../Tests/Hardening/retargeted-warp-native-acceptance-2026-12-04.json).
Full production Motion Warping, rotation/GPU, graph/event/cook and devices remain open.

## Additive local pose input

The Foundation-only AdditivePoseMixer can evaluate owned compressed overlays/reference poses and
joint masks before the existing Tick target seam. This bridge continues owning visible/inertial
history, CPU palettes and the one root-authority motor; the mixer introduces no actor mutation or
clock/event authority. Supply layered targets consistently to BeginTransition and its previous-
target history. In-place root translation, collision, streaming holds, strict tick IDs and staged
pose/motor rollback retain their existing contracts. The independent
[additive character validation](../../Tests/Animation/additive-pose-validation.md) passed ✅ in both
client link modes at `504f588e` in [manual Action 47423679904](https://github.com/jimlee1972/Nexora/actions/runs/47423679904); all four profiles passed280 required
executions, zero selected skips/failures/errors. No GPU additive, new Runtime dependency, automatic
layer clock/state machine or physical/full M8 acceptance is claimed.
