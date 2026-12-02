# Integrated 2D scene services

The scene, configured main-project Play, native Project Player, standalone 2D Player and
pool services share the same Sprite extraction and fixed simulation owners. See
[the delivery plan](../../Roadmap/en/Advanced_Sprite_Plan.md) for acceptance status.

## Sorting and source drawing

`Sprite::render` stores Simple/Sliced/Tiled mode, target world size and an explicit SortingGroup
root. Root zero inherits the nearest group in the entity hierarchy; pools have no hierarchy.
Groups are independent scene components with layer/order/Y sorting. Nested group extraction
keeps transparent parts contiguous across Atlases. Destroy/unload clears references to retired
roots; unknown roots reject rather than silently ungrouping. Reload candidates own their metadata
and pool state. `nexora.h` and `nexora.zig` expose the negotiated render extension.

Sliced and Tiled use Sprite-source Border/PPU and the same geometry implementation in CPU/native
frames. Nearest and linear Atlases both work. Per-patch full source bounds survive partial tile
cropping; native shaders clamp samples by half a texel inside each source slice. Main Game View
and 2D Studio preserve these bounds through private ImGui metadata. Metadata callbacks are read
as owned bytes; flattening does not execute arbitrary callbacks. UI nine-slice remains separate.
Main Inspector edits use current project/content authority and one Undo transaction. Unsupported
opaque versions are preserved and cannot be overwritten through these controls.

## Independent Sprite masks

A mask writer owns a Sprite-source UUID and exact World pose, independently of a color Sprite.
Its settings are cutoff, opacity, soft alpha, exclusion, enabled and X/Y flips. A receiver chooses
None/Inside/Outside and either an explicit mask root or nearest hierarchy scope. The root's
ancestor writers intersect in hierarchy order. Exclusion inverts one layer; Outside inverts the
combined coverage. Disabled writers add no layer. Inside with no active layers is invisible;
Outside with no layers is fully visible. Final coverage multiplies straight alpha once, including
HDR emission composition, while preserving source RGB. HUD and subsequent unmasked draws reset
mask state. Missing source/Atlas data rejects the frame instead of exposing an unmasked Sprite.

Frames freeze metadata before asset callbacks, resolve each immutable source/Atlas once, and
retain Atlas owners through submission. Camera/viewport offsets and GUI DPI conversion transform
mask UV rows consistently. Limits are 4,096 writers/stacks, hierarchy depth 32 and eight enabled
layers per receiver. Cycles, dangling roots and overflow reject. Scene and pool writes preflight
before publication. Removing an explicitly referenced writer rejects; entity destruction/unload
clears those references. Reload forks retain logical IDs with separate mutable metadata.
`gameplay_sprite_mask.h`/`mask2d.zig` provide extension kind 3; capture phases permit reads but
reject writes, and owner-thread/generation guards apply to cached tables.

## Animation graphs and live assets

`AnimationStateMachine` owns a validated graph of immutable Clip values. States select a Clip
and speed. Typed Boolean/Integer/Float/Trigger parameters drive AND conditions. Transitions sort
by descending priority then ascending stable ID; source zero means Any State. Optional absolute
normalized exit time and non-loop completion conditions split elapsed time at transition
boundaries. Only the winning transition consumes its triggers. Loops retain event order; paused
clocks do not advance. Invalid deltas, immediate cycles or bounded-work overflow preserve the
last good clock/parameters/events and Sprite sample.

Limits: 256 states, 128 parameters, 1,024 transitions, 65,536 aggregate Clip frames, 1 MiB event
text, 64 immediate transitions and 65,536 processed frame boundaries/events per advance. A bridge
retains at most 4,096 clocks and 64 MiB each of graph and copied event payloads. Versioned NGA2
stores the graph; NSA2 snapshots bind to graph identity/fingerprint and preserve state, elapsed
phase, playback speed/pause and typed parameters/triggers. The C wrapper also preserves automatic
host ticking. Restore clears transient event deliveries. This is discrete Sprite animation;
it does not introduce skeletal blending.

Scene animators initialize before gameplay module startup and automatically tick once per host
fixed update, including module-free authored Play. C `gameplay_animator2d.h` and Zig
`animator2d.zig` negotiate extension kind 2 for entities and pool handles. Read buffers are copied;
short outputs report size without partial payload writes. Clip/source/Atlas reimport validates all
future states against a candidate catalog, migrates normalized playback phase and compatible
parameters/triggers, and stages both entity and pool samples. Rejecting/discarding a candidate
preserves the active generation. Asset roots include future graph states and independent writers.

## Main-project Tilemaps and rigid bodies

The runtime Tilemap component carries an ND2T payload and Atlas dependency. Cooking and Play
capture close that typed dependency. Main configured Play/Player own a mutable map and anchor,
route C/Zig paint/read/chunk/query calls, and include transformed cells in global Sprite ordering.
Painting rejects absent Atlas regions. Loaded collision cells become bounded fixture batches in
Physics2D; unload removes them. Static and kinematic hierarchy drivers are supported, including
rotating kinematic anchors. A colliding Tilemap below a dynamic body rejects rather than
publishing incompatible solver geometry. Maps without collision remain renderable there.

[Physics2D](../Physics2D/README.md) is optional and independent of Runtime/Presentation. The bridge
owns its fixed clock; gameplay cannot change the host step. Fixed simulation runs after gameplay
fixed callbacks and deferred World changes, then atomically publishes entity/pool transforms.
Body-only projects need no dummy Sprite or Atlas. Lightweight collision queries remain available
independently and do not substitute for rigid-body response.

## Persistence and ownership

NX2S readers retain schemas 2/3. Schema 4 adds draw/groups, 5 adds bodies, 6 adds animation graphs
and 7 adds mask writers/receivers. Default scenes still emit the original schema and exact legacy
bytes. Clone/import remaps known entity references; delete/Undo preserves opaque component data.
Runtime scene schema 3 and existing Atlas/Clip formats are unchanged. New optional C extension
tables preserve old prefix negotiation; public C++ layout changes require rebuilding consumers.

All mutation and observation use the owning thread. Asset callbacks borrow frozen input during
extraction. Native GPU mask resources retire behind frame fences. Failed graph, mask, body,
Tilemap or asset admission preserves the respective last good owner; this does not make an entire
application gameplay callback and all earlier writes one global transaction.
