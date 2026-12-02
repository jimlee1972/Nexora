# Sprite sliced/tiled C++ core — Linux acceptance

✅ The frame-local C++ core passed Linux Development **297/297**, zero failures/skips,
in **266.28 seconds**, plus Monolithic Shipping and O3/LTO/Werror consumer checks on
2026-12-02. [receipt.json](receipt.json) identifies the eight tested source files by SHA-256.
The full Sprite feature remains open: nearest-only Tiled is the accepted sampling scope;
filtered Tiled, gameplay C/Zig, persistent components and Inspector integration are pending.
This does not change TwoD 9/11 or the Editor/physical-host milestones.

## Accepted behavior

Explicit target sizes use the source Sprite Border, PPU and Pivot. Sliced expands to at most
nine quads; Tiled repeats centers/edges and crops partial final tiles. Small targets shrink
borders proportionally. Flips and negative World scale compose correctly. Each original
Sprite remains one SortingGroup item, retains its Atlas generation and propagates matching
lighting/emission transforms to every patch. Legacy extraction has no draw overrides.

`twod.sprite_patches` checks geometry and UVs independently, fractional PPU/shared edges,
collapsed centers, hidden/unknown/duplicate overrides, missing sources, trim/sampling refusals,
repack/retained owners, callback mutation snapshots, per-patch culling and expansion budgets.
The real Vulkan native fixture checks eight patterned-image cases, each against more than
300 independently mapped screen-pixel samples, covering both modes, flips, Pivot, partial
tiles and negative scale. The compact GPU packet carries one instance per emitted patch.

## Commands and environment

The task environment provides installed CMake/Ninja, Clang, Slang, X11/Xvfb and Mesa lavapipe,
with writable XDG paths. Slang was enabled in the build cache. No preset file or CI policy
was changed. The final commands all exit 0:

```sh
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
cmake --preset linux-shipping -DNEXORA_ENABLE_SLANG=ON
cmake --build --preset linux-shipping -j 2
```

Development has native Vulkan and Slang enabled; graphical Editor and Zig gameplay are off.
Shipping is the existing Monolithic Minimal profile with TwoD enabled. Two standalone
consumers link the actual Shipping static archives using the original O3/LTO/warnings-as-error
flags: the complete SpritePatch CPU fixture and the isolated new native group/panel cases.
Both compile and run with exit 0. The compressed consumer script, exact commands, native
harness and Xvfb launch receipt are retained alongside complete build/CTest logs.

The Vulkan device is **llvmpipe (LLVM 19.1.7, 256 bits)**, a CPU software Vulkan device on
Xvfb. These checks establish native backend correctness on Linux; they do not establish
physical GPU performance, a physical display, DX12, Metal or full graphical Editor workflows.

## Limits and retained failures

The first build/iteration log is retained rather than replaced by the successful final gate.
The old whole native fixture has a separate GCC14 O3/LTO optional-lifetime warning documented
in the SortingGroup receipt; no warning is disabled here. The new native cases are isolated
for the extra Shipping consumer check, with their original assertions intact.

The core rejects unsupported filtered Tiled and trimmed sources. It bounds each Sprite at
4,096 patches and each prepared frame at 100,000 quads, including later-culled geometry.
Failure publishes no partial frame. No masks or animation state machine are delivered by
this slice. See [the contract](../../SpriteDrawing.md) and
[the advanced Sprite plan](../../../../Roadmap/en/Advanced_Sprite_Plan.md).
