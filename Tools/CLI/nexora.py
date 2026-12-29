#!/usr/bin/env python3
"""Nexora commands, optional native Player inspection and MCP stdio transport."""

import argparse
import base64
import concurrent.futures
import json
import math
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

VERSION = "1.2"
PROTOCOLS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")
MAX_LINE = 1024 * 1024


class Invalid(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise Invalid(message)


def parse(data):
    def unique(pairs):
        result = dict(pairs)
        require(len(result) == len(pairs), "Duplicate JSON keys")
        return result

    def reject(_):
        raise Invalid("Expected a finite number")

    return json.loads(data, object_pairs_hook=unique, parse_constant=reject)


def encode(value):
    return json.dumps(value, ensure_ascii=True, allow_nan=False, separators=(",", ":"))


def obj(required, **optional):
    return {
        "type": "object",
        "properties": {**required, **optional},
        "required": list(required),
        "additionalProperties": False,
    }


def choice(*values):
    return {"type": "string", "enum": list(values)}


def vector(size):
    return {
        "type": "array",
        "minItems": size,
        "maxItems": size,
        "items": {"type": "number"},
    }


STEM = {
    "type": "string",
    "pattern": "^[A-Za-z0-9_-]{1,64}$",
    "description": "Portable basename without extension or Windows device name.",
}
ID = {"type": "string", "pattern": "^[1-9][0-9]{0,19}$"}
TOKEN = {"type": "string", "pattern": "^(0|[1-9][0-9]{0,19})$"}
NAME = {
    "type": "string",
    "minLength": 1,
    "maxLength": 256,
    "description": "Single line of UTF-8, at most 256 bytes.",
}
DRY = {"type": "boolean", "default": False, "description": "Preview without saving."}
PROJECT = {"project": STEM}
SCENE = {**PROJECT, "scene": STEM}
EDIT = {**SCENE, "revision": TOKEN}
UUID = {
    "type": "string",
    "pattern": "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$",
}
NUMBER = {"type": "number"}
PAGE = {
    "offset": {"type": "integer", "minimum": 0, "maximum": 4294967295},
    "limit": {"type": "integer", "minimum": 1, "maximum": 128},
}
FRAMES = {
    "type": "integer",
    "minimum": 0,
    "maximum": 600,
    "description": "Fixed steps from the saved scene at 60 Hz. Each call starts fresh.",
}
ACTIONS = {
    "mesh": obj({"id": ID, "asset": UUID}),
    "material": obj({"id": ID, "asset": UUID}),
    "box": obj(
        {"id": ID, "halfExtent": vector(2)},
        motion=choice("dynamic", "static", "kinematic"),
        velocity=vector(2),
    ),
    "circle": obj(
        {"id": ID, "radius": NUMBER},
        motion=choice("dynamic", "static", "kinematic"),
        velocity=vector(2),
    ),
    "unbody": obj({"id": ID}),
    "create": obj(
        {"name": NAME}, parent=TOKEN, kind=choice("Entity", "Camera", "Light")
    ),
    "rename": obj({"id": ID, "name": NAME}),
    "delete": obj({"id": ID}),
    "parent": obj({"id": ID, "parent": TOKEN}),
    "position": obj({"id": ID, "value": vector(3)}),
    "rotation": obj({"id": ID, "value": vector(4)}),
    "scale": obj({"id": ID, "value": vector(3)}),
    "add": obj({"id": ID, "component": choice("Camera", "Light")}),
    "remove": obj({"id": ID, "component": choice("Camera", "Light")}),
}
OPERATIONS = {
    "type": "array",
    "minItems": 1,
    "maxItems": 64,
    "items": {
        "oneOf": [
            {
                **spec,
                "properties": {"op": choice(op), **spec["properties"]},
                "required": ["op", *spec["required"]],
            }
            for op, spec in ACTIONS.items()
        ]
    },
}
# name -> (description, schema, native verb, optional single action)
COMMANDS = {}


def register(name, description, schema, action=None):
    COMMANDS[name] = (description, schema, "scene_edit" if action else name, action)


register(
    "project_list", "List project folders under the configured workspace.", obj({})
)
register(
    "project_create",
    "Create a new schema-2 project in a new directory.",
    obj(PROJECT, dryRun=DRY),
)
register("project_inspect", "Read project identity and root scene names.", obj(PROJECT))
register(
    "project_validate",
    "Parse the project workspace and all root scenes without running scripts.",
    obj(PROJECT),
)
register("scene_list", "List root .scene files in the project.", obj(PROJECT))
register(
    "scene_create",
    "Save a new empty root scene without overwriting.",
    obj(SCENE, dryRun=DRY),
)
register(
    "scene_inspect",
    "Read revision, entity IDs, local TRS and built-in component summaries.",
    obj(
        SCENE,
        offset={"type": "integer", "minimum": 0, "maximum": 4294967295},
        limit={"type": "integer", "minimum": 1, "maximum": 128},
    ),
)
register(
    "scene_edit",
    "Apply up to 64 ordered edits in one save. Use the latest scene_inspect revision. "
    "Positions and scales are local. Rotation is XYZW. Parent 0 denotes the root.",
    obj({**EDIT, "operations": OPERATIONS}, dryRun=DRY),
)
register(
    "scene_undo",
    "Restore the matching pre-edit checkpoint for this revision.",
    obj(EDIT, dryRun=DRY),
)
FILTER = {**PAGE, "query": {"type": "string", "maxLength": 256}}
register(
    "asset_scan",
    "Validate Content sources without allocating identities.",
    obj(PROJECT, **FILTER),
)
register(
    "asset_import",
    "Import the Content tree and persist missing UUID sidecars. Query only filters output.",
    obj(PROJECT, dryRun=DRY, **FILTER),
)
register(
    "asset_list",
    "List indexed assets with persistent UUIDs. Run asset_import after adding sources.",
    obj(PROJECT, **FILTER),
)
register(
    "mesh_create",
    "Create a triangulated OBJ in Content. Triangle indices are zero based.",
    obj(
        {
            **PROJECT,
            "name": STEM,
            "vertices": {
                "type": "array",
                "minItems": 3,
                "maxItems": 4096,
                "items": vector(3),
            },
            "triangles": {
                "type": "array",
                "minItems": 1,
                "maxItems": 4096,
                "items": {
                    "type": "array",
                    "minItems": 3,
                    "maxItems": 3,
                    "items": {"type": "integer", "minimum": 0, "maximum": 4095},
                },
            },
        },
        dryRun=DRY,
    ),
)
register(
    "material_create",
    "Create a scalar PBR .nmaterial with linear RGB values in Content.",
    obj(
        {**PROJECT, "name": STEM, "baseColor": vector(3)},
        metallic=NUMBER,
        roughness=NUMBER,
        occlusion=NUMBER,
        emission=vector(3),
        dryRun=DRY,
    ),
)
register(
    "scene_dependencies",
    "Resolve the scene's mesh and material UUIDs against Content.",
    obj(SCENE),
)
register(
    "runtime_step",
    "Read world poses after isolated 60 Hz Body2D simulation without gameplay scripts.",
    obj({**SCENE, "frames": FRAMES}, **PAGE),
)
register(
    "physics_raycast",
    "Query Body2D fixtures from origin to end in world XY at the requested frame.",
    obj({**SCENE, "origin": vector(2), "end": vector(2)}, frames=FRAMES),
)
register(
    "profiler_memory",
    "Sample command host RSS, scene snapshot, referenced CPU geometry bytes and Play timing.",
    obj(SCENE, frames=FRAMES),
)
register(
    "capture_screenshot",
    "CPU orthographic mesh preview, looking down -Z. Center is world XY and span is visible height.",
    obj(SCENE, frames=FRAMES, center=vector(2), span=NUMBER),
)
PLAYER = {"player_capture": 1, "profiler_gpu": 60}
for tool_name, default_frames in PLAYER.items():
    register(
        tool_name,
        (
            "Launch the configured native Player and capture the final presented frame as PNG."
            if tool_name == "player_capture"
            else "Launch the configured native Player to sample GPU submission times and memory without pixel readback."
        )
        + " Opens a window. Uses a fixed package, independent of Play snapshots. Check software_rasterizer.",
        obj(
            {},
            backend=choice("automatic", "vulkan", "dx12", "metal"),
            frames={
                "type": "integer",
                "minimum": 1,
                "maximum": 600,
                "default": default_frames,
            },
        ),
    )
LIVE = {
    "runtime_start": "runtime_step",
    "runtime_status": "runtime_step",
    "runtime_advance": "runtime_step",
    "runtime_raycast": "physics_raycast",
    "runtime_capture": "capture_screenshot",
    "runtime_profile": "profiler_memory",
    "runtime_stop": None,
}
register(
    "runtime_start",
    "Open one paused Play snapshot in this MCP or CLI session.",
    obj(SCENE, **PAGE),
)
register(
    "runtime_status",
    "Read current Play tick and world poses without advancing.",
    obj({}, **PAGE),
)
register(
    "runtime_advance",
    "Advance the retained Play world by a relative number of 60 Hz steps, then pause.",
    obj({"frames": {"type": "integer", "minimum": 1, "maximum": 600}}, **PAGE),
)
register(
    "runtime_raycast",
    "Query the retained Body2D solver at the current tick.",
    obj({"origin": vector(2), "end": vector(2)}),
)
register(
    "runtime_capture",
    "Render the current Play tick in an orthographic CPU mesh preview.",
    obj({}, center=vector(2), span=NUMBER),
)
register("runtime_profile", "Measure memory of the retained Play host.", obj({}))
register(
    "runtime_stop", "Release the retained snapshot and solver without saving.", obj({})
)
SPECIAL = {
    "mesh": "mesh_assign",
    "material": "material_assign",
    "box": "physics_box",
    "circle": "physics_circle",
    "unbody": "physics_remove",
}
for action, spec in ACTIONS.items():
    prefix = "component" if action in ("add", "remove") else "entity"
    register(
        SPECIAL.get(action, f"{prefix}_{action}"),
        (
            f"Replace the entire Body2D with one {action} fixture. Requires Physics2D. Supply the scene_inspect revision."
            if action in ("box", "circle")
            else f"Scene edit: {action}. Supply the scene_inspect revision. "
            "Transforms are local, quaternion XYZW. Deleting a node can delete descendants."
        ),
        obj(
            {**EDIT, **{key: spec["properties"][key] for key in spec["required"]}},
            dryRun=DRY,
            **{
                k: v for k, v in spec["properties"].items() if k not in spec["required"]
            },
        ),
        action,
    )


def validate(value, schema, key="arguments"):
    if "oneOf" in schema:
        op = value.get("op") if isinstance(value, dict) else None
        for variant in schema["oneOf"]:
            if op in variant["properties"]["op"]["enum"]:
                validate(value, variant, key)
                return
        raise Invalid(f"{key}: unknown edit")
    kind = schema["type"]
    expected = {
        "object": (dict,),
        "array": (list,),
        "string": (str,),
        "boolean": (bool,),
        "number": (int, float),
        "integer": (int,),
    }
    require(type(value) in expected[kind], f"{key}: expected {kind}")
    if kind == "object":
        fields = schema["properties"]
        require(set(value) <= fields.keys(), f"{key}: unexpected field")
        for field in schema["required"]:
            require(field in value, f"{key}: missing {field}")
        for field, item in value.items():
            validate(item, fields[field], f"{key}.{field}")
    elif kind == "array":
        require(
            schema["minItems"] <= len(value) <= schema["maxItems"],
            f"{key}: invalid length",
        )
        for i, item in enumerate(value):
            validate(item, schema["items"], f"{key}[{i}]")
    elif kind == "string":
        require(
            not any(ord(c) < 32 or ord(c) == 127 for c in value),
            f"{key}: control character",
        )
        require(
            schema.get("minLength", 0)
            <= len(value.encode())
            <= schema.get("maxLength", 256),
            f"{key}: invalid UTF-8 length",
        )
        if "pattern" in schema:
            require(re.fullmatch(schema["pattern"], value), f"{key}: invalid format")
        if "enum" in schema:
            require(value in schema["enum"], f"{key}: unsupported value")
    elif kind == "integer":
        require(schema["minimum"] <= value <= schema["maximum"], f"{key}: out of range")
    elif kind == "number":
        require(math.isfinite(value), f"{key}: expected a finite number")


def fields(edit):
    op = edit["op"]
    if op in ("mesh", "material"):
        return [op, edit["id"], edit["asset"]]
    if op in ("box", "circle"):
        dimensions = edit["halfExtent"] if op == "box" else [edit["radius"]]
        return [
            "body",
            edit["id"],
            edit.get("motion", "dynamic"),
            op,
            *edit.get("velocity", [0, 0]),
            *dimensions,
        ]
    if op == "create":
        return [op, edit.get("parent", "0"), edit.get("kind", "Entity"), edit["name"]]
    return [
        op,
        edit["id"],
        *[edit[k] for k in ("name", "parent", "component") if k in edit],
        *edit.get("value", []),
    ]


def png(data, width=256, height=256, *, rgba=False):
    """Pack top-down display RGB, ignoring swapchain alpha as an opaque window would."""

    def chunk(tag, value):
        return (
            struct.pack(">I", len(value))
            + tag
            + value
            + struct.pack(">I", zlib.crc32(tag + value))
        )

    require(
        type(width) is int
        and type(height) is int
        and 0 < width <= 4096
        and 0 < height <= 4096
        and width * height <= 4096 * 2160,
        "Invalid frame extent",
    )
    require(
        isinstance(data, str) and len(data) == width * height * (8 if rgba else 6),
        "Invalid frame size",
    )
    pixels = bytearray.fromhex(data)
    if rgba:
        del pixels[3::4]
    pitch = width * 3
    require(len(pixels) == pitch * height, "Invalid RGB frame size")
    rows = b"".join(
        bytes([0]) + pixels[i : i + pitch] for i in range(0, len(pixels), pitch)
    )
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    image = (
        bytes.fromhex("89504e470d0a1a0a")
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(rows))
        + chunk(b"IEND", b"")
    )
    return base64.b64encode(image).decode("ascii")


