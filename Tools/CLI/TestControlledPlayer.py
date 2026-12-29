"""Native Linux acceptance from source authoring through controlled Vulkan readback."""

import base64
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Tests/EditorImGui"))
from LinuxDisplayAcceptance import start_xvfb

HOST, PLAYER, XVFB = sys.argv[1:]


class ControlledPlayer(unittest.TestCase):
    def request(self, name, error=None, **args):
        self.client.stdin.write(json.dumps({"name": name, "arguments": args}) + "\n")
        self.client.stdin.flush()
        row = json.loads(self.client.stdout.readline())
        if error:
            self.assertEqual(row.get("code"), error, row)
            return None
        self.assertTrue(row["ok"], row)
        return row["result"]

    def test_build_run_reload(self):
        server, display = start_xvfb(XVFB, "1280x720x24")
        self.addCleanup(server.wait, timeout=5)
        self.addCleanup(server.terminate)
        self.assertTrue(display)
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.client = subprocess.Popen(
            [
                sys.executable,
                "-I",
                str(Path(__file__).with_name("nexora.py")),
                "--host",
                HOST,
                "--player",
                PLAYER,
                "--root",
                root.name,
                "--write",
                "session",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            env=dict(os.environ, DISPLAY=display),
        )
        self.addCleanup(self.client.stdout.close)
        self.addCleanup(self.client.wait, timeout=10)
        self.addCleanup(self.client.stdin.close)
        project = {"project": "Demo"}
        scene = {**project, "scene": "Main"}
        call = self.request
        call("project_create", **project)
        revision = call("scene_create", **scene)["revision"]
        call("project_build", **scene, revision=revision, error="build_failed")
        call(
            "mesh_create",
            **project,
            name="Triangle",
            vertices=[[-1, -1, 0], [1, -1, 0], [0, 1, 0]],
            triangles=[[0, 1, 2]],
        )
        uuid = call("asset_import", **project)["assets"][0]["uuid"]
        created = call(
            "scene_edit",
            **scene,
            revision=revision,
            operations=[
                {"op": "create", "name": "View", "kind": "Camera"},
                {"op": "create", "name": "Actor"},
            ],
        )
        camera, actor = created["affectedIds"]
        edited = call(
            "scene_edit",
            **scene,
            revision=created["revision"],
            operations=[
                {"op": "position", "id": camera, "value": [0, 0, 5]},
                {"op": "mesh", "id": actor, "asset": uuid},
            ],
        )
        edit = {**scene, "revision": edited["revision"]}
        preview = call("project_build", **edit, dryRun=True)
        self.assertFalse((Path(root.name) / "Demo" / preview["package"]).exists())
        build = call("project_build", **edit)
        self.assertGreater(build["bytes"], 0)
        path = Path(root.name) / "Demo" / build["package"]
        original = path.read_bytes()
        call("project_build", **scene, revision=revision, error="conflict")
        self.assertEqual(path.read_bytes(), original)
        program = call(
            "gameplay_create",
            **edit,
            rules=[
                {"device": 1, "control": 71, "velocity": [6, 0, 0]},
                {"device": 2, "control": 0, "velocity": [0, 6, 0]},
                {"device": 3, "control": 32, "velocity": [0, 0, 6]},
            ],
        )
        bound = call(
            "gameplay_bind", **edit, id=actor, scriptRevision=program["scriptRevision"]
        )
        start = call("player_start", **scene, backend="vulkan")
        self.assertEqual(start["tick"], 0)
        self.assertEqual(start["scriptTarget"], actor)
        for device, control, value in [(1, 71, 1), (2, 0, 1), (3, 32, -0.5)]:
            call("player_input", device=device, control=control, value=value)
        call("player_pointer", position=[40, 60], wheel=[0, 1])
        self.assertEqual(call("player_step", frames=5)["tick"], 5)
        state = call("player_status", id=actor)
        self.assertEqual(state["pendingInputs"], 0)
        for actual, expected in zip(state["position"], [0.5, 0.5, -0.25], strict=True):
            self.assertAlmostEqual(actual, expected)
        new_rules = [{"device": 0, "control": 0, "velocity": [-6, 0, 0]}]
        call(
            "gameplay_update",
            **edit,
            rules=new_rules,
            scriptRevision=program["scriptRevision"],
            error="conflict",
        )
        call(
            "gameplay_update",
            **edit,
            rules=new_rules,
            scriptRevision=bound["scriptRevision"],
        )
        self.assertEqual(call("gameplay_reload")["tick"], 5)
        call("player_step", frames=5)
        self.assertAlmostEqual(call("player_status", id=actor)["position"][0], 0)
        image = call("player_snapshot")
        self.assertEqual(image["tick"], 10)
        self.assertTrue(base64.b64decode(image["pngBase64"]).startswith(b"\x89PNG"))
        self.assertEqual(call("player_profile")["gpu"]["backend"], "vulkan")
        self.assertTrue(call("player_resume")["running"])
        self.assertFalse(call("player_pause")["running"])
        self.assertIn("game.log", call("player_logs"))
        call("player_stop")
        self.assertEqual(call("player_errors")["exitCode"], 0)
        call("player_status", error="not_running")
        self.assertEqual(path.read_bytes(), original)
        mesh = Path(root.name) / "Demo/Content/Triangle.obj"
        mesh.write_text(mesh.read_text().replace("v -1 -1 0", "v -2 -1 0"))
        call("project_output", **scene, error="conflict")
        call("project_build", **edit)
        call("entity_rename", **edit, id=actor, name="Changed")
        call("player_start", **scene, error="conflict")


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
