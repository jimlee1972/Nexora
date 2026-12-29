"""Subprocess contract checks against the actual authoring library."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HOST = Path(sys.argv.pop(1)).resolve()
CLIENT = Path(__file__).with_name("nexora.py")


class Commands(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.base = [
            sys.executable,
            "-I",
            str(CLIENT),
            "--host",
            str(HOST),
            "--root",
            str(self.root),
        ]

    def cli(self, command, args=None, writable=True, error=None):
        options = self.base + (["--write"] if writable else []) + command.split()
        if args is not None:
            options.extend(["--args", json.dumps(args)])
        run = subprocess.run(options, check=False, capture_output=True, timeout=30)
        self.assertEqual(run.returncode, 1 if error else 0, (run.stdout, run.stderr))
        value = json.loads(run.stdout)
        self.assertEqual(value["ok"], not error)
        if error:
            self.assertEqual(value["code"], error)
            return None
        return value.get("result", value)

    def test_transaction(self):
        self.cli("project create Game", writable=False, error="read_only")
        self.cli("project create Game --dry-run")
        self.assertEqual(list(self.root.iterdir()), [])
        self.cli("project create ../Game", error="invalid_argument")
        self.cli("project create Game")
        self.cli("project create Game", error="conflict")
        self.assertEqual(self.cli("project list")["projects"], ["Game"])
        self.cli("scene create Game Main")
        self.cli("scene create Game Main", error="conflict")
        path = self.root / "Game" / "Main.scene"
        baseline = path.read_bytes()
        scene = self.cli("scene inspect Game Main", writable=False)
        args = {
            "revision": scene["revision"],
            "operations": [
                {"op": "create", "name": "Player"},
                {"op": "create", "name": "Camera", "kind": "Camera"},
            ],
        }
        self.assertEqual(self.cli("scene edit Game Main --dry-run", args)["total"], 2)
        self.assertEqual(path.read_bytes(), baseline)
        result = self.cli("scene edit Game Main", args)
        self.cli("scene edit Game Main", args, error="conflict")
        player, camera = result["affectedIds"]
        saved = path.read_bytes()
        edit = {
            "revision": result["revision"],
            "operations": [
                {"op": "position", "id": player, "value": [1, 2, 3]},
                {"op": "add", "id": player, "component": "Light"},
                {"op": "parent", "id": camera, "parent": player},
                {"op": "parent", "id": player, "parent": camera},
            ],
        }
        self.cli("scene edit Game Main", edit, error="edit_failed")
        self.assertEqual(path.read_bytes(), saved)
        edit["operations"].pop()
        changed = self.cli("scene edit Game Main", edit)
        inspected = self.cli("scene inspect Game Main")
        self.assertEqual(changed["revision"], inspected["revision"])
        self.assertEqual(inspected["entities"][0]["position"], [1, 2, 3])
        self.assertIn("Light", inspected["entities"][0]["components"])
        self.cli(
            "scene undo Game Main", {"revision": result["revision"]}, error="conflict"
        )
        self.cli("scene undo Game Main", {"revision": changed["revision"]})
        self.assertEqual(saved, path.read_bytes())
        self.assertEqual(self.cli("project validate Game")["scenes"], ["Main"])
        path.write_bytes(b"corrupt")
        self.cli("project validate Game", error="invalid_scene")

    def test_boundaries(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        scene = self.cli("scene inspect Game Main")
        self.cli(
            "entity create Game Main",
            {"name": "bad\nname", "revision": scene["revision"]},
            error="invalid_argument",
        )
        self.cli("scene inspect Game Main", {"limit": True}, error="invalid_argument")
        self.cli("scene inspect Game Main", {"root": "/tmp"}, error="invalid_argument")
        try:
            (self.root / "Game" / "Other.scene").symlink_to(
                self.root / "Game" / "Main.scene"
            )
        except OSError:
            self.skipTest("Creating symlinks requires platform permission")
        self.cli("scene inspect Game Other", error="unsafe_path")

    def test_mcp(self):
        def request(method, number, **params):
            return {"jsonrpc": "2.0", "method": method, "id": number, "params": params}

        messages = [
            request("tools/list", 0),
            request(
                "initialize",
                1,
                capabilities={},
                protocolVersion="2025-06-18",
                clientInfo={"name": "test", "version": "1"},
            ),
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            request("tools/list", 2),
            request(
                "tools/call", 3, name="project_create", arguments={"project": "Game"}
            ),
            request("tools/call", 4, name="project_list"),
            request(
                "tools/call",
                5,
                name="project_inspect",
                arguments={"project": "../Game"},
            ),
            request("ping", 6),
        ]
        for writable in (False, True):
            options = self.base + (["--write"] if writable else [])
            payload = "".join(json.dumps(msg) + "\n" for msg in messages)
            run = subprocess.run(
                options + ["mcp"],
                input=payload.encode(),
                capture_output=True,
                check=True,
                timeout=30,
            )
            rows = [json.loads(line) for line in run.stdout.splitlines()]
            self.assertEqual([row["id"] for row in rows], list(range(7)))
            self.assertEqual(rows[0]["error"]["code"], -32002)
            self.assertIn("tools", rows[1]["result"]["capabilities"])
            self.assertEqual(
                rows[2]["result"]["tools"],
                self.cli("commands", writable=writable)["tools"],
            )
            if writable:
                self.assertFalse(rows[3]["result"]["isError"])
            else:
                self.assertIn("error", rows[3])
            projects = rows[4]["result"]["structuredContent"]["result"]["projects"]
            self.assertEqual(projects, ["Game"] if writable else [])
            self.assertTrue(rows[5]["result"]["isError"])
            self.assertEqual(rows[6]["result"], {})


if __name__ == "__main__":
    unittest.main()