def extra_fields(verb, args):
    page = [args.get("offset", 0), args.get("limit", 64)]
    if verb in ("asset_scan", "asset_list", "asset_import"):
        return [*page, args.get("query", "")]
    if verb == "material_create":
        return [
            args["name"],
            *args["baseColor"],
            args.get("metallic", 0),
            args.get("roughness", 0.5),
            args.get("occlusion", 1),
            *args.get("emission", [0, 0, 0]),
        ]
    if verb == "mesh_create":
        result = [args["name"]]
        for key in ("vertices", "triangles"):
            result.append(len(args[key]))
            for triple in args[key]:
                result.extend(triple)
        return result
    frames = args.get("frames", 0)
    if verb == "runtime_step":
        return [frames, *page]
    if verb == "physics_raycast":
        return [frames, *args["origin"], *args["end"]]
    if verb == "capture_screenshot":
        return [frames, *args.get("center", [0, 0]), args.get("span", 10)]
    if verb in ("profiler_memory", "scene_dependencies"):
        return [frames]
    return []


def failure(code, message):
    return {"ok": False, "code": code, "message": message}


class Player:
    """Only the launcher can authorize a specific binary and package."""

    def __init__(self, executable, package, game=False):
        self.executable = Path(executable).resolve(strict=True)
        self.package = Path(package).resolve(strict=True)
        require(
            self.executable.is_file() and self.package.is_file(),
            "Expected Player and package files",
        )
        if sys.platform == "win32":
            require(
                self.executable.suffix.lower() == ".exe",
                "Expected a native Player executable",
            )
        self.game = game

    def call(self, name, args):
        frames = args.get("frames", PLAYER[name])
        backend = args.get("backend", "automatic")
        capture = name == "player_capture"
        command = [
            str(self.executable),
            "--run-game-package" if self.game else "--run-package",
            str(self.package),
            f"--frames={frames}",
            f"--backend={backend}",
            "--capture-frame" if capture else "--gpu-profile",
        ]
        try:
            proc = subprocess.run(
                command,
                stdin=subprocess.DEVNULL,
                capture_output=True,
                cwd=self.executable.parent,
                timeout=60,
                check=False,
            )
            if proc.returncode:
                return failure(
                    "player_failed",
                    "Native Player failed. Check package, display, backend and capture support.",
                )
            report = parse(proc.stdout.decode())
            expected = "RENDERED_GAME_PACKAGE" if self.game else "RENDERED_STATIC_VIEW"
            require(
                report["status"] == expected
                and report["native_rendering"] is True
                and report["gameplay_loaded"] is False
                and report["drained"] is True
                and report["delivered_frames"] == frames
                and report["presented_frames"] >= frames
                and type(report["software_rasterizer"]) is bool,
                "Incomplete Player result",
            )
            gpu = report["gpu"]
            require(
                gpu["backend"] in ("vulkan", "dx12", "metal")
                and backend in ("automatic", gpu["backend"]),
                "Unexpected graphics backend",
            )
            require(
                type(gpu["last_submission"]) is int
                and gpu["last_submission"] > 0
                and isinstance(gpu["samples"], list)
                and gpu["timing_source"]
                in (
                    "unavailable",
                    "dx12-timestamps",
                    "vulkan-timestamps",
                    "metal-command-buffer",
                ),
                "Invalid GPU report",
            )
            times = []
            last = 0
            for sample in gpu["samples"]:
                sequence = sample["submission"]
                require(
                    type(sequence) is int and last < sequence <= gpu["last_submission"],
                    "Invalid timing order",
                )
                last = sequence
                duration = sample["milliseconds"]
                if duration is not None:
                    require(
                        type(duration) in (int, float)
                        and math.isfinite(duration)
                        and duration >= 0,
                        "Invalid GPU duration",
                    )
                    times.append(duration)
            times.sort()
            gpu["measured_samples"] = len(times)
            gpu["mean_ms"] = math.fsum(times) / len(times) if times else None
            gpu["p95_ms"] = times[math.ceil(len(times) * 0.95) - 1] if times else None
            if capture:
                image = report["capture"]
                require(
                    image["submission"] == gpu["last_submission"]
                    and image["submission"] > 0,
                    "Mismatched capture submission",
                )
                report["pngBase64"] = png(
                    image.pop("rgba8"), image["width"], image["height"], rgba=True
                )
            else:
                require("capture" not in report, "Unexpected readback")
            return {"ok": True, "command": name, "mode": "player", "result": report}
        except subprocess.TimeoutExpired:
            return failure("player_timeout", "Native Player exceeded 60 seconds")
        except OSError:
            return failure("player_unavailable", "Cannot launch the configured Player")
        except (
            KeyError,
            TypeError,
            ValueError,
            OverflowError,
            RecursionError,
            AttributeError,
        ):
            return failure("player_protocol", "Invalid native Player report")


