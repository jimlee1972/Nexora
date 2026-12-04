# Continuous translation retargeting — native validation pending

The [Animation contract](../../Engine/Animation/README.md) adds explicit remaining-window cubic
Hermite retargeting. [AnimationIntegration](../../Engine/AnimationIntegration/README.md) rebases
from actual CharacterState position while preserving root-authority motor and collision ownership.

`runtime.v2_m8_retargeted_character_motor` covers independent three-axis polynomial coefficients,
96 interior samples, finite-difference start/end derivative checks, interval partitioning, copied
and moved ownership, repeated/same-time updates, loop seams, double world anchors, malformed/
expired/retrograde/numeric refusal, original deadline and retired-sample guards. Real compressed
TRS, CPU hierarchy/palette, inertial transition, PhysicsWorld and StandardCharacterMotor cases
check moving targets, actual wall collision/rebase, continued wall authority, streaming hold/latest
target/resume, transactional invalid pose retry, duplicate ticks, seek/rebind and fixed-command
replay/partitioning. Marker:

```text
RETARGETED_WARP polynomial=1 c1=1 moving_target=1 actual_collision=1 hold=1 replay=1
```

Native acceptance is pending. The strict manual Cloud matrix requires68 client/29 headless cases
per link mode (194 executions); both clients execute the new actual integration case, while
headless retains the previous renderer-free29-case registry. Existing192 cases remain required.
The eight actual optional Animation source/dependency graphs also remain required in each client.
No local native configure/build/CTest was run. This is explicit bounded translation retargeting;
rotation/root extraction, automatic target tracking/obstacle adaptation, speed/acceleration/jerk
limits, locomotion quality, graph/event/cook, physical/non-Linux and full V2-M8 remain open.
