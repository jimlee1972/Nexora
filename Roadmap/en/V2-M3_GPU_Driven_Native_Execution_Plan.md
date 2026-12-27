# V2-M3 GPU-Driven Rendering — Native Backend Execution Plan

> Version: v1.0 | Status: in progress; Linux Vulkan Phase 2 and Windows/DX12 Phase 3 accepted on target hosts, Metal and full parity open | Updated: 2026-10-17 | Relates to:
> `Cross-platform_3D_Engine_V2_Complete_Plan_v1_4.md` §V2-M3

## 1. Purpose

V2-M3's gate has four checked items (portable command batching, no-readback contract diagnostics,
RenderGraph queue/barrier ownership, CPU-reference correctness comparison) and one unchecked item:
**native DX12/Vulkan/Metal target-tier parity on target hosts**. This document plans the work
needed to check that last box. Phases 1a and 1b are complete and Phase 2 has passed its Slang-enabled Linux Vulkan CPU/GPU comparison; the milestone remains open and no roadmap progress percentage changes until all remaining phases land and pass their gates.

## 2. Current baseline (verified against source, not just roadmap prose)

`Engine/Renderer/src/GPUDrivenPipeline.cpp`'s `RecordGPUDrivenExecution()` is the single call site
that drives the real (non-test) GPU-driven path: it calls `compute_commands.Dispatch(...)` for
culling/compaction and `graphics_commands.DrawIndirect(...)` for the compacted draw. Both are
virtual methods on `rhi::CommandList` (`Engine/RHI/include/Nexora/RHI/Device.h`) whose *base*
implementations unconditionally throw (`"compute dispatch is unsupported"` /
`"indirect drawing is unsupported"`) unless a backend overrides them. Verified per backend:

| Backend | `Dispatch` | `DrawIndirect` | Evidence |
| --- | --- | --- | --- |
| `ValidationDevice` (portable CPU reference) | ✅ overridden | ✅ overridden | `renderer.v2_gpu_driven` exercises the full culling/Hi-Z/compaction/indirect-generation pipeline deterministically. |
| `VulkanDevice` | ✅ overridden (`vkCmdDispatch`) | ✅ overridden (`vkCmdDrawIndirect`) | Slang-enabled Linux `renderer.v2_gpu_driven` executes the full compute/indirect path and compares bounded output against the CPU reference. |
| `D3D12Device` | ✅ overridden (`ID3D12GraphicsCommandList::Dispatch`) | ✅ overridden (`ExecuteIndirect`) | ✅ Windows target-host gate passed locally on 2026-10-02 through `renderer.v2_gpu_driven`: default-heap storage buffers, `t0`/`u1`–`u3` bindings, state transitions, readback, and exact `CompareGPUDrivenResults()` match on an NVIDIA GTX 960 using SDK `dxc` `sm_6_0` DXIL. |
| `MetalDevice` | Source implemented | Source implemented | Compute pipeline/storage binding/dispatch and canonical-stride indirect draw are present; macOS execution evidence remains open. |

The production recording contract is exercised by the CPU validation device, and the Linux
Vulkan acceptance now invokes its shared compute/indirect stage recorders in separate RenderGraph
passes, then compares their native output against `CompareGPUDrivenResults()`. +
still require their own target-host comparison evidence. This matches
`Engine/Renderer/README.md`'s own statement distinguishing implemented plumbing from verified
target-host parity: none of the above is inferred from validation-backend coverage alone. This plan
tracks that evidence phase by phase; see §5 for the authoritative, most recently updated status of
each phase.

## 3. Scope and non-goals

In scope: implementing `Dispatch`/`DrawIndirect` (where missing) on all three native backends,
writing the actual compute shaders the culling/Hi-Z/compaction/indirect-generation stages need,
wiring `RecordGPUDrivenExecution` to run unmodified against each native device, and target-host
validation.

Out of scope (separate future work, not touched by this plan): V2-M3's later "then add" items
(temporal upscaler interface, compute skinning, meshlet metadata) -- those follow after target-tier
parity, not before it; async compute queue scheduling beyond what `RenderGraph`'s existing
ownership-barrier tracking already covers; any V2-M4+ milestone.

## 4. Dependencies and constraints

