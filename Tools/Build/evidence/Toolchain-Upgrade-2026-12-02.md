# Zig 0.17.1 and Dear ImGui 1.93.1 upgrade

Task: `nexora-3lj`. Qualification date: 2026-12-02 (Asia/Taipei).
Pre-integration Linux Development qualification passes **573/573**, zero failures/skips, in
**6523.40 seconds**, with `CTEST_PARALLEL_LEVEL=1` and Mesa `LP_NUM_THREADS=2`. Shipping also passes.
This evidence covers the upgrade working tree based on `536cdbb7265b9c8f15251c7ff215d605c7ba175a`,
before integration with concurrently advanced main. Earlier failures and controls remain below.

Main subsequently introduced a manual-only build policy in `AGENTS.md`/`CLAUDE.md`. The upgrade is
integrated with main `0c1e2a7f0abb51578a5cbae5cf382dacc5985fe9`; that integrated source requires
applicable successful manually initiated CI before merge. No new local compiled validation or
automatic workflow dispatch is authorized by a code-change request under that policy. Earlier
Linux results do not certify the incoming AI/animation/network/DDC changes or the integrated tree.

## Sources and resulting behavior

- Zig moves from 0.14.0 to the [official stable 0.17.1 release](https://ziglang.org/download/).
  CI, cloud setup, Windows presets, current SDK producer metadata and active instructions agree.
  The cloud compiler is the `ziglang==0.17.1` Python wheel and reports `0.17.1`.
- Dear ImGui moves from `v1.91.9b-docking` to
  [`v1.93.1-docking`](https://github.com/ocornut/imgui/releases/tag/v1.93.1), resolved commit
  `144727fad6ded3055d388dadc4072c9c25ee1891`. Docking and 32-bit Unicode storage remain enabled.
- Zig reflection uses `field_names`, zero arrays use `@splat`, and ABI tests translate the actual
  C header on every invocation before importing `c`. Size/alignment/offset and optional-service
  assertions are retained. No C wire layout or Gameplay ABI version changes.
- Linux standalone Zig objects use host libc/compiler builtins with `-fno-compiler-rt` and the
  existing `-fno-stack-check`; Zig-linked dynamic modules keep their private compiler runtime.
  Final Showcase symbol inspection reports undefined imports `memset@GLIBC_2.2.5` and
  `memcpy@GLIBC_2.14`, with no Zig definitions interposing on native libraries.
- Diagnostic holds use OS calls. The macOS engine-owned entry writes panic messages to stderr
  and traps without standard Zig IO/TLS. Safety checks remain enabled. Both macOS SDK-entry and
  HD2D arm64 objects contain no TLS sections. Windows x64 voice-diagnostic object compilation
  also succeeds. These are cross-compiles/static inspection, not native Windows/macOS runs.
- The ImGui backend keeps its supported prebuilt-atlas path, bounded DPI rebuilds and existing
  completion retirement. It uses baked glyphs, RGBA-before-glyph raster inspection,
  `FontScaleMain`, `ImTextureRef` and current drawing/text APIs. The bitmap default stays explicit.
- Current SDK verification accepts the known original 0.14.0 and new 0.17.1 compiler contracts;
  0.17.1 payloads additionally require the shared diagnostic implementation. Immutable published
  archives are unchanged. Release notes refer to the promoted archive's own compiler metadata.

## Linux environment and commands

GCC 14.2.0, CMake 4.5.1, Ninja 1.13.2, Zig 0.17.1, Slang 2026.18; Xvfb 1600x1000 and
Mesa 25.0.7 llvmpipe (LLVM 19.1.7), with Khronos validation layer 1.4.309 available.
Tools, XDG state/config/data/cache and the Beads database are outside the checkout.

The Development cache enables Zig gameplay, graphical Editor, Slang, ProjectPlayer and its native
path. X11/Vulkan library locations point to the task's extracted development/runtime packages.
The recorded pre-integration gate, completed before adopting the new manual-only policy, was:

```sh
cmake --preset linux-development
cmake --build --preset linux-development -j 4
ctest --preset linux-development
```

This full gate used `CTEST_PARALLEL_LEVEL=1`, matching the preset's serial execution.
Native tests retain their original deadlines, including the 0.15-second pointer release bound.
Shipping uses `linux-shipping`, Zig gameplay and Slang enabled, Showcase disabled, with the same
X11/Vulkan paths. Its preset retains Monolithic/Minimal and testing disabled.

```sh
cmake --preset linux-shipping
cmake --build --preset linux-shipping -j 4
build/linux-shipping/Gameplay/Zig/NexoraZigTwoD --frames 60 --report /tmp/nexora-toolchain-upgrade/shipping-headless.json
build/linux-shipping/Gameplay/Zig/NexoraZigTwoD --native --frames 60 --report /tmp/nexora-toolchain-upgrade/shipping-native.json
```

## Focused acceptance

Shipping configure/build passes. The actual Shipping Zig 2D executable passes 60 headless
frames and 60 native Vulkan frames (60 acquired/presented, 120 UI draws, 60 instanced draws);
both reports retain Gameplay ABI 3 and balanced allocations. No Vulkan validation errors occur.

- C/Zig ABI and SDK adapter CTest: **11/11 pass**, 7.92 s.
- SDK manifest/promotion unit tests: **10/10 pass**, including original compiler compatibility,
  missing 0.17.1 diagnostic payload and unsupported-compiler rejection.
- Existing API contract Python tests: **25/25 pass**, 6.219 s.
- Actual ImGui core contract: **pass**, including DPI/input, texture retirement and the 512-frame
  renderer soak. The regular CTest instance remains part of the full gate.
- Font glyphs, icon buttons and appearance at 1x/2x: **5/5 pass**, 1.89 s.
- Vulkan Showcase virtual display, real Zig 2D native execution and 2D graphical controls:
  **3/3 pass**, 9.56 s after the ELF runtime fix.
- ABI negative control: adding a u64 to a temporary C scene-transition structure fails the
  original test with `expected 40, found 32`; translation does not replace ABI validation.

## Retained failure and repair boundaries

The first environment had no CMake/Ninja/Zig/X11 development files, no `clang++`, and a read-only
home state path. Task-local tools/packages and XDG directories supply those prerequisites.
These failures did not authorize skipped or weakened tests.

The initial Zig compile rejects array repetition, old struct reflection and `@cImport`. The final
source uses the current language and explicit header translation. The first macOS diagnostic
object still contained `__thread_bss`/`__thread_vars` because Zig 0.17's simple panic now calls
standard IO. The direct stderr/trap handler removes those sections; panic remains fatal.

The first font-glyph test fails raster parity: alpha-format conversion rebuilds the atlas while
an earlier glyph pointer/UV is borrowed. Inspection now reads the renderer's RGBA format before
borrowing glyphs, preserving the actual raster assertions. Atlas width is configured before the
first font creates its texture. The standalone 2D panel fixture now assigns its uploaded font
texture ID, separate from its Sprite texture ID, as required by current ImGui assertions.

Native Vulkan initially aborts in Zig `compiler_rt.fastMemset` at `dest.?`, reached from lavapipe.
The bundled ELF object exported a weak `memset` from the executable and intercepted driver calls.
Linux objects now leave libc/compiler helpers with the host C++ driver; native assertions and
validation remain enabled. The focused native reproductions pass after this change.

Historical roadmap evidence and published SDK requirements retain their original versions.
This supporting upgrade does not advance physical-device or platform-native acceptance milestones.

Additional current-version UI qualification retains the original assertions:

- The new `CheckboxSelectedBg` slot uses the existing neutral frame palette, including read-only
  checked controls. Native reflected editing/Undo/Redo/read-only source invariance passes.
- Default bitmap fonts explicitly retain one-sample rasterization and pixel-aligned advances.
  Recovery pointer tests capture the submitted button rectangle; they no longer estimate it
  using the context font after Render. Cross-scope journal and exactly-once assertions pass.
- Literal Content tests reuse the existing atlas bake and compare glyph positions at the
  rendered window's logical font size. Full literal glyph/UV, marker-ID and keyboard assertions
  pass at both DPI values. The small Game test scrolls only when Apply is not already visible;
  actual Apply/pause/Undo/read-only/DPI confirmation assertions pass.
- Native layout persistence uses the pinned 1.93.1 seeded Hierarchy tab ID `0xAB9B59D7`, verified
  through `ImHashStr`; reopen selection remains asserted. Upstream 1.93 now restarts a `###`
  hash after the marker itself, so old opaque selected-tab IDs can fall back on first upgrade;
  no legacy selected-tab migration is claimed. Real compiler diagnostics retain exact
  source/message/raw-output assertions with Zig 0.17.1's observed failure exit code 1.
- A four-way parallel exploratory run exceeded the unchanged 45-second native Scene deadlines
  and the existing pointer-release interval. The same unmodified strict tests run serially:
  preview **36.98 s**, center **39.20 s**, authored meshes **39.09 s**, pointer buttons **8.48 s**;
  **4/4 pass, 123.78 s**. This establishes serial software-renderer coverage, not concurrent-load
  performance acceptance. The later passing pre-integration full gate runs serially as well.

The serial full run fails `editor.linux_packaged_source_reload` after five successful replacements
and six initial expected rejections. Replacement 6 misses the unchanged 90-second publication /
first-Update wait at 665.86 seconds; its Zig compilation is still running. The owned process scope
retains original exit 1, six leftover compiler-chain descendants and zero cleanup survivors.
`editor.linux_packaged_source_reimport` also fails a real `xdotool mousemove` at its unchanged
three-second subprocess deadline. Neither failure is repaired or accepted by earlier focused passes.
The task has a four-CPU cgroup quota and no OOM events; software Vulkan rendering consumes multiple
cores during compilation. This observation does not establish the timeout root cause. A complete
controlled rerun with Mesa `LP_NUM_THREADS=1` passes HD2D native in 116.69 seconds but times out
Showcase interaction at its unchanged 180-second deadline. That run was interrupted after this
failure (97 cases started); it is not an accepted full gate. A focused control now uses
`LP_NUM_THREADS=2` for Showcase interaction and both originally failed native source cases,
retaining every original assertion/deadline.

The two-worker control passes Showcase interaction (**117.97 s**) and the complete source reload
case (**1635.53 s**, all 33 replacements and original rejection/cancellation/cleanup assertions).
Reimport instead fails at **179.53 s** with partial native Content search text `Source.`; this is
a distinct observed input failure, not evidence that every prior timeout had the same cause.
The native search helper now acknowledges each typed prefix before sending the next character.
All characters share the original eight-second acknowledgement budget, measured before typing;
exact full-query, native input, publication, pixel and authored-input assertions remain.
The complete reimport case then passes **438.28 s**, including all 70 publications and unchanged
fault/last-good/build/save/reopen checks. The final unfiltered gate now uses two Mesa workers;
the resulting pre-integration full gate passes **573/573** in **6523.40 s**. It includes complete
source reload **1657.54 s**, complete reimport **432.19 s**, and interleaved updates **352.93 s**.
Every case passes without skips or case-level retries in that cohort. Original strict Scene
preview/center/mesh deadlines pass at **30.39 / 34.19 / 35.10 s**. The earlier failed cohorts remain
failed; this establishes scoped software-renderer qualification, not an environment-independent
performance guarantee or acceptance of the subsequently integrated main.
