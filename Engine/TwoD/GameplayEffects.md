# Optional 2D effects service

HD2D-01 delivers the data contract and snapshot service, not a native renderer. That original stage did not register the service in Player; the native integration below
now registers supported features. A host must advertise only native features it actually
implements: lighting=1, shadows=2, selective bloom=4. The default service advertises zero and
rejects enabled submissions. No effect is silently emulated by the existing 3D path.

`NexoraGameplayTwoDEffectsApiV1` is independently negotiated through the appended
`get_twod_effects_api` services suffix. The full previous services prefix is unchanged. Probe
`struct_size` before reading the getter; absent/short/wrong-version services are unsupported.
Zig uses `nx.getTwoDEffects(services)` or `try context.effects()`. Check `capabilities()` before
requesting effects; the presence of a table alone is not feature support.

## Ownership, lifetime and publication

The host owns the service until after module Stop/Destroy. APIs are borrowed and all callbacks
run on the construction thread. Wrong-thread calls return LIFECYCLE. Null arguments return
INVALID_ARGUMENT; short/wrong versions return UNSUPPORTED. Output structures are untouched on
failure. Exceptions, including allocation failure, are contained as LIFECYCLE.

`submit` is a complete replacement, not a patch. It validates a bounded batch, resolves every
Sprite identity and optional emission dependency, copies all arrays, then atomically publishes
one pending immutable snapshot. Failure leaves pending/active state and revision unchanged.
The caller may immediately release or modify its arrays after return. The latest accepted batch
wins before publication. `BeginFrame` is called by the host before game updates; submissions during
that update take effect on the following boundary, not partway through rendering. Multiple fixed
updates and presentation share the same frozen camera/content/effects frame. Retained snapshots
own their arrays and may outlive subsequent publications; they do not own World or GPU resources.

State distinguishes accepted and active revisions. Counts/enabled describe active state, not
pending requests. Zero-array submissions explicitly remove previous effects. Repeated BeginFrame
without a submission retains the same object/revision. No callback consumes input or performs GPU
work. Only the owner may call BeginFrame; violations throw before changing state.

Host-provided Sprite and mask resolvers borrow live World/pool/catalog owners and must not mutate
or reenter the service. Full generation-bearing entity/pool handles are used, never render indices.
The renderer must resolve identities against its extraction snapshot again: an object destroyed
after submission cannot transfer settings to a reused slot. Immutable asset generations retained
by extraction protect GPU dependencies; this service alone does not keep an Atlas resident.

## Units and bounds

All vectors use existing 2D world coordinates; camera projection is host-owned. Light/ambient and
emission colors are linear RGB. Intensity and color channels are finite [0, 1e6]; positions are
finite [-1e6, 1e6]. Radius is (0, 1e6], bias [0,radius], softness and frame strength [0,1]. IDs are
nonzero, unique within each light/occluder namespace. Sprite identities are unique per kind.
Groups are u32 bit masks; zero matches nothing. A light affects a receiver when their masks
intersect; its shadow map includes casters intersecting that light mask. Receiver masks select
lights, not a second per-receiver subset of that light's casters. Shader arithmetic must remain finite for accepted
inputs; native paths must bound accumulation before conversion to RGBA16F.

Limits: 32 lights, 8 shadow-casting lights, 256 polygons, 16 vertices/polygon, 2048 total polygon
edges, 100000 Sprite overrides, 1024 angular shadow samples/light. These are admission limits,
not performance guarantees. Exceeding a limit rejects the entire batch as INVALID_ARGUMENT.

Occluders contain 3..16 vertices without a repeated closing vertex. Closure is implicit. Either
winding and concave simple polygons are legal; nonfinite coordinates, zero-length edges,
adjacent backtracking, self-intersections/touching and zero area reject. Unused fixed-array vertices
are ignored. Each polygon must have a nonzero stable ID; polygons are not inferred from alpha.

