# Synchronized two-clip GPU playback — native acceptance pending

The [owning optional player contract](../../Engine/GpuSkinning/README.md#synchronized-two-clip-gpu-playback)
connects existing SyncGroup marker/phase clocks to compressed GPU sampling, masks, hierarchy and
skinning. It adds no shader/dependency and performs no CPU pose/matrix/vertex work or production
readback. Clocks publish after successful native submission; invalid/native errors preserve time.

`gpu_skinning.sync_packet` checks stable clip ordering, independently calculated marker times
(A duration2 with markers0/.5; B duration4 with markers0/3), phase fallback, tie/leader choice,
normalized/zero/extreme weights, huge finite and invalid deltas, owning source/replacement masks,
nonadvancing previews, atomic invalid rebind, reset and retained preview packets. Admission tests
cover exact clip count/IDs, skeletons/joint counts, moved/empty storage, invalid markers/time/weights/
masks, GPU numeric bounds,256/257 joints and aggregate1048576 compressed sample budget.

```text
GPU_SYNC_PACKET markers=1 phase=1 weights=1 ownership=1 atomic_bind=1 cap=1 preview=1
```

`gpu_skinning.sync_native` runs36 successful real five-stage frames:1/65/256 joints, three modes
(marker sync, incompatible-marker phase fallback, partial joint masks), four ticks each including
secondary leader switch/primary endpoint/tie/multiple-loop wrap. The256-joint fixture deforms4096
vertices. Independent complete CPU graph clocks and CPU compressed samples/double masked nlerp/
CharacterPoseRuntime plus separate vertex/normal transforms provide the oracle. Authored uniform
positive scales and identity inverse binds allow independent normal orientation without sharing the
GPU inverse-transpose implementation. Local scalar tolerance is3e-4; position/normal tolerance2e-3;
fixture quaternion signs agree (general sign identity is not promised). Headers, flags, inactive
regions and16 output canaries are checked. Per-frame diagnostics require five actual dispatches,
four dependencies and no production readbacks; all180 successful dispatches produce checked output.
Masks update at runtime; clip source bytes are released after Bind. Output survives player/source/
pass release. The existing accepted blend test separately verifies a later actual GPU consumer and
its fence retention.

A wrapper delegates to the actual native device and deliberately throws once before Submit in
each of nine player instances. The real pass cleanup runs; the test requires unchanged future clocks.
These deliberately unsubmitted commands are excluded from the180 successful dispatch claim. Wrong
mesh IDs, invalid deltas and all-zero pause also preserve time; zero weights submit nothing. No
simulated shader/device result supplies acceptance evidence.

```text
GPU_SYNC_NATIVE backend=<native API> software=1 frames=36 successful_dispatches=180 markers=1 phase=1 leader_switch=1 mask=1 cpu_vertices=1 failure_atomic=1 ownership=1
```

The manual focused matrix requires14 tests per four Linux/Windows software Vulkan/DX12 profiles
and6 per two macOS C++/actual offline Apple Metal profiles (68 total), preserving all earlier shader/
SDK/ABI/source/endpoint/CPU/GPU/fence guards. Nine actual configured optional graphs require five
sources when ON and strip all five when OFF. Four regular cloud profiles retain82 client/38 headless
cases per link mode (240 total). All308 required executions are pending. Full multiway/additive/
inertial/retarget/root-motion/event/render/cook/async-RHI and physical/Metal-device/performance/
V2-M8/GFX acceptance remain open.