class Commands:
    """One fixed workspace and trusted executable per client session."""

    def __init__(self, root, host, writable=False, player=None):
        self.player = player
        self.root = Path(root).resolve(strict=True)
        self.host = Path(host).resolve()
        self.writable = writable
        self.child = None
        require(
            self.root.is_dir() and not re.search(r"[\x00-\x1f]", str(self.root)),
            "Expected a workspace directory",
        )

    def close(self):
        proc, self.child = self.child, None
        if proc is None:
            return
        try:
            proc.stdin.close()
            proc.wait(timeout=3)
        except (subprocess.TimeoutExpired, OSError):
            proc.kill()
            proc.wait()
        finally:
            proc.stdout.close()

    def live(self, name, args, lines):
        if name == "runtime_start":
            if self.child is not None:
                return failure("conflict", "Stop the active Play snapshot first")
            try:
                self.child = subprocess.Popen(
                    [str(self.host)],
                    cwd=self.host.parent,
                    stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL,
                )
            except OSError:
                return failure("host_unavailable", "Cannot start the native Play host")
        elif self.child is None:
            return failure("not_running", "Use runtime_start in the same session first")
        elif name == "runtime_stop":
            self.close()
            return {"ok": True, "command": name, "result": {"stopped": True}}
        else:
            lines = [LIVE[name]]
        lines.extend(extra_fields(LIVE[name], args))
        proc = self.child

        def exchange():
            proc.stdin.write(("\n".join(map(str, lines)) + "\n").encode())
            proc.stdin.flush()
            return proc.stdout.readline(MAX_LINE + 1)

        try:
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                try:
                    response = pool.submit(exchange).result(timeout=60)
                except concurrent.futures.TimeoutError:
                    proc.kill()
                    raise
            require(response.endswith(b"\n"), "Truncated Play response")
            report = parse(response.decode())
            if not report["ok"]:
                self.close()
            elif name == "runtime_capture":
                frame = report["result"]
                frame["pngBase64"] = png(frame.pop("rgb"))
            return {"command": name, "mode": "session", **report}
        except (
            ValueError,
            KeyError,
            TypeError,
            OSError,
            concurrent.futures.TimeoutError,
        ):
            self.close()
            return failure("host_error", "Play session ended without a valid reply")

    def tools(self):
        for name, (description, schema, _, _) in COMMANDS.items():
            writes = "dryRun" in schema["properties"]
            if name in PLAYER and self.player is None:
                continue
            if self.writable or not writes:
                yield {
                    "name": name,
                    "description": description,
                    "inputSchema": schema,
                    "annotations": {
                        "readOnlyHint": name not in PLAYER
                        and not writes
                        and name
                        not in ("runtime_start", "runtime_advance", "runtime_stop"),
                        "openWorldHint": name in PLAYER,
                        "destructiveHint": writes,
                    },
                }

    def call(self, name, args):
        if not isinstance(name, str) or name not in COMMANDS:
            return failure("unknown_command", "Unknown command")
        _, schema, verb, action = COMMANDS[name]
        try:
            validate(args, schema)
            if name in PLAYER:
                if self.player is None:
                    return failure(
                        "player_disabled",
                        "Configure --player and --package or --game-package at launch",
                    )
                return self.player.call(name, args)
            writes = "dryRun" in schema["properties"]
            mode = "preview" if args.get("dryRun") else "apply" if writes else "read"
            if writes and not self.writable:
                return failure("read_only", "Host did not enable writes")
            lines = [str(self.root), mode, verb]
            if "project" in args:
                lines.append(args["project"])
            if "scene" in args:
                lines.append(args["scene"])
            if verb in LIVE:
                return self.live(verb, args, lines)
            lines.extend(extra_fields(verb, args))
            if verb == "scene_inspect":
                lines.extend([args.get("offset", 0), args.get("limit", 64)])
            if "revision" in args:
                lines.append(args["revision"])
            if verb == "scene_edit":
                edits = [dict(args, op=action)] if action else args["operations"]
                lines.append(len(edits))
                for edit in edits:
                    lines.extend(fields(edit))
            payload = ("\n".join(map(str, lines)) + "\n").encode()
        except (ValueError, OverflowError) as exc:
            return failure("invalid_argument", str(exc))
        try:
            proc = subprocess.run(
                [str(self.host)],
                input=payload,
                capture_output=True,
                cwd=self.host.parent,
                timeout=60,
                check=False,
            )
            report = parse(proc.stdout.decode())
            if (
                not isinstance(report, dict)
                or type(report.get("ok")) is not bool
                or (report["ok"], proc.returncode)
                not in (
                    (True, 0),
                    (False, 1),
                )
            ):
                raise Invalid("Invalid native response")
            if verb == "capture_screenshot" and report["ok"]:
                frame = report["result"]
                frame["pngBase64"] = png(frame.pop("rgb"))
        except subprocess.TimeoutExpired:
            return failure(
                "timeout", "Host timed out. Inspect the scene before retrying."
            )
        except OSError:
            return failure(
                "host_unavailable",
                "Supply a trusted NexoraCommandHost executable via --host",
            )
        except (ValueError, RecursionError):
            return failure(
                "host_error",
                "Invalid native response. Inspect the scene before retrying.",
            )
        return {"command": name, "mode": mode, **report}


