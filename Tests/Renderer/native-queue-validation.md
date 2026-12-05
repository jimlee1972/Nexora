# Ordered native Graphics/Compute queue validation

Native acceptance is pending.

- `renderer.native_queue_model`: retained ownership/timeline models, explicit default-OFF option,
  native-timeline prerequisite before backend work and strict Validation refusal with zero fake
  native queue diagnostics.
- `renderer.native_queue_native`: native support discovery while default routing stays off. When
  supported,96 owning empty lists alternate Graphics/Compute over four explicit completion cohorts,
  48 per native queue and95 actual GPU waits, monotonic values, no implicit CPU wait, exact retirement,
  rejected Copy/render-on-Compute/unknown waits, compute-last idle, private graphics buffer roundtrip,
  ordinary synchronous Compute and final pending-Compute teardown. D3D12/WARP must execute; Vulkan
  with fewer than two compatible same-family queues must explicitly refuse with no emulated work.
- `renderer.native_queue_graph`: actual two-compute/one-graphics dependency graph, raw/waw producer
  revisions, GPU-generated indirect draw, existing independent CPU frustum/LOD/HiZ/classification/
  compaction/indirect-buffer oracle, zero production readback/prefix CPU waits and one native GPU
  handoff before final completion/retirement. Unsupported Vulkan must strictly refuse separately;
  its actual single-queue output oracle remains required in the existing tests.

Two native D3D12 link profiles must prove actual queue execution. Vulkan availability is recorded
per profile and does not turn refusal into execution evidence. Two macOS profiles compile C++/ObjC++
and actual offline Metal shaders and run portable models only. All prior required regular/native
proofs stay selected. No separate-family ownership, Copy queue, texture work on native Compute,
unordered GPU concurrency, heap aliasing, physical/Metal GPU/full GFX/performance or recovery claim.
