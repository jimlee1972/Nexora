# Bounded GPU additive pose validation

Status: implementation and tests prepared; exact-source manual native acceptance pending.

Scope: one owned additive reference/mask config over two real compressed GPU samples, through
hierarchy/inverse-bind/normal palette and actual skinned vertices. PoseBlendABI v1 nlerp remains
valid; the separate additive variant requires full config extent in all native backends before dispatch.

- `gpu_skinning.additive_packet`: reference/mask/factor admission,256-joint cap, inactive zeros,
  q/-q/signed-zero canonicalization, independent source/copy/assignment/move ownership and refusal.
- `gpu_skinning.additive_native`:58 actual five-stage cases at1/65/256 joints,4096 vertices,
  depth64, nonidentity references, masks/factors, twelve noncommuting pi-neighborhood cases,
  independent CPU AdditivePoseMixer plus CharacterPoseRuntime palettes and Gaussian-inverse
  normals/weighted vertex oracle. Zero-weight bits, inactive regions and canaries are checked.
  Eighteen raw global/joint guards cover forged headers and native short-config refusal, headers, weights, contributing
  flags/quaternions/reference scales, output translation/scale bounds and inactive data. Actual
  later GPU consumer retention, pass teardown, independent same-pass legacy nlerp and strict typed packet refusal are exercised.
- `gpu_skinning.additive_owned_native`: repeats the complete native corpus with explicit owned
  submission; all118 sampling/additive/legacy-nlerp/later-consumer command lists retire without submit waits.
  Raw malformed-buffer tests retain the existing synchronous diagnostic submission path.

Manual `cloud-integration.yml` with `gpu_skinning=true` selects four Linux regular profiles and
six focused Vulkan/DX12/macOS profiles. Vulkan/lavapipe and DX12/WARP execute actual compute;
macOS compiles C++ and the shared translated Metal shader offline with the actual Apple SDK.
Required cases reject skips/failures/errors and retain exact source, recipe, JUnit, SDK/shader and
selected source hashes. Static preflight does not configure, compile or execute native tests.

CPU and GPU float arithmetic differ: comparisons use measured finite corpus tolerances, and the
CPU additive mixer has independently tested compensated large-anchor and matrix-rotation checks.
This does not establish arbitrary-input precision, multiple GPU additive layers, CPU512-joint
parity, clocks/state machines/events/history/cook/render-draw integration, physical/Metal-device
execution, performance or complete V2-M8/GFX acceptance.
