#!/usr/bin/env python3
"""Nexora headless commands and MCP stdio transport. Python 3.10+, standard library."""

import argparse
import json
import math
import re
import subprocess
import sys
from pathlib import Path

VERSION = "1.0"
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
ACTIONS = {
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
for action, spec in ACTIONS.items():
    prefix = "component" if action in ("add", "remove") else "entity"
    register(
        f"{prefix}_{action}",
        f"Scene edit: {action}. Supply the scene_inspect revision. "
        "Transforms are local, quaternion XYZW. Deleting a node can delete descendants.",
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
    if op == "create":
        return [op, edit.get("parent", "0"), edit.get("kind", "Entity"), edit["name"]]
    return [
        op,
        edit["id"],
        *[edit[k] for k in ("name", "parent", "component") if k in edit],
        *edit.get("value", []),
    ]


def failure(code, message):
    return {"ok": False, "code": code, "message": message}


class Commands:
    """One fixed workspace and trusted executable per client session."""

    def __init__(self, root, host, writable=False):
        self.root = Path(root).resolve(strict=True)
        self.host = Path(host).resolve()
        self.writable = writable
        require(
            self.root.is_dir() and not re.search(r"[\x00-\x1f]", str(self.root)),
            "Expected a workspace directory",
        )

    def tools(self):
        for name, (description, schema, _, _) in COMMANDS.items():
            writes = "dryRun" in schema["properties"]
            if self.writable or not writes:
                yield {
                    "name": name,
                    "description": description,
                    "inputSchema": schema,
                    "annotations": {"readOnlyHint": not writes, "openWorldHint": False},
                }

    def call(self, name, args):
        if not isinstance(name, str) or name not in COMMANDS:
            return failure("unknown_command", "Unknown command")
        _, schema, verb, action = COMMANDS[name]
        try:
            validate(args, schema)
            writes = "dryRun" in schema["properties"]
            mode = "preview" if args.get("dryRun") else "apply" if writes else "read"
            if writes and not self.writable:
                return failure("read_only", "Host did not enable writes")
            lines = [str(self.root), mode, verb]
            if "project" in args:
                lines.append(args["project"])
            if "scene" in args:
                lines.append(args["scene"])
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
            result = {
                "isError": not report["ok"],
                "content": [{"type": "text", "text": encode(report)}],
            }
            if self.protocol >= "2025-06-18":
                result["structuredContent"] = report
        else:
            return rpc_error(identifier, -32601, "Method not found")
        return {"jsonrpc": "2.0", "id": identifier, "result": result}


def serve(commands):
    session = Session(commands)
    stream = sys.stdin.buffer
    while line := stream.readline(MAX_LINE + 1):
        if len(line) > MAX_LINE:
            while line and not line.endswith(b"\n"):
                line = stream.readline(MAX_LINE + 1)
            reply = rpc_error(None, -32600, "Message exceeds 1 MiB")
        else:
            try:
                reply = session.request(parse(line.decode()))
            except (ValueError, RecursionError, OverflowError):
                reply = rpc_error(None, -32700, "Invalid JSON")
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
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument(
        "--json", action="store_true", help="JSON is the default output"
    )
    parser.add_argument("--args", help="Additional command arguments as a JSON object")
    parser.add_argument(
        "group", help="commands, mcp, project, scene, entity or component"
    )
    parser.add_argument("action", nargs="?")
    parser.add_argument("project", nargs="?")
    parser.add_argument("scene", nargs="?")
    options = parser.parse_args()
    try:
        commands = Commands(options.root, options.host, options.write)
        if options.group in ("commands", "mcp"):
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
            if options.group == "mcp":
                serve(commands)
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
            report = commands.call(f"{options.group}_{options.action}", arguments)
    except (ValueError, OSError, RecursionError) as exc:
        print(encode(failure("invalid_argument", str(exc))), file=sys.stderr)
        return 2
    print(encode(report))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
