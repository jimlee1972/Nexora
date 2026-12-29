# Nexora CLI and MCP

The Python entry point exposes the same command registry through a shell, Python
(`Commands.tools()` and `Commands.call(name, arguments)`) and a local MCP server.
The native host uses ProjectWorkspace, SceneDocument and SceneFileSession. It opens no
windows, starts no gameplay and loads no project-supplied code.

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
delete entities. The client cannot switch the root, enable writes, choose an executable,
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
| Scene | list, create, inspect, edit, undo |
| Entity | create, rename, delete, parent, position, rotation, scale |
| Component | add, remove (Camera or Light) |

- Read-only sessions advertise project list/inspect/validate and scene list/inspect.
  All other commands require write access, including previews. The per-call native
  process owns the project lease during an applied write. A preview uses read-only
  state and cannot predict later lock contention or disk errors.
- Project and scene basenames use 1–64 ASCII letters, digits, hyphens or underscores.
  Windows device names are reserved. Use schema 2 projects with a plain `.nexora`
  directory. Symlinks, reparse points, hard-linked files and pending recovery are
  rejected on managed paths. Discovery lists up to 256 projects or root scenes.
  Validation parses the workspace and root scene documents. Nested Content scenes,
  asset dependency verification, startup settings and package verification are outside
  this command set.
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

The registered `cli.commands_and_mcp` integration test exercises the real host and
both transports. Execution and platform acceptance are pending.
