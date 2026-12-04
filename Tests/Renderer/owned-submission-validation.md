# Owned deferred native submission — selected cloud reference accepted ✅

The opt-in RHI path retains command allocations through native completion while preserving legacy
synchronous Submit. The portable ledger owns64 fixed entries before native acceptance. Its actual
C++ model checks null/capacity ownership, completed-prefix release, reused-slot finalization order,
pre-accept cleanup, accepted-uncertain pin/poison/idle drain, finalization retry and unsupported
Validation. No guessed completion can retire an uncertain entry.

The native test submits96 actual command lists in four batches, verifies monotonic real completion,
explicit waits/collection, zero synchronous Submit wait requests, retirement counts, default-off/
foreign/null refusal, unknown wait rejection, healthy teardown and the optional Vulkan cache bound.
These are empty native lists; actual GPU computation is verified by separate owned dispatch cases.

The skinning and compressed-pose owned cases retain their complete independent CPU oracle and raw
GPU header/index/nonfinite/canary/revision/generation guards:13 and52 actual owned submissions. The
synchronized owned case executes36 frames/180 kernels against the independent CPU graph/vertices,
including leader changes, endpoints, masks, paused clocks, failed-submit rollback and owning assets.
Its36 command submissions retire with no synchronous Submit wait request. These counters do not
prove hardware overlap, eliminate upload/readback/destructor waits or establish performance.

Manual Cloud Integration selects client92/headless43 per link mode (270 regular cases). The focused
GPU matrix selects19 cases in each Vulkan/lavapipe and DX12/WARP link mode (76), plus7 in each
macOS link mode (14). macOS compiles the actual ObjC++ backend and translated Metal offline with
the Apple SDK; its selected tests execute portable contracts, not Metal GPU commands. The selected
aggregate of360 selected executions passed ✅ at `93fdb93c86b8d48c25f85eee5399b932c2d60b5a` in
[manual Cloud Action 47409071444](https://github.com/jimlee1972/Nexora/actions/runs/47409071444), zero selected skips/failures/errors. All ten downloaded ZIPs
matched GitHub digest metadata and independently verified exact source/recipe/JUnit/SDK/shader and
owning proof identities. Four actual native software GPU profiles and two macOS compilation-only
profiles passed. [PR917](https://github.com/jimlee1972/Nexora/pull/917) merged as `9d5d828f52ebfc69c253c066d9c9e746dd319495` with its
identical tested tree. The [durable receipt](../Hardening/owned-deferred-submission-native-acceptance-2026-12-04.json) retains all ten successful jobs,
13 input hashes and source-bound proof identities.

No local native build or execution is claimed. Physical-GPU acceptance is deferred. General graph
ownership, queue-family separation/timelines/aliasing, device-loss recovery and full GFX gates stay
open. This is a bounded completion/lifetime contract on each backend's existing native queue.