Sprite kind 0 is entity, 1 is pool. Missing host identity/mask resolvers are UNSUPPORTED, invalid
or stale identities/dependencies are INVALID_ARGUMENT. No emission Atlas (both UUID halves zero)
requires region and emission intensity zero. A present Atlas/region must resolve even with zero
emission strength. Reserved fields must be zero. Receive-light/shadow and enabled fields are 0/1.

Bloom intensity is finite [0,1e6], radius [0,64] output pixels, levels 0..5. Nonzero intensity
requires at least one level. The native path begins at half resolution; UI remains outside.
Strength scales decorative light/emission/bloom; games keep critical hazards independent.
Disabled snapshots may retain validated configuration; no native feature is claimed or executed.

## Compatibility and acceptance

The original services minimum stays unchanged; the new getter extends only the tail. Each prefix
is copied only through a complete advertised field. Existing C/Zig Sprite, Atlas and Clip wires
are unchanged. Runtime holds only the language-neutral table, with no TwoD dependency.

C++ tests cover prefix byte guards, thread/version/output failures, stale identity/mask rejection,
copy/retention/publication, invalid polygons, duplicates and capacity. Zig tests compare sizes,
alignment and offsets with canonical C, and probe old/absent hosts. Native effects, content tools,
Zig diagnostic and SDK publication remain later gates in the
[paired roadmap](../../Roadmap/en/HD2D_Lighting_Plan.md).

## Lighting host and full pool identities (HD2D-03)

The generic native 2D Player registers the service with LIGHTING when its surface supports
the optional linear 2D path. Headless hosts advertise zero native features; enabled requests
remain Unsupported. Old modules that never enable effects keep the original rendering path.
The Player activates pending effects before game updates and retains that snapshot through one
camera/asset extraction and presentation. A submission during update applies at the next boundary.
Sprite styles are resolved against live identities after update, copied into extraction inputs,
then carried through sorting. Only adjacent Atlas **and style** matches batch together; no
sorted-array index is used as an identity. Stale/deleted objects receive no old override.

The original effects table prefix ends at `submit_frame`. An optional appended `pool_identity`
callback accepts the **complete existing pool handle** (owner, index, generation) and returns an
opaque 64-bit token for `Sprite.kind=POOL`. Do not pack or truncate the 128-bit pool handle into
`Sprite.handle`. Full pool ownership and generation are revalidated both at submission and during
render extraction. Entity styles continue to use the existing World entity ID. Neither kind's
runtime identity is a persistent save-game identifier.

The negotiated effects getter copies only complete original/new prefixes. An old module's
three-callback table works with the new host. New Zig bindings retain the original operations
on an old effects host and return Unsupported only when the appended identity callback is needed.
Other services and the original Sprite wire are unchanged. The independent lighting suffix baseline
protects the new callback's placement; C/Zig tests cover every field offset and old/new prefix.

Identity lookup follows the service owner thread. Repeated requests for one live full handle return
the same token. Process-wide monotonic tokens never repeat, including across service instances;
exhaustion fails explicitly. The registry owns no World/instance storage, caps entries at 100,000,
prunes dead handles at frame boundaries or capacity pressure, and releases on service destruction.
Failed lookup preserves output and does not advance effect revisions. Resolver callbacks must not
mutate/reenter. Active snapshots retain only value tokens; deleting/reusing a pool slot cannot
retarget an old snapshot to the replacement instance.

Flat point lights use linear RGB times intensity and smooth attenuation `(1 - (d/r)^2)^2` for
`d < r`, zero outside. Environment light is independent of decorative strength; strength scales
point contributions once. Sprite receiving flags and group-mask intersection select illumination.
The CPU preparation validates all supplied render values before culling (including offscreen data),
then removes radius/frame-disjoint, group-zero and zero-intensity lights without reordering.
The inverse rotated orthographic camera includes the safe-frame pixel offset; DPI/UI scale is
not applied again. No normal map, height shadow or emissive-light inference is involved.

