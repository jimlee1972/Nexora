# RenderGraph transient lifetime reuse validation

Native acceptance is pending.

- `renderer.transient_lifetime_model`: original default-owned and pool models remain required.
  Eight disjoint logical lifetimes project to one physical owner; physical conflict admission prevents
  simultaneous recording. A declared late read retains two physical objects and forces two actually
  overlapping independent workers; mismatched width/height/format never merge. Reversed creation/
  first-use order, unused IDs, moved-owner Collect failure/retry, default-mode replay of the unchanged
  compiled graph, explicit no-pool refusal, CpuWait completion, callback/cancellation/partial acceptance
  failure and failed-drain shared-owner quarantine require exactly one physical release/return.
- `renderer.transient_lifetime_native`: two frames, eight stages, sixteen used plus one unused
  logical scratch per frame. Each stage has two simultaneous scratch lifetimes and two independent
  imported output images; all later stages reuse those two scratch objects. Final ShaderRead state
  is restored to RenderTarget on the next frame. Fresh ordinary synchronous execution is compared
  with serial and parallel-requested GPU ordered pooled reuse; physical conflicts must force safe
  recording fallback. Four actual Vulkan/lavapipe and DX12/WARP profiles each execute54 lists,
  96 draws and73728 compared bytes, including all output pixels plus test-only final physical-image
  probes. Two pooled modes create only4 scratch images with4 cross-frame cache hits;64 logical
  lifetimes across those modes reuse56 intervals while charging only2 physical owners per graph.
  Commands retire before owner return/Trim, with no production readback or prefix CPU wait.

Two macOS profiles provide C++/ObjC++ compilation, models and actual offline Metal shaders only.
All prior required source-bound regular/native proofs stay selected. Same-object interval reuse does
not establish distinct-resource/native heap aliasing, GPU texture sampling, multi-queue, physical
GPU/memory/performance, broad/full GFX or device-loss recovery acceptance.
