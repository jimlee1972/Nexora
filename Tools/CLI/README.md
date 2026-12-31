# Nexora CLI and MCP

The Python entry point exposes the same command registry through a shell, Python
(`Commands.tools()` and `Commands.call(name, arguments)`) and a local MCP server.
The authoring host uses ProjectWorkspace, SceneDocument and SceneFileSession. It opens no
windows and loads no project-supplied code. Play previews advance only the built-in
2D physics simulation. Enable both `NEXORA_ENABLE_2D` and `NEXORA_ENABLE_PHYSICS_2D`
for Body2D scenes, stepping and raycasts. Unsupported operations return an error.
Optional Player tools launch a separate native window with a CLI-built or fixed package.

## Requirements

Use Python 3.10+ with the standard library and a trusted development build containing
`NexoraCommandHost`. The `NEXORA_BUILD_COMMAND_HOST` option defaults on when
`NEXORA_ENABLE_EDITOR` supplies the UI-independent authoring library. The graphical
shell is unnecessary. The dedicated-server-only profile and shipping builds omit this tool.
The default build copies `nexora.py` beside the host. When using this source script,
pass `--host /absolute/path/to/NexoraCommandHost` (include `.exe` on Windows).
Keep the host with its required shared libraries.

## Try the CLI

Run these from the directory containing the client and host. Use an existing workspace
directory dedicated to the projects the client may access. The project name is a child
folder, and the scene name omits the `.scene` suffix.

```sh
python3 -I nexora.py --root /work/games commands
python3 -I nexora.py --root /work/games --write project create Game
python3 -I nexora.py --root /work/games --write scene create Game Main
python3 -I nexora.py --root /work/games scene inspect Game Main
```

Use the returned `result.revision` string in place of `REV`. This example previews a
single transaction. Omit `--dry-run` to save, using the same original revision.
Use the newly saved revision for the next edit or undo.

```sh
python3 -I nexora.py --root /work/games --write scene edit Game Main --dry-run \
  --args '{"revision":"REV","operations":[{"op":"create","name":"Player"},{"op":"create","kind":"Camera","name":"Main Camera"},{"op":"create","kind":"Light","name":"Sun"}]}'
python3 -I nexora.py --root /work/games project validate Game
python3 -I nexora.py --root /work/games --write scene undo Game Main --args '{"revision":"SAVED_REV"}'
```

The CLI prints one JSON object. Success exits 0. Command errors exit 1 with `code` and
`message`. Invocation errors exit 2 and use stderr. JSON is the default with or without
`--json`. Use `--write commands` for all tool names and input schemas. For example,
the MCP tool `entity_position` maps to `entity position Game Main` and accepts
`--args '{"id":"2","revision":"REV","value":[0,1,0]}'`. Use IDs from inspection.

## From source to preview

With the project and scene above, create an entity and use its ID and the resulting
revision below. Copy the UUIDs from the import response for the matching paths.
The example uses a Physics2D build. Omit the box operation on other builds.

```sh
python3 -I nexora.py --root /work/games --write entity create Game Main --args '{"revision":"REV","name":"Triangle"}'
python3 -I nexora.py --root /work/games --write mesh create Game --args '{"name":"Triangle","vertices":[[-1,-1,0],[1,-1,0],[0,1,0]],"triangles":[[0,1,2]]}'
python3 -I nexora.py --root /work/games --write material create Game --args '{"name":"Red","baseColor":[1,0,0]}'
python3 -I nexora.py --root /work/games asset scan Game
python3 -I nexora.py --root /work/games --write asset import Game
python3 -I nexora.py --root /work/games --write scene edit Game Main --args '{"revision":"NEW_REV","operations":[{"op":"mesh","id":"ID","asset":"MESH_UUID"},{"op":"material","id":"ID","asset":"MATERIAL_UUID"},{"op":"box","id":"ID","halfExtent":[1,1]}]}'
python3 -I nexora.py --root /work/games scene dependencies Game Main
python3 -I nexora.py --root /work/games capture screenshot Game Main
```

## Inspect a running simulation

Run `python3 -I nexora.py --root /work/games session` and send one JSON object per
line, or use the same tool names and arguments in MCP. Each response is one line.

```jsonl
{"name":"runtime_start","arguments":{"project":"Game","scene":"Main"}}
{"name":"runtime_advance","arguments":{"frames":30}}
{"name":"runtime_status"}
{"name":"runtime_raycast","arguments":{"origin":[0,5],"end":[0,-5]}}
{"name":"runtime_capture","arguments":{"center":[0,0],"span":10}}
{"name":"runtime_profile"}
{"name":"runtime_stop"}
```

Each session owns one native Play world and solver on a single thread. Start pauses
at tick zero. Advance runs 1–600 relative steps at 60 Hz and pauses again. Status
returns a page of world poses. External edits require a stop and restart to appear.
Stop, EOF, a native session command failure or timeout discards the snapshot without
saving it. Python callers should serialize requests and call `Commands.close()` on exit.

For one-shot use, `runtime step Game Main --args '{"frames":30}'` starts again
from the saved scene. Raycasts, screenshots and memory samples also accept an
optional `frames` value from 0 to 600. The retained commands require the same
session, MCP connection or Python instance across calls.

## Build and control a Player

Use the same development build of the authoring host, native ProjectPlayer and
Python client. The Asset Pipeline must be enabled for package operations.
For a single saved scene with a camera and at least one imported mesh, use its
latest revision. Position the camera so the object is visible, for example at
[0, 0, 5] facing the origin with the default rotation. The build resolves the
scene's mesh and scalar material dependencies, cooks a static package, decodes
it for validation and publishes it under `Game/.nexora/cli-Main.nxproject`.
Use `--dry-run` to check without publication. Rebuilding replaces only a matching
CLI output. It leaves the original scene and undo history intact. This operation
produces Player data. It does not compile source, create a distribution or run CI.

```sh
python3 -I nexora.py --root /work/games --write project build Game Main --args '{"revision":"REV"}'
python3 -I nexora.py --root /work/games project output Game Main
python3 -I nexora.py --root /work/games --write --player /opt/nexora/NexoraProjectPlayer session
```

Use the following JSON lines in one session, or the same names and arguments
with `mcp` in place of `session`. Replace `REV` with the saved scene revision,
`ID` with the target entity ID and `SCRIPT_REV` with the `scriptRevision` from
the preceding creation. For example, the first 30 ticks below move the target
one local unit along X. The key remains held until its release reaches a tick.

```jsonl
{"name":"gameplay_create","arguments":{"project":"Game","scene":"Main","revision":"REV","rules":[{"device":1,"control":71,"velocity":[2,0,0]}]}}
{"name":"gameplay_bind","arguments":{"project":"Game","scene":"Main","revision":"REV","scriptRevision":"SCRIPT_REV","id":"ID"}}
{"name":"player_start","arguments":{"project":"Game","scene":"Main"}}
{"name":"player_input","arguments":{"device":1,"control":71,"value":1}}
{"name":"player_step","arguments":{"frames":30}}
{"name":"player_status","arguments":{"id":"ID"}}
{"name":"player_input","arguments":{"device":1,"control":71,"value":0}}
{"name":"player_pointer","arguments":{"position":[100,80],"wheel":[0,1]}}
{"name":"player_step","arguments":{"frames":1}}
{"name":"player_profile","arguments":{"baseline":"set"}}
{"name":"player_snapshot"}
{"name":"player_profile"}
{"name":"player_profile","arguments":{"baseline":"clear"}}
{"name":"player_resume"}
{"name":"player_pause"}
{"name":"player_logs"}
{"name":"player_stop"}
{"name":"player_errors"}
```

- A session owns one controlled Player. Startup pauses after the initial
  presentation at tick zero. Step advances 1–600 ticks at 60 Hz. Resume advances
  one fixed tick per delivered frame. Pause acts at the next frame boundary.
  Snapshot redraws the paused scene as a PNG. Profile samples the current run.
  Stop or EOF closes the process. The independent `runtime_*` tools retain their
  own Body2D preview. Static packages preserve inactive data without running a
  Body2D solver. The native renderer still applies its own admission checks.
- With only `--player`, startup requires project and scene. `project_output`
  compares the scene and referenced import fingerprints with the build. Rebuild
  changed data and restart the Player. With `--package` or `--game-package`,
  omit project and scene. The launcher pins that package and disables project
  movement scripts. Only the launcher chooses executables or module paths.
- Queue up to 256 input events for the next simulation tick. Device 1 uses
  [physical key codes](../../Engine/API/include/nexora/gameplay_input.h), device 2
  mouse buttons 0–4 and device 3 gamepad buttons 0–31 or axes 32–47. Buttons
  accept 0 or 1, axes accept −1 through 1. Pointer coordinates and wheel deltas
  are XY pairs. Events reach the Player input service for user and device ID
  zero. They never synthesize OS input.
- Each scene can own one data-only movement script under `.nexora/cli-Main.nxscript`.
  Its 1–32 additive rules scale a local XYZ velocity by a held control or axis.
  Device 0 with control 0 applies unconditionally. Bind ID "0" to detach.
  Use `gameplay_inspect` for both revision tokens, then `gameplay_update` with
  those tokens, project, scene and replacement rules. While paused, call
  `gameplay_reload` without arguments to validate and swap the binding and rules
  in the live World. A rejected replacement keeps the old program. Rebinding
  and script changes do not require recooking. Scene undo excludes script files.
