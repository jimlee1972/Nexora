"""Native Linux acceptance from source authoring through controlled Vulkan readback."""

import base64
import json
import math
import os
import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Tests/EditorImGui"))
from LinuxDisplayAcceptance import start_xvfb

HOST, PLAYER, XVFB = sys.argv[1:4]
FONT = sys.argv[4] if len(sys.argv) > 4 else ""


class ControlledPlayer(unittest.TestCase):
    def request(self, tool, error=None, **args):
        self.client.stdin.write(json.dumps({"name": tool, "arguments": args}) + "\n")
        self.client.stdin.flush()
        row = json.loads(self.client.stdout.readline())
        if error:
            self.assertEqual(row.get("code"), error, row)
            return row
        self.assertTrue(row["ok"], row)
        return row["result"]

    def launch(self, root, display, game=None):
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
                *(
                    [
                        "--session-file",
                        str(Path(root.name) / "game.nxsession"),
                        "--game-package",
                        str(game),
                        "--replay-file",
                        str(Path(root.name) / "game.nxreplay"),
                    ]
                    if game
                    else ["--session-file", str(Path(root.name) / "project.nxsession")]
                ),
                *(["--font", FONT] if FONT and not game else []),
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

    def test_build_run_reload(self):
        server, display = start_xvfb(XVFB, "1280x720x24")
        self.addCleanup(server.wait, timeout=5)
        self.addCleanup(server.terminate)
        self.assertTrue(display)
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.launch(root, display)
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
                {"op": "create", "name": "Sun", "kind": "Light"},
            ],
        )
        camera, actor, light = created["affectedIds"]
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
        # No setup calls yet. Restore held input and one queued release together.
        call("player_input", device=2, control=0, value=0)
        first = call("player_checkpoint_save", checkpointRevision="0")
        call("player_stop")
        resumed = call(
            "player_start",
            **scene,
            backend="vulkan",
            checkpointRevision=first["checkpointRevision"],
        )
        self.assertEqual((resumed["tick"], resumed["pendingInputs"]), (5, 1))
        call("player_step", frames=1)
        for actual, expected in zip(
            call("player_status", id=actor)["position"], [0.6, 0.5, -0.3], strict=True
        ):
            self.assertAlmostEqual(actual, expected)
        call("player_stop")
        call(
            "player_start",
            **scene,
            backend="vulkan",
            checkpointRevision=first["checkpointRevision"],
        )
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
        call(
            "player_checkpoint_save",
            checkpointRevision=first["checkpointRevision"],
            error="conflict",
        )
        call("player_session_save", sessionRevision="0", error="conflict")
        self.assertEqual(call("gameplay_reload")["tick"], 5)
        call("player_step", frames=5)
        self.assertAlmostEqual(call("player_status", id=actor)["position"][0], 0)
        call("player_profile", baseline="invalid", error="invalid_argument")
        base = call("player_profile", baseline="set")["gpu"]["allocations"]
        delta = base["since_baseline"]
        self.assertEqual(delta["new_count"], 0)
        self.assertEqual(delta["released_count"], 0)
        self.assertEqual(delta["largest"], [])
        self.assertEqual(delta["largest_sites"], [])
        self.assertEqual(delta["site_count"], 0)
        self.assertEqual(delta["transient_count"], 0)
        self.assertEqual(delta["transient_bytes"], 0)
        image = call("player_snapshot")
        self.assertEqual(image["tick"], 10)
        self.assertTrue(base64.b64decode(image["pngBase64"]).startswith(b"\x89PNG"))
        live = call("player_profile")["gpu"]
        self.assertEqual(live["backend"], "vulkan")
        self.assertEqual(image["gpu"]["last_submission"], live["last_submission"])
        for gpu in (image["gpu"], live):
            counts = gpu["completed_frames"]
            self.assertEqual(
                counts["graphics"], len(gpu["samples"]) + counts["outside_samples"]
            )
            self.assertGreater(counts["graphics"], 0)
            self.assertLessEqual(counts["graphics"], gpu["last_submission"])
            self.assertGreaterEqual(counts["graphics_timed"], gpu["measured_samples"])
            current = gpu["allocations"]
            change = current["since_baseline"]
            self.assertEqual(change["checkpoint"], delta["checkpoint"])
            for key in ("count", "bytes"):
                self.assertEqual(
                    current[key],
                    base[key] + change["new_" + key] - change["released_" + key],
                )
            self.assertEqual(len(change["largest"]), min(16, change["new_count"]))
            self.assertGreaterEqual(
                change["transient_bytes"], change["transient_count"]
            )
            self.assertGreaterEqual(change["transient_count"], 0)
            sites = change["largest_sites"]
            self.assertEqual(len(sites), min(16, change["site_count"]))
            self.assertEqual(
                len({(s["source"], s["line"], s["local"]) for s in sites}), len(sites)
            )
            self.assertEqual(sites, sorted(sites, key=lambda site: -site["bytes"]))
            if change["site_count"] <= 16:
                for key in ("count", "bytes"):
                    self.assertEqual(
                        sum(site[key] for site in sites), change["new_" + key]
                    )
            for row in change["largest"]:
                self.assertGreater(int(row["id"]), int(delta["checkpoint"]))
        cleared = call("player_profile", baseline="clear")["gpu"]
        self.assertIsNone(cleared["allocations"]["since_baseline"])
        self.assertIsNone(
            call("player_profile")["gpu"]["allocations"]["since_baseline"]
        )
        self.exercise_live_tools(call, root, camera, actor, light, image)
        preview = call("player_preset_save", presetRevision="0", dryRun=True)
        self.assertFalse(call("preset_inspect", **scene)["exists"])
        saved = call("player_preset_save", presetRevision="0")
        token = saved["presetRevision"]
        self.assertEqual(preview["presetRevision"], token)
        call("player_preset_save", presetRevision="0", error="conflict")
        preset = call("preset_inspect", **scene)
        self.assertEqual(len(preset["steps"]), saved["calls"])
        self.assertNotIn("audio_play", [op["name"] for op in preset["steps"]])
        if call("player_scenes")["animation"]:
            call("animation_pause", paused=False)
            call("player_step", frames=2)
        call(
            "physics3d_sphere",
            id=camera,
            motion="dynamic",
            radius=1,
            velocity=[0, 0, 0],
            gravity=0,
            trigger=False,
        )
        call(
            "physics3d_angular",
            id=camera,
            mass=2,
            momentum=[0, 0, 1],
            torque=[0, 0, 0.5],
            damping=0.1,
        )
        call("physics3d_surface", id=camera, friction=0.75, restitution=0.25)
        active = None
        if call("audio_status")["available"]:
            active = call("audio_play", source="10", bus="sfx", loop=True, gain=0.4)[
                "voice"
            ]
        call("player_step", frames=1)
        if active:
            call("audio_voice", voice=active, action="pause", gain=0)
            self.assertEqual(
                call("audio_voice", voice=active, action="status", gain=0)["cursor"],
                800,
            )

        def progress():
            data = [
                call("player_status", id=target)["position"]
                for target in (actor, light)
            ]
            data.extend(
                [
                    call("physics3d_status", id=camera)["momentum"],
                    call("player_status", id=camera)["rotation"],
                ]
            )
            if call("player_scenes")["animation"]:
                data.extend(
                    [
                        call("animation_status"),
                        call("animation_skin_status", id=actor, vertex=0)["position"],
                    ]
                )
            return data

        before_save = progress()
        old = first["checkpointRevision"]
        preview = call("player_checkpoint_save", checkpointRevision=old, dryRun=True)
        self.assertEqual(call("checkpoint_inspect", **scene)["checkpointRevision"], old)
        checkpoint = call("player_checkpoint_save", checkpointRevision=old)
        self.assertEqual(preview, checkpoint)
        current = checkpoint["checkpointRevision"]
        info = call("checkpoint_inspect", **scene)
        self.assertNotIn("state", info)
        self.assertEqual(info["tick"], checkpoint["tick"])
        direct = call("player_session_save", sessionRevision="0")
        call("player_step", frames=2)
        continued = progress()
        call("player_stop")
        resumed = call(
            "player_start",
            **scene,
            backend="vulkan",
            sessionRevision=direct["sessionRevision"],
        )
        self.assertEqual(resumed["scriptGeneration"], 2)
        self.assertEqual(resumed["scriptTarget"], actor)
        self.assertEqual(call("player_status", id=camera)["camera"]["verticalFov"], 58)
        self.assertEqual(
            call("player_preset_save", presetRevision=token, dryRun=True)["calls"],
            len(
                json.loads((Path(root.name) / "project.nxsession").read_text())["steps"]
            ),
        )
        for expected in (before_save, continued):
            for left, right in zip(progress(), expected, strict=True):
                if isinstance(left, dict):
                    self.assertEqual(left, right)
                else:
                    for actual, wanted in zip(left, right, strict=True):
                        self.assertAlmostEqual(actual, wanted, places=5)
            call("player_step", frames=2)
        self.exercise_compact_save(
            call, root, scene, direct["sessionRevision"], token, preset, camera, actor
        )
        call("player_stop")
        call("player_start", **scene, checkpointRevision=old, error="conflict")
        call(
            "player_start",
            **scene,
            checkpointRevision=current,
            presetRevision=token,
            error="invalid_argument",
        )
        restored = call(
            "player_start", **scene, backend="vulkan", checkpointRevision=current
        )
        self.assertEqual(restored["tick"], checkpoint["tick"])
        surface = call("physics3d_status", id=camera)
        self.assertEqual((surface["friction"], surface["restitution"]), (0.75, 0.25))
        if active:
            self.assertEqual(
                call("audio_voice", voice=active, action="status", gain=0)["cursor"],
                800,
            )
        for expected in (before_save, continued):
            for left, right in zip(progress(), expected, strict=True):
                if isinstance(left, dict):
                    self.assertEqual(left, right)
                else:
                    for actual, wanted in zip(left, right, strict=True):
                        self.assertAlmostEqual(actual, wanted, places=5)
            call("player_step", frames=2)
        if active:
            self.assertEqual(
                call("audio_voice", voice=active, action="status", gain=0)["cursor"],
                800,
            )
            call("audio_voice", voice=active, action="resume", gain=0)
            call("player_step", frames=1)
            self.assertEqual(
                call("audio_voice", voice=active, action="status", gain=0)["cursor"], 0
            )
            source = next(
                step for step in preset["steps"] if step["name"] == "audio_source"
            )
            call("audio_source", **source["arguments"])
            call(
                "player_checkpoint_save",
                checkpointRevision=current,
                dryRun=True,
                error="unsupported_voice",
            )
            call("audio_voice", voice=active, action="stop", gain=0)
            self.assertEqual(
                call("checkpoint_inspect", **scene)["checkpointRevision"], current
            )
        self.assertTrue(call("player_resume")["running"])
        self.assertFalse(call("player_pause")["running"])
        self.assertIn("game.log", call("player_logs"))
        call("player_stop")
        self.assertEqual(call("player_errors")["exitCode"], 0)
        call("player_status", error="not_running")
        self.assertEqual(path.read_bytes(), original)
        call(
            "player_start",
            **scene,
            backend="vulkan",
            presetRevision="1",
            error="conflict",
        )
        restored = call("player_start", **scene, backend="vulkan", presetRevision=token)
        self.assertEqual(restored["presetRevision"], token)
        self.assertEqual(restored["tick"], 0)
        self.assertEqual(call("player_status", id=camera)["camera"]["verticalFov"], 58)
        self.assertEqual(call("ui_status")["buttons"], [])
        call("player_stop")
        call("player_start", **scene, backend="vulkan")
        self.exercise_contacts(call, camera, light)
        call("player_stop")
        # A blade makes one full revolution per old rotation slice. Its
        # endpoints coincide, yet the interior arc must hit the small sphere.
        call("player_start", **scene, backend="vulkan")
        zero = [0, 0, 0]
        call(
            "physics3d_body",
            id=light,
            motion="dynamic",
            halfExtent=[6, 0.01, 0.01],
            velocity=zero,
            gravity=0,
            trigger=False,
        )
        call(
            "physics3d_sphere",
            id=camera,
            motion="static",
            radius=0.05,
            velocity=zero,
            gravity=0,
            trigger=False,
        )
        initial = (36 + 0.01**2) / 3 * math.tau * 16 * 60
        call(
            "physics3d_angular",
            id=light,
            mass=1,
            momentum=[0, initial, 0],
            torque=zero,
            damping=0,
        )
        call("player_step", frames=1)
        blade = call("physics3d_status", id=light)
        self.assertLess(blade["momentum"][1], initial - 1)
        self.assertGreater(math.hypot(*blade["velocity"]), 1)
        call("player_stop")
        extra = call("scene_create", **project, scene="Other")
        prefab = call("prefab_create", **edit)
        other = call(
            "prefab_instantiate",
            **project,
            scene="Other",
            revision=extra["revision"],
            asset=prefab["asset"],
            prefabRevision=prefab["prefabRevision"],
        )
        game = call(
            "game_build",
            **project,
            scenes=[
                {"scene": "Main", "revision": edit["revision"]},
                {"scene": "Other", "revision": other["revision"]},
            ],
        )
        self.client.stdin.close()
        self.client.wait(timeout=10)
        self.launch(root, display, Path(root.name) / "Demo" / game["package"])
        call("player_start", backend="vulkan")
        second = game["scenes"][1]["asset"]
        for mode in ("additive", "replace"):
            request = call(
                "player_scene_load", asset=second, mode=mode, persistent=False
            )
            call("player_step", frames=1)
            loaded = call("player_scenes")
            self.assertEqual(loaded["transition"]["request"], request["request"])
            self.assertEqual(loaded["transition"]["state"], 2)
            self.assertEqual(len(loaded["instances"]), 2 if mode == "additive" else 1)
            scene_id = next(
                v["id"] for v in loaded["instances"] if v["asset"] == second
            )
            if mode == "additive":
                call("player_input", device=1, control=71, value=1)
                preview = call("player_replay_save", replayRevision="0", dryRun=True)
                self.assertFalse(call("player_replay_inspect")["exists"])
                saved = call("player_replay_save", replayRevision="0")
                self.assertEqual(saved, preview)
                self.assertEqual(saved["moduleCoverage"], "absent")
                verified = call(
                    "player_replay_verify", replayRevision=saved["replayRevision"]
                )
                self.assertTrue(verified["matches"])
                self.assertIsNone(verified["moduleMatches"])
                self.assertTrue(verified["traceMatches"])
                self.assertTrue(verified["mixerMatches"])
                self.assertTrue(verified["transitionsMatch"])
                call("player_replay_verify", replayRevision="0", error="conflict")
                call("player_replay_save", replayRevision="0", error="conflict")
                call("player_stop")
                token = saved["replayRevision"]
                self.assertEqual(call("player_replay_inspect")["replayRevision"], token)
                call(
                    "player_start",
                    backend="vulkan",
                    replayRevision="1",
                    error="conflict",
                )
                resumed = call("player_start", backend="vulkan", replayRevision=token)
                self.assertEqual((resumed["tick"], resumed["pendingInputs"]), (1, 1))
                self.assertEqual(
                    call("player_scenes")["instances"], loaded["instances"]
                )
                direct = call("player_session_save", sessionRevision="0")
                self.assertNotIn("world", direct)
                call("player_session_save", sessionRevision="0", error="conflict")
                before = call("player_profile", baseline="set")["gpu"]["allocations"]
                call("player_scene_unload", id=scene_id)
                queued = call("player_replay_verify", replayRevision=token)
                self.assertTrue(queued["tickMatches"])
                self.assertFalse(queued["stepsMatch"])
                self.assertFalse(queued["transitionsMatch"])
                self.assertTrue(queued["traceMatches"])
                self.assertFalse(queued["matches"])
                call("player_step", frames=1)
                self.assertEqual(len(call("player_scenes")["instances"]), 1)
                after = call("player_profile")["gpu"]["allocations"]
                change = after["since_baseline"]
                self.assertEqual(
                    change["checkpoint"], before["since_baseline"]["checkpoint"]
                )
                self.assertEqual(
                    after["bytes"],
                    before["bytes"] + change["new_bytes"] - change["released_bytes"],
                )
        replaced = call("player_replay_save", replayRevision=token)
        call("player_stop")
        session_revision = call("player_session_inspect")["sessionRevision"]
        self.assertEqual(session_revision, direct["sessionRevision"])
        call("player_start", backend="vulkan", sessionRevision="1", error="conflict")
        restored = call(
            "player_start", backend="vulkan", sessionRevision=session_revision
        )
        self.assertEqual((restored["tick"], restored["pendingInputs"]), (1, 1))
        loaded = call("player_scenes")["instances"]
        self.assertEqual(len(loaded), 2)
        # Controls for the retired scene must never be replayed on the remaining one.
        transient = next(v for v in loaded if v["asset"] == second)
        targets = [
            entity
            for entity in transient["entities"]
            if call("player_status", id=entity)["parent"] == "0"
        ]
        call(
            "physics3d_sphere",
            id=targets[0],
            motion="dynamic",
            radius=0.25,
            velocity=[0, 0, 0],
            gravity=0,
            trigger=False,
        )
        if call("player_scenes")["animation"]:
            call("animation_skeleton", bones=[targets[1]])
        call("player_scene_unload", id=transient["id"])
        call("player_step", frames=1)
        survivor = call("player_scenes")["instances"]
        self.assertEqual(len(survivor), 1)
        detached = call("player_session_save", sessionRevision=session_revision)
        call("player_stop")
        session_revision = detached["sessionRevision"]
        call("player_start", backend="vulkan", sessionRevision=session_revision)
        self.assertEqual(call("player_scenes")["instances"], survivor)
        call("physics3d_status", id=targets[0], error="invalid_argument")
        call("player_stop")
        session_path = Path(root.name) / "game.nxsession"
        data = json.loads(session_path.read_text())
        data["tick"] += 1
        session_path.write_text(json.dumps(data))
        call("player_session_inspect", error="invalid_checkpoint")
        call(
            "player_start",
            backend="vulkan",
            sessionRevision=session_revision,
            error="invalid_checkpoint",
        )
        saved_path = Path(root.name) / "game.nxreplay"
        payload = json.loads(saved_path.read_text())
        revision = replaced["replayRevision"]
        page = call("player_replay_inspect", offset=1, limit=1)
        self.assertEqual(page["stepCount"], 3)
        self.assertEqual(page["boundaries"], [{"replayStep": 2, "tick": 2, "calls": 5}])
        call("player_start", backend="vulkan", replayStep=1, error="invalid_argument")
        call(
            "player_start",
            backend="vulkan",
            replayRevision=revision,
            replayStep=4,
            error="invalid_argument",
        )
        # A verified prefix excludes events queued after its last player_step.
        prefix = {"replayRevision": revision, "replayStep": 1}
        partial = call("player_start", backend="vulkan", **prefix)
        self.assertEqual((partial["tick"], partial["pendingInputs"]), (1, 0))
        self.assertTrue(call("player_replay_verify", **prefix)["matches"])
        self.assertEqual(len(call("player_scenes")["instances"]), 2)
        full = call("player_replay_verify", replayRevision=revision)
        self.assertEqual(full["firstMismatchStep"], 2)
        self.assertEqual(full["firstMismatchRecordedTick"], 2)
        self.assertIsNone(full["firstMismatchLiveTick"])
        self.assertFalse(full["matches"])
        self.assertEqual(full["firstMismatchFields"], ["missingLiveCheck"])
        self.assertEqual(full["firstCommandDifference"]["call"], 3)
        self.assertEqual(call("player_replay_diff", **prefix)["total"], 0)
        call("player_replay_diff", replayRevision="0", error="conflict")
        call("player_replay_diff", **prefix, replayTick=1, error="invalid_argument")
        call("player_input", device=1, control=72, value=1)
        page = call("player_replay_diff", replayRevision=revision, limit=1)
        self.assertEqual((page["total"], page["nextOffset"]), (5, 1))
        self.assertEqual(
            page["differences"],
            [
                {
                    "call": 3,
                    "recordedName": "player_input",
                    "liveName": "player_input",
                    "argumentPaths": ["/control"],
                    "pathsTruncated": False,
                    "mediaChanged": False,
                }
            ],
        )
        tail = call(
            "player_replay_diff", replayRevision=revision, offset=page["nextOffset"]
        )
        self.assertIsNone(tail["nextOffset"])
        self.assertEqual(tail["differences"][0]["call"], 4)
        self.assertIsNone(tail["differences"][0]["liveName"])
        self.assertEqual(call("player_status")["tick"], 1)
        self.assertEqual(call("player_step", frames=3)["replayStep"], 2)
        points = call("player_replay_diff", replayRevision=revision, scope="checks")[
            "differences"
        ]
        self.assertEqual([v["replayStep"] for v in points], [2, 3])
        self.assertEqual((points[0]["recordedTick"], points[0]["liveTick"]), (2, 4))
        self.assertIn("tickMatches", points[0]["mismatches"])
        self.assertEqual(points[1]["mismatches"], ["missingLiveCheck"])
        branch = call("player_replay_save", replayRevision=revision, dryRun=True)
        self.assertEqual((branch["tick"], branch["stepCount"]), (4, 2))
        self.assertEqual(call("player_replay_inspect")["replayRevision"], revision)
        call("player_stop")
        call("player_start", backend="vulkan", replayTick=1, error="invalid_argument")
        call(
            "player_start",
            backend="vulkan",
            replayTick=1,
            **prefix,
            error="invalid_argument",
        )
        call("player_start", backend="vulkan", replayTick=1, replayRevision=revision)
        traced = call("player_step", frames=5, checkEvery=2)
        self.assertEqual(
            (traced["advancedFrames"], traced["remainingFrames"], traced["replayStep"]),
            (5, 0, 4),
        )
        traced = call("player_step", frames=3, checkEvery=1)
        self.assertEqual((traced["tick"], traced["replayStep"]), (9, 7))
        recorded = call("player_replay_save", replayRevision=revision)
        call("player_stop")
        ticks = [point["tick"] for point in call("player_replay_inspect")["boundaries"]]
        self.assertEqual(ticks, [1, 3, 5, 6, 7, 8, 9])
        target = {"replayRevision": recorded["replayRevision"], "replayTick": 8}
        call(
            "player_start",
            backend="vulkan",
            replayRevision=target["replayRevision"],
            replayTick=2,
            error="invalid_argument",
        )
        resumed = call("player_start", backend="vulkan", **target)
        self.assertEqual((resumed["tick"], resumed["replayStep"]), (8, 6))
        self.assertTrue(call("player_replay_verify", **target)["matches"])
        call("player_replay_verify", **target, replayStep=6, error="invalid_argument")
        call("player_stop")
        invalid = json.loads(saved_path.read_text())
        invalid["steps"][1]["arguments"]["checkEvery"] = 1
        saved_path.write_text(json.dumps(invalid))
        call("player_replay_inspect", error="invalid_replay")
        # Keep the final state intact and change only an intermediate mixer check.
        point = payload["steps"][1]["check"]
        original = point["mixer"]
        point["mixer"] = str(int(original) ^ 1)
        saved_path.write_text(json.dumps(payload))
        changed = call("player_replay_inspect")["replayRevision"]
        rejected = call(
            "player_start",
            backend="vulkan",
            replayRevision=changed,
            error="replay_diverged",
        )
        self.assertEqual((rejected["replayStep"], rejected["tick"]), (1, 1))
        self.assertEqual(rejected["mismatches"], ["mixerMatches"])
        call("player_status", error="not_running")
        point["mixer"] = original
        point["tick"] = 2
        saved_path.write_text(json.dumps(payload))
        call("player_replay_inspect", error="invalid_replay")
        point["tick"] = 1
        # A valid recording with a mismatched progress fingerprint must
        # discard the candidate process even when every step succeeds.
        payload["progress"] = "1" if payload["progress"] != "1" else "2"
        saved_path.write_text(json.dumps(payload))
        changed = call("player_replay_inspect")["replayRevision"]
        call(
            "player_start",
            backend="vulkan",
            replayRevision=changed,
            error="replay_diverged",
        )
        call("player_status", error="not_running")
        payload["steps"].append({"name": "player_stop", "arguments": {}})
        saved_path.write_text(json.dumps(payload))
        call(
            "player_start",
            backend="vulkan",
            replayRevision=replaced["replayRevision"],
            error="invalid_replay",
        )
        call("player_status", error="not_running")
        self.client.stdin.close()
        self.client.wait(timeout=10)
        self.launch(root, display)
        mesh = Path(root.name) / "Demo/Content/Triangle.obj"
        mesh.write_text(mesh.read_text().replace("v -1 -1 0", "v -2 -1 0"))
        call("project_output", **scene, error="conflict")
        call("project_build", **edit)
        call("entity_rename", **edit, id=actor, name="Changed")
        call("player_start", **scene, error="conflict")

    def exercise_compact_save(
        self, call, root, scene, revision, preset_token, preset, camera, actor
    ):
        audio = next(
            step["arguments"]
            for step in preset["steps"]
            if step["name"] == "audio_source"
        )
        texture = next(
            step["arguments"]
            for step in preset["steps"]
            if step["name"] == "material_texture"
        )
        call("audio_source", **{**audio, "source": "20"})
        call("audio_source", **audio)
        call("material_texture", **texture)
        call("material_texture", **texture)
        call(
            "material_set",
            slot=0,
            color=[0.5, 0.25, 0.75],
            metallic=0.25,
            roughness=0.125,
            emission=[0.1, 0.2, 0.3],
        )
        materials = call("material_list")
        zero = [0, 0, 0]
        call(
            "physics3d_body",
            id=actor,
            motion="static",
            halfExtent=[0.1, 0.2, 0.3],
            velocity=zero,
            gravity=0,
            trigger=False,
        )
        call(
            "physics3d_joint",
            id="25",
            kind="hinge",
            a=camera,
            b=actor,
            anchorA=[0, 0, -5],
            anchorB=zero,
            axisA=[0, 0, 2],
            axisB=[0, 0, 3],
        )
        for i in range(130):
            call("ui_button", id="87", rect=[0, 0, 100, 30], label=f"BTN{i}")
        if FONT:
            call(
                "ui_label",
                id="88",
                rect=[20, 45, 300, 36],
                button=True,
                fontSize=24,
                script="Latn",
                language="fr",
                rtl=False,
                text="Entrée 2 CE SP1",
            )
        call("player_pointer", position=[10, 10])
        call("player_input", device=2, control=0, value=1)
        call("player_step", frames=1)
        buttons = call("ui_status")
        self.assertEqual(buttons["buttons"][0], {"id": "87", "clicks": 1})
        call(
            "player_preset_save",
            presetRevision=preset_token,
            dryRun=True,
            error="limit",
        )
        saved = call("player_session_save", sessionRevision=revision)
        data = json.loads((Path(root.name) / "project.nxsession").read_text())
        self.assertTrue(data["compact"])
        self.assertEqual(
            [s["name"] for s in data["steps"]],
            ["audio_source", "audio_source", "material_texture"],
        )
        self.assertEqual(
            [s["arguments"]["source"] for s in data["steps"][:2]], ["10", "20"]
        )

        def progress():
            return [
                call("physics3d_joint_status", id="25"),
                call("physics3d_status", id=camera),
            ]

        before = progress()
        call("player_step", frames=1)
        after = progress()
        call("player_stop")
        call(
            "player_start",
            **scene,
            backend="vulkan",
            sessionRevision=saved["sessionRevision"],
        )
        self.assertEqual(call("material_list"), materials)
        self.assertEqual(call("ui_status"), buttons)
        self.assertEqual(progress(), before)
        call("player_step", frames=1)
        self.assertEqual(progress(), after)
        call(
            "player_preset_save",
            presetRevision=preset_token,
            dryRun=True,
            error="limit",
        )
        call("material_reset", slot=0)
        queued = call(
            "player_session_save",
            sessionRevision=saved["sessionRevision"],
            background=True,
        )
        self.assertTrue(queued["queued"])
        status = call("player_session_write_status", wait=True)
        self.assertFalse(status["pending"])
        self.assertTrue(status["lastSave"]["ok"])
        token = status["lastSave"]["result"]["sessionRevision"]
        data = json.loads((Path(root.name) / "project.nxsession").read_text())
        self.assertEqual(
            [s["name"] for s in data["steps"]], ["audio_source", "audio_source"]
        )

        call(
            "player_session_autosave",
            sessionRevision="0",
            everyTicks=2,
            error="conflict",
        )
        call(
            "player_session_autosave", sessionRevision=token, everyTicks=2, dryRun=True
        )
        self.assertEqual(call("player_session_write_status")["everyTicks"], 0)
        call("player_session_autosave", sessionRevision=token, everyTicks=2)
        call("player_step", frames=1)
        self.assertEqual(call("player_session_inspect")["sessionRevision"], token)
        tick = call("player_step", frames=1)["tick"]
        status = call("player_session_write_status", wait=True)
        self.assertEqual(status["lastSave"]["result"]["tick"], tick)
        live = call("player_session_inspect")
        self.assertNotEqual(live["sessionRevision"], token)
        call(
            "player_session_autosave",
            sessionRevision=live["sessionRevision"],
            everyTicks=0,
        )

    def exercise_contacts(self, call, camera, light):
        zero = [0, 0, 0]
        box = {
            "id": light,
            "halfExtent": [2, 0.25, 0.25],
            "gravity": 0,
            "velocity": zero,
            "trigger": False,
        }
        call("physics3d_body", **box, motion="dynamic")
        inertia = (4 + 0.25**2) / 3
        call(
            "physics3d_angular",
            id=light,
            mass=1,
            momentum=[0, 0, inertia * 30 * math.pi],
            torque=zero,
            damping=0,
        )
        call("player_step", frames=1)
        call("physics3d_body", **box, motion="static")
        self.assertEqual(
            call("physics3d_overlap", center=[0, 1.5, 0], halfExtent=[0.1] * 3)["ids"],
            [light],
        )
        self.assertEqual(
            call("physics3d_overlap_sphere", center=[1.5, 0, 0], radius=0.1)["ids"], []
        )
        if call("player_scenes")["raycast3d"]:
            hit = call(
                "physics3d_raycast", origin=[3, 1, 0], direction=[-1, 0, 0], distance=5
            )["hit"]
            self.assertAlmostEqual(hit["distance"], 2.75)
            self.assertAlmostEqual(hit["normal"][0], 1)
        call(
            "physics3d_surface",
            id=light,
            friction=1,
            restitution=2,
            error="invalid_argument",
        )
        call("physics3d_surface", id=light, friction=1, restitution=1)
        self.assertEqual(call("physics3d_status", id=light)["restitution"], 1)
        call(
            "physics3d_sphere",
            id=camera,
            motion="dynamic",
            radius=0.25,
            velocity=[6, 0, -600],
            gravity=0,
            trigger=False,
        )
        call("player_step", frames=1)
        result = call("physics3d_status", id=camera)
        self.assertAlmostEqual(result["velocity"][2], 600)
        self.assertLess(result["velocity"][0], 6)
        self.assertGreater(result["momentum"][1], 0)

    def exercise_live_tools(self, call, root, camera, actor, light, image):
        caps = call("player_scenes")
        self.assertIn(actor, caps["instances"][0]["entities"])
        call("render_camera", id=camera, verticalFov=58, near=0.1, far=200)
        call("render_light", id=light, intensity=1.25)
        call(
            "render_settings", hdr=True, exposure=1, bloom=0.1, contrast=1, saturation=1
        )
        call(
            "render_shadow",
            enabled=True,
            matrix=[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],
        )
        call(
            "material_set",
            slot=0,
            color=[1, 1, 1],
            metallic=0,
            roughness=2,
            emission=[0, 0, 0],
            error="invalid_argument",
        )
        call(
            "material_set",
            slot=0,
            color=[1, 1, 1],
            metallic=0,
            roughness=0.5,
            emission=[0, 0, 0],
        )
        folder = Path(root.name) / "Demo/Imports"
        folder.mkdir(exist_ok=True)
        (folder / "Base.tga").write_bytes(
            bytes([0, 0, 2] + [0] * 9 + [1, 0, 1, 0, 24, 32, 0, 0, 255])
        )
        texture = call("asset_source", project="Demo", name="Base", format="tga")
        call("material_texture", slot=0, project="Demo", asset=texture["uuid"])
        self.assertNotEqual(call("material_list")["materials"][0]["texture"], "0")
        with wave.open(str(folder / "Tone.wav"), "wb") as stream:
            stream.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
            stream.writeframes(bytes(3200))
        audio = call("asset_source", project="Demo", name="Tone", format="wav")
        call("audio_source", source="10", project="Demo", asset=audio["uuid"])
        call("audio_mix", bus="sfx", gain=0.5)
        play = {"source": "10", "bus": "sfx", "loop": True, "gain": 0.5}
        if call("audio_status")["available"]:
            voice = call("audio_play", **play)["voice"]
            for action in ("pause", "gain", "resume", "status", "stop"):
                call("audio_voice", voice=voice, action=action, gain=0.25)
        else:
            call("audio_play", **play, error="playback_unavailable")
        call("ui_canvas", size=[960, 640], visible=True)
        call("ui_button", id="11", rect=[0, 0, 240, 100], label="PLAY")
        call("ui_text", id="12", rect=[0, 100, 240, 100], label="READY")
        call("player_pointer", position=[20, 20])
        for value in (0, 1, 0):
            call("player_input", device=2, control=0, value=value)
        self.assertNotEqual(call("player_snapshot")["pngBase64"], image["pngBase64"])
        self.assertEqual(call("ui_status")["buttons"][0]["clicks"], 0)
        call("player_step", frames=1)
        self.assertEqual(call("ui_status")["buttons"][0]["clicks"], 1)
        call("ui_remove", id="11")
        label = {
            "id": "13",
            "rect": [10, 200, 220, 48],
            "button": False,
            "fontSize": 24,
            "script": "Latn",
            "language": "fr",
            "rtl": False,
            "text": "Entrée",
        }
        if FONT:
            prior = call("player_snapshot")
            call("ui_label", **label)
            self.assertNotEqual(
                call("player_snapshot")["pngBase64"], prior["pngBase64"]
            )
            call("ui_remove", id="13")
        else:
            call("ui_label", **label, error="unsupported")
        call("material_reset", slot=0)
        body = {
            "id": light,
            "motion": "dynamic",
            "velocity": [6, 0, 0],
            "gravity": 0,
            "trigger": False,
        }
        call("physics3d_body", **body, halfExtent=[0, 1, 1], error="invalid_argument")
        call("physics3d_body", **body, halfExtent=[1, 1, 1])
        call("player_step", frames=1)
        self.assertAlmostEqual(call("player_status", id=light)["position"][0], 0.1)
        self.assertEqual(
            call("physics3d_overlap", center=[0, 0, 0], halfExtent=[1, 1, 1])["ids"],
            [light],
        )
        if caps["raycast3d"]:
            self.assertEqual(
                call(
                    "physics3d_raycast",
                    origin=[0, 0, 4],
                    direction=[0, 0, -1],
                    distance=10,
                )["hit"]["id"],
                light,
            )
        call("physics3d_sphere", **body, radius=0, error="invalid_argument")
        call("physics3d_sphere", **body, radius=0.5)
        self.assertEqual(call("physics3d_status", id=light)["shape"], "sphere")
        self.assertEqual(
            call("physics3d_overlap_sphere", center=[0.55, 0.45, 0], radius=0.1)["ids"],
            [],
        )
        if caps["raycast3d"]:
            hit = call(
                "physics3d_raycast",
                origin=[0.1, 0, 4],
                direction=[0, 0, -2],
                distance=10,
            )["hit"]
            self.assertAlmostEqual(hit["distance"], 3.5)
        call(
            "physics3d_body",
            id=camera,
            motion="static",
            velocity=[0, 0, 0],
            gravity=0,
            trigger=False,
            halfExtent=[0.5, 0.5, 0.5],
        )
        call("physics3d_velocity", id=light, velocity=[0, 0, 600])
        call("player_step", frames=1)
        self.assertAlmostEqual(call("player_status", id=light)["position"][2], 4)
        self.assertEqual(call("physics3d_status", id=light)["velocity"], [0, 0, 0])
        zero = [0, 0, 0]
        call(
            "physics3d_angular", id=light, mass=2, momentum=zero, torque=zero, damping=0
        )
        call("physics3d_impulse", id=light, impulse=[0, 1, 0], offset=[1, 0, 0])
        spin = call("physics3d_status", id=light)
        self.assertEqual(spin["momentum"], [0, 0, 1])
        self.assertEqual(spin["angularVelocity"], [0, 0, 5])
        self.assertEqual(spin["velocity"], [0, 0.5, 0])
        call("player_step", frames=1)
        self.assertAlmostEqual(
            call("player_status", id=light)["rotation"][2], math.sin(5 / 120)
        )
        joint = {
            "id": "80",
            "a": camera,
            "b": light,
            "anchorA": [0, 0, -1],
            "anchorB": zero,
        }
        call("physics3d_joint", **joint, kind="distance", distance=0.5)
        gap = call("physics3d_joint_status", id="80")["error"]
        call("player_step", frames=4)
        self.assertLess(abs(call("physics3d_joint_status", id="80")["error"]), abs(gap))
        call("physics3d_joint_remove", id="80")
        call("physics3d_joint", **joint, kind="ball")
        call("player_step", frames=4)
        self.assertLess(call("physics3d_joint_status", id="80")["error"], 0.15)
        call(
            "physics3d_joint",
            **joint,
            kind="hinge",
            axisA=zero,
            axisB=[0, 0, 1],
            error="invalid_argument",
        )
        call("physics3d_joint", **joint, kind="hinge", axisA=[0, 0, 1], axisB=[0, 1, 0])
        call("player_step", frames=3)
        self.assertGreater(call("physics3d_joint_status", id="80")["axisCosine"], 0.5)
        call("physics3d_remove", id=camera)
        call("physics3d_joint_status", id="80", error="invalid_argument")
        call("physics3d_remove", id=light)
        if caps["animation"]:
            # A quarter of the influence stays in world space. The rest
            # follows the mesh as its movement script travels -0.1 along X.
            call("animation_skeleton", bones=[light, actor])
            call(
                "animation_skin",
                id=actor,
                first=0,
                count=2,
                influences=[{"joint": 0, "weight": 1}, {"joint": 1, "weight": 3}],
            )
            before = call("animation_skin_status", id=actor, vertex=0)
            call("player_step", frames=1)
            after = call("animation_skin_status", id=actor, vertex=0)
            self.assertAlmostEqual(
                after["position"][0] - before["position"][0], 0.025, places=5
            )
            call("animation_skeleton", bones=[light])
            call("animation_skin_status", id=actor, vertex=0, error="invalid_argument")
            skin = {
                "id": actor,
                "first": 0,
                "count": 1,
                "influences": [{"joint": 0, "weight": 3}],
            }
            call("animation_skin", **{**skin, "count": 4}, error="invalid_argument")
            call("animation_skin", **skin)
            original = call("animation_skin_status", id=actor, vertex=0)
            self.assertEqual(original["influences"], [{"joint": 0, "weight": 1}])
            unbound = call("animation_skin_status", id=actor, vertex=1)["position"]
            call("animation_unskin", id=actor)
            call("animation_skin_status", id=actor, vertex=0, error="invalid_argument")
            call("animation_skin", **skin)
            call(
                "animation_clip",
                clip="1",
                duration=1,
                loop=True,
                tracks=[
                    {"joint": 0, "keys": [[0, 0, 0, 0]], "rotations": [[0, 0, 0, 0, 0]]}
                ],
                error="invalid_argument",
            )
            for clip in ("1", "2"):
                call(
                    "animation_clip",
                    clip=clip,
                    duration=1,
                    loop=True,
                    tracks=[
                        {
                            "joint": 0,
                            "keys": [[0, 0, 0, 0], [1, 6, 0, 0]],
                            **(
                                {
                                    "rotations": [[0, 0, 0, 0, 1], [1, 0, 0, 1, 0]],
                                    "scales": [[0, 1, 1, 1], [1, 2, 2, 2]],
                                }
                                if clip == "1"
                                else {}
                            ),
                        }
                    ],
                )
            call("animation_transition", source="1", target="2", after=0.05, blend=0.1)
            call("animation_play", clip="1", blend=0)
            call("player_step", frames=3)
            self.assertEqual(call("animation_status")["clip"], "2")
            changed = call("animation_skin_status", id=actor, vertex=0)
            self.assertNotEqual(changed["position"], original["position"])
            self.assertAlmostEqual(math.hypot(*changed["normal"]), 1, places=5)
            self.assertEqual(
                call("animation_skin_status", id=actor, vertex=1)["position"], unbound
            )
            skinned = call("player_snapshot")
            self.assertIn("pngBase64", skinned)
            report = skinned["gpu"]
            counts = report["completed_frames"]
            self.assertLessEqual(counts["compute"], counts["skin"])
            if report["samples"][-1]["skin_dispatched"]:
                self.assertGreater(counts["skin"], 0)
            if report["samples"][-1]["compute_submitted"]:
                self.assertGreater(counts["compute"], 0)
            call("animation_pause", paused=True)
            pose = call("player_status", id=light)
            self.assertAlmostEqual(
                pose["rotation"][2], math.sin(math.pi * 0.025), places=5
            )
            self.assertAlmostEqual(pose["scale"][0], 1.05, places=5)
            self.assertAlmostEqual(
                call("player_status", id=light)["position"][0], 0.3, places=5
            )


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
