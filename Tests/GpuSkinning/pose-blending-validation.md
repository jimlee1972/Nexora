# Masked two-pose GPU blending — selected cloud reference accepted ✅

The [optional contract](../../Engine/GpuSkinning/README.md#masked-two-pose-gpu-blending) composes two
actual GPU compressed samples, per-joint masked weighted nlerp, hierarchy/normal palettes and vertex
skinning. Production runs five compute stages/four explicit buffer dependencies without CPU pose,
matrix or vertex readbacks. Single-clip dispatch remains three stages/two dependencies. CPU graph,
clock/history/retarget/root-motion/gameplay authority remains separate.

`gpu_skinning.blend_packet` validates1..256 owning masks/factor, identity, exact config words,
inactive zeros, signed-zero canonicalization, copy/move/source release, nonfinite/range rejection
and baseline validation-backend refusal. Nine configured optional graphs now require four source
files when ON and strip all four when OFF; independent module dependencies remain unchanged.

```text
GPU_BLEND_PACKET mask256=1 factor=1 owning=1 bounds=1 baseline=1 validation_refuses=1
```

`gpu_skinning.blend_native` executes46 five-stage chains:1/65/256 joints ×three mask patterns
(all-zero,all-one,mixed0/.5/1) ×five factors (0/.25/.5/.75/1), plus the full depth64 hierarchy.
The256-joint cases deform4096 vertices. Different actual compressed clips/frames provide varying
translation, positive nonuniform scale and negative-dot rotations. Existing CPU compressed sampling,
independent double weighted nlerp, CharacterPoseRuntime hierarchy and separate Gauss-Jordan normal/
double skinning calculations provide the oracle. Local translation/scale use absolute2e-4+relative2e-5;
quaternion sign-equivalent components differ by at most2e-4. Matrices/normals/vertices use absolute2e-3
+relative2e-4. These are measured corpus tolerances, not universal or bitwise equality guarantees.

Separate actual native samples supply the bit oracle: every joint whose effective weight is0 or1
must preserve all ten selected endpoint scalar bits. Headers/status/reserved words, inactive local/
palette/vertex regions and16-word output canaries are checked. Actual per-dispatch diagnostics must
show five compute stages/four barriers and zero production readbacks; a later single-clip request
must still use three/two. Invalid identities/counts and moved mask packets refuse. Input/pass release
retains owning output; a later real GPU consumer reads the blended pose and retains its actual fence.

Fifteen raw shader validation cases cover eight malformed global layouts/controls, four bad local
mask/quaternion/contributing-flag cases, two endpoint selections with faulty inactive data and one
exact antipodal quaternion interior blend. Endpoint selection includes negative-zero bit preservation.
Global source layout remains mandatory even at zero factor. Host checks reject all four undersized
bindings, invalid dispatch shapes, aliases, missing bindings and changed/recreated config/source
snapshots. Raw fixtures isolate the new shader; all46 acceptance chains sample both clips on GPU.

```text
GPU_BLEND_NATIVE backend=<native API> software=1 chain_cases=46 guard_cases=15 dispatches=<at least246> five_stage=1 endpoint_bits=1 gpu_consumer=1
```

The focused manual matrix now requires12 native tests per Linux/Windows link mode and5 portable/
shader tests per macOS link mode (58 total). All four shaders retain actual Slang2026.18 SDK/compiler,
source/ABI and SPIR-V/MSL plus Windows DXIL/macOS offline Apple AIR identities. The regular four
cloud profiles require82 client/38 headless cases per mode (240 executions), preserving all prior238
requirements. All298 required executions passed ✅ at exact source `7a88a9446a82deab71fcae88f72a08759339922f` in
[manual Cloud Action 47360616659](https://github.com/jimlee1972/Nexora/actions/runs/47360616659),240 regular plus58 focused cases across ten successful jobs,
zero selected skips/failures/errors. Four Vulkan/DX12 software profiles each executed46 five-stage
CPU/endpoint/palette/vertex oracle chains,15 raw cases and a later actual GPU blended-pose consumer.
Two macOS profiles compiled C++ and all four shaders offline with the actual Apple SDK. Ten
downloaded artifacts independently verified source/recipes/exact test sets, native proof markers,
SDK identities and four source/ABI/SPIR-V/DXIL/MSL/AIR hashes as applicable. Windows CRLF checkout
hashes independently derive from exact Git LF bytes; retained codec/navigation/inference/graph/
stripping proofs also passed. [PR903](https://github.com/jimlee1972/Nexora/pull/903) merged as
`10d9ed9af84d6aa13f9b04f91ac7793d0a8c36cc` with the identical tested tree. The
[durable receipt](../Hardening/gpu-pose-blending-native-acceptance-2026-12-04.json) retains ten successful jobs and source-bound artifact/
evidence/SDK/shader identities. The unselected 2D job was skipped; no required case skipped. No local native configure/build/CTest/shader/
GPU execution is used. Physical/Metal-device/performance, multiway/additive/inertial/full graph/
root-motion/retarget/draw/cook/async-RHI and full V2-M8/GFX gates remain open.