The 32-light/8-shadow capacity contract remains. The Player additionally advertises SHADOWS
when the surface reports native compute support. The Player additionally advertises BLOOM only on native surfaces supporting its selective pipeline;
headless/older hosts retain explicit Unsupported behavior. Capacity is not a target
60FPS guarantee. GPU frame constants/styles are copied into completed-frame-owned uploads;
old input arrays and effect snapshots never serve as GPU pointers.


## Shadow preparation (HD2D-04)

The same frozen effects/camera snapshot prepares lights and closed contour edges. Validation
includes every submitted polygon and shadow light before culling: 256 polygons, 16 vertices each,
2,048 total edges and eight shadow lights. Duplicate contour IDs, self-intersection and invalid
geometry reject; unused fixed-array vertices are ignored. Spatial culling is conservative against
visible shadow lights and their caster groups. Compaction rebuilds shadow-slot mappings using
visible light indices. Moving/removing contours replaces the entire edge list at the next boundary.
No contour is inferred from a Sprite image or rectangular bounds.

Each active shadow light computes 1,024 centered angular samples. Bias uses world units; softness
[0,1] controls a bounded angular tent with wrap interpolation. A light's mask selects casters and
receivers; receive-shadow=false bypasses only shadow visibility, leaving light contribution intact.
Environment light is never shadowed. This flat approximation excludes height/roof shadows, colored
transmission and physically correct area-light penumbra. Frame-owned copied edges/uniforms and
GPU-completion retirement apply on all native backends. See [evidence](evidence/HD2D-04-Linux-2026-10-31.md).

HD2D-05 connects explicit mask dependencies and bloom to the same frozen Player frame.
See [companion format, Zig loading and ownership](EmissionAssets.md); submission ABI and Sprite wire remain unchanged.


## Completed-frame observations and debug view (HD2D-06)

The optional table appends `get_diagnostics` (end offset 56 on 64-bit) and `set_debug_view`
(end offset 64). The old minimum remains 40; pool identity remains available at 48. Copy only
complete callbacks through the negotiated prefix. C/Zig baseline checks cover every boundary.
`NexoraTwoDEffectsDiagnosticsV1` is 160 bytes on supported 64-bit targets. It is a copied
owner-thread query, not a retained pointer. Headless/no provider returns UNSUPPORTED; bad size,
thread, provider data or nonfinite timing preserves the caller's output. Querying never waits
for the GPU. Enable Player `--gpu-timing` to request native timestamp resources.

Completed frame/revision identifies one retired GPU slot. Its four counters and intervals are
shadow dispatches, world draw calls, bloom passes and composite draws, excluding HUD. The
`timing_mask` bits 1/2/4/8 are valid independently. Source 0 is unavailable, 1 Vulkan timestamps,
2 DX12 queue timestamps, 3 Metal counter timestamps. Status 0 disabled, 1 pending, 2 available,
3 unsupported hardware, 4 allocation/read failure. Fields without valid bits are placeholders;
reports print null/UNAVAILABLE, never infer zero cost. Collection occurs after existing slot
completion, without an added GPU wait. Native counter allocation/read failures remain visible
without disabling otherwise supported rendering. These are software-GPU measurements in Linux
cloud tests, not evidence of target-PC 60FPS.

Resource observations report current scene/emission target, shadow and bloom bytes, upload
capacity, texture count and observed peaks. Effect-byte peak includes those targets/buffers and
upload capacity; it excludes driver/private pipeline/query allocations and Atlas texture bytes.
Texture count includes the surface UI/Atlas cache. These are owned-allocation observations,
not process RSS or physical VRAM readings. Last completed timing may lag current resource usage.

`set_debug_view(0,0)` restores normal composition; `(1,slot)` selects one of eight native shadow
maps. A nonexistent active slot is magenta, not a fabricated map. Map grayscale is nearest
occluder distance / light radius, sampled across the safe viewport, with the existing HUD on
top. The renderer reads the actual GPU map. The request is copied into the next effects snapshot;
invalid arguments, missing SHADOWS support or wrong thread leave the previous view/revision.
Repeated identical requests do not advance revision. `submit_frame` preserves the chosen view.
The debug pass does not change public Sprite wires or use the 3D renderer.

