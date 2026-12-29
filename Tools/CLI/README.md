# Nexora CLI and MCP

The Python entry point exposes the same command registry through a shell, Python
(`Commands.tools()` and `Commands.call(name, arguments)`) and a local MCP server.
The authoring host uses ProjectWorkspace, SceneDocument and SceneFileSession. It opens no
windows and loads no project-supplied code. Play previews advance only the built-in
2D physics simulation. Enable both `NEXORA_ENABLE_2D` and `NEXORA_ENABLE_PHYSICS_2D`
for Body2D scenes, stepping and raycasts. Unsupported operations return an error.
Optional Player tools launch a separate native window with a fixed package.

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

## Player screenshots and GPU profiling

Use a trusted native [NexoraProjectPlayer](../../Apps/ProjectPlayer/README.md#gpu-inspection)
and an existing package. These two commands work without the authoring host or
Editor. They require a desktop and a native presentation backend. Each call starts
a new Player, opens a window, presents the requested number of complete frames
and exits. No gameplay module, save directory or shell command is supplied.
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
and `tools/call`. Supported protocol dates are 2024-11-05, 2025-03-26, 2025-06-18
and 2025-11-25 for this tool subset. Tool results contain JSON text and, from
2025-06-18, structured content. Command failures set `isError`. Invalid requests
and unavailable tools return JSON-RPC errors. EOF ends the session. Calls are serialized,
with a 1 MiB input line limit and a 60-second subprocess timeout. Reinspect after timeouts
or transport errors because publication may already have succeeded.

## Commands and persistence

| Group | Operations |
| --- | --- |
| Project | list, create, inspect, validate |
| Scene | list, create, inspect, edit, undo, dependencies |
| Entity | create, rename, delete, parent, position, rotation, scale |
| Component | add, remove (Camera or Light) |
| Asset | scan, import, list |
| Mesh / Material | create, assign |
| Physics | box, circle, remove, raycast |
| Runtime | step, start, status, advance, raycast, capture, profile, stop |
| Capture / Profiler | screenshot / memory |
| Player / Profiler | capture / gpu (configured Player only) |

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
readback, CLI profiling and MCP PNG content. Execution and platform acceptance
are pending.
