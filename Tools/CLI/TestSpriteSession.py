"""Exercise native 2D edits, V3 handoff and immediate re-saves across processes."""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Tests/EditorImGui"))
from LinuxDisplayAcceptance import start_xvfb

FIXTURE, MODULE, PLAYER, XVFB = sys.argv[1:]
CLIENT = Path(__file__).with_name("nexora.py")


class SpriteSession(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="nexora-sprite-session-")
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        game = root / "masked sprites.nxgame"
        self.file = root / "sprites.nxsession"
        second = root / "second.so"
        shutil.copyfile(MODULE, second)
        third = root / "third.so"
        shutil.copyfile(MODULE, third)
        subprocess.run([FIXTURE, "--write-game", game], check=True, timeout=15)
        server, display = start_xvfb(XVFB, "1280x720x24")
        self.addCleanup(server.wait, timeout=5)
        self.addCleanup(server.terminate)
        self.assertTrue(display)
        self.env = dict(os.environ, DISPLAY=display)
        self.command = [
            sys.executable,
            "-I",
            CLIENT,
            "--write",
            "--player",
            PLAYER,
            "--game-package",
            game,
            "--gameplay-module",
            MODULE,
            "--reload-module",
            second,
            "--reload-module",
            third,
            "--session-file",
            self.file,
            "session",
        ]

    def run_session(self, *calls, errors=None):
        payload = "".join(
            json.dumps({"name": name, "arguments": args}) + "\n" for name, args in calls
        )
        process = subprocess.run(
            self.command,
            check=False,
            env=self.env,
            input=payload,
            capture_output=True,
            text=True,
            timeout=45,
        )
        self.assertEqual(process.returncode, 0, process.stderr + process.stdout[:512])
        rows = [json.loads(line) for line in process.stdout.splitlines()]
        self.assertEqual(
            [None if row["ok"] else row["code"] for row in rows],
            errors or [None] * len(calls),
            process.stderr + process.stdout[:512],
        )
        return [row.get("result") for row in rows]

    def resave(self, saved, tick, generation):
        request = {"sessionRevision": saved["sessionRevision"]}
        resumed, again, _ = self.run_session(
            ("player_start", dict(request, backend="vulkan")),
            ("player_session_save", request),
            ("player_stop", {}),
        )
        self.assertEqual(
            (resumed["tick"], resumed["moduleGeneration"]), (tick, generation)
        )
        self.assertEqual(again["format"], saved["format"])
        self.assertIn(
            b"NPS3", bytes.fromhex(json.loads(self.file.read_bytes())["world"])
        )
        return {"backend": "vulkan", "sessionRevision": again["sessionRevision"]}

    def test_sprite_reload(self):
        _, _, edited, first, _ = self.run_session(
            ("player_start", {"backend": "vulkan"}),
            ("player_step", {"frames": 1}),
            ("player_snapshot", {}),
            ("player_session_save", {"sessionRevision": "0"}),
            ("player_stop", {}),
        )
        self.assertEqual(first["format"], "NexoraSession1")
        # Only camera and tint changed. There is no live pool to force a full save.
        launch = self.resave(first, 1, 1)
        _, restored, _, _, step, changed, saved, _, logs = self.run_session(
            ("player_start", launch),
            ("player_snapshot", {}),
            ("player_step", {"frames": 1}),
            ("gameplay_reload_module", {}),
            ("player_step", {"frames": 1}),
            ("player_snapshot", {}),
            ("player_session_save", {"sessionRevision": launch["sessionRevision"]}),
            ("player_stop", {}),
            ("player_logs", {}),
        )
        self.assertTrue(
            restored["pngBase64"] == edited["pngBase64"],
            "tint or camera changed after restore",
        )
        self.assertTrue(
            restored["pngBase64"] != changed["pngBase64"], "pooled Sprite is invisible"
        )
        self.assertEqual((step["tick"], step["moduleGeneration"]), (3, 2))
        self.assertEqual(saved["format"], "NexoraSession2")
        self.assertIn("Sprite handle restored at tick 2", logs["stderr"])
        launch = self.resave(saved, 3, 2)
        _, resumed, step, third, last, _, logs = self.run_session(
            ("player_start", launch),
            ("player_snapshot", {}),
            ("player_step", {"frames": 1}),
            ("gameplay_reload_module", {}),
            ("player_session_save", {"sessionRevision": launch["sessionRevision"]}),
            ("player_stop", {}),
            ("player_logs", {}),
        )
        self.assertTrue(
            resumed["pngBase64"] == changed["pngBase64"], "post-reload frame changed"
        )
        self.assertEqual((step["tick"], step["moduleGeneration"]), (4, 2))
        self.assertIn("Sprite handoff tick 2", logs["stderr"])
        self.assertIn("Sprite import tick 3", logs["stderr"])
        self.assertIn("Sprite handle restored at tick 3", logs["stderr"])

        self.assertEqual(third["moduleGeneration"], 3)
        self.resave(last, 4, 3)
        # Recompute the outer checksum. Native validation must reject a wrong
        # resolved binding signature even with an otherwise intact payload.
        data = json.loads(self.file.read_bytes())
        del data["checksum"]
        world, edits = re.subn(
            rb" SP2 ([0-9]+) ",
            lambda m: b" SP2 " + str(int(m[1]) ^ 1).encode("ascii") + b" ",
            bytes.fromhex(data["world"]),
            count=1,
        )
        self.assertEqual(edits, 1)
        data["world"] = world.hex()
        encoded = json.dumps(data, separators=(",", ":")).encode("ascii")
        data["checksum"] = hashlib.sha256(encoded).hexdigest()
        self.file.write_bytes(json.dumps(data).encode("ascii"))
        [record] = self.run_session(("player_session_inspect", {}))
        self.run_session(
            (
                "player_start",
                {"backend": "vulkan", "sessionRevision": record["sessionRevision"]},
            ),
            ("player_status", {}),
            errors=["invalid_checkpoint", "not_running"],
        )


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
