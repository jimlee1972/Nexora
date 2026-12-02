# Frame-local Sprite sorting groups

`SortingGroup`, `SortingGroupMember` and the `SpriteSorting` extraction overload group
multi-part Sprites without changing their transforms, geometry or material state. This is
an explicit C++ extraction capability. Gameplay C/Zig tables, persisted components, automatic
hierarchy membership and Inspector controls remain separate delivery work in
[the advanced Sprite plan](../../Roadmap/en/Advanced_Sprite_Plan.md).

## Ordering

A group participates as one unit in its parent. Root groups compare with ungrouped Sprites;
nested groups compare with their parent's direct members and other child groups. Each level
uses `(layer, order, descending world Y when enabled, id, kind)`. Groups precede Sprites only
when every preceding key, including ID, is equal. Group and Sprite IDs have separate
namespaces. Within a group, each Sprite retains its own layer/order/world-Y key. A part's
layer cannot escape the group, and its Y position does not move the group's external anchor.

The caller supplies `worldY` and updates it when the group anchor moves. No parent transform,
source Pivot, camera-relative sorting or World hierarchy is inferred. Group IDs are nonzero;
`parent == 0` means root. A Sprite without membership remains at root. There is no implicit
default group, and a membership naming group zero rejects.

Groups preserve transparency ordering across Atlas boundaries. Batching still merges only
adjacent matching Atlas/lighting commands; a group does not promise one draw call or prevent
adjacent compatible commands from merging. Camera culling and missing asset accounting remain
per Sprite, so an offscreen or unavailable part does not hide another part.

```cpp
const std::array groups{SortingGroup{10, 0, 0, 0, actorWorldY, true}};
const std::array members{SortingGroupMember{bodyId, 10},
                         SortingGroupMember{weaponId, 10}};
auto frame = scene.Extract(camera, atlasResolver, sourceResolver, {groups, members});
// General extraction uses the same path for mixed scene/pool instance snapshots:
auto mixed = ExtractSprites(instances, camera, atlasResolver, sourceResolver, {groups, members});
```

Membership IDs must name the actual extraction input, including hidden inputs. An entity without
a Sprite is not an input instance. The caller gives scene/pool inputs unique IDs if combining
them. Input iteration order never resolves a tie. Omitting sorting or supplying two empty spans
uses the original ordering and avoids group graph allocation.

## Bounds, ownership and failure

The owner thread serializes extraction with input/World mutation. All spans are borrowed for
the call; there is no persistent group owner or cache. Before the first Atlas/source callback,
extraction validates all input instances, duplicate IDs and the complete group graph, then
captures the final ordering ranks. Resolver callbacks cannot change the captured instance
data or ordering by editing the caller's group/member vectors. Returned geometry and Atlas
owners have the existing `SpriteFrame` lifetime and do not borrow group memory.

Limits are 100,000 instances, 4,096 groups, 32 group levels and one membership per instance.
The entire call rejects for duplicate/zero group IDs, missing parents, cycles, excess depth,
nonfinite/out-of-range anchors (`abs(worldY) > 1e12`), unknown instances/groups or duplicate
memberships, including duplicates on hidden Sprites. Empty groups still validate. Invalid
graphs invoke no asset resolver and publish no frame. Existing asset/geometry validation and
missing-source behavior remain unchanged. Allocation exceptions follow existing extraction
behavior; this API introduces no exception swallowing or partial publication.

Groups are supplied per frame and are not written into NX2S, authored source/Clip payloads,
pool slots or gameplay descriptors. Source-free and source-bearing scene bytes are unchanged.
Existing C/Zig layouts and native instance formats are unchanged; C++ consumers rebuild to use
the additional exported overloads.

`twod.sorting_groups` checks nested contiguity, Y crossing, mixed Atlases, compact GPU packet
ordering, stable permutations, graph/budget failures, hidden/missing/culling cases, scene bytes
and callbacks that mutate caller data. `twod.native_pixels` adds an independent blend oracle
through the actual Vulkan compact instancing path when native prerequisites are available.
Execution results and platform limits are recorded in the delivery evidence; registration of
a native test does not establish that it ran.
