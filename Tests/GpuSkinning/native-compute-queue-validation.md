# GPU animation native Compute queue validation

Native acceptance is pending. Explicit `--native-queues` runs use the existing real CPU/native
oracle and guard suites for SkinningPass, PoseSamplingPass, synchronized nlerp animation and
additive animation. They require owned submission plus native timeline and strict native Queue
admission. The ordinary default route is probed independently before enabling the feature.

Windows software D3D12 must execute actual Compute command lists. Every observed production
Dispatch admits exactly one Compute list with no Graphics user submission, implicit Submit CPU
wait or production readback. The suites retain respectively seven skinning oracles/six guards,
40 pose oracles/12 guards, 36 synchronized frames/180 kernels, and 58 additive chains/18 guards.
Independent CPU vertices/poses, output canaries, endpoint bytes, masks, principal-pi rotations,
clock failure atomicity, result/pass/source lifetimes and later Graphics consumer retirement
remain required. Explicit test readback is outside production Dispatch.

Required user Compute/Graphics submission counts are 7/6, 40/12, 36/0 and 117/18. One additive
size guard rejects before submission. The additive raw Graphics guard fixtures use owned lists
only in explicit native-queue mode; their CPU consumer waits deliberately. Actual private graphics
operations can add GPU waits without adding user Graphics submissions. Wait counters count enqueued
native GPU waits, not stalls or overlap. Final ownership must be fully retired with no implicit
synchronous Submit wait. Existing default/owned oracle tests remain required independently.

A Vulkan implementation with insufficient same-family queues must explicitly refuse the option
and emit availability-only evidence in all four suites. It cannot pass by silently routing to
Graphics or emulating a queue. Existing actual single-queue Vulkan animation oracles still run.
macOS compiles the changed C++/ObjC++ and actual offline Metal shaders; no Metal GPU execution is
claimed. No local native builds, changed shader/profile ABI, new module/SDK/dependency, unrelated
2D/Editor/Showcase, unordered GPU overlap, distinct-family ownership or full V2 gate closure.