## Released consumer path

Immutable Windows SDK0.2.0/source93a8dd51 delivers this independently negotiated contract, its optional completed-frame diagnostics and Zig diagnostic controls; original services/Sprite prefixes and default-off legacy rendering remain unchanged. [Game PR31](https://github.com/jimlee1972/OnmyojiSurvivors/pull/31) validates same-product native F9 transitions and completion-based retirement using those existing APIs. No API extension was needed for the game integration. [SDK receipt](../../Tools/SDK/evidence/HD2D-07-Linux-2026-10-31.md) records the exact published archive/hash, source-free consumer, native readbacks and failures/retries; physical/formal-game gates remain separate.

## World mesh effects in TwoDPlayer

Query optional 2D extension 5, version 1, with `NexoraGetMeshFxV1` or Zig
`getMeshFx`. Hosts without the extension can continue using sprites. During each
variable Update submit the complete list once. The active generation copies it
immediately. A successful replacement supersedes the preceding list, an empty
list clears it, and invalid input preserves the previous successful call in that
Update. The next Update starts empty. Keep animation time and simulation in gameplay.

The following Zig example rotates a vertical textured blade around its ground
anchor. Supply an existing atlas region and advance the angle in radians.

```zig
fn blade(api: nx.MeshFxApi, high: u64, low: u64, region: u32, angle: f32) bool {
    const dx = @cos(angle);
    const dy = @sin(angle);
    const vertices = [_]nx.MeshFxVertex{
        .{ .x = -dx, .y = -dy, .z = 0, .u = 0, .v = 1 },
        .{ .x = dx, .y = dy, .z = 0, .u = 1, .v = 1 },
        .{ .x = 0, .y = 0, .z = 2, .u = 0.5, .v = 0, .rgba = 0x80ffffff },
    };
    return api.replace(&.{.{
        .atlas_high = high, .atlas_low = low, .region = region,
        .vertices = &vertices, .vertex_count = vertices.len,
    }});
}
```

- Use world XY and height Z. The camera rotates XY, then adds Z to camera Y
  before applying the same orthographic scale as sprites. At Z zero both paths align.
- Each draw uses one atlas region. UV runs from 0 to 1 between texel centers
  with V increasing downward. Vertex color is straight alpha in `0xAABBGGRR`.
- Layer, order, descending ground `sort_y` and stable frame ID place each draw
  among sprites before the HUD. A binary space partition splits translucent faces along triangle planes
  and draws the far side, coplanar faces in submission order, then the near side.
  Generated edges interpolate world positions, UV and straight RGBA.
  Extension 5 orders each draw independently. To straddle an actor use distinct
  order values or ground anchors.
- Optional extension 6 (`NexoraGetMeshFxSharedDepthV1` or `nx.getMeshFxSharedDepth`)
  sorts consecutive draws together when layer, order and ground anchor match exactly.
  Different atlas regions and textures are supported. Each cut piece retains its
  original material. An intervening sprite, different sorting group or mask
  breaks the group. Extensions 5, 6 and 7 replace the same frame. Use one per Update.
  This is geometric ordering without a GPU depth buffer.
- Groups or individual draws over 512 triangles use stable mean depth (Z minus camera Y). The same
  fallback applies within a partition at 24 levels, with a degenerate or edge-on
  plane, or after exhausting the group's split budget (one split per input
  triangle, pooled across the group). These cases can show approximate overlap.
  The output contains at most three times the input triangle count.
- The limit is 1,024 draws and 49,152 vertices total, in complete triangles.
  Existing frame limits (including 64 atlases and 100,000 instances) still apply.
  If adding the list would exceed the instance limit, the Player omits the entire list.
  Mesh batches retain indexed triangles. Adjacent sprite batches use GPU quad
  instancing in both standard and linear paths, even with the same texture.

To draw two intersecting effects on different atlases, use the same ground anchor
for both. Their vertices still use absolute XYZ coordinates. On older hosts this
example keeps the two effects in submission order.

