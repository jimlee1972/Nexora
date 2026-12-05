# GPU animation native Compute queue validation

Selected cloud reference accepted ✅ at `13b1fe7828d98aef1d10744626b60d37bfde300a` in
[manual Action 47503122898](https://github.com/jimlee1972/Nexora/actions/runs/47503122898): 380 regular plus 212 focused, 592 required executions, zero selected
skips/failures/errors. Both Windows D3D12/WARP profiles executed all four suites on native Compute
queues. 2 Vulkan profiles explicitly refused unavailable native queues (availability only);
two macOS C++/ObjC++/offline Metal profiles passed compilation/models only. Ten artifact ZIP metadata
digests, source/recipe/JUnit/SDK/shader/proof identities and 111 canonical source hashes (19 animation
queue inputs) were independently verified. [PR #969](https://github.com/jimlee1972/Nexora/pull/969)
merged as `7caf1bf87364073e01f060992d6e387417e256e3` with the identical tested tree. The [source-bound receipt](../Hardening/animation-compute-queue-native-acceptance-2026-12-05.json)
preserves successful original job identities and separates execution from unsupported availability.

Explicit `--native-queues` runs use the existing real CPU/native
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
