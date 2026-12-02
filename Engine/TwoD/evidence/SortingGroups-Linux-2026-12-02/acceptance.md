# SortingGroup C++ extraction — Linux acceptance

✅ The explicit frame-local C++ extraction slice passed Linux Development and Monolithic
Shipping validation on 2026-12-02. Baseline: `14554746aa7604cfc1e095b707a586d6a3c91ed0`
plus the working patch identified by the eight source hashes in [receipt.json](receipt.json).
This accepts the extraction slice, not gameplay/authoring integration or the complete advanced
Sprite feature set. Delivery PR/CI remains a separate step; TwoD 9/11 and M6/M7 are unchanged.

## Behavior and checks

Groups stay contiguous across Atlas boundaries, compare externally by their own layer/order/Y
anchor and sort nested children locally. Root/group ties are deterministic, independent of
input order. The complete graph, including hidden inputs and empty groups, validates before
any asset callback. Duplicate/unknown memberships, missing parents, cycles, depth/capacity and
nonfinite anchors reject without a frame. Existing source handling, per-member culling,
missing-asset accounting and retained Atlas ownership remain intact. Empty sorting retains
legacy ordering and scene bytes are unchanged.

`twod.sorting_groups` passes nested contiguity, Y crossing, 128 input/group/member permutations,
compact GPU packet order, namespace ties, graph limits/failures, source callback mutation,
retained frames and SpriteScene extraction. `twod.native_pixels` executes the real compact
Vulkan instancing path: a nested cross-Atlas group crosses an external opaque blue Sprite.
The independent center-pixel oracle expects blue in front, or red plus half-green encoded
once to sRGB `(187,188,0)` when the group moves in front. Both cases pass.

## Commands and results

Tools: GCC 14.2, CMake 4.5.1, Ninja 1.13.2, Slang 2026.18, Clang 19.1.7. Native execution uses
X11/Xvfb and the explicitly selected Mesa lavapipe ICD. A Vulkan API probe reports the only
available device as `llvmpipe (LLVM 19.1.7, 256 bits)`, type 4 (CPU). This is software native
Vulkan correctness evidence, not physical GPU performance or a real monitor.

The task environment supplies writable XDG state/data/config/cache paths and the installed
tools/library/include paths. No repository preset, system sandbox setting or product logging
policy was changed. Slang was initially enabled with `-DNEXORA_ENABLE_SLANG=ON`; the final
exact preset commands reuse that cache:

```sh
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
cmake --preset linux-shipping -DNEXORA_ENABLE_SLANG=ON
cmake --build --preset linux-shipping -j 2
```

All commands exit 0. The final full registered Development suite passes **296/296**, zero
failures/skips, **295.47 seconds**. This configuration does not enable the graphical Editor or
Zig gameplay; it must not be represented as the full graphical/Zig CI matrix.

Shipping is Monolithic Minimal, TwoD enabled and testing disabled. Two external consumers link
against the actual Shipping static archives with the original `-O3`, LTO and warning-as-error
flags. The unchanged `SortingGroupTests.cpp` consumer and the isolated new native SortingGroup
case both compile and execute with exit 0. The native consumer's Xvfb launch receipt reports
acceptance passed and retains a capture. The exact compiler/link commands and harness are in
[the compilation receipt](shipping-consumer-compilation.json.gz),
[the consumer script](shipping-consumers.py.gz) and
[the isolated native harness](SortingNativeShipping.cpp.gz).

## Retained failures and limits

The first Development build found an incorrect fixture call from `ISurface` to the
`RenderSurface` wrapper. The fixture now uses the existing `PrepareSpriteDraws`/`RenderUi`
path; no renderer behavior or assertion was weakened.