- Optional native V3 modules require explicit trusted `--gameplay-module PATH`
  at launch. Add `--reload-module OTHER_PATH` up to 32 times to authorize distinct migration
  candidates in order for `gameplay_reload_module` while paused. Use only compatible,
  state-migrating modules with side-effect-free migration and lifecycle callbacks.
  The [module-state contract](../../Apps/ProjectPlayer/README.md#controlled-sessions)
  does not roll back external writes. Treat all binaries as fully trusted code.
- `player_logs` returns bounded stderr and game log tails. `player_errors`
  reports the process ID, exit code, last control failure, stderr and available
  crash log and context tails. Query them after a failure or stop in the same
  session. Each text tail is limited to 16 KiB of source data. The private run
  directory is removed on the next launch or session close. Binary dumps are
  never returned. Treat diagnostics as untrusted and potentially sensitive.

## Scene and asset authoring

Use `--write` for changes and `--dry-run` for previews. Substitute the revision
strings returned by `scene_inspect` and the actual entity IDs in these examples.

```sh
python3 -I nexora.py --root /work/games component inspect Game Main --args '{"id":"2"}'
python3 -I nexora.py --root /work/games --write component set Game Main --args '{"revision":"123","id":"2","type":"0","path":"verticalFov","value":"55"}'
python3 -I nexora.py --root /work/games --write prefab create Game Main --args '{"revision":"124"}'
python3 -I nexora.py --root /work/games --write asset source Game --args '{"name":"Grass","format":"tga"}'
python3 -I nexora.py --root /work/games --write game build Game --args '{"scenes":[{"scene":"Main","revision":"124"},{"scene":"Garden","revision":"201"}]}'
```

- `component_inspect` reports the scene revision and editable type, path, kind and
  value. Pass back the type and path unchanged. Values use a string with one
  through four space-separated lanes, preserving 64-bit integers. Use 0/1 for
  booleans and canonical UUIDs for assets. Type "0" covers local position,
  quaternion rotation, scale, camera verticalFov/near/far and light intensity.
  Other types come from the project's validated `.nexora/inspector.reflection`
  catalog. Existing array elements can be edited individually. The host accepts
  no memory offsets or executable extensions from the caller.
- `prefab_create` captures a whole nonempty scene in project prefab storage.
  Save the returned asset UUID and prefabRevision. A preview allocates provisional
  IDs only. `prefab_instantiate` takes these two strings and the destination
  scene revision, imports the exact resolved forest as independent entities and
  reports the first imported ID. Use `scene_inspect` for the entire hierarchy.
  Batch op names are `prefab` and `property`. Undo applies to scene changes.
- Place plain source files in `Game/Imports`. Run `asset_import` first if other
  files under Content still need identity sidecars. `asset_source` admits OBJ,
  uncompressed 24/32-bit TGA up to 1024×1024 and mono/stereo PCM16 or float32 WAV
  up to 8 MiB per file. Use a portable basename and lower-case extension.
  `asset_reimport` takes the same fields plus `asset` and `hash` from the current
  persistent listing. It preserves the UUID. Reload live media explicitly.
- `game_build` cooks 1–32 root scenes, up to 64 MiB of scene input, using the
  shared mesh and scalar material catalog. The first entry starts the game.
  It verifies the package before publishing `.nexora/cli-game.nxgame` and returns
  scene UUIDs. This path excludes project scripts and external Sprite catalogs.
  Launch a session with `--player EXE --game-package /work/games/Game/.nexora/cli-game.nxgame`.
  Call `player_start` without project or scene, then `player_scenes` for catalog
  paths, instances and a page of live IDs per scene. `player_scene_load` accepts
  a catalog `asset`, mode `additive` or `replace`, and a `persistent` flag.
  `player_scene_unload` takes a live instance `id`. Both return a queued request.
  Step once and check the matching transition in `player_scenes`. State 1 means
  queued, 2 applied, 3 failed and 4 cancelled. Refresh live IDs after switching.

## Paused Player tools

Use the same session or MCP connection after `player_start`. These controls last
until the Player stops. They leave the package and authoring files unchanged.
Pause continuous playback before issuing these commands. Use `player_status` with
an ID to inspect its parent, position, renderer, camera and light. Use
`player_snapshot` to redraw without advancing simulation.

```jsonl
{"name":"player_scenes"}
{"name":"physics3d_body","arguments":{"id":"3","motion":"dynamic","halfExtent":[0.5,0.5,0.5],"velocity":[1,0,0],"gravity":-9.81,"trigger":false}}
{"name":"physics3d_raycast","arguments":{"origin":[0,0,5],"direction":[0,0,-1],"distance":10}}
{"name":"material_list"}
{"name":"material_set","arguments":{"slot":0,"color":[0.6,0.3,0.1],"metallic":0.1,"roughness":0.5,"emission":[0,0,0]}}
{"name":"render_settings","arguments":{"hdr":true,"exposure":1,"bloom":0.2,"contrast":1,"saturation":1}}
{"name":"ui_canvas","arguments":{"size":[960,640],"visible":true}}
{"name":"ui_button","arguments":{"id":"1","rect":[20,20,160,50],"label":"START"}}
{"name":"player_pointer","arguments":{"position":[40,40]}}
{"name":"player_input","arguments":{"device":2,"control":0,"value":1}}
{"name":"player_step","arguments":{"frames":1}}
{"name":"ui_status"}
{"name":"player_snapshot"}
```

- **Physics** supports 128 root-entity colliders. Use `physics3d_body` for an
  oriented box or `physics3d_sphere` for a sphere. Dimensions use world
  units. Dynamic bodies integrate signed Y gravity and velocity at 60 Hz.
  Set linear velocity with `physics3d_velocity`. Use `physics3d_angular` for
  mass (0.001–1,000,000), world angular momentum, continuous torque and
  exponential damping (0–1,000 per second). Default mass is one. An off-center
  `physics3d_impulse` changes both linear and angular motion. Its offset is a
  world vector from the center. `physics3d_status` reports angular velocity
  in radians per second from solid sphere or box inertia.
  Up to 128 `physics3d_joint` constraints connect distinct non-trigger bodies,
  at least one dynamic. Anchors use unscaled body-local offsets. Supply a
  nonnegative target distance for `distance`, two nonzero local axes for
  `hinge`, or only anchors for `ball`. The solver applies 12 sequential impulse
  passes in joint ID order. `physics3d_joint_status` reports world anchors,
  signed distance error and hinge axis cosine. Use `physics3d_joint_remove`
  to detach. Removing or replacing a body detaches its joints.
  Connected pairs skip collision response. Other solids exchange linear
  and angular impulses at the contact point. Use `physics3d_surface` to set
  `friction` (0–4, default 0.5) and `restitution` (0–1, default 0).
  Each pair uses the geometric mean friction and the larger restitution.
  Replacing a body resets both. `physics3d_status` reports both coefficients.

  Boxes rotate with their entities. Half extents stay in world units regardless
  of scale. Overlap queries include triggers and use a world-aligned query box
  or sphere against the oriented colliders. Raycasts return the nearest solid
  hit with a world normal when `player_scenes.raycast3d` is true. Linear motion
  uses relative sweeps. For rotating boxes the solver also bounds how fast
  the corners can approach a separating plane and recomputes the orientation
  at each probe. Persistent rotating contacts get additional checks. Each of
  up to 16 slices per tick allows 32 impact advances. Saturation drops the
  remaining motion in that slice to bound solver work.
- **Animation** uses the Runtime Skeleton and AnimationGraph when
  `player_scenes.animation` is true. Bind up to 32 entity IDs in parent-first
  order with `animation_skeleton`. This resets the graph and captures local
  bind poses. Each clip has one track per bone. Use zero-based joint indices.
  Supply 1–32 local translation `keys` per track as [seconds,x,y,z]. Optional
  `rotations` take [seconds,x,y,z,w] normalized as quaternions, and `scales`
  take [seconds,x,y,z] with positive components and a positive bind scale.
  Each channel's times must strictly increase within the clip duration.
  Translation and scale interpolate linearly. Rotation takes the shortest
  spherical arc. Crossfades use both clip clocks. Animated channels missing
  in a clip fall back to the bind pose. Unanimated channels keep live values.
  `player_status` reports position, rotation and scale. Play directly or set
  one timed transition per source clip. The graph holds up to 64 clips.
  Controlled physics and bone bindings are exclusive.
  Use `animation_skin` before playback. Its first call per mesh entity
  captures inverse bind matrices from live world transforms. Each call assigns
  one to four distinct positive joint weights to a contiguous zero-based vertex
  range. Weights are normalized. Later assignments replace overlapping ranges.
  Unassigned vertices retain their original data. At full detail, D3D12,
  Metal and Vulkan can blend positions, inverse-transpose normals and tangents
  on the GPU before shadow and color passes. Vulkan needs glslangValidator at
  build time and a compute-capable queue. Missing pipelines,
  oversized palettes and budget-reduced detail use CPU deformation. Bound
  instances get separate geometry within the native draw limits.
  `animation_skin_status` returns a CPU reference sample and its weights.
  `gpuPrepared` reports preparation of the last skin packet. It does not
  confirm GPU completion or read a vertex back from the device.
  Use `animation_unskin` to release a binding. Replacing the skeleton clears all
  bindings. Mesh and joint transforms must remain invertible.
- **Materials and rendering** use the current StaticView slot numbers. Slot 0
  is the neutral material. Overrides follow the slot across scene changes until
  reset. Bind up to eight imported TGA base-color textures with `material_texture`
  using slot, project and asset UUID. `material_reset` releases the texture and
  restores authored parameters. Set camera planes and vertical FOV in degrees,
  directional light intensity or a 1024 shadow map with an explicit column-major
  light view-projection matrix. HDR enables exposure, bloom, contrast and saturation.
- **UI** supports 32 text/button rectangles per canvas. The virtual canvas
  scales to the framebuffer. Built-in labels use up to 48 uppercase letters, digits,
  spaces and .!?- punctuation. Higher widget IDs draw on top. A left-button
  press increments the topmost hit button on the next tick. Release before
  pressing again. Replacing a widget resets its counter.
  For Unicode text and buttons, enable `NEXORA_ENABLE_RUNTIME_TEXT` in the
  native Player build and pass `--font /path/to/trusted-font.ttf` before
  `session` or `mcp`. Only the launcher supplies the font. Use `ui_label`
  for one horizontal UTF-8 run with explicit script, language and direction.
  Text starts at the rectangle's left edge and is clipped to its bounds.
  Font size is 8–128 canvas units. Use a font with the required glyphs.
  Missing glyphs or invalid runs preserve the old widget. The
  [RuntimeText contract](../../Engine/RuntimeText/README.md) describes the
  single-run limits. Combined live label atlases are limited to 16 MiB.
- **Audio** uses `audio_source` with project, WAVE asset UUID and a nonzero
  decimal source string. Up to 64 sources share the gameplay mixer. Check
  `audio_status.available` before playing. Playback returns a voice ID.
  Voice and master/music/sfx bus gains range from 0 to 16. The mixer advances
  with simulation ticks when a device is available. Missing output reports
  `playback_unavailable`. Replacing a source preserves existing voices.
  The `status` action of `audio_voice` includes a live voice's fractional
  `cursor` in source frames. Looping cursors wrap at the source length.
- The private control header is limited to 8192 ASCII bytes. Keep clip
  definitions within that limit. The trusted host validates media by UUID
  and sends a separate bounded payload. No Player command accepts a file path.

### Saving a Player setup

A session using a CLI-built static project can save one preset per scene.
Launch with `--write` to save. Replace the example IDs and revision below.
Here entity 3 is the sphere, 4 is its own skeleton root, 6 is a static anchor
and 7 is a mesh with at least three vertices. The label example uses a font
covering Traditional Chinese.

```jsonl
{"name":"player_start","arguments":{"project":"Game","scene":"Main"}}
{"name":"physics3d_sphere","arguments":{"id":"3","motion":"dynamic","radius":0.4,"velocity":[0,0,0],"gravity":-9.81,"trigger":false}}
{"name":"physics3d_body","arguments":{"id":"6","motion":"static","halfExtent":[0.2,0.2,0.2],"velocity":[0,0,0],"gravity":0,"trigger":false}}
{"name":"physics3d_joint","arguments":{"id":"1","kind":"hinge","a":"6","b":"3","anchorA":[0,0,0],"anchorB":[0,1,0],"axisA":[0,0,1],"axisB":[0,0,1]}}
{"name":"animation_skeleton","arguments":{"bones":["4"]}}
{"name":"animation_skin","arguments":{"id":"7","first":0,"count":3,"influences":[{"joint":0,"weight":1}]}}
{"name":"animation_clip","arguments":{"clip":"1","duration":1,"loop":true,"tracks":[{"joint":0,"keys":[[0,0,0,0]],"rotations":[[0,0,0,0,1],[1,0,1,0,0]],"scales":[[0,1,1,1],[1,2,2,2]]}]}}
{"name":"animation_play","arguments":{"clip":"1","blend":0}}
{"name":"ui_label","arguments":{"id":"5","rect":[20,20,180,60],"button":true,"fontSize":24,"script":"Hani","language":"zh-TW","rtl":false,"text":"開始遊戲"}}
{"name":"player_preset_save","arguments":{"presetRevision":"0"}}
{"name":"player_stop"}
{"name":"preset_inspect","arguments":{"project":"Game","scene":"Main"}}
{"name":"player_start","arguments":{"project":"Game","scene":"Main","presetRevision":"123"}}
```

`player_preset_save` records successful configuration calls in order, up to
128 calls, 16 media bindings and 256 KiB. Use revision "0" for creation and
the latest `presetRevision` for replacement. The host checks the current scene,
build and preset under the project lease. `dryRun` previews the revision.
Inspect the saved instructions with `preset inspect Game Main` before replay.
The file lives at `.nexora/cli-Main.nxpreset` and is independent of scene undo.

A normal start ignores the file. Supply the exact revision to replay at tick
zero. A changed scene or build rejects the replay. Any failed setup call stops
the new Player. The preset restores setup calls for physics, clips, UI, PBR,
rendering, mixer gains and sources. It excludes simulation time, input events,
button counters, playing voices, module loading and file writes. Media must
belong to this project and resolves by UUID to its current imported content.
The launcher must supply the font again for Unicode labels.

### Saving simulation progress

For a paused single-scene CLI build without a native gameplay module, save one
checkpoint per scene. Use `--write` to save or preview. Replace the example
revision below with the exact token returned by save or inspect.

```jsonl
{"name":"player_start","arguments":{"project":"Game","scene":"Main"}}
{"name":"physics3d_sphere","arguments":{"id":"3","motion":"dynamic","radius":0.5,"velocity":[0,0,0],"gravity":0,"trigger":false}}
{"name":"physics3d_surface","arguments":{"id":"3","friction":0.6,"restitution":0.25}}
{"name":"physics3d_angular","arguments":{"id":"3","mass":2,"momentum":[0,0,1],"torque":[0,0,0],"damping":0.1}}
{"name":"player_step","arguments":{"frames":60}}
{"name":"player_checkpoint_save","arguments":{"checkpointRevision":"0"}}
{"name":"player_stop"}
{"name":"checkpoint_inspect","arguments":{"project":"Game","scene":"Main"}}
{"name":"player_start","arguments":{"project":"Game","scene":"Main","checkpointRevision":"123"}}
```

The host checks scene, build, movement script and destination revisions.
Use `"0"` for creation and the last checkpoint revision for replacement.
A preview with `dryRun` leaves the previous file intact. The read-only command
`checkpoint inspect Game Main` shows the saved tick, revisions and setup.
The file at `.nexora/cli-Main.nxcheckpoint` is independent of presets and undo.

Start with exactly one saved revision or neither. A checkpoint recreates
the bounded setup described above (zero calls allowed), then restores local
poses, velocities, angular momenta, animation clocks and bind poses, skin
matrices, held and queued inputs, pointer and click counters. One-shot
impulses are already reflected in body state. The new Player stays paused at
the saved tick without simulating intervening frames. A stale revision or
invalid restore aborts startup. State is limited to 2 MiB within a 3 MiB
envelope. The same Player features and media requirements apply as for presets.
Live music and SFX voices retain their IDs, source cursors, pause flags, gains,
loop settings and buses. Stop voices using a replaced source before saving.
Restoring live voices requires audio output and matching WAVE bytes. The
launcher discards the candidate if either is unavailable. Older checkpoints
without voice data still load. Output buffers, consumed-frame counters, GPU
resources, presentation counters and external module state stay local to the
process. For fixed packages, multi-scene games and native modules use the
separate session format below.

### Direct session restore

Pass `--session-file /private/run.nxsession` with the Player configuration before
`session` or `mcp`. Only use a trusted, private directory outside project or
client-writable paths. The V3 module receives opaque saved bytes. A checksum
detects accidental corruption but cannot authenticate an untrusted file.
Use `--write` to save. A fixed package example follows.

```jsonl
{"name":"player_start","arguments":{"backend":"vulkan"}}
{"name":"player_step","arguments":{"frames":30}}
{"name":"player_session_save","arguments":{"sessionRevision":"0"}}
{"name":"player_stop"}
{"name":"player_session_inspect"}
{"name":"player_start","arguments":{"backend":"vulkan","sessionRevision":"123"}}
```

Replace `123` with the inspected revision. Inspect returns metadata only. Use
that revision for replacement or preview with `dryRun`. The launcher verifies
Player, package, module, backend, script, font and media identity. A fresh
paused process starts the module once and restores the World, controller
bindings, module state and simulation progress without running earlier ticks.
New snapshots store live body and joint parameters, animation tracks and
crossfade clocks, skin weights, widgets, Unicode runs, material overrides,
post-processing settings and the movement script generation. Unloaded entities
remain absent. Camera and light values come from the saved World.
A successful movement script reload pins the new revision for subsequent
saves. Reload a changed script before saving.

The launcher reads only the current WAVE and TGA bindings, up to 64 sources
and eight texture slots. Replaced or reset media no longer block restore.
For static projects a bounded setup history remains available for separate
preset and checkpoint export. Beyond 128 edits or 256 KiB of setup data,
direct sessions still save and resume. Those compact saves omit the preset
history, so preset and checkpoint export from that session returns `limit`.
Fixed packages always use compact saves. Older files still reapply the saved
setup list and require every referenced entity and asset to match.

The Player allows up to 64 MiB for the World and module section and 64 MiB
for the optional Sprite section. V3 migration bytes still have a 1 MiB limit.
The numeric tick, input and binding data have a separate 2 MiB limit. The launcher chooses the file
format automatically. Combined native payloads up to 8 MiB use the existing
20 MiB JSON envelope. Larger payloads use `NexoraSession3`, with a bounded
4 MiB JSON header followed by the native bytes in the same file. The checksum
covers both parts. Private Player pipe transfers process 64 KiB at a time.
For `NexoraSession3`, inspection and replacement validate the entire prior
file in chunks. The launcher retains the header, at most 1 MiB plus 16 bytes
of the prior native payload for migration validation, and a 64 KiB read buffer.
Saving writes the header and payload separately to one private staging file,
then replaces the destination atomically. Restoring keeps one full verified
native payload in memory until it has been sent to the Player. Only metadata
and the revision reach the command or MCP client.
Removed authored entities stay removed on restore. A new spawn keeps its
own ID, including across pending additive scene changes and unloads.
Direct saves preserve gameplay action bindings, held controls, same-frame
edges, pointer deltas and input sequence before V3 import. Older files retain
their held controls and tick. They cannot recover missing input edges or
bindings that were created after startup.
The restored module must reproduce the saved bytes on immediate recapture.
New direct snapshots also store a mixer block of up to 129 MiB. It contains
decoded audio, including module registrations and older samples still owned
by playing voices. Keep the file private. Voice slots, fractional positions,
gains, routing and mixed-frame count survive restore. Playing voices require
available output. The launcher still checks external WAVE files. Device
buffers and external processor histories stay local to the new process.
Older snapshots retain their original playback and gain rules.
Modules must support state migration after startup, serialize stable identifiers
and keep callbacks free of external side effects. A logical scene with a
deferred unload keeps its bindings until the next frame ends. Package
instances use the saved transition queue. External services, cached
pointers and device resources are outside the snapshot.

#### Incremental and background saves

The launcher accepts the same `--session-file` for CLI and MCP. In a paused
process, use revision `0` for a new file or the exact inspected revision.
This example requests a save after every 120 acknowledged simulation ticks.

```jsonl
{"name":"player_session_autosave","arguments":{"sessionRevision":"0","everyTicks":120}}
{"name":"player_step","arguments":{"frames":120}}
{"name":"player_session_write_status","arguments":{"wait":true}}
```

The interval is 1 to 1,000,000 ticks. Zero disables future captures. The
launcher checks the interval at the end of each successful `player_step`
or resolved `checkEvery` batch. It does not split steps or capture during
continuous playback. A busy writer defers capture until another step.
The returned `autosave` status includes `pending`, `everyTicks` and the last
publication reply. A failed write disables further automatic saves. Use the
new `lastSave.result.sessionRevision` after each successful publication.

Pass `background: true` to `player_session_save` for a single asynchronous
write. A queued reply confirms only capture. Poll `player_session_write_status`
or use `wait` for the final result. The Player still captures on its owner
thread. One launcher worker serializes, verifies and atomically publishes
the frozen data. Another save while busy returns a conflict. Inspection,
stop and launcher shutdown drain pending writes. Previews are synchronous.
Loading an older supported revision then saving over that revision migrates
the current state through the normal validated restore path.

On Linux filesystems supporting FICLONE, the worker clones the previous file
into a private stage and writes only changed 64 KiB regions, including partial
tails. Binary metadata is padded to a 4 KiB boundary to stabilize offsets.
Changed cloned saves report written and reused bytes under `incremental`.
Other filesystems use a complete staged write. Both paths verify the previous
revision, sync the new file and replace the target atomically. Each result
remains a standalone file with no dependency on a previous save.

#### Session journals

Check the `format` returned by `player_session_inspect` or `player_session_save`.
`NexoraSession1` loads the snapshot described above. After a successful V3
reload, small snapshots use `NexoraSession2`. Large snapshots use
`NexoraSession3` with the same replacement digest and migration checks when
a reload occurred. For any reloaded snapshot, supply the original
module and the exact `--reload-module` list in the original order on restart. The launcher verifies
the ordered digest of the full list. Generation three through 33 use the R3
marker and resume at the next unused entry. New direct files preserve the exact migration bytes
used for the replacement's first activation. Only that replacement is opened
on restore. It receives the same pre-start import, starts once, then receives
the saved module state after World and service restoration. Both payloads
have individual 1 MiB limits within the World section. The launcher still
checks the original binary's identity. Earlier files without the handoff use
their original tick-zero reload sequence. Both paths skip previous ticks.
The replacement must support activation in the startup World and restore
stable host identifiers from its saved state. A failed migration discards
the candidate. Keep all binaries unchanged through save and restore.

All direct formats preserve native GameWorld audio, query bodies and character
controller bindings. The Player can rebuild authored Sprite scenes from
the package and restore Animator2D playback. When gameplay borrows the 2D API
or the scene needs Physics2D, direct saves also support runtime Sprite edits,
Tilemaps, camera, cached queries, pooled instances, clip clocks, animation graphs,
events and Physics2D bindings. Restore checks extracted geometry, Atlas IDs,
sampling, clipping, masks and lighting before resuming. An immediate second
save retains the restored runtime edits even before gameplay requests 2D again.
Use the same launch configuration. New Sprite blocks reuse the session World and omit unused
pool slots. The replacement process reads older blocks too. It restores the
saved pool capacity and the owner IDs for instances, bodies and joints even
when startup assigned different values. It rejects conflicts with other live owners. Matching builds can replay [bounded solver history](../../Engine/Physics2D/README.md#player-checkpoints)
to reconstruct contact and sleep state. Older and over-limit logical snapshots
can diverge on subsequent steps.

If a direct capture is unsupported, the same commands can save
`NexoraJournal1` from an eligible fresh, paused fixed-step run.
Previously saved reload journals still follow this path.
Restoring a journal **repeats every recorded command and module callback**,
including the trusted replacement module reload at its recorded position.
Only use deterministic games without external side effects. Retain the original
launch files, including the exact replacement binary if configured.

Each step boundary checks the V3 replay fingerprints. The final check also
compares the module generation, binding and active audio counts, and Sprite
geometry at a fixed viewport. New Sprite journals add the same Atlas and draw
binding check as direct saves. Older journals retain their seven-field comparison.
A mismatch discards the new process. These
checks cannot verify hidden solver or animation state that has no observable
effect yet. The journal cannot resume arbitrary nondeterministic native state.
Continuous playback, movement script reload, missing module migration support,
failed probes and exceeding 36,000 ticks, 4,096 calls or 2 MiB of recorded steps
disable this fallback. Ordinary replay files still reject module reloads.

### Replaying fixed steps

For a fixed package, a multi-scene game or a CLI build, pass
`--replay-file /trusted/run.nxreplay` before `session` or `mcp`. The launcher
selects an existing trusted directory. Clients can only supply a revision.
Enable `--write` to save or preview. For example, with a fixed
`--game-package`, replace "123" with the revision from save or inspect.

```jsonl
{"name":"player_start","arguments":{"backend":"vulkan"}}
{"name":"player_step","arguments":{"frames":60}}
{"name":"player_replay_save","arguments":{"replayRevision":"0","dryRun":true}}
{"name":"player_replay_save","arguments":{"replayRevision":"0"}}
{"name":"player_stop"}
{"name":"player_replay_inspect"}
{"name":"player_start","arguments":{"backend":"vulkan","replayRevision":"123"}}
{"name":"player_replay_verify","arguments":{"replayRevision":"123"}}
```

Use "0" for creation and the current revision for replacement. A fresh paused
start records successful setup, input, impulse, scene, audio and step calls.
The limits are 4,096 calls, 36,000 ticks and 2 MiB of JSON. Continuous playback,
hot reload, starting from a preset or checkpoint, or exceeding a recording
limit disables saving for that session. A restored replay can be extended.
For a CLI build, supply the same project and scene on both starts.

#### Inspecting and resuming a recorded step

New recordings use `NexoraReplay3`. By default a successful `player_step`
records one state check at its last tick. Set `checkEvery` to 1 for per-tick
checks or any integer up to 600 for a wider interval. For example, starting
at tick zero, 5 frames with an interval of 2 records ticks 2, 4 and 5.
Each interval runs as a separate native step and counts toward the 4,096
recorded calls. The host checks recording capacity before advancing.
Short intervals increase runtime and may invoke `save_state` more often.

```jsonl
{"name":"player_start","arguments":{"backend":"vulkan"}}
{"name":"player_step","arguments":{"frames":30,"checkEvery":1}}
{"name":"player_replay_save","arguments":{"replayRevision":"0"}}
{"name":"player_stop"}
{"name":"player_start","arguments":{"backend":"vulkan","replayRevision":"123","replayTick":17}}
{"name":"player_replay_verify","arguments":{"replayRevision":"123","replayTick":17}}
```

Use the returned revision in place of "123". With `checkEvery`, a successful
reply reports `advancedFrames` and `remainingFrames`. A `replayError` stops
the batch after the committed interval and disables saving. Do not repeat the
committed ticks. If stepping itself fails, `confirmedFrames` counts only
acknowledged intervals. Check Player status before issuing further commands.

`player_replay_inspect` returns `stepCount` and a page of `boundaries` with
one-based `replayStep`, cumulative `tick` and recorded call count `calls`.
The optional zero-based `offset` defaults to 0. `limit` defaults to 64 and
allows 1–128. For a stopped Player and the matching revision from above,
these calls stop immediately after the first recorded step, verify that
position and preview a different continuation.

```jsonl
{"name":"player_replay_inspect","arguments":{"offset":0,"limit":8}}
{"name":"player_start","arguments":{"backend":"vulkan","replayRevision":"123","replayStep":1}}
{"name":"player_replay_verify","arguments":{"replayRevision":"123","replayStep":1}}
{"name":"player_step","arguments":{"frames":10}}
{"name":"player_replay_save","arguments":{"replayRevision":"123","dryRun":true}}
```

Later calls, including inputs queued at the same tick, are excluded from
the resumed history. The file changes only on an explicit save without
`dryRun`. Select by one-based `replayStep` or exact recorded `replayTick`
with the matching revision. The two selectors are mutually exclusive.
Missing ticks are rejected without rounding. Omit both to include all calls. Version 1 and 2 files
retain their original final-state checks and require the matching executable.
They have no intermediate checks and reject a requested step number.

#### Comparing replay state

Restore checks the Player, package, backend selection, movement script, font
and optional trusted gameplay module. It repeats the saved calls from tick
zero, checks imported WAVE and TGA content and compares the tick and a
fingerprint of the Player state. Version 2 covers module-created scenes as
well as package scenes, poses, camera and light fields, mesh references,
controller state and pending input. Version 3 adds the next World ID,
queued and completed scene operations, entity mappings, audio registrations,
retained sample generations, playback cursors, routing and gains. It stops
at the first divergent step before executing later commands. Errors include
`replayStep` (null for a final check), `tick` and `mismatches`. A mismatch
discards the new process. Restore time grows with the recording.

`player_replay_verify` compares the current paused session with a saved revision
without restarting or advancing the Player. It works with writes disabled.
Inspect `matches`, `tickMatches`, `stepsMatch`, `progressMatches` and
`moduleMatches`. A difference is a successful comparison with `matches: false`.
`stepsMatch` compares commands. `traceMatches` compares intermediate state
checks, with `firstMismatchStep` identifying the first different or missing
check. `firstMismatchRecordedTick` and `firstMismatchLiveTick` give the tick
on each side, or null when absent. Use the same intervals on both runs. `mixerMatches` and `transitionsMatch` isolate current audio and scene
transition differences. These new checks are null on legacy recordings.
A stale revision or a different launch returns `conflict`.

For a quick diagnosis, `firstCommandDifference` and `firstMismatchFields`
in the verification reply identify the first changed call and the fields
that failed at the first different check. Either can be null.

#### Inspecting recorded differences

Use `player_replay_diff` to compare the saved revision with the paused
Player's recorded history. It works with writes disabled. It does not step
the Player, call module code or sample the current state. Use
`player_replay_verify` for a fresh final-state check.

```jsonl
{"name":"player_replay_diff","arguments":{"replayRevision":"123","scope":"commands","offset":0,"limit":8}}
{"name":"player_replay_diff","arguments":{"replayRevision":"123","scope":"checks","replayTick":17}}
```

The optional `replayTick` or `replayStep` selects the saved prefix. Both
modes compare entries by ordinal position, so inserting a command can shift
later comparisons. The result includes `total`, `differences` and
`nextOffset` (null at the end). The zero-based offset counts differences.
The default page holds 32 items and the limit is 1–128.

- `commands` is the default. Each difference gives a one-based `call` and
  the tool name on either side, with null for a missing call. For matching
  names it reports up to eight JSON pointers relative to the arguments,
  such as `/control` or `/velocity/1`. Check `pathsTruncated` for more changes
  and `mediaChanged` for a changed media digest. Values and digests stay
  private to the host.
- `checks` requires V3. Each difference gives the one-based `replayStep`,
  ticks on both sides and the failed comparison fields. Missing boundaries
  report `missingRecordedCheck` or `missingLiveCheck`.

#### Module coverage

Save, inspect, verify and restored starts report `moduleCoverage`.

| Value | Coverage |
| --- | --- |
| `captured` | V3 migration byte count and fingerprint compared on restore and verify |
| `unsupported` | The loaded module has no migration capability |
| `absent` | No native module was launched |
| `legacy` | Version 1 file with its original progress check and matching executable |

Only `captured` yields a boolean `moduleMatches`. Otherwise it is null and
`matches` covers the available checks. Add `--require-module-state` with
`--gameplay-module` and `--replay-file` to require captured coverage on save,
verify and restore. Inspection still works on older files.

A V3 module must supply stable, side-effect-free `save_state` output of 1 byte
through 1 MiB. Recording steps, saving, previewing and verifying may call it. A failed capture
returns `module_capture_failed`. A module mismatch on restore returns
`module_diverged`. The file stores a change fingerprint and length only.
The Player never loads module bytes from a replay. Use trusted recordings and
deterministic callbacks that are safe to repeat. Unserialized fields and
external I/O are outside verification. External writes may happen again even
on a failed restore.

## Player screenshots and GPU profiling

Use a trusted native [NexoraProjectPlayer](../../Apps/ProjectPlayer/README.md#gpu-inspection)
and an existing package. These two commands work without the authoring host or
Editor. They require a desktop and a native presentation backend. Each one-shot call starts
a new Player, opens a window, presents the requested number of complete frames
and exits. One-shot tools supply no gameplay module, save directory or shell command.
Use `--game-package` for a multi-scene game or `--package` for a static project.
The launcher authorizes both paths independently of the authoring workspace.
Keep the executable, libraries, package and any companion assets in trusted locations.

```sh
python3 -I nexora.py --player /opt/nexora/NexoraProjectPlayer --game-package /games/Demo.nxgame player capture --args '{"frames":4}'
python3 -I nexora.py --player /opt/nexora/NexoraProjectPlayer --game-package /games/Demo.nxgame profiler gpu --args '{"frames":120,"backend":"vulkan"}'
```

For MCP, add both path options before `mcp` in the launcher configuration.

```json
{
  "mcpServers": {
    "nexora-player": {
      "command": "/usr/bin/python3",
      "args": ["-I", "/opt/nexora/nexora.py", "--player", "/opt/nexora/NexoraProjectPlayer", "--package", "/games/Demo.nxproject", "mcp"]
    }
  }
}
```

Both tools accept only `frames` (1–600) and `backend` (`automatic`, `vulkan`,
`dx12`, `metal`). They are hidden without launcher configuration and require no
workspace writes. They read the packaged scene independently of unsaved changes
and the retained Body2D session. The 60-second call limit includes startup and drain.

- `player_capture` defaults to one frame. The final presented image is returned
  as an opaque RGB PNG in `result.pngBase64` or an MCP image block. Metadata
  includes the extent, submission and GPU report. The last timing can include
  readback. Unavailable capture returns an error with no CPU preview fallback.
- `profiler_gpu` defaults to 60 frames and skips image readback. Inspect
  `result.gpu.samples`, `measured_samples`, `mean_ms` and nearest-rank `p95_ms`.
  Missing hardware timings are null and excluded from aggregates. A run with
  no measurements returns null aggregates. Check `result.software_rasterizer`
  and `result.gpu.device_name` before using measurements as hardware evidence.
  The report includes surface and adapter accounting and the largest live
  surface allocations. See the Player contract for sampling scope.

### GPU intervals and mesh pages

`gpu.intervals` gives sample counts, means and nearest-rank p95 for `skin_ms`,
`compute_ms`, `copy_ms` and `copy_overlap_ms`. Missing measurements stay null.
`skin_dispatched` includes inline work. `gpu.independent_compute_submissions`
counts observed samples with `compute_submitted`. The first skin dispatch is
already part of the compute batch or, for inline dispatch, the graphics interval.
`copy_submitted` and `copy_overlap_ms` refer to same-frame uploads.

Each entry in `gpu.samples` can include `pipeline_statistics`, `render_cycles`,
`hardware_counters` and `device_counters`. Use `gpu.counter_coverage` to see
how many of the `retained_samples` (up to 600 in the current device generation)
have each record and how many have a measured `shader_occupancy_percent` or
`memory_bandwidth_gbps`. Zero counts as measured. Device-wide rates do not
count toward these two metrics. Older reports without counter history omit
`counter_coverage`.

A delayed NvPerf range appears on its original submission if retained. A
device interval appears only on the sample where it was observed and can span
multiple submissions. The top-level fields can repeat these values and are
excluded from the counts. Gaps in observed submissions remain gaps.
D3D12 and Metal reports include the most recent completed sample from each
frame slot on drain. The Player orders these by submission ID and counts
repeated observations once. This also applies to control-mode snapshots.

`gpu.pipeline_statistics` is null or a native sample matching the last completed
submission. Its `scope` is `frame` on D3D12 and Vulkan or `render_pass` on
Metal. It reports vertex, fragment and optional compute shader invocations.
The launcher derives `fragments_per_vertex` for nonzero vertex counts.
D3D12, Vulkan and Metal can report `clipper_invocations` and
`clipper_primitives_out`. The derived `primitives_per_clipper_invocation`
is null for missing counts or zero input. It may exceed one when clipping
splits a primitive. Metal also reports `fragments_passed` for fragments
passing depth, stencil and scissor tests in the sampled pass. Each available
field has its own measured sample count under `gpu.counter_coverage`.
These counts cannot establish shader occupancy or DRAM bandwidth.
Use like-for-like views and resolutions to investigate changes in shader work.
Neither wave occupancy nor physical memory bandwidth can be inferred from
invocations. A separate `gpu.hardware_counters` sample from Vulkan can
populate `shader_occupancy_percent` and `memory_bandwidth_gbps` (decimal
GB/s). It must match the newest completed submission. Its scope is the
graphics command buffer, excluding work submitted to independent queues.
A build with a vendor submission counter provider can report
`Intel_DX12_provider` or `Metal_provider` at `graphics_command_buffer` scope.
No such vendor reader is included. The CLI and MCP validate the exact
submission and independently recompute occupancy from `resident_slot_cycles`
and `available_slot_cycles` and decimal GB/s from `dram_read_bytes`,
`dram_write_bytes` and `duration_ns`. Each group is optional. Metal values
stay on `hardware_counters` because the pipeline statistics describe just
one pass. The standard build leaves unavailable metrics empty.

Hardware counters can be available without pipeline statistics. Unsupported
metrics remain null. Zero denotes a measurement.

On supported AMD D3D12 devices a Player built with
`NEXORA_ENABLE_AMD_GPA` can report `source` equal to `AMD_GPUPerfAPI_DX12`.
`shader_occupancy_percent` measures wave occupancy. The optional
`local_video_memory_bytes` includes reads and writes and may include
Infinity Cache traffic. Only when `local_video_memory_only` is true can
`memory_bandwidth_gbps` report the average local video memory rate.
CLI and MCP check that rate against bytes divided by graphics milliseconds
and 1,000,000 for the same submission. A zero or missing duration leaves
the rate null. The Metal common counter sets expose neither wave occupancy
nor DRAM bandwidth.

With the optional NVIDIA Nsight Perf SDK, `gpu.hardware_counters`
can have source `NVIDIA_NvPerf_DX12` and scope `graphics_queue_range`.
The range covers one graphics submission. It can report active warp
occupancy in percent and DRAM throughput in decimal GB/s. Check
`submission` and `submissions_since_measurement` before comparing
with a frame. Only a zero gap allows these readings to populate the
latest pipeline statistics. The Player samples one range at a time.
A pending decode can leave later submissions unsampled.

For D3D12, inspect `gpu.device_counters` separately. This optional
`device` scope includes all processes and queues. `observed_submission`
identifies when Player read the result. CLI and MCP report
`submissions_since_observation` when a later completion reuses it.
`interval_ms` is the sampling window, independent of frame duration.

- `Intel_IGCL` reports `read_gbps`, `write_gbps` and their derived
  `total_gbps` in decimal GB/s over a device timestamp interval.
- `NVIDIA_NVML_GPM` reports `sm_occupancy_percent` and
  `dram_utilization_percent` over a host interval exceeding 100 ms.
  Each percentage may be null. DRAM utilization measures a fraction
  of theoretical bandwidth and does not yield an absolute byte rate.

The launcher leaves pipeline statistics unchanged by these samples.
Short runs and unsupported configurations may return null.

### Capture a D3D12 frame in PIX

Install PIX for Windows and use a native Player built with
`NEXORA_ENABLE_PIX_CAPTURE`. Select an existing private directory at launch.
The Windows command below requests a 60-frame game run.

```powershell
python -I nexora.py --player C:\Tools\NexoraProjectPlayer.exe --game-package C:\Games\Demo.nxgame --pix-trace-directory C:\Traces profiler pix_trace
```

For MCP, pass the same launch options before `mcp` and call
`profiler_pix_trace` with `frames` (1–600, default 60). The directory option
permits new PIX captures without enabling project edits. Metal and PIX
destinations are independent. Each call writes `frame.wpix` under a fresh
subdirectory. The returned `pix_trace.path` is relative to the configured
directory. Open the file in PIX and find `pix_trace.capture_label` for
`pix_trace.submission`. The trace targets the final frame attempt and can
include work from other queues or retries. It can contain sensitive assets.
A failed run may leave a partial file.

The launcher checks for a nonempty file and matching final submission.
It does not read PIX documents or replay the capture. Analyze the same
file in PIX for available range metrics before correlating measurements.

### Capture a Metal GPU trace

On macOS 10.15 or later, configure an existing private output directory
and a trusted native Player with a static or game package.

```sh
python3 -I nexora.py --player /opt/nexora/NexoraProjectPlayer --game-package /games/Demo.nxgame --metal-trace-directory /private/traces profiler metal_trace --args '{"frames":60}'
```

The same launch options expose `profiler_metal_trace` to MCP. Setting
`--metal-trace-directory` authorizes trace writes separately from project
edits. The tool accepts only `frames` (1–600, default 60). It enables
Metal capture in the child, requests the Metal backend and starts
recording immediately before the final frame. Device-wide capture may
include auxiliary queues and retries. Each invocation creates a new
subdirectory. The returned `metal_trace.path` is relative to the configured
directory. `metal_trace.submission` and `metal_trace.capture_label`
identify the last graphics command buffer in the Player report.

Open the resulting `.gputrace` in Xcode and locate the reported label.
GPU traces can contain asset data and use substantial disk space.
A failed capture can leave a partial artifact. The launcher checks the
output and submission before reporting success. It does not parse Xcode
documents or verify the counters available during replay.

### Correlate external GPU measurements

Timed Intel D3D12 and PIX graphics lists and Metal command buffers carry labels
when recorded. The Player reports `gpu.samples[].capture_label`. CLI and
MCP collect those labels in `gpu.capture_labels` in submission order.
Capture the **same run** with Intel GPA, PIX or Xcode. If the tool preserves
the labels and supplies counters for the exact marked range, copy the
labels into `labels` and normalize the corresponding measurements as
shown below. The example values are illustrative.

```sh
python3 -I nexora.py profiler correlate --args '{"source":"xcode","labels":["NX-M-123456789abcdef0-1","NX-M-123456789abcdef0-4"],"measurements":[{"label":"NX-M-123456789abcdef0-4","occupancyPercent":51,"dramReadBytes":4000000,"dramWriteBytes":2000000,"durationNs":300000}]}'
```

The read-only MCP tool `profiler_correlate` takes the same object.
Use `intel_gpa` for `NX-I-` labels, `pix` for `NX-P-` and `xcode` for `NX-M-`.
Give a shader occupancy percentage, a decimal `dramGBps` rate, or both.
Instead of a direct rate, supply both DRAM byte counts and the measured
range duration in nanoseconds. The example yields 20 GB/s for submission
4 and leaves submission 1 unmatched. Omit unavailable metrics.
Device-wide utilization, cache traffic, and measurements from a single
stage of a larger range do not qualify.

For raw occupancy, supply `residentSlotCycles` and `availableSlotCycles`
instead of `occupancyPercent`. These must measure resident shader slots and
total slot capacity integrated over the same cycles. Activity, instruction
counts and stage utilization cannot substitute for these counters.

A measurement can also contain a full `durationNs` and up to 600 `segments`.
Use contiguous half-open intervals relative to the start of the range. Each
segment must provide the same counter pairs as deltas, excluding cumulative
snapshots. Do not mix segments with whole-range metrics.

```bash
python3 -I nexora.py profiler correlate --args '{"source":"intel_gpa","labels":["NX-I-123456789abcdef0-1"],"measurements":[{"label":"NX-I-123456789abcdef0-1","durationNs":40,"segments":[{"startNs":0,"endNs":10,"residentSlotCycles":10,"availableSlotCycles":10,"dramReadBytes":90,"dramWriteBytes":10},{"startNs":10,"endNs":40,"residentSlotCycles":0,"availableSlotCycles":90,"dramReadBytes":0,"dramWriteBytes":100}]}]}'
```

This synthetic example yields 10% occupancy (10 of 100 slot cycles) and
5 GB/s (200 bytes over 40 ns). `occupancy_from_slot_cycles`, `rate_from_bytes`
and `segment_count` identify the calculation. `counter_coverage` counts
requested and matched submissions and non-null values per metric, including
zero. Supply these fields only when the profiler exposes the required data.

The tool checks label identity, order, duplicates and numeric bounds.
It accepts up to 600 labels from one surface and returns separate
`external_graphics_range` samples and `unmatched_submissions`. It cannot
authenticate caller-supplied measurements, open native trace files or
enable hardware counters. Native Player readings remain unchanged.

### Metal render cycles

Metal can independently report `gpu.render_cycles` for one render pass.
`highest_cycle_stages` lists all stages tied for the largest nonzero count
among vertex, fragment and render target. Stage activity can overlap. Use
these counts to choose where to investigate, without adding them as elapsed time.
Each overlap window reports `graphics_only_ms` and either `compute_only_ms`
or `copy_only_ms`. Each value subtracts concurrent time from one lane.
The two windows may differ. Exclusive work alone cannot establish a stall.

`gpu.completed_frames` counts all collected frames on the current device,
including completions between Player polls. `graphics` is the total. `skin`
counts frames with a skin dispatch on either queue. `compute` and `copy`
count frames that used each independent queue. Several batches on the
same queue within a frame contribute one. `graphics_timed`, `compute_timed`
and `copy_timed` count frames with a measured duration on that lane.
For example, `compute` of 12 and `compute_timed` of 9 means that three
frames used independent compute without a duration. `outside_samples`
counts completed frames missing from the retained sample list. Older
Players omit this object. Means and percentiles still use retained samples.

`gpu.compute_overlap` merges the most recent 32 comparable completed graphics
and compute intervals on the device generation, including those between polls.
It reports each lane's sample count and covered milliseconds. Divide
`overlap_ms` by `compute_ms` and multiply by 100 to get `concurrent_compute_percent`.
A zero percentage means measured serialization. Missing comparable clocks or
an empty lane produce a null window. Vulkan accepts unequal timestamp widths
on a shared device clock and resets this window after an ambiguous counter
wrap. Individual submission durations remain available when measurable.
The calculation excludes the graphics
wait for its own skin batch. Other waits may remain in the intervals, so this
metric cannot establish shader occupancy.

`gpu.copy_overlap` uses a separate rolling window with the same size and
clock requirements. `graphics_samples`, `copy_samples`, `graphics_ms`,
`copy_ms` and `overlap_ms` describe the two unions and their intersection.
`concurrent_copy_percent` divides this intersection by transfer time and
multiplies by 100. For example, a 2 ms upload overlapping 1.5 ms of an
earlier frame reports 75% even with a same-frame `copy_overlap_ms` of zero.
Metal excludes known dependency waits from the rolling comparison. A null
window means comparable coverage is unavailable. Older reports can omit it.

Both windows expose `window_ms` from the earliest measured GPU start to
the latest measured end. `uncovered_ms` is time outside the two measured
lanes and can include work on other queues. `graphics_coverage_percent` and
`compute_coverage_percent` or `copy_coverage_percent` use the whole window.
`parallel_percent` is the fraction of that window with both lanes active,
expressed as a percentage. For example, if 1 ms of a 2 ms compute batch
overlaps graphics over an 80 ms span, `concurrent_compute_percent` is 50
and `parallel_percent` is 1.25. Older reports omit these five fields.

`gpu.independent_copy_submissions` counts observed frame samples marked
`copy_submitted`. Several transfers may share one frame or command buffer.

`gpu.mesh_heap.pages` describes the retained mesh allocator on budgeted Player
surfaces. For each page, fragmented bytes equal free bytes minus its largest
continuous gap. Totals sum per-page fragmentation and report the largest single
gap across all pages. Compare moves, busy skips and budget skips over time.
The mesh heap is null if no mesh cache was observed or sampling failed.

`gpu.texture_heap` applies the same page accounting to sampled Sprite and
scene textures through 16 MiB per move. It reports `moves`, `moved_bytes`, `failed_moves` and
`budget_skips`. A move records a GPU copy. Old and new placements can appear
together until completion. Page IDs match allocation leases. The totals are
already included in `resource_bytes`. A null heap means sampling failed. An
empty list means there were no live pooled pages. Dedicated resources,
attachments and driver-private allocations are outside these page statistics.

`gpu.sparse_atlas` reports [Player Sprite residency](../../Engine/Presentation/README.md#sparse-sprite-atlases).
`enabled` records the request and `supported` the device path. Individual
formats and full-frame sampling may still need dense storage. `atlases`,
`source_bytes`, `backing_bytes`, `mapped_tiles` and `capacity_tiles` describe
the current residents. The CLI and MCP check the counters and return
`source_minus_backing_bytes` for the same selected mip chains. This difference
excludes staging, retired resources and allocator padding of a hypothetical
dense image. `creations`, `updates`, `extensions`, `replacements`,
`uploaded_tiles`, `recycled_tiles`, `uploaded_bytes` and `dense_fallbacks`
are cumulative for the device. Upload bytes count payload without pitch padding.
Newer Players include `copy_queue_batches` and `copy_queue_bytes` for
independent Copy. CLI and MCP derive `graphics_queue_batches` and
`graphics_queue_bytes` from the remaining transfers. A batch is one creation,
update or replacement. Several can share a queue submission. An extension
is already included in its update. These counters measure routing alone.
When present, `reserve_reductions` counts successful creations, extensions
and replacements that needed a retry without optional spare tiles.
Extensions preserve the native image. A replacement preserves only the Sprite ID.

When present, `multi_level_atlases` and `secondary_tiles` describe current
residency below the finest selected level. `predicted_tiles` counts speculative
uploads. Metal reports `device_copy_bytes` reused during heap replacement.
CLI and MCP subtract those bytes from `uploaded_bytes` to derive
`host_staged_bytes`. `feedback_samples` counts completed Metal tile maps
accepted by the cache. `feedback_hot_tiles` sums accessed resident tiles
across those samples. Zero samples provide no evidence of GPU inactivity.

D3D12 and Vulkan report `visibility_samples` for completed sparse draw
queries accepted by the cache. `visible_draws` counts the subset with
nonzero coverage. These counters describe draws, including instanced
batches. A separate `tile_probes` count tracks accepted mip-specific
footprint tests. `tile_probe_hits` counts positive results. `probes_by_mip`
and `hits_by_mip` split these totals across the first three levels of
the selected mip chain. `probes_by_source` splits accepted probes into
`base`, `emission` and `mask`. Their sum must equal `tile_probes`.
Masks always use mip zero. New Players count accepted GPU bitmaps in
`tile_maps` and their evaluated pages in `map_tiles`. One bitmap covers
1 to 256 live candidates. During normal playback it covers one source
of one draw. GPU profiling attempts all sparse UI and linear world
sources and merges candidates by atlas generation and role per frame. `tile_probes` counts
pages, so it can exceed `visibility_samples`. Subtract `map_tiles` from
`tile_probes` to count single-tile results.
The cumulative `frame_maps` subset of `tile_maps` counts accepted
profiling maps. `feedback_frames` counts processed frames with sparse
replay attempts. `complete_feedback_frames` requires every source to
be recorded and every candidate to survive readback and binding checks.
CLI and MCP derive `incomplete_feedback_frames` from the difference.
`feedback_replays` and `feedback_skips` count recorded and skipped
draw sources. Each retained sample exposes `tile_map_replays` and
`tile_map_skips` for that submission. Shader footprints estimate
coverage. They do not measure hardware texture traffic.
`tile_probe_recorded` flags each retained GPU sample that includes an
extra draw with color writes disabled. `gpu.tile_probe_submissions` sums
these flags. Replays affect timings and pipeline counters even when a
stale result is discarded.
A fallback counts selection of the dense path even if its admission later fails.

### Compare live GPU allocations

In a controlled session, call `player_profile` with `{"baseline":"set"}` after
warmup. Load and unload a scene, allow outstanding frames to complete, then call
`player_profile` without arguments. The same comparison appears on
`player_snapshot`. Neither operation advances the baseline. Inspect
`gpu.allocations.since_baseline` for the count and bytes of new leases still
live and baseline leases released. The comparison lists the 16 largest new
leases separately, even when older caches dominate the full list. A resource
created and released since the baseline contributes only to `transient_count`
and `transient_bytes`. These counters accumulate until the baseline changes.
Inspect `largest_sites` for the top 16 sources by total new live bytes. This
includes small leases outside the largest individual allocations. Compare
`site_count` with the list length to detect truncation. Repeat the cycle to
investigate persistent growth. Caches and work in flight can also grow.

Use `{"baseline":"clear"}` to stop comparing. A new Player or device generation
also clears the baseline. The comparison is null without a baseline. Check
`gpu.headroom_bytes`, `gpu.gpu_quality_level`, `gpu.gpu_memory_history`,
`gpu.geometry_residency` and `gpu.sprite_cache` alongside these changes.
A zero `gpu.headroom_bytes` includes a fully exhausted adapter. A null value
means no budget applies. `adapter_budget_active` and `adapter_usage_retained`
distinguish an active global budget and use of a recent peer measurement.
`unassigned_usage_bytes` can remain positive during a brief query outage,
even when the local `reported_usage_bytes` is null.
See [GPU inspection](../../Apps/ProjectPlayer/README.md#gpu-inspection) for units and scope.

## MCP setup

Example client configuration for read-only access, with absolute trusted paths:

```json
{
  "mcpServers": {
    "nexora": {
      "command": "/usr/bin/python3",
      "args": ["-I", "/opt/nexora/nexora.py", "--root", "/work/games", "mcp"]
    }
  }
}
```

Add `"--write"` before `"mcp"` only for a workspace where the client may edit and
delete entities, create sources and write asset metadata. The client cannot switch
the root, enable writes, choose an executable,
or submit shell commands via a tool call. Treat names and diagnostics as untrusted data.
Use OS permissions and a dedicated account for untrusted clients. The file checks assume
cooperating local writers and do not defend against a hostile process racing path changes.

The server exchanges one UTF-8 JSON-RPC message per line on stdio. It negotiates
`initialize`, waits for `notifications/initialized` and handles `ping`, `tools/list`
and `tools/call`, plus the discovery methods below. Supported protocol dates
are 2024-11-05, 2025-03-26, 2025-06-18
and 2025-11-25 for this protocol subset. Tool results contain JSON text and, from
2025-06-18, structured content. Command failures set `isError`. Invalid requests
and unavailable tools return JSON-RPC errors. EOF ends the session. Calls are serialized,
with a 1 MiB input line limit and a 60-second subprocess timeout. Reinspect after timeouts
or transport errors because publication may already have succeeded.

### Workspace resources and review prompts

Use `resources/list` to discover two JSON resources. Read
`nexora://workspace/projects` for project basenames and
`nexora://workspace/commands` for the command schemas enabled in this session.
`resources/templates/list` advertises four templates under the same URI prefix.
`resources/read` returns the current query result as JSON text in
`contents[0]`. The CLI returns the same object in `result`.

| URI after `nexora://workspace/` | Contents |
| --- | --- |
| `projects/{project}` | Project identity and scene names |
| `projects/{project}/assets{?offset,limit}` | Indexed assets and persistent UUIDs |
| `projects/{project}/scenes/{scene}{?offset,limit}` | Scene revision and entity summaries |
| `projects/{project}/scenes/{scene}/dependencies` | Referenced mesh and material assets |

Use portable basenames without extensions. Optional `offset` starts at zero
and `limit` ranges from 1 to 128. Duplicate fields, arbitrary paths, escapes
and unknown queries are rejected. Reads use the same workspace and native
read-only checks even with `--write`. Lists fit in one response. Refresh by
reading again. The server does not offer subscriptions.

```sh
python3 -I nexora.py resource list
python3 -I nexora.py resource templates
python3 -I nexora.py resource read --args '{"uri":"nexora://workspace/projects/Game/scenes/Main?offset=0&limit=32"}'
python3 -I nexora.py resource complete --args '{"uriTemplate":"nexora://workspace/projects/{project}/scenes/{scene}{?offset,limit}","argument":"scene","value":"Ma","project":"Game"}'
python3 -I nexora.py prompt list
python3 -I nexora.py prompt get --args '{"name":"scene_review","project":"Game","scene":"Main"}'
```

`prompts/list` exposes `project_review` for validation and asset checks and
`scene_review` for a revision-aware hierarchy and dependency review.
`prompts/get` takes the prompt name and an `arguments` object with `project`
and, for `scene_review`, `scene`. It only renders the instructions. The client
decides whether to run the suggested queries. Launch without `--write` to
enforce read-only authoring access.

`completion/complete` accepts a `ref/resource` with the exact template URI
or a `ref/prompt` with the prompt name. Supply `argument.name` and the
case-sensitive prefix in `argument.value`. Scene suggestions require
`context.arguments.project`. Missing project context and numeric page
fields yield no suggestions. A reply contains up to 100 names, `total` and
`hasMore`.

```json
{"jsonrpc":"2.0","id":4,"method":"completion/complete","params":{"ref":{"type":"ref/prompt","name":"scene_review"},"argument":{"name":"scene","value":"Ma"},"context":{"arguments":{"project":"Game"}}}}
```

## Commands and persistence

| Group | Operations |
| --- | --- |
| Resource | list, templates, read, complete |
| Prompt | list, get |
| Project | list, create, inspect, validate, build, output |
| Scene | list, create, inspect, edit, undo, dependencies |
| Entity | create, rename, delete, parent, position, rotation, scale |
| Game / Prefab | build / create, instantiate |
| Component | add, remove (Camera or Light), inspect, set |
| Asset | scan, import, list, source, reimport |
| Mesh / Material | create, assign |
| Physics | box, circle, remove, raycast |
| Runtime | step, start, status, advance, raycast, capture, profile, stop |
| Capture / Profiler | screenshot / memory |
| Player / Profiler | capture / gpu (fixed package only) |
| Controlled Player | start, status, pause, resume, step, input, pointer, snapshot, profile, logs, errors, stop |
| Gameplay | create, inspect, update, bind, reload, reload_module |
| Player scenes | scenes, scene_load, scene_unload |
| Preset | preset_inspect, player_preset_save |
| Checkpoint | checkpoint_inspect, player_checkpoint_save, player_start with checkpointRevision |
| Direct session | player_session_inspect, player_session_save, player_session_autosave, player_session_write_status, player_start with sessionRevision |
| Fixed-step replay | player_replay_inspect, player_replay_save, player_replay_verify, player_replay_diff, player_start with replayRevision |
| Physics3D | body, sphere, velocity, surface, angular, impulse, joint, joint_status, joint_remove, status, remove, raycast, overlap, overlap_sphere |
| Animation | skeleton, skin, skin_status, unskin, clip, play, transition, pause, status |
| Material overrides | list, set, texture, reset |
| Render | camera, light, settings, shadow |
| UI | canvas, button, text, label, status, remove |
| Audio | source, play, voice, mix, status |

- Read-only sessions expose inspection, scanning and Play tools. Commands with
  a `dryRun` argument require `--write`, even for previews. The per-call native
  process owns the project lease during an applied write. A preview uses read-only
  state and cannot predict later lock contention or disk errors.
- Project and scene basenames use 1–64 ASCII letters, digits, hyphens or underscores.
  Windows device names are reserved. Use schema 2 projects with a plain `.nexora`
  directory. Symlinks, reparse points, hard-linked files and pending recovery are
  rejected on managed paths. Discovery lists up to 256 projects or root scenes.
  Project validation parses the workspace and root scene documents. Use
  `scene_dependencies` separately to resolve mesh and scalar material references.
  Nested Content scenes, startup settings and package verification are outside this scope.
- Scene inspection returns authoring nodes in storage order with local transform
  and built-in component summaries. Offset defaults to 0, limit to 64 (maximum 128).
  IDs and revisions are decimal strings. Entity names accept up to 256 UTF-8 bytes.
  Parent `"0"` means root. Rotation is a quaternion in XYZW order.
- A batch applies 1–64 operations to one isolated scene, in order. Failed edits discard
  the in-memory candidate. The host checks the expected revision and rechecks the
  source bytes before publishing one save. Edits report affected IDs in order, the
  resulting revision and the first 32 nodes. Reinspect after conflicts. A revision
  detects accidental stale writes and is not an authorization token.
- Undo restores a matching pre-edit document through the native parser and serializer.
  Two rotating checkpoints per scene under `.nexora/cli-*.undo.*` hold the before
  and after bytes (up to 64 MiB each). Undo requires an exact match to the saved
  result. Legacy scene representations may normalize when saved. Project and scene
  creation do not overwrite an existing destination and cannot be undone with scene undo.
  There is no multi-file transaction or automatic deletion of projects.

### Assets and physics

- Source creation publishes a new OBJ or scalar PBR `.nmaterial` under `Content`
  without overwriting. The filesystem must support hard links. Use 3–4096 XYZ
  vertices and 1–4096 zero-based triangle triples. Materials accept linear RGB
  `baseColor`, optional RGB `emission`, `metallic`, `roughness` and `occlusion`.
- Scan and dry-run import validate sources without publishing UUIDs. Import scans
  the whole tree, then writes missing UUID sidecars. A later I/O error can leave
  earlier sidecars in place. List requires persistent identities. The optional
  `query`, `offset` and `limit` filter results only. The scan budget is 16,384
  entries, 512 MiB of files and 4,096 indexed sources.
- Assign the mesh before its material. Use `asset` UUIDs, entity `id` and scene
  `revision`. Batch equivalents are `mesh` and `material`. Scene undo affects
  bindings only and leaves sources and metadata in place.
- Box and circle replace the complete Body2D record with one fixture. Supply
  `halfExtent` (XY) or `radius`. Motion defaults to dynamic, with static and
  kinematic also supported. Initial XY velocity defaults to zero. Batch operations
  are `box`, `circle` and `unbody`. Rays use world XY endpoints and return up to
  1,024 fixture hits. Play limits work to 10,000 entities and one million
  entity-steps including the initial state per call.

### Authoring preview and memory scope

- Capture uses a 256 × 256 CPU orthographic depth buffer looking down −Z, with
  mesh base colors. Center defaults to world XY [0, 0] and visible height to 10.
  CLI returns `result.pngBase64`. MCP sends an image block alongside metadata.
  The preview excludes Player shaders, lights, textures, sprites and UI.
- Memory reports command host resident bytes (null when unavailable), runtime
  snapshot size, deduplicated referenced CPU mesh bytes, world preparation time
  and the last nonzero simulation batch duration and frame count. GPU allocations
  and other Player processes are outside these measurements.

The registered `cli.commands_and_mcp` integration test exercises the real host and
both transports. The Linux native static and game Player tests cover Vulkan
readback, CLI profiling and MCP PNG content. The optional `cli.controlled_player`
case includes Vulkan/Xvfb fixtures for scene transitions, live physics, clip
transitions, mixer availability, material uploads, UI input, HDR snapshots,
angular impulses, joint constraints, oriented box queries, spinning rebounds,
fast rotating contacts, vertex deformation, checkpoint continuity including
paused voices and additive scene replay. The Linux static package fixture
also saves through CLI, restores through MCP with writes disabled and checks
module state drift and legacy replay rejection under strict coverage.
Execution and platform acceptance
are pending.