No new third-party dependency is introduced by this plan -- it uses the Vulkan/D3D12/Metal APIs
`Engine/RHI` already links against, plus the Slang shader toolchain already gated behind
`NEXORA_ENABLE_SLANG` (see `build.shader_contract`, `Tools/Build/ValidateShaderContract.cmake`).
New compute shader sources go under `Shaders/` alongside the existing `Triangle.slang` and must
pass the same shader-contract validation. This keeps the work inside the "no new dependency, no CI
change" category CLAUDE.md asks to be explained before crossing -- it is not crossed here.

+
session (no MSVC, no Apple host); those phases are implementable and locally testable for Vulkan
here, but their DX12/Metal counterparts need to be run and evidenced on native hosts, same as
`Window_Presentation_Roadmap.md`'s WP-M1/WP-M2 already established for the windowing side.

**Operational note, learned the hard way in Phase 1a**: `cmake --preset linux-development` on its
own (this repo's default) does **not** enable Slang, and `VulkanDevice`'s constructor unconditionally
requires a compiled SPIR-V artifact via `NEXORA_SLANG_SPIRV_PATH` -- without it, every native-Vulkan
code path silently reports itself unavailable via `IsBackendAvailable` and every test guarded by it
silently skips with a passing exit code. Genuinely exercising any native-Vulkan work in this plan
requires `-DNEXORA_ENABLE_SLANG=ON` (matching `build.yml`'s actual desktop-job invocation) with a
`slangc` binary on `PATH` (this session installed `shader-slang/slang` v2026.18 the same way
`build.yml`'s "Install Slang (Linux and macOS)" step does), *and* the relevant CTest target needs
the same `NEXORA_SLANG_SPIRV_PATH`/`NEXORA_REQUIRE_NATIVE_BACKENDS` environment properties
`renderer.contracts` already has in `Tests/Renderer/CMakeLists.txt` -- a new test target does not
inherit them automatically. A near-instant runtime for a test that claims to exercise real Vulkan
is a reliable tell that it silently skipped instead.

## 5. Phased plan

### ✅ Phase 1a -- Vulkan compute dispatch, shape-level (done, corrected)

- ✅ Implemented `VulkanCommandList::Dispatch` (`vkCmdDispatch`), mirroring the existing
  `VulkanCommandList::DrawIndirect` pattern; wired `DeviceDiagnostics::compute_dispatches`
  aggregation in `VulkanDevice::Submit`, matching how `DrawCalls()`/`IndirectDraws()` already
  aggregate.
- ✅ Fixed a real, previously-latent bug found while getting genuine verification working:
  `VulkanDevice::CreateCommandList` unconditionally rejected `QueueType::Compute`
  (`"Vulkan triangle backend only supports graphics queue"`), even though the underlying command
  pool is created against the one graphics-capable queue family regardless of the requested queue
  type and that family supports compute on every host this backend targets. Relaxed the check to
  accept `Graphics`/`Compute` and reject only `Copy` (genuinely unsupported -- no separate transfer
  queue family is selected).
- **Correction to this plan's own earlier claim**: an initial version of this phase added a test
  (`TestNormalPathOnVulkan`) that ran `RecordGPUDrivenExecution` end-to-end against real Vulkan and
  claimed (in the PR that introduced it) to have "confirmed it exercises the real Vulkan path...
  not silently skipped." That claim was wrong. The local build used to check it had
  `NEXORA_ENABLE_SLANG` off (this repo's default), under which `VulkanDevice`'s constructor -- which
  unconditionally requires the `NEXORA_SLANG_SPIRV_PATH` environment variable and throws otherwise
  -- always failed, so `IsBackendAvailable(Vulkan)` always returned `false` and the test always
  silently skipped. The exit code looked identical to a genuine pass either way, which is precisely
  how this went unnoticed initially. Root-caused and fixed properly: installed the pinned Slang
  toolchain this repo's CI uses (`shader-slang/slang` v2026.18) into this session, reconfigured with
  `-DNEXORA_ENABLE_SLANG=ON` (matching `build.yml`'s actual desktop-job invocation, which this
  session's plain `cmake --preset linux-development` does not match by default), and added the same
  `NEXORA_SLANG_SPIRV_PATH`/`NEXORA_REQUIRE_NATIVE_BACKENDS` CTest environment properties to
  `renderer.v2_gpu_driven` that `renderer.contracts` already had (only that one test had them).
  `renderer.contracts` went from ~0.00s to ~0.1s once genuinely exercising Vulkan -- a useful tell
  for "was this actually skipped" that's worth checking on any future native-backend claim in this
  repo.
- **With genuine Vulkan execution turned on, `TestNormalPathOnVulkan` immediately segfaulted** --
  not gracefully, a real crash, confirmed via `gdb` to be inside Mesa's `libvulkan_lvp.so` (the
  software Vulkan driver this sandbox uses), on a driver worker thread, during queue execution.
  Root cause: `RecordGPUDrivenExecution`'s `Dispatch` call has no compute pipeline bound --
  correct per its "shape-only" design (see §2), and harmless against `ValidationDevice`, which
  doesn't model pipeline-binding state -- but `vkCmdDispatch` with no bound compute pipeline is
  undefined behavior per the Vulkan spec, and this sandbox has no validation layers installed to
  turn that into a clean error instead of a driver crash. Since there is no way to create *any*
  compute pipeline yet (Phase 1b), there is no way to make this call safely today. **Removed
  `TestNormalPathOnVulkan`** and replaced it with `TestDispatchPreconditionsOnVulkan`, which only
  exercises `Dispatch`'s own precondition checks (e.g. rejecting a zero group count) -- these throw
  before recording anything, so they never reach the driver. A real end-to-end native dispatch test
  has to wait for Phase 1b to provide something to bind.
- Verified (with Slang genuinely enabled this time): `linux-development` (36/36 ctest, including
  `build.shader_crosscompile` which only exists under `NEXORA_ENABLE_SLANG`). Also re-verified the
  plain `linux-development` preset without Slang (this repo's default) still degrades cleanly
  (35/35, the extra shader-crosscompile test absent as expected).
- `linux-sanitizers` with Slang on is 35/36: `renderer.contracts` now fails under ASan with a
  112-byte/2-allocation leak, stack entirely inside `libNexoraCore.so` on a `core::JobSystem`
  worker thread (`asan_thread_start` -> `start_thread`, no Vulkan/RHI symbol anywhere in the
  trace). Confirmed this is pre-existing and unrelated to this phase's changes, not something this
  work introduced: reproduces identically (`git stash` back to the prior commit, rebuild, rerun)
  with none of Phase 1a's `Dispatch`/`CreateCommandList` changes present. It was never caught
  before simply because this is the first time in this session `renderer.contracts` has run under
  ASan *and* genuinely exercised real Vulkan at the same time (every earlier sanitizer run in this
  session also had Slang off). Left unfixed here -- it's a `core::JobSystem` thread-lifecycle issue,
  a different subsystem than V2-M3's RHI/Renderer scope -- but flagged here rather than silently
  ignored, since it's a real, reproducible ASan finding a future session should pick up.
  **Resolved (2026-09-25):** `Stop` now drains and joins workers, then releases thread closures and
  retained queue storage at the lifecycle boundary instead of wrapper destruction; the Core
  contract suite covers capture release plus stop/start reuse. This closes the recorded lifecycle
  leak; it does not change V2-M3 milestone completion or claim additional native-backend parity.
- **What Phase 1a actually established**, stated precisely this time: `Dispatch` is implemented and
  its precondition checks are real-Vulkan-verified; `CreateCommandList(Compute)` now works; the
  `renderer.contracts` triangle-frame test was already genuinely exercising `DrawIndirect` on real
  Vulkan once Slang is on (that part of the original roadmap claim holds). Nothing about
  `RecordGPUDrivenExecution`'s actual culling/compute output has been verified against real
  hardware -- that remains entirely Phase 1b + Phase 2 work.

### ✅ Phase 1b -- buffer resources and compute-pipeline creation in the RHI (done)

> **Update (2026-09-25):** the paragraphs below describe the gap as found while starting Phase 1a.
> Since then, a parallel effort (`Editor_ImGui_Integration_Plan.md`, driven by a different agent
> session) has added real `Device::CreateBuffer`/`WriteBuffer`/`DestroyBuffer`,
> `CommandList::BindVertexBuffer`/`BindIndexBuffer`/`BindTexture`, `DrawIndexed`, `SetScissor`, and
> a proper submission timeline (`Submit` returns a completion value; `CompletedSubmissionValue`/
> `WaitForSubmission`) to `Engine/RHI/include/Nexora/RHI/Device.h` -- verified present on `main` as
> of this update. That closes the "no way to create/upload/destroy a buffer at all" half of this
> gap. It does **not** close the compute-specific half: `PipelineDescriptor` is unchanged (still no
> compute path, still hardcoded `vkCreateGraphicsPipelines` in `VulkanDevice::CreatePipeline`), and
> there is still no way to bind a buffer as a compute shader's storage resource (only
> vertex/index/texture binding exists, all graphics-oriented -- unsurprising, since that work's
> purpose was ImGui rendering, not compute culling). So Phase 1b now has a narrower, real remaining
> scope: compute pipeline creation and compute-resource (descriptor-set) binding, reusing the new
> buffer create/write/destroy primitives rather than re-inventing them. The rest of this section is
> kept as-written for the record of what was actually verified at the time, not edited to look like
> a correct prediction in hindsight.

Verified against source while starting Phase 1a: the RHI has **no way to create, upload to, bind,
or read back a GPU buffer**, and `Device::CreatePipeline` **unconditionally builds a graphics
pipeline** (hardcoded vertex+fragment stages, `vkCreateGraphicsPipelines`) with no compute path.
Specifically:

- `Types.h` already declares `BufferHandle`/`BufferTag`/`BufferDescriptor`/
  `BindingType::StorageBuffer` -- but nothing in `Device` or `CommandList` ever creates, destroys,
  binds, or maps one. These are unused scaffolding, presumably put in place for exactly this work
  and never finished.
- `VulkanDevice.cpp` already loads the raw Vulkan function pointers this needs
  (`vkCreateBuffer`, `vkGetBufferMemoryRequirements`, `vkBindBufferMemory`, `vkMapMemory`/
  `vkUnmapMemory`, `vkCreateDescriptorSetLayout`, `vkCreateDescriptorPool`,
  `vkAllocateDescriptorSets`, `vkUpdateDescriptorSets`) and uses them internally for exactly one
  fixed-purpose object: a single 64-byte uniform buffer bound at descriptor set 0/binding 0 for the
  hardcoded triangle pipeline. None of this is exposed publicly or general enough to bind an
  arbitrary storage buffer for a compute shader's scene/view/output data.
- A real culling compute shader needs, at minimum: a read-only structured/storage buffer of scene
  object data, a storage buffer for compacted-instance output, a storage buffer for indirect
  command output, and a small uniform buffer for view/frustum parameters -- several buffers of
  varying type and size, not the one fixed uniform binding that exists today.

Closing this gap means extending the shared `rhi::Device`/`rhi::CommandList` abstract interface
(`Engine/RHI/include/Nexora/RHI/Device.h`) with buffer create/destroy/upload and a
compute-resource-binding mechanism, and adding a compute pipeline creation path alongside the
existing graphics one. Because these are pure-virtual additions to a shared interface, **every**
backend (`ValidationDevice`, `VulkanDevice`, `D3D12Device`, `MetalDevice`) needs at least a
minimal implementation for the build to keep compiling, even though only Validation and Vulkan
need to work correctly right now. This is a genuinely separate, foundational piece of work -- not
"write one shader" -- and is exactly the kind of RHI-wide interface change this repository's
standing rules ask to be discussed before starting, even though it introduces no new third-party
dependency or CI change. **Completed with a backend-neutral compute pipeline kind, four fixed storage-buffer slots, host-visible uploads, and an explicitly test-only bounded readback seam. The fixed slots keep this phase narrow; a general descriptor builder remains future work.**

### ✅ Phase 2 -- Full compute stages on Vulkan (Linux acceptance)

> **Update (2026-09-30): Linux Vulkan acceptance passed.** The Slang 2026.18 build ran `renderer.v2_gpu_driven` on Mesa lavapipe with `NEXORA_REQUIRE_NATIVE_BACKENDS=1`. Its RenderGraph compute and indirect callbacks invoke the same stage recorders used by `RecordGPUDrivenExecution()`, and bounded output readbacks pass `CompareGPUDrivenResults()` including statistics. GitHub Actions run `36609837931` passed the full Linux Development configure/build/CTest job and the Linux shipping, package/evidence, sanitizer, and TSan build-contract job. The current Work Mode container's local CTest remains 50/51 solely because its image lacks `clang++`; this does not supersede the successful CI run. Physical-GPU performance and Metal target-host/full-parity gates remain open; the local DX12 Phase 3 record is described below.
>
> Historical note (2026-09-25): implementation complete; native acceptance pending. The shader and native test cover every Phase 2 stage, but Phase 2 is not marked ✅ until the Slang-enabled Linux Vulkan test actually runs and `CompareGPUDrivenResults()` passes. Shader compilation, a non-throwing dispatch, and diagnostics counters are not acceptance evidence.

- `GPUDriven.slang` now executes frustum rejection, distance rejection and LOD selection,
  conservative max-depth Hi-Z testing (including relaxed and invalidated policies), visible-instance
  compaction, deterministic material/mesh/LOD classification, and indirect-command generation.
- The Linux native acceptance packs the same scene, view, LOD thresholds, and Hi-Z pyramid used
  by `BuildGPUDrivenCommands()`, reads back only after completion, reconstructs the backend result,
  and requires `CompareGPUDrivenResults()` to match every instance, command, and statistic.
- The acceptance workload executes through RenderGraph compute and graphics passes and verifies
  both ownership transfers before issuing native indirect drawing. Normal execution remains
  readback-free; the bounded readbacks exist only in the correctness gate.
- The deterministic single-invocation kernel is deliberately an acceptance implementation: it
  is intended to prove the complete native semantics without subgroup/atomic ordering differences. Parallel scan,
  radix classification, and production-scale performance tuning remain optimization work and do not
  alter the result contract.
- ✅ The indirect buffer is now pinned to one public RHI ABI: a four-word non-indexed native draw
  prefix followed by five classification words (36-byte stride). C++ and Slang consume the same
  word-offset include, and Vulkan binds that canonical stride. D3D12 and Metal must consume this
  record directly rather than defining or translating private command layouts.

### ✅ Phase 3 -- D3D12 backend

> **Update (2026-10-02): Windows target-host acceptance passed.** The backend now binds four
> fixed storage-buffer slots (`t0`, `u1`, `u2`, `u3`) to default-heap UAV-capable resources, records
> upload copies and resource-state transitions, dispatches the Slang-compatible compute kernel, and
> consumes the generated canonical-stride buffer through `ExecuteIndirect`. The test-only readback
> seam restores the recorded buffer state before comparing output.
>
> The local Windows NVIDIA GTX 960 host passed `renderer.v2_gpu_driven` with
> `NEXORA_REQUIRE_NATIVE_BACKENDS=1` and a Windows SDK `dxc` `sm_6_0` artifact compiled from
> `Shaders/GPUDriven.slang`; `CompareGPUDrivenResults()` matched all bounded instances, indirect
> commands, and culling statistics. The CMake Slang compute-DXIL profile is now `sm_6_0` so the
> generated artifact remains usable on feature-level 11_0-class adapters. This is a target-host
> record for D3D12 Phase 3; Metal execution, native queue/timeline separation, and full parity
> remain open for V2-M3.

- ✅ Implemented `Dispatch` and `DrawIndirect` on `D3D12Device`'s command list with
  `ID3D12GraphicsCommandList::Dispatch` and `ExecuteIndirect` using the canonical command signature.
- ✅ Ported the Phase 1/2 compute shader path to Windows DXIL and verified its resource registers
  against the D3D12 root signature.
- ✅ Added the Windows target-host comparison gate; compilation, dispatch counters, or a
  non-throwing command record alone are not treated as acceptance evidence.

### Phase 4 -- Metal backend

**2026-10-17 follow-up:** the real `GPUDriven.metal` artifact, four-slot list-local binding replay,
shared-buffer test readback and bounded worker ownership now replace the smoke-only acceptance
path. Slang-enabled macOS tests require full-stage CPU comparison plus 320 isolated and 48 graph
output comparisons, forced overlap and failed-batch reuse. Linux can generate the artifact but
cannot certify Metal execution; hosted macOS checks must pass. Full target-tier parity and native
queue/timeline separation remain open. Evidence is retained in the paired
[V2 graphics plan](V2_Advanced_Graphics_Capability_Plan.md#metal-full-kernel-compute-and-worker-ownership--2026-10-17).
The older source-only implementation notes below are historical.

> **Source implementation complete; macOS acceptance pending.** Metal now creates compute pipelines and shared storage buffers, binds storage slots, records `dispatchThreadgroups`, and consumes canonical 36-byte records through indirect draws. A portable source-contract test guards these entry points on Linux; no macOS execution or CPU/GPU comparison is claimed.
>
> **Bug fix (2026-09-27, source-reviewed, unverified on macOS):** `LoadShaderLibrary()`'s fallback
> compute-shader path never checked `compute_function_` for nil after compiling the embedded
> fallback source, unlike every other Metal object this file creates. A nil function passed to
> `newComputePipelineStateWithFunction:error:` raises an uncaught Objective-C exception
> (`std::terminate()`, not a catchable `std::runtime_error`) rather than failing gracefully. Added
> the missing nil check with a `std::runtime_error`, matching this file's existing pattern. This
> cannot be built or exercised in this Linux cloud session; a macOS host must confirm it compiles
> and that the fallback path still behaves correctly.


- Record native macOS execution and CPU/GPU comparison evidence for the full kernel.
- Keep separate queue/timeline and full target-tier acceptance open until their own evidence exists.

### Phase 5 -- Target-tier parity closeout

- With all three native backends executing the identical pipeline and passing
  `CompareGPUDrivenResults()` on their respective target hosts, check V2-M3's remaining gate item
  and update `Cross-platform_3D_Engine_V2_Complete_Plan_v1_4.md`'s gate checklist and progress
  percentage to reflect it -- not before.

## 6. Validation and Definition of Done

- Every new native code path is proven against `CompareGPUDrivenResults()`, not merely "compiles
  and runs without throwing."
- Vulkan phases (1-2) are fully verifiable on this repository's Linux CI/cloud gate.
- D3D12 Phase 3 now has a recorded Windows target-host comparison; Metal (Phase 4) still requires
  macOS target-host execution and `CompareGPUDrivenResults()` evidence. The full parity gate remains
  open, matching this repository's standing rule against claiming unverified platform coverage.
- No change to the CPU-reference (`BuildGPUDrivenCommands()`, `CompareGPUDrivenResults()`) semantics
  is in scope -- backends conform to it, it does not change to accommodate a backend.

## 7. Risks

- Compute shader correctness bugs are easy to introduce and hard to spot without the
  `CompareGPUDrivenResults()` gate catching them immediately; each stage should land with its
  comparison test in the same change, not deferred.
- `ExecuteIndirect`'s command-signature setup on D3D12 is a common source of subtle
  layout-mismatch bugs; the indirect-buffer layout must be pinned down once (Phase 1, Vulkan) and
  reused verbatim rather than redefined per backend.
- Async/queue-ownership behavior is the one area where the portable contract's "logical tracking"
  and real hardware queues can diverge; Phase 2's RenderGraph integration step exists specifically
  to catch that before D3D12/Metal work begins on top of an unverified assumption.
- **Resolved (2026-10-02):** every backend (Validation, Vulkan, D3D12, Metal) now checks the full
  range at `DrawIndirect`, where `command_count` is known, through one shared rule,
  `rhi::IndirectDrawRangeFits` (`IndirectCommand.h`): `(command_count - 1) * stride + offset +
  DrawIndirectArgumentSize <= size`, overflow-safe. `renderer.v2_gpu_driven` exercises it on the
  Validation device and, with Slang enabled, on real Vulkan (mutation-checked: removing either
  check fails the test). The D3D12 and Metal checks are source-only on Linux and guarded by
  `renderer.indirect_range_source_contract`; they still need Windows and macOS execution. The
  original finding follows for the record.
- **Flagged, not fixed (found 2026-09-27):** `BindIndirectBuffer` on all three native backends
  (`VulkanDevice.cpp`, `D3D12Device.cpp`, `MetalDevice.mm`) validates only that the *first* indirect
  command's bytes fit the bound buffer (`offset + DrawIndirectArgumentSize <= size`), not that the
  full range a later `DrawIndirect(command_count)` call will read (`offset +
  command_count * stride`) does. A caller that binds a buffer sized for one command and then draws
  more reads past the allocation on every backend identically -- this is a pre-existing, symmetric
  gap across the reference (Vulkan) and both newer backends, not a regression introduced by any
  recent phase, so it is out of scope to fix as part of landing D3D12/Metal parity. A future pass
  should validate the full range at `DrawIndirect` time (where `command_count` is actually known)
  on all three backends together, since fixing only one would silently create a
  cross-backend contract mismatch.

PR633 native acceptance: both Windows314/314 suites execute bounded Work Graphs and pipeline/inline rays; all36 checks passed before squash merge. Linux365/365 and Metal304/304 compute fallbacks pass. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full graphics gates remain open.
Bounded SER follow-up adds actual SM6.9 HitObject/Reorder/Invoke and separate OPTIONS22 actual-reordering reporting; native Windows proof remains pending. WARP does not prove thread reordering. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full DXR/SER gates remain open.

DXR1.2 follow-up adds opt-in real two-state subdivision1 OMM-array/BLAS/TLAS construction and explicitly OMM-enabled traversal. All16 masks are checked against CPU and real explicit-microgeometry compute; Windows native proof remains pending. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full gates stay open.

VRS Tier2 follow-up adds bounded immutable rate images, source snapshot/reset/generation admission and a hardware SV_ShadingRate witness. Native Windows preview evidence is pending; full-rate fallback remains explicit. See [the graphics plan](V2_Advanced_Graphics_Capability_Plan.md); full Ultimate gates stay open.

### Runtime readiness correction and accepted advanced-path integration

The final8b1c8995 system Windows preflight still fails explicit mip2→mip0 while its adapter
reports `software_device=false`. The earlier software-only gate was insufficient; that flag
cannot establish feedback correctness. Native feedback now requires the explicit isolated
preview runtime and its tested SM6.10 profile for every adapter. Raw support/tier remains visible;
ordinary devices execute the existing real compute reference. The mandatory preview fixture
retains exact output/canary assertions and cannot select fallback. Physical adapter and other
runtime routes remain unaccepted until equivalent native proof exists.

✅ PR636 merged after all38 final-head checks in both event workflows passed: Windows315/315,
Linux366/366 and macOS305/305. Both preview jobs pass5/5, including bounded SER/DXR1.2 OMM,
VRS2 witnesses and modern recipes. This feedback branch integrates that accepted implementation
without changing its feature enums or bounded modern-variant checks. The preview job now runs
all seven cases including both feedback barrier modes and Node/Feedback/Node. Final integrated
local and hosted validation remains required. Physical performance and full V2-GFX gates stay open.

The integrated final local gate passes Development223/223,zero failures/skips (130.05s), Shipping Minimal/Monolithic/LTO, and Khronos object/synchronization19/19 (10.18s),41 confirmed layer insertions with zero Validation Error/VUID/SYNC-HAZARD markers. Actual feedback SDK helper and Windows-conditional preview test syntax pass with warnings-as-errors; documentation/workflow16/16 and guarded cleanup27/27 pass. At that point, hosted Windows runtime readiness and all final-head CI checks were still required for acceptance.

> **✅ Owned deferred native command submission — selected cloud reference accepted:**
> Explicit default-off RHI admission transfers up to64 command lists into fixed completion-owned
> storage, polls actual Vulkan fences/D3D12 queue fences/Metal command buffers, and collects commands
> only after completion. Legacy borrowed Submit stays synchronous. GPU skinning, compressed pose
> sampling and synchronized five-stage frames use the owning path only on admitted devices; their
> result owners collect commands before releasing assets. Pre-accept refusal and accepted-uncertain
> pin/drain remain distinct. See [contract and validation](../../Tests/Renderer/owned-submission-validation.md).
> Manual Action `47409071444` at `93fdb93c` passed270 regular plus90 focused executions,
>360 total, zero selected skips/failures/errors; ten source-bound ZIP/JUnit/SDK/shader/ownership
> identities were independently verified. Native Vulkan/DX12 outputs
> and macOS compilation/offline Metal are separate evidence. Full parallel recording, graph-owned
> asynchronous retirement, queue-family/timeline/aliasing integration and physical/full gates stay open.

> **✅ Owned deferred RenderGraph completion — selected cloud reference accepted:**
> Explicit ExecuteDeferred returns a move-only owner for final-cohort completion and graph-created
> textures. It joins all recording jobs, uses admitted RHI SubmitOwned, waits once before successor
> callbacks, caps cohorts at64 and collects commands before transient release. Legacy Execute stays
> synchronous. Graph/pool teardown, move/retry/destructor/quarantine and cancellation/error lifetimes
> have dedicated portable contracts; actual graphics pixels and Compute/WAW/Indirect CPU-oracle
> paths passed276 regular plus116 focused executions (392 total) at `0669544a` in manual
> Action `47415352226`, zero selected skips/failures/errors. Ten actual ZIP/source/recipe/JUnit/SDK/
> shader/native/model identities were independently verified. See
> [contract/native validation](../../Tests/Renderer/deferred-graph-validation.md). Physical/Metal-device,
> native queue-family/timeline/aliasing, performance and full parallel/V2-GFX acceptance stay open.
