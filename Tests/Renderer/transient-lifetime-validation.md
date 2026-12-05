# RenderGraph transient lifetime reuse validation

Selected cloud reference accepted ✅ at `0cece817da040559637e0d47bb7a61af5bd45743` in
[manual Action 47497297227](https://github.com/jimlee1972/Nexora/actions/runs/47497297227):378 regular plus182 focused,560 required executions, zero selected
skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS C++/ObjC++/
offline Metal profiles passed. Ten ZIP metadata digests, exact source/recipes/JUnit/SDK/shader/proof
identities and106 selected canonical source hashes (17 shared inputs) independently checked.
[PR965](https://github.com/jimlee1972/Nexora/pull/965) merged as `7704d0e0d33c419178831ee125d1b91ad4a2508c` with identical tested tree.
The [source-bound receipt](../Hardening/transient-lifetime-native-acceptance-2026-12-05.json) preserves ten original successful jobs and hashes.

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