```zig
fn submitPair(twod: nx.TwoDApiV1, a: nx.MeshFxDraw, b: nx.MeshFxDraw) bool {
    const api = nx.getMeshFxSharedDepth(twod) orelse (nx.getMeshFx(twod) orelse return false);
    var second = b;
    second.layer = a.layer;
    second.order = a.order;
    second.sort_y = a.sort_y;
    return api.replace(&.{ a, second });
}
```

### Posed geometry and materials

The standalone Player exposes optional extension 7 through `NexoraGetMeshFxInstancesV1`
and `nx.getMeshFxInstances(twod)`. It uses the same owner-thread gate, frame lifetime,
budgets, atomic replacement and shared ordering as extension 6. Old hosts return
unsupported. Existing descriptors for extensions 5 and 6 retain their original strides.

- Reuse one local triangle buffer in several descriptors. Each instance counts
  its vertices against the frame budget. The host transforms and copies geometry
  on the CPU before returning. No persistent mesh handle or release call is needed.
- Supply a positive uniform scale, nonzero XYZW quaternion and XYZ translation.
  Rotation follows scale. Translation follows rotation. C callers must initialize
  scale and quaternion W to one for identity. Zig supplies these defaults.
  `draw.sort_y` is the absolute ground anchor, independent of model size and height.
- Null normals select flat face shading by winding. For smooth shading supply three
  local floats per vertex in the same order. Set `normal_count` to the number of
  XYZ triples, or zero for null normals. Explicit normals must be finite and
  nonzero. A world direction toward the light enables diffuse vertex shading with
  an ambient floor in [0,1]. A zero direction preserves vertex colors. Alpha stays
  unchanged. `unlit` skips scene lights and shadows. `independent` breaks depth grouping.
- A positive emission intensity requires a bilinear atlas. Linear rendering uses
  the same region's red channel as the mask and multiplies by linear RGB and
  intensity. Enable the existing HD2D service and bloom separately for a halo.
  Standard rendering keeps the base texture and vertex shading. Both paths use
  straight-alpha blending without writing transparent fragments to a depth buffer.
- Mesh positions and poses apply to the current Update. HD2D global lights and
  bloom configuration retain their existing next-frame publication timing.
  Calculate hit centers and warning radii from the same gameplay snapshot as the
  meshes. No renderer callback changes collision or damage.

### Calibration without an authoring tool

[Zig geometry helpers](../../Bindings/Zig/mesh_fx.zig) write into caller-provided
storage. `Arc.write` generates a closed ring, sector or folded surface. `ribbon`
connects pairs of edge points with interpolated alpha. `Snapshot.submit` accepts
up to eight blade poses and 33 trail samples. The calibration below takes a
normalized simulation phase, an existing filtered atlas region and a world center.

```zig
fn calibration(twod: nx.TwoDApiV1, region: nx.mesh_fx.Region, center: [3]f32,
               phase: f32, reduced: bool) !bool {
    const api = nx.getMeshFxInstances(twod) orelse return false;
    var scratch = nx.mesh_fx.Calibration{};
    var sample = try scratch.sample(center, 3, phase);
    sample.reduced = reduced;
    sample.glow = true;
    return sample.submit(api, region, region);
}
```

The scratch object owns the sample until the next call. Copy the phase from simulation
time and hold it constant during pause. At phase 0.25 the centers lie three world units
above and below the anchor. At phase 1 both return to it. Change camera rotation, zoom
and actor size while checking the projected ground circle. The reduced variant keeps
the same boundary and positions while removing the trail, glow and extra folds.
Submit an empty list or omit submission after a scene change.

Pending native checks include `twod.mesh_fx` and `gameplay.zig_sprite_source_wire_layout`.
Compare standard and HD2D frames with meshes before and after an instanced actor,
cross-atlas clipping, HUD composition, pause, scene changes and reduced quality.
The sample is engine calibration geometry. Game-specific event wiring and art live
in the consuming project.
