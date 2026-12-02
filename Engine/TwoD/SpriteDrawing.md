# Explicit Sprite sliced and tiled drawing

`SpriteDraw` supplies optional frame-local source Sprite draw settings to the common
`SpriteScene::Extract`/`ExtractSprites` path. It uses Sprite geometry and compact GPU
instancing, independently of image UI nine-slice and Tilemap. The frame-local API also underlies
[persisted scene, Inspector and negotiated C/Zig controls](AdvancedIntegration.md).

```cpp
const std::array draws{SpriteDraw{entityId, SpriteDrawMode::Sliced, {8, 7}}};
auto frame = scene.Extract(camera, atlasResolver, sourceResolver, {}, draws);
// A mixed scene/pool snapshot can supply SortingGroup metadata at the same boundary:
auto mixed = ExtractSprites(instances, camera, atlasResolver, sourceResolver, sorting, draws);
```

## Geometry and sampling

The override names an input instance ID, mode (`Sliced` or `Tiled`) and target size in local
world units, before the instance's World transform. It requires a source-bound Sprite and a
complete, untrimmed source canvas. The immutable source provides pixels-per-unit, pixel Pivot
and left/right/top/bottom Border. Target Pivot is the same fraction of the source canvas,
scaled to the target rectangle. The World position and Y-sort anchor never move.

Borders normally retain `pixels / PPU` world widths. If the target is smaller than the two
borders on an axis, both shrink proportionally and the center collapses on that axis.
Zero-area cells are omitted. Sliced stretches each remaining center/edge region once; it
generates at most nine quads. A positive target center requires a nonempty corresponding
source center; an all-border source cannot invent texels for a larger center.

Tiled repeats center cells and the corresponding edges at source PPU, crops the final
partial tile and keeps corner regions fixed. Zero Border tiles the entire image. Tile edges
share exactly computed float32 positions. UVs remain within the original packed Atlas region;
repacking updates their Atlas coordinates without changing source identity or target shape.

Tiled and Sliced support nearest and linear Atlases. Every patch carries the full source slice
sampling bounds, including cropped partial tiles. Native shaders clamp by half a texel within
those bounds, preventing cross-slice filtering. Atlas gutters and straight-alpha/linear-color
behavior are unchanged.

Authored flips mirror local geometry about the source Pivot and flip texture sampling;
negative World scale composes normally. `BuildSpritePatches` is the owning, IO-free geometry
helper. Its flip arguments mirror geometry; returned UV rectangles remain canonical source
bounds, so direct consumers apply the authored UV flips as extraction does. It does not
choose a sampler; extraction and native sampling apply the immutable Atlas filter mode.

Lighting and emission styles remain associated with the original Sprite. Every patch uses
the same ordered style and emission Atlas transform; tiled UV repetition also repeats the
paired emission region. A SortingGroup orders the Sprite as one item, so its expanded quads
cannot escape the item's position in the group. Adjacent compatible quads still batch.

## Bounds, ownership and failure

At most one override may name each input instance, including hidden instances. Unknown/zero
IDs, duplicate overrides, invalid mode, absent source identity, nonfinite/nonpositive target
sizes or target sizes above 1,000,000 reject the entire extraction before asset callbacks.
Hidden inputs do not trigger source IO; source-dependent trim/sampler checks occur only when
the source is actually prepared. Missing source/Atlas data retains normal unavailable counts.

The geometry helper accepts a caller budget of 1..4,096 quads. Extraction caps each Sprite at
4,096 and the complete prepared frame at 100,000 quads, including geometry later culled.
Axis counts/product and remaining frame budget are checked before expanding output. Invalid
or unrepresentable local geometry, empty source centers needed by the target, trimmed sources
and invalid sampling bounds reject without publishing a partial frame. Caller-owned
last-good frames remain valid. Allocation/exception behavior follows existing extraction.

Input settings are copied and validated before external callbacks, alongside existing matrix,
Sprite and ordering snapshots. Mutation of the caller's override vector during resolution
cannot affect the current frame. No override, patch vector or source pointer is borrowed by
the returned frame. It owns final vertices/indices and retains the same immutable Atlas
owners as ordinary extraction; previous frames keep prior generations after repack.

`statistics.input`, `visible`, `culled` and `unavailable` count original Sprites. Vertex/index
and compact GPU instance totals reflect expanded quads. `coveredPixels` sums clipped patch
AABBs and remains an approximate overlap diagnostic, not measured GPU overdraw.

An explicit frame override takes precedence over the Sprite render component. Without an
override, extraction uses persisted Simple/Sliced/Tiled settings; default Simple retains ordinary
source geometry. Atlas/Clip and old C/Zig prefixes remain compatible. The scene owns additive
NX2S metadata; a raw frame override alone does not mutate or persist authoring state.
`twod.sprite_patches` checks independent bounds/UVs, fractional/shrunken borders, tiled partial
cells, exact shared edges, budget/refusal cases, group ordering, emission alignment, repack,
callback snapshots and culling. The native fixture adds eight patterned-image pixel cases for
both modes, flips, Pivot and negative scale. Execution evidence is required separately from
test registration; this is not Windows/Metal or physical performance acceptance.

✅ [Linux core acceptance](evidence/SpriteDrawing-Linux-2026-12-02/acceptance.md): 297/297, Shipping and eight native patterned cases. This historical core receipt covers nearest sampling only. Current gameplay/authoring and
linear Tiled integration are tracked in the [integrated contract](AdvancedIntegration.md).