def rpc_error(identifier, code, message):
    return {
        "jsonrpc": "2.0",
        "id": identifier,
        "error": {"code": code, "message": message},
    }


class Session:
    def __init__(self, commands):
        self.commands = commands
        self.protocol = None
        self.ready = False

    def request(self, request):
        if (
            not isinstance(request, dict)
            or request.get("jsonrpc") != "2.0"
            or not isinstance(request.get("method"), str)
            or type(request.get("id", 0)) not in (int, str)
        ):
            return rpc_error(None, -32600, "Invalid request")
        method = request["method"]
        params = request.get("params", {})
        if "id" not in request:
            if (
                method == "notifications/initialized"
                and self.protocol
                and isinstance(params, dict)
            ):
                self.ready = True
            return None
        identifier = request["id"]
        if not isinstance(params, dict):
            return rpc_error(identifier, -32602, "Expected object params")
        if method == "ping":
            result = {}
        elif method == "initialize" and self.protocol is None:
            requested = params.get("protocolVersion")
            if (
                not isinstance(requested, str)
                or not isinstance(params.get("capabilities"), dict)
                or not isinstance(params.get("clientInfo"), dict)
            ):
                return rpc_error(identifier, -32602, "Invalid initialization")
            self.protocol = requested if requested in PROTOCOLS else PROTOCOLS[0]
            result = {
                "protocolVersion": self.protocol,
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "nexora", "version": VERSION},
            }
        elif not self.ready:
            return rpc_error(identifier, -32002, "Server not initialized")
        elif method == "tools/list":
            result = {"tools": list(self.commands.tools())}
        elif method == "tools/call":
            name = params.get("name")
            if not isinstance(name, str) or name not in {
                t["name"] for t in self.commands.tools()
            }:
                return rpc_error(identifier, -32602, "Unknown or disabled tool")
            report = self.commands.call(name, params.get("arguments", {}))
            image = report.get("result", {}).pop("pngBase64", None)
            result = {
                "isError": not report["ok"],
                "content": [{"type": "text", "text": encode(report)}],
            }
            if image:
                result["content"].append(
                    {"type": "image", "mimeType": "image/png", "data": image}
                )
            if self.protocol >= "2025-06-18":
                result["structuredContent"] = report
        else:
            return rpc_error(identifier, -32601, "Method not found")
        return {"jsonrpc": "2.0", "id": identifier, "result": result}


