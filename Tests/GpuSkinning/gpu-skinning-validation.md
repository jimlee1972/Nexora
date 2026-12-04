# Native compute skinning — validation pending

[GpuSkinning](../../Engine/GpuSkinning/README.md) consumes actual CharacterPoseRuntime palettes
through a copied fixed C++/Slang ABI and native RHI compute buffers. Validation never simulates the
kernel and production Dispatch never requests a CPU readback.

`gpu_skinning.packet` checks actual fixed packing/header counts, inverse-transpose entries for
reflected nonuniform scale, source ownership, root-motion exclusion, zero-weight canonicalization,
maximum budgets, invalid skeleton/weights/indices/normals/matrices and old-packet preservation.
It checks implied baseline compute admission without higher Shader Model requirements, and requires
both the pass and pipeline to reject validation-only execution before submission.

`gpu_skinning.native_compute` strictly requires the actual native backend/artifacts. Linux selects
Vulkan through lavapipe; Windows explicitly requests the software adapter. It compares1/63/65/129/
4096-vertex batches with256 bones against independent double Gauss-Jordan inverse-transpose and
position/normal oracles, including bone255, rotation, nonuniform scale and reflection. It checks
exact normal cancellation policy and a real CharacterPoseRuntime hierarchy/palette consumer.
Production submission must increment dispatch count without adding readbacks. Results survive
source packet/pass destruction; returned buffer header/positions/normals/flags/inactive regions and
canaries are read only by the tests. Raw malformed headers, bad indices and NaN matrices must be
contained by actual GPU guards. Invalid groups, undersized/aliased bindings, CPU writes and recycled
handles reject; retirement values are monotonic. This does not claim asynchronous queue execution.

`build.gpu_skinning_profiles` checks nine actual configured File API/source graphs: default OFF,
enabled Modular/Monolithic, explicit OFF, Animation-OFF, Shipping Minimal/Full/Dedicated and headless.
It checks source/target removal, Animation's Foundation-only edge, declared Animation/RHI dependencies
and absence of Runtime/Renderer/reverse edges. Ordinary OFF/CPU packing needs no new SDK.

The regular strict cloud recipe now requires61 client/26 headless per link mode (174 executions),
retaining the previous168-case set. The manually initiated GPU Skinning Reference matrix (standalone after merge, or called by
the existing Cloud Integration entry with gpu_skinning=true)
requires Linux/Windows native Modular/Monolithic (six cases each:packing/native kernel/shader contract/
triangle/modern compute/GPU-driven regressions) and macOS Modular/Monolithic C++/offline Apple Metal
compilation (packing/shader contract),28 required case executions. Slang archive/compiler identity,
source/ABI and actual shader binary hashes accompany exact-source JSON/JUnit; software/native-driver
observations are required. macOS does not run or claim a Metal device. Offline Apple compilation is
an independent compile gate, not a native GPU result.

Both matrices are pending. No local CMake configure/build/CTest, shader compiler or native device
execution is performed. The [earlier168-case receipt](../Hardening/audio-playback-native-acceptance-2026-12-04.json)
retains its own source/recipe. Physical-GPU quality/performance, Metal execution, GPU pose sampling,
general rendering/editor/cook/plugin integration, production and full V2-M8/GFX remain open.
