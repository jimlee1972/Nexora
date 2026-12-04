# Owned deferred native submission — manual cloud acceptance pending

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
the Apple SDK; its selected tests execute portable contracts, not Metal GPU commands. Expected
aggregate:360 selected executions, all at one immutable source. Exact test identities, SDK/shader
hashes and owning proof markers are required. Compiled results are pending until manual evidence.

No local native build or execution is claimed. Physical-GPU acceptance is deferred. General graph
ownership, queue-family separation/timelines/aliasing, device-loss recovery and full GFX gates stay
open. This is a bounded completion/lifetime contract on each backend's existing native queue.