The first complete suite passed 282/296 and failed 14 tests in 262.11 seconds: `clang++` was
absent and existing diagnostic startup tried to write outside the writable sandbox. Clang was
installed and XDG paths moved to task-owned storage. Four focused recovery checks passed,
then the final configure/build/full suite above passed. The original full log is retained.
The tools were subsequently installed under `/workspace/.nexora-tools`, with launchers in the
user's default executable path; a direct C++20 Clang compile/run smoke also passed.

An additional attempt to compile the entire pre-existing native fixture with Shipping O3/LTO
was rejected by GCC14's `maybe-uninitialized` diagnostic on the earlier `held` optional reset.
That failure is retained; no warning was suppressed and no unrelated fixture was rewritten.
The exact new SortingGroup native case was isolated and compiled/run with the original
Shipping flags. This does not establish acceptance of the entire existing native fixture
under that extra configuration.

No Windows/DX12, macOS/Metal, physical-host, minimum-hardware or graphical Editor workflow
acceptance ran here. C/Zig tables, persistent SortingGroup components, hierarchy attachment,
Inspector controls, Sprite sliced/tiled rendering, masks and animation state machines remain
open in [the plan](../../../../Roadmap/en/Advanced_Sprite_Plan.md).

## Windows CI compile follow-up

Manual Build [46795669711](https://github.com/jimlee1972/Nexora/actions/runs/46795669711),
head `905153ca`, failed in Windows job `143169406367` before tests: the existing rename-dialog
`capture` lambda at EditorImGui.cpp:5364 shadows the outer `capture` at line 4919, rejected by
MSVC C4456 with warnings as errors. SortingGroup source compiled before that failure.
The four-line identifier-only repair names the inner helper and its three calls
`capture_rename_control`; runtime behavior and ED-WF ownership are unchanged.

The original UI source fails a separate GCC14 `-Wshadow=local -Werror -fsyntax-only` check;
the repaired exact source passes with TwoD/test access enabled and pinned ImGui
`4806a1924ff6181180bf5e4b8b79ab4394118875`. No warning is disabled. The repaired source also
passes a fresh complete Linux configure/build/CTest: **296/296**, zero failures/skips,
**251.01 seconds**. Existing Shipping/TwoD code hashes are unchanged by this identifier repair.
[The follow-up receipt](ci-repair.json) retains hashes, commands, failures and full logs.
A new exact-head Windows CI run is still required; the Linux syntax result is not MSVC runtime
or graphical workflow acceptance.

## Windows diagnostic-test portability follow-up

Retry Build [46798308232](https://github.com/jimlee1972/Nexora/actions/runs/46798308232),
head `3b49ad19`, passed Windows compilation and **487/488** tests, including
`twod.sorting_groups`. The remaining `editor.game_view_preview` failure compared the full
LF compiler input with Dear ImGui's rendered-text log, which replaces source newlines with
platform `IM_NEWLINE` (`CRLF` on Windows). The test now builds the exact expected logged
string using that macro and checks popup/input focus separately. It still requires the
complete compiler output, including its 8,192-character line and trailing error.

An isolated Linux reproduction compiles the pinned ImGui implementation with only its log
newline macro changed to CRLF. The original complete Editor fixture fails with the same
diagnostics assertion; the repaired fixture passes at both 1x and 2x DPI. The normal Linux
graphical fixture also passes through CTest (**1/1**, 4.10 seconds). No product behavior,
warning policy, timeout or output-length assertion changes. This newline simulation is not
native Windows acceptance; a new exact-head Windows run remains required before merging.
The standard Linux Development configure/build/full CTest also passes **296/296**, zero
failures/skips, in **258.60 seconds**, with the graphical shell and Zig gameplay disabled.

The separate [newline repair receipt](diagnostic-newline-repair.json) retains exact source
hashes, before/after reproduction commands, targeted graphical checks, complete standard
Linux preset results and the failed Windows job excerpt. The exploratory full graphical
build was deliberately stopped after its libraries built, then the relevant fixture was
built and run explicitly; no full graphical-suite acceptance is claimed.
