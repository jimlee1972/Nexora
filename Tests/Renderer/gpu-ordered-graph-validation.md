# GPU ordered RenderGraph dependency validation

Native acceptance is pending.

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