def serve(commands, rpc):
    session = Session(commands)
    stream = sys.stdin.buffer
    while line := stream.readline(MAX_LINE + 1):
        if len(line) > MAX_LINE:
            while line and not line.endswith(b"\n"):
                line = stream.readline(MAX_LINE + 1)
            reply = (
                rpc_error(None, -32600, "Message exceeds 1 MiB")
                if rpc
                else failure("limit", "Message exceeds 1 MiB")
            )
        else:
            try:
                request = parse(line.decode())
                if rpc:
                    reply = session.request(request)
                elif isinstance(request, dict):
                    reply = commands.call(
                        request.get("name"), request.get("arguments", {})
                    )
                else:
                    reply = failure("invalid_argument", "Expected a command object")
            except (ValueError, RecursionError, OverflowError):
                reply = (
                    rpc_error(None, -32700, "Invalid JSON")
                    if rpc
                    else failure("invalid_argument", "Invalid JSON")
                )
        if reply is not None:
            print(encode(reply), flush=True)


class Parser(argparse.ArgumentParser):
    def error(self, message):
        self.exit(2, encode(failure("invalid_argument", message)) + "\n")


def main():
    parser = Parser(description=__doc__, allow_abbrev=False)
    parser.add_argument(
        "--root", type=Path, default=Path.cwd(), help="Workspace containing projects"
    )
    parser.add_argument(
        "--host",
        type=Path,
        default=Path(__file__).with_name(
            "NexoraCommandHost.exe" if sys.platform == "win32" else "NexoraCommandHost"
        ),
    )
    parser.add_argument(
        "--write", action="store_true", help="Enable edits for this process"
    )
    parser.add_argument(
        "--player", type=Path, help="Trusted native NexoraProjectPlayer executable"
    )
    packages = parser.add_mutually_exclusive_group()
    packages.add_argument("--package", type=Path, help="Fixed static project package")
    packages.add_argument(
        "--game-package", type=Path, help="Fixed multi-scene game package"
    )
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument(
        "--json", action="store_true", help="JSON is the default output"
    )
    parser.add_argument("--args", help="Additional command arguments as a JSON object")
    parser.add_argument(
        "group", help="commands, mcp, session, or a group listed by commands"
    )
    parser.add_argument("action", nargs="?")
    parser.add_argument("project", nargs="?")
    parser.add_argument("scene", nargs="?")
    options = parser.parse_args()
    try:
        package = options.package or options.game_package
        require(
            bool(options.player) == bool(package),
            "Supply --player with exactly one package",
        )
        player = (
            Player(options.player, package, options.game_package is not None)
            if package
            else None
        )
        commands = Commands(options.root, options.host, options.write, player)
        if options.group in ("commands", "mcp", "session"):
            require(
                not any(
                    (
                        options.action,
                        options.project,
                        options.scene,
                        options.args,
                        options.dry_run,
                    )
                ),
                "Unexpected arguments",
            )
            if options.group in ("mcp", "session"):
                try:
                    serve(commands, options.group == "mcp")
                finally:
                    commands.close()
                return 0
            report = {"ok": True, "tools": list(commands.tools())}
        else:
            arguments = parse(options.args) if options.args else {}
            require(isinstance(arguments, dict), "Expected an argument object")
            for key in ("project", "scene"):
                if value := getattr(options, key):
                    require(key not in arguments, f"Duplicate {key}")
                    arguments[key] = value
            if options.dry_run:
                arguments["dryRun"] = True
            name = f"{options.group}_{options.action}"
            require(
                name not in LIVE, "Use session or mcp for retained runtime commands"
            )
            report = commands.call(name, arguments)
    except (ValueError, OSError, RecursionError) as exc:
        print(encode(failure("invalid_argument", str(exc))), file=sys.stderr)
        return 2
    print(encode(report))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
