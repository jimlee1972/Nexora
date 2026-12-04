# Continuous translation retargeting — selected Linux native acceptance ✅

The [Animation contract](../../Engine/Animation/README.md) adds explicit remaining-window cubic
Hermite retargeting. [AnimationIntegration](../../Engine/AnimationIntegration/README.md) rebases
from actual CharacterState position while preserving root-authority motor and collision ownership.

`runtime.v2_m8_retargeted_character_motor` covers independent three-axis polynomial coefficients,
97 grid samples (including endpoints), finite-difference start/end derivative checks, interval
partitioning, copied and moved ownership, repeated/same-time updates, loop seams, double world anchors, malformed/
expired/retrograde/numeric refusal, original deadline and retired-sample guards. Real compressed
TRS, CPU hierarchy/palette, inertial transition, PhysicsWorld and StandardCharacterMotor cases
check moving targets, actual wall collision/rebase, continued wall authority, streaming hold/latest
target/resume, transactional invalid pose retry, duplicate ticks, seek/rebind and fixed-command
replay/partitioning. Marker:

```text
RETARGETED_WARP polynomial=1 c1=1 moving_target=1 actual_collision=1 hold=1 replay=1
```

Native acceptance passed ✅ at exact source `d2ed047ef946ff7226941abc349d62bf82db87cf` in
[manual Cloud Action 47311977574](https://github.com/jimlee1972/Nexora/actions/runs/47311977574): 68 client/29 headless per link mode,
194 required executions, zero skips/failures/errors. Both clients passed the actual retarget
integration proof marker and preserved all existing source/recipe-bound required cases. Downloaded
JSON/JUnit independently verified exact names, actual ONNX/FFmpeg/ICU/font SDK identities, linked
codec/ICU process versions and both client optional-module stripping checks.
[PR885](https://github.com/jimlee1972/Nexora/pull/885) merged as `e627a38d828b3a95c083cd43ed8af886041b723c` with the identical tested tree.
The [durable receipt](../Hardening/retargeted-warp-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/evidence/SDK hashes. Native GPU/2D matrices were
unselected and their acceptance scope is unchanged.

The strict manual Cloud matrix requires 68 client/29 headless cases
per link mode (194 executions); both clients execute the new actual integration case, while
headless retains the previous renderer-free 29-case registry. Existing 192 cases remain required.
The eight actual optional Animation source/dependency graphs also remain required in each client.
No local native configure/build/CTest was run. This is explicit bounded translation retargeting;
rotation/root extraction, automatic target tracking/obstacle adaptation, speed/acceleration/jerk
limits, locomotion quality, graph/event/cook, physical/non-Linux and full V2-M8 remain open.
