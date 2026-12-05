# GPU ordered RenderGraph dependency validation

Selected cloud reference accepted ✅ at `353a296dc5a1a721e070aa791a431348ca00ae1b` in
[manual Action 47491653160](https://github.com/jimlee1972/Nexora/actions/runs/47491653160):374 regular plus162 focused,536 required executions, zero selected
skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS C++/ObjC++/
offline Metal profiles passed. Ten ZIP metadata digests, exact source/recipes/JUnit/SDK/shader/proof
identities and106 selected canonical source hashes (17 shared inputs) independently checked.
[PR961](https://github.com/jimlee1972/Nexora/pull/961) merged as `a821985ead1eba19044bd6c5cc62b9767f28ba5e` with identical tested tree.
The [source-bound receipt](../Hardening/gpu-ordered-graph-native-acceptance-2026-12-05.json) preserves ten original successful jobs and hashes.

- `renderer.gpu_ordered_graph_model`: preserves original CpuWait model; serial and parallel64-pass
  dependent DAGs retain all pending lists/transients after graph destruction. Prefix completion,
  move, nonblocking Collect, collection failure/retry/idempotence, strict capability/owned/queue/
  mode/65-pass admission, pre-cancellation, accepted-prefix cancellation and callback/partial submit
  failures require no early release. Existing destructor/quarantine and default behavior run too.
- `renderer.gpu_ordered_graph_native`: ordinary synchronous reference vs GPU ordered serial and
  parallel native timeline modes;72 lists,144 draws and24576 compared bytes, nonempty pixels,
  repeated color-target dependencies, no pre-owner native wait request, graph-before-owner teardown
  and exact command retirement/transient release. Four actual Vulkan/lavapipe and DX12/WARP profiles
  are required. macOS is compilation/model/offline shader evidence only.
- `renderer.gpu_ordered_graph_gpu_driven`: three dependency-linked passes, compute/recompute
  RAW/WAW, logical Compute→Graphics handoff, two dispatches and one actual indirect draw. Existing
  independent CPU frustum/LOD/HiZ/classification/compaction/indirect buffer and pixel oracles must pass;
  no production readback or intermediate native CPU wait; final explicit completion precedes tests.

Existing regular and focused proofs remain required. No new module, dependency, SDK, local native
execution, physical performance, full parallel/GFX, independent Queue/family/GPU wait, aliasing or
Metal GPU acceptance is claimed.
