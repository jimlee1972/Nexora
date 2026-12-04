# GPU sampled hierarchy deformation — native acceptance pending

The [optional contract](../../Engine/GpuSkinning/README.md#gpu-sampled-hierarchy-deformation) composes
actual GPU compressed sampling, hierarchy/inverse-bind/normal palettes and vertex skinning with
explicit buffer barriers. Production performs no CPU pose/matrix/vertex readback. Local root
translation is replaced by a host-authored anchor; gameplay/root-motion authority remains separate.

`gpu_skinning.animated_packet` validates static parent topology/depth64,1..256 joints/1..4096 vertices,
affine nonsingular inverse binds, finite ranges, weights/normals, copied source lifetime and moved
packets. Depth65, invalid roots/cycles/negative parents, malformed binds/vertices and validation GPU
simulation refuse. Nine actual optional graphs now require all three source files when enabled;
source/target omission and independent Animation/RHI dependencies remain unchanged.

```text
GPU_ANIMATED_PACKET topology=1 depth64=1 inverse_bind=1 vertices=1 owning=1 validation_refuses=1
```

`gpu_skinning.animated_native` executes49 three-stage GPU workloads:1/3/65/256 joints ×1/65/4096
vertices ×four endpoint/fractional frame times, plus the full depth64 chain. Actual existing CPU
AnimationPoseStorage sampling and CharacterPoseRuntime hierarchy/in-place root/inverse-bind matrices
provide one oracle; a separate double Gauss-Jordan inverse and double skinning computation provide
normal/vertex references. Every matrix, normal matrix and deformed position/normal is compared with
absolute2e-3 + relative2e-4 tolerance for this measured corpus. Nonuniform root scale, reflected inverse
binds, rotations, hierarchy order and changing sampled root translation are exercised. These numeric
tolerances are not a worst-case bound over all admitted hierarchies, a bitwise determinism claim or
physical quality/performance acceptance.

Each production dispatch must add three actual compute calls/two barriers and zero readbacks.
Tests alone read final vertices, actual intermediate palette and local-pose buffers, checking headers,
flags, inactive data and16-word canaries. Outputs survive source/packet/pass release; a later real
GPU consumer reads the retained palette, submits another deformation, and retains its actual fence.

Thirteen raw shader guards use eight malformed global/pose headers, four malformed parents/pose
flags/inverse matrices, and a raw depth65 hierarchy. These execute the native palette and unchanged
skinning kernel, requiring global status1/no vertices or per-vertex flags2/zero results as appropriate.
Host checks reject undersized static/prepared/pose bindings, invalid dispatch shape, aliases and
changed/destroyed/recreated pose input revisions. Synthetic raw inputs isolate validation; the49
acceptance workloads derive local poses from the actual GPU compressed sampler.

```text
GPU_ANIMATED_NATIVE backend=<native API> software=1 oracle_cases=49 guard_cases=13 dispatches=<at least174> three_stage=1 gpu_consumer=1
```

The focused manual matrix now requires10 tests per Linux/Windows native link mode and4 per macOS
portable/offline-Metal link mode (48 total). Slang2026.18 SDK/compiler identities, three actual shader
sources/ABIs and SPIR-V/MSL plus Windows DXIL/macOS offline Apple AIR artifacts remain source-bound.
The regular four cloud profiles require81 client/38 headless per mode (238 executions), retaining all
prior236 requirements. All286 required cases are pending current-source acceptance. No local native
configure/build/CTest/shader/GPU execution is used. Physical/Metal-device/performance, complete GPU
blend/history/graph/retarget/root-motion/draw/cook integration and full V2-M8/GFX gates remain open.
