# Compressed local pose sampling — selected cloud reference accepted ✅

The [optional GpuSkinning contract](../../Engine/GpuSkinning/README.md#compressed-local-pose-sampling)
selects and owns two **unchanged compressed** NPS1 samples per joint. Native compute decodes and
interpolates local TRS; the existing independent CPU `AnimationPoseStorage::Sample` is the oracle.
Hierarchy, palette generation, blending/history/root motion, gameplay and physical GPU/performance
are separate gates.

`gpu_skinning.pose_packet` checks exact bound/sample byte identity, frame/header/size admission,
endpoints,1..256 joints, finite/range validation, source release, owned copies/moves, baseline compute
requirements and validation backend refusal. Nine configured profile graphs require both source
files when ON, strip both when OFF, preserve Animation/RHI dependencies and retain no reverse edge.

```text
GPU_POSE_PACKET compressed_bytes=1 owning=1 frame_bounds=1 cap256=1 baseline=1 validation_refuses=1
```

`gpu_skinning.pose_native` requires actual native Vulkan or DX12 software compute in the selected
cloud profiles. Forty cases combine1/3/63/65/256 joints with eight endpoint/fractional frame positions.
They cover static/varying translation/scale, nonuniform/tiny valid scale, identity, near rotations,
canonicalized antipodal input, shortest-arc negative-dot endpoints and pi rotation. Readback exists
only in this test; each of10 TRS scalars must match the independently decoded CPU sample within
absolute2e-4 + relative2e-5. Header/status/reserved words, inactive output and16 canaries are checked.
These tolerances apply to the measured corpus, not all possible magnitude/error combinations.

Eight raw invalid global layouts and four raw malformed joints execute on the GPU and must refuse
before out-of-bounds publication. Additional native host checks reject undersized slabs, dispatch
shape/count, aliases, missing bindings, changed source revisions and destroyed/recreated handles.
Production diagnostics must count actual compute without readbacks. Source/packet/pass release
retains the owning result and pipeline; actual fence readiness and monotonic consumer retention are
checked. No validation emulation can satisfy this test.

```text
GPU_POSE_NATIVE backend=<native API> software=1 oracle_cases=40 guard_cases=12 dispatches=<at least52>
```

The focused manual matrix now requires8 native tests per Linux/Windows link mode and3 portable/
shader tests per macOS link mode,38 executions total. All six retain actual Slang2026.18 compiler/SDK
identities and complete SPIR-V/MSL artifacts; Windows retains DXIL and macOS compiles both generated
shaders offline with the actual Apple SDK. Four native profiles must execute both skinning and pose
oracles. The four regular cloud profiles additionally require80 client/38 headless cases per mode,
236 total; the nine configured optional graphs run in every profile. All old requirements remain.

Acceptance passed ✅ at exact source `81356b76d8a28ba07b3c82a18cc9ddb1a099dcb6` in
[manual Cloud Action 47348668579](https://github.com/jimlee1972/Nexora/actions/runs/47348668579):236 regular plus38 focused executions,274 total across ten
successful jobs, zero selected skips/failures/errors. Four Vulkan/DX12 software profiles executed
40 existing CPU-sampler comparisons and12 raw guards each; two macOS profiles compiled actual
Apple Metal shaders offline. All ten downloaded artifacts independently verified exact source,
recipes, required test names, native proof markers, compiler/SDK identities and both shaders' actual
SPIR-V/DXIL/MSL/Apple AIR bytes/hashes as applicable. Windows hashes independently match exact
Git LF source converted to checkout CRLF. [PR899](https://github.com/jimlee1972/Nexora/pull/899)
merged as `b5e04b2f0fd68a3272b4c5d7446d6335ae814eac` with the identical tested tree. The
[durable receipt](../Hardening/gpu-pose-sampling-native-acceptance-2026-12-04.json) retains ten actual successful jobs and verified artifact/
evidence/SDK/shader identities. The unselected 2D diagnostic job was skipped; no required case skipped.
No local native configure/build/CTest, shader compiler or GPU runs are used.
No Metal device or physical quality/performance, GPU-only pose-to-palette/draw integration, general
production animation or full V2-M8/GFX gate is inferred from software compute/offline compilation.
