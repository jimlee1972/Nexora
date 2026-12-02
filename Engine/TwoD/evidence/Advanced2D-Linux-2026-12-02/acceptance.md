# Advanced 2D integration — Linux acceptance

Date: 2026-12-02. Scope: all six features in [the delivery plan](../../../../Roadmap/en/Advanced_Sprite_Plan.md).
Beads: `nexora-06x`. This acceptance does not advance independently owned ED-WF-05/08/09,
TwoD 9/11, Editor 0/8 or physical-host M6/M7/HD2D milestones.

## Machine and build

Linux cloud, four CPU quota cores; GCC 14.2, CMake 4.5, Ninja, Zig 0.14.0 and Slang 2026.18.
Clang++ 19.1.7 is installed. Graphical tests use Xvfb and software Vulkan llvmpipe LLVM 19.1.7.
These are native backend pixel tests, not physical GPU performance, DX12 or Metal execution.

Commands completed with exit zero:

```sh
source /workspace/.nexora-tools/env.sh
cmake --preset linux-development
cmake --build --preset linux-development -j 4
cmake --preset linux-shipping
cmake --build --preset linux-shipping -j 3
```

Development enables the graphical Editor, Slang, native Vulkan and main Project Player.
Shipping is Monolithic/Minimal with TwoD and Physics2D enabled. Separate configurations build
TwoD with Physics2D disabled, and a monolithic host with both disabled; the latter has no Box2D
or TwoD targets. Box2D is pinned to 3.1.1 and its exact MIT license travels with SDK/game exports.

## Full gate and regression recovery

The initial complete `ctest --preset linux-development -j 4 --output-on-failure` executed all
522 then-registered cases: 510 passed, 12 failed in 4844.59 seconds. The unchanged initial
[receipt](full-dev-ctest.log) is retained. A single all-green full invocation is not claimed.
One native GUI mask test was subsequently registered, bringing the total to 523.

[Serial recovery](serial-regression.log) passed 20/22, including the original legacy-prefix,
body-only project, game export and native scene/input/display failures. Two remaining failures
were fixed and [all four focused cases passed](narrow-focus-tests2.log):

- Reflected numeric inputs now fit the remaining Inspector width when the new component
  sections introduce a scrollbar. Existing label/checkbox placement remains intact. Tests
  cover native editing plus 1280/1600-wide layouts at 1x/2x.
- Authored native preview focuses the window and waits for actual tonemapped source pixels
  before capturing its baseline. The original 32 Play cycles and equality checks remain.

The initial packaged-source reload reached generation 27 before its unchanged 90-second
publication deadline under concurrent compilation/software rendering. The [isolated rerun](isolated-source-reload.log), with `LP_NUM_THREADS=1` to reserve compiler
CPU capacity, passed in 1364.91 seconds: 32 replacements, expected candidate refusals, state/
pool/pixel checks, Capture-write refusal, Stop cancellation and reopen. Original deadlines,
iteration counts and assertions were retained. All 12 initial failures now have passing
recovery receipts. Together with the subsequently added GUI case, all 523 registered test
identities have a successful result across the complete run and explicit recoveries.

## Feature evidence

- [Native pixels](final-native-pixels.log): filtered Sliced/Tiled, partial tiles, independent
  nested/excluded soft/hard masks, transparency/HDR, and the actual Editor GUI at 1x/2x with
  viewport offset and mask reset. Captures were visually inspected.
- [Final focused contracts](delivery-focused-tests.log): SortingGroup/draw APIs, masks,
  animation clocks, physics scene/pool integration and Editor fixed services: 8/8 passed.
- [Solver response](group-response-test2.log): forces, eight joint kinds, contacts/sensors,
  sleep/reload edge preservation and positive collision groups with zero category/mask bits.
- [Physics-off contracts](no-physics-final-tests.log): render, animator and mask APIs: 3/3 passed.
- [Shipping consumer](ShippingConsumer.cpp), compiled separately with C++20, O3, LTO,
  `-Wall -Wextra -Wpedantic -Werror` against the Shipping archive closure, passed filtered
  Tiled, masks/groups, saved graph state, NX2S7, four negotiated C extensions and 60 rigid-body
  fixed steps. [Actual run](delivery-consumer-run.log). Engine/client IPO remains enabled;
  the private upstream Box2D C archive is compiled separately without IPO.

The full gate also passed asset cooking, future Clip/pool reimport, C/Zig wire layouts,
main Game rendering and native soak tests. API-M6 validation covers 187 documented exports.
The new helper getters reject unsupported parent ABI versions without invoking callbacks.

## Contract limits

See [AdvancedIntegration](../../AdvancedIntegration.md) and [Physics2D](../../../Physics2D/README.md)
for ownership, bounds, errors and numerical reload behavior. Solver forks preserve public
state, pending forces, logical handles and event edges, not private bitwise warm-start caches.
Runtime joints are created through C++/C/Zig; there is no joint authoring component Inspector.
The existing 3D Scene source proxy is separate from advanced 2D Studio/main Game rendering.

## Delivery and updated validation policy

The latest main introduced a [manual-build policy](../../../../AGENTS.md#manual-build-policy-2026-12-02)
while the original work was running; the local runs above preceded reading that policy.
PR #837 was subsequently merged by another operation as `33e38bf4`. The user's explicit
continuation authorized manually initiated Actions for the integrated source.

[Run 46892041992](https://github.com/jimlee1972/Nexora/actions/runs/46892041992) on integrated main
`ada72d23` failed the strict documentation routing contract before compilation. The retired
branch-only cloud candidate wrapper is removed in [PR #841](https://github.com/jimlee1972/Nexora/pull/841),
while its independent manual workflow remains. The next run exposed the DX12 HDR path's missing
mask-pass creation, Zig 0.17.1's removed array-repeat syntax and MSVC local/member shadow warnings.
The followup creates the frame-fenced mask pass, adopts `@splat` and gives locals distinct names;
no ABI bytes, warning settings, assertions or deadlines change. Windows Shipping also exposed
Zig 0.17's additional `LdrRegisterDllNotification` dependency. The host librarian generates an
explicit `ntdll.dll` import thunk for object consumers; the SDK NT import library remains linked,
and no OS function is replaced. The macOS Shipping job already passed before these followups.

Current manual CI results and exact source are tracked on **PR #841**. Its applicable successful
checks and source/base/review guards govern merge; no Linux result implies physical GPU, DX12
or Metal execution. No additional local compiled validation is claimed after main synchronization.
