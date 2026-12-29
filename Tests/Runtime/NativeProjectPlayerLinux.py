"""Real standalone StaticView package pixels, resize, close and bounded presentation."""
import argparse
import base64
import ctypes
import json
import os
import re
import select
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

# Reuse only generic Xvfb/WM_DELETE/XImage helpers; no Editor executable, project or SDK is used.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "EditorImGui"))
from LinuxDisplayAcceptance import request_window_close, start_xvfb
from LinuxNativeScenePreview import XImage, channel


def require(value, message):
    if not value:
        raise RuntimeError(message)


def pixels(display_name, window, width, height):
    x11 = ctypes.CDLL("libX11.so.6")
    x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
                             ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
    x11.XGetImage.restype = ctypes.POINTER(XImage)
    x11.XGetPixel.argtypes = [ctypes.POINTER(XImage), ctypes.c_int, ctypes.c_int]
    x11.XGetPixel.restype = ctypes.c_ulong
    x11.XDestroyImage.argtypes = [ctypes.POINTER(XImage)]
    x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
    display = x11.XOpenDisplay(display_name.encode())
    require(display, "native pixel reader could not connect")
    try:
        image = x11.XGetImage(display, window, 0, 0, width, height,
                              ctypes.c_ulong(-1).value, 2)
        require(image, "native pixel readback failed")
        try:
            colors = []
            for y in range(8, height - 8, 8):
                for x in range(8, width - 8, 8):
                    value = x11.XGetPixel(image, x, y)
                    colors.append(tuple(channel(value, mask) for mask in
                                        (image.contents.red_mask, image.contents.green_mask,
                                         image.contents.blue_mask)))
            return colors
        finally:
            x11.XDestroyImage(image)
    finally:
        x11.XCloseDisplay(display)


def inspect_module_replay(args, package, environment, root):
    client = Path(__file__).resolve().parents[2] / "Tools/CLI/nexora.py"
    command = [
        sys.executable, "-I", str(client), "--write", "--player", args.player,
        "--package", str(package), "--gameplay-module", args.gameplay_fixture,
        "--session-file", str(root / "module.nxsession"),
        "--replay-file", str(root / "module.nxreplay"), "--require-module-state", "session",
    ]

    def session(*requests, failures=None):
        lines = "".join(json.dumps({"name": name, "arguments": data}) + "\n"
                        for name, data in requests)
        process = subprocess.run(command, input=lines, env=environment, text=True,
                                 capture_output=True, check=False, timeout=30)
        rows = [json.loads(line) for line in process.stdout.splitlines()]
        require(process.returncode == 0 and len(rows) == len(requests),
                process.stderr + process.stdout[:1024])
        require([row.get("code") if not row["ok"] else None for row in rows]
                == (failures or [None] * len(rows)), process.stdout[:1024])
        return [row.get("result") for row in rows]

    saved = session(("player_start", {"backend": "vulkan"}),
                    ("player_step", {"frames": 3}),
                    ("player_replay_save", {"replayRevision": "0"}),
                    ("player_stop", {}))
    direct = session(("player_start", {"backend": "vulkan"}),
                     ("player_input", {"device": 1, "control": 71, "value": 1}),
                     ("player_step", {"frames": 3}),
                     ("player_session_save", {"sessionRevision": "0"}),
                     ("player_stop", {}))
    token = direct[3]["sessionRevision"]
    resumed = session(("player_session_inspect", {}),
                      ("player_start", {"backend": "vulkan", "sessionRevision": token}),
                      ("player_step", {"frames": 1}), ("player_stop", {}), ("player_logs", {}))
    require(resumed[0]["sessionRevision"] == token and resumed[1]["tick"] == 3
            and resumed[2]["tick"] == 4 and "updates=4 fixed=4" in resumed[4]["stderr"]
            and "input import: sequence=3 held=1 pressed=0 legacy=1" in resumed[4]["stderr"],
            "direct module checkpoint did not resume counters or cached input before load_state")
    replacement = root / "session-replacement.so"
    replacement.write_bytes(Path(args.gameplay_fixture).read_bytes())
    command[3:3] = ["--reload-module", str(replacement)]
    migrated = session(("player_start", {"backend": "vulkan", "sessionRevision": token}),
                       ("gameplay_reload_module", {}), ("player_step", {"frames": 1}),
                       ("player_session_save", {"sessionRevision": token}), ("player_stop", {}))
    require(migrated[3]["format"] == "NexoraSession2", "reload did not capture a direct snapshot")
    load = {"backend": "vulkan", "sessionRevision": migrated[3]["sessionRevision"]}
    restored_session = session(("player_start", load), ("player_step", {"frames": 1}),
                               ("player_session_save", {"sessionRevision": load["sessionRevision"]}),
                               ("player_stop", {}), ("player_logs", {}))
    logs = restored_session[4]["stderr"]
    require(restored_session[0]["tick"] == 4 and restored_session[0]["moduleGeneration"] == 2
            and logs.count("player gameplay start:") == 1
            and "migration handoff: fixed=3 updates=3" in logs
            and "updates=5 fixed=5 despawn=1" in logs
            and "input import: sequence=4 held=1 pressed=0 legacy=1" in logs,
            "reloaded generation or retained entity bindings did not resume")
    load["sessionRevision"] = restored_session[2]["sessionRevision"]
    again = session(("player_start", load), ("gameplay_reload_module", {}),
                    ("player_step", {"frames": 1}), ("player_stop", {}), ("player_logs", {}),
                    failures=[None, "reload_failed", None, None, None])
    require(again[0]["tick"] == 5 and again[2]["tick"] == 6
            and again[4]["stderr"].count("player gameplay start:") == 1
            and "migration handoff: fixed=3 updates=3" in again[4]["stderr"]
            and "updates=6 fixed=6 despawn=1" in again[4]["stderr"],
            "resaving a restored replacement lost its migration handoff")
    protected = session(("player_start", {"backend": "vulkan"}), ("player_step", {"frames": 7}),
                        ("gameplay_reload_module", {}), ("player_status", {}), ("player_stop", {}),
                        failures=[None, None, "reload_failed", None, None])
    require(protected[3]["moduleGeneration"] == 1 and protected[3]["tick"] == 7,
            "denied cached service write published a reload candidate")
    replacement.write_bytes(b"changed")
    session(("player_start", load), failures=["conflict"])
    del command[3:5]
    session(("player_start", load), failures=["conflict"])
    revision = {"replayRevision": saved[2]["replayRevision"]}
    require(saved[2]["moduleCoverage"] == "captured", "missing V3 coverage")
    # Restore through read-only MCP. Verification is available without allowing saves.
    requests = [
        {"jsonrpc": "2.0", "id": 1, "method": "initialize",
         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                    "clientInfo": {"name": "replay", "version": "1"}}},
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
    ]
    calls = [("player_start", {"backend": "vulkan", **revision}),
             ("player_replay_verify", revision), ("player_step", {"frames": 2, "checkEvery": 1}),
             ("player_replay_verify", revision), ("player_replay_diff", {**revision, "scope": "checks"}),
             ("player_stop", {}), ("player_logs", {})]
    for index, (name, arguments) in enumerate(calls, 3):
        requests.append({"jsonrpc": "2.0", "id": index, "method": "tools/call",
                         "params": {"name": name, "arguments": arguments}})
    readonly = [arg for arg in command[:-1] if arg != "--write"]
    process = subprocess.run([*readonly, "mcp"], env=environment, capture_output=True, text=True,
                             input="".join(json.dumps(row) + "\n" for row in requests),
                             timeout=30, check=True)
    _, listing, *answers = [json.loads(line)["result"] for line in process.stdout.splitlines()]
    names = {tool["name"] for tool in listing["tools"]}
    require({"player_replay_inspect", "player_replay_verify", "player_replay_diff"} <= names
            and "player_replay_save" not in names and "player_session_inspect" in names
            and "player_session_save" not in names, "MCP replay and session write permissions")
    require(len(answers) == len(calls) and all(not row["isError"] for row in answers),
            process.stdout[:1024])
    restored = [row["structuredContent"]["result"] for row in answers]
    require(restored[4]["total"] == 2 and
            restored[4]["differences"][0]["mismatches"] == ["missingRecordedCheck"],
            "read-only MCP trace inspection")
    require(restored[0]["tick"] == 3 and restored[2]["tick"] == 5 and
            "updates=5 fixed=5" in restored[6]["stderr"], "module replay did not repeat callbacks")
    require(restored[1]["matches"] and restored[1]["moduleMatches"]
            and not restored[3]["matches"] and not restored[3]["moduleMatches"],
            "module step mismatch was not detected")

    # The fixture tries a write through a cached audio table during save_state.
    # A failed check must not turn a successful step into a retryable command.
    denied = session(("player_start", {"backend": "vulkan"}),
                     ("player_step", {"frames": 10, "checkEvery": 1}), ("player_status", {}),
                     ("player_replay_save", revision), ("player_stop", {}),
                     failures=[None, None, None, "unsupported", None])
    require(denied[1].get("replayError") == "module_capture_failed" and denied[2]["tick"] == 7
            and denied[1]["advancedFrames"] == 7 and denied[1]["remainingFrames"] == 3,
            "rejected cached write did not preserve the committed tick")

    # Change only the private state fingerprint. The scene and ticks still match.
    path = root / "module.nxreplay"
    data = json.loads(path.read_text())
    require(data["moduleBytes"] == 32 and data["format"] == "NexoraReplay3", "module metadata")
    require(data["steps"][0]["check"]["tick"] == 3 and restored[1]["traceMatches"]
            and restored[3]["firstMismatchStep"] == 2 and restored[3]["firstMismatchLiveTick"] == 4
            and restored[2]["advancedFrames"] == 2, "MCP step verification")
    data["moduleState"] = str(int(data["moduleState"]) ^ 1)
    path.write_text(json.dumps(data))
    changed = session(("player_replay_inspect", {}))[0]["replayRevision"]
    session(("player_start", {"backend": "vulkan", "replayRevision": changed}),
            ("player_status", {}), failures=["module_diverged", "not_running"])
    for step in data["steps"]:
        step.pop("check", None)
    data.pop("transitions")
    data.pop("mixer")
    data["format"] = "NexoraReplay2"
    path.write_text(json.dumps(data))
    previous = session(("player_replay_inspect", {}))[0]
    require(previous["moduleCoverage"] == "captured" and previous["stepCount"] == 0,
            "version 2 coverage")
    data.pop("moduleBytes")
    data.pop("moduleState")
    data["format"] = "NexoraReplay1"
    path.write_text(json.dumps(data))
    legacy = session(("player_replay_inspect", {}))[0]
    require(legacy["moduleCoverage"] == "legacy", "legacy coverage")
    session(("player_start", {"backend": "vulkan", "replayRevision": legacy["replayRevision"]}),
            ("player_status", {}), failures=["unsupported", "not_running"])


def inspect_player(player, package, environment, game=False):
    client = Path(__file__).resolve().parents[2] / "Tools/CLI/nexora.py"
    command = [
        sys.executable,
        "-I",
        str(client),
        "--player",
        player,
        "--game-package" if game else "--package",
        str(package),
    ]
    args = {"frames": 4, "backend": "vulkan"}
    profile = subprocess.run(
        command + ["profiler", "gpu", "--args", json.dumps(args)],
        check=False,
        env=environment,
        capture_output=True,
        timeout=20,
    )
    require(profile.returncode == 0, profile.stdout[:1024])
    report = json.loads(profile.stdout)["result"]
    gpu = report["gpu"]
    require(
        report["delivered_frames"] == 4
        and "capture" not in report
        and gpu["backend"] == "vulkan"
        and gpu["reserved_bytes"] > 0
        and gpu["samples"][-1]["submission"] == gpu["last_submission"],
        "GPU profile incomplete",
    )
    remaining = [
        max(0, gpu[prefix + "budget_bytes"] - gpu[prefix + "reserved_bytes"])
        for prefix in ("", "adapter_")
        if gpu[prefix + "budget_bytes"]
        or (prefix and gpu["adapter_budget_active"])
        or (not prefix and (gpu["reported_budget_bytes"] or gpu["over_budget_bytes"]))
    ]
    require(
        gpu["headroom_bytes"] == min(remaining, default=None)
        and gpu["adapter_budget_active"]
        and type(gpu["adapter_usage_retained"]) is bool
        and gpu["unassigned_usage_bytes"] >= 0
        and gpu["allocations"]["since_baseline"] is None
        and gpu["gpu_quality_level"] in (0, 1, 2)
        and len(gpu["gpu_memory_history"]) <= 60
        and gpu["mesh_selected_vertices"] <= gpu["mesh_input_vertices"]
        and "geometry_residency" in gpu and "sprite_cache" in gpu
        and "mesh_heap" in gpu and "compute_overlap" in gpu and "copy_overlap" in gpu
        and gpu["texture_heap"]["native_bytes"] <= gpu["resource_bytes"]
        and gpu["sparse_atlas"]["enabled"] is True
        and gpu["sparse_atlas"]["backing_bytes"] <= gpu["resource_bytes"]
        and gpu["sparse_atlas"]["source_minus_backing_bytes"] >= 0
        and gpu["completed_frames"]["graphics"] == gpu["last_submission"]
        and gpu["completed_frames"]["outside_samples"] == gpu["last_submission"] - len(gpu["samples"])
        and gpu["completed_frames"]["compute"] >= gpu["independent_compute_submissions"]
        and gpu["completed_frames"]["copy"] >= gpu["independent_copy_submissions"]
        and gpu["independent_compute_submissions"] == sum(s["compute_submitted"] for s in gpu["samples"])
        and gpu["independent_copy_submissions"] == sum(s["copy_submitted"] for s in gpu["samples"])
        and gpu["sparse_atlas"]["graphics_queue_bytes"] + gpu["sparse_atlas"]["copy_queue_bytes"]
        == gpu["sparse_atlas"]["uploaded_bytes"]
        and all(s["compute_submitted"] or s["compute_ms"] is None for s in gpu["samples"])
        and all(gpu["intervals"][key]["samples"] == sum(s[key] is not None for s in gpu["samples"])
                for key in ("copy_ms", "copy_overlap_ms", "skin_ms", "compute_ms"))
        and all(s["copy_overlap_ms"] == (0 if s["copy_submitted"] else None) for s in gpu["samples"]),
        "GPU budget or streaming diagnostics incomplete",
    )
    durations = [
        row["milliseconds"] for row in gpu["samples"] if row["milliseconds"] is not None
    ]
    require(
        len(durations) == gpu["measured_samples"]
        and (
            (not durations and gpu["mean_ms"] is None and gpu["p95_ms"] is None)
            or (durations and min(durations) >= 0 and gpu["p95_ms"] == max(durations))
        ),
        "unexpected duration aggregation",
    )
    requests = [
        {
            "jsonrpc": "2.0",
            "id": 1,
            "method": "initialize",
            "params": {
                "protocolVersion": "2025-06-18",
                "capabilities": {},
                "clientInfo": {"name": "gpu", "version": "1"},
            },
        },
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
        {
            "jsonrpc": "2.0",
            "id": 3,
            "method": "tools/call",
            "params": {"name": "player_capture", "arguments": args},
        },
    ]
    process = subprocess.run(
        command + ["mcp"],
        env=environment,
        capture_output=True,
        input="".join(json.dumps(r) + "\n" for r in requests).encode(),
        timeout=20,
        check=True,
    )
    _, listing, call = [
        json.loads(line)["result"] for line in process.stdout.splitlines()
    ]
    tools = {tool["name"] for tool in listing["tools"]}
    require(
        {"player_capture", "profiler_gpu"} <= tools and "scene_edit" not in tools,
        "GPU tools changed workspace permissions",
    )
    require(not call["isError"], call["content"][0]["text"])
    result = call["structuredContent"]["result"]
    image = result["capture"]
    require(
        result["delivered_frames"] == 4
        and image["submission"] == result["gpu"]["last_submission"]
        and "rgba8" not in image
        and "pngBase64" not in result,
        "wrong captured submission",
    )
    block = call["content"][1]
    require(block["mimeType"] == "image/png", "missing image content")
    png = base64.b64decode(block["data"], validate=True)
    width, height = image["width"], image["height"]
    require(
        (width, height) == (960, 640)
        and png[:8] == bytes.fromhex("89504e470d0a1a0a")
        and png[37:41] == b"IDAT",
        "invalid Player PNG",
    )
    rgb = zlib.decompress(png[41 : 41 + int.from_bytes(png[33:37], "big")])
    require(len(rgb) == (width * 3 + 1) * height, "unexpected PNG extent")
    if not game:
        colors = [
            rgb[i : i + 3]
            for y in range(8, height - 8, 8)
            for i in range(y * (width * 3 + 1) + 25, (y + 1) * (width * 3 + 1) - 24, 24)
        ]
        require(
            sum(r > g * 2 + 20 and r > b * 2 + 20 for r, g, b in colors) >= 20
            and sum(g > r * 2 + 20 and g > b * 2 + 20 for r, g, b in colors) >= 20,
            "captured Player frame lacks fixture materials",
        )


def main():
    parser = argparse.ArgumentParser()
    for name in ("fixture", "player", "xvfb", "xdotool", "gameplay-fixture"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="nexora-native-player-") as temporary:
        root = Path(temporary).resolve()
        package = root / "專案 µ package with spaces.nxproject"
        written = subprocess.run([args.fixture, "--write-fixture", str(package)],
                                 check=False, capture_output=True, text=True, timeout=15)
        require(written.returncode == 0, written.stderr)
        baseline = package.read_bytes()
        server, display = start_xvfb(args.xvfb, "1280x720x24")
        player = None
        try:
            require(display, "Xvfb did not become ready")
            environment = dict(os.environ, DISPLAY=display)
            player = subprocess.Popen([args.player, "--run-package", str(package), "--backend=vulkan"],
                                      env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            captured = b""
            deadline = time.monotonic() + 15
            window = None
            while time.monotonic() < deadline:
                searched = subprocess.run([args.xdotool, "search", "--name", "^Nexora Project Player$"],
                                          check=False, env=environment, capture_output=True, text=True, timeout=3)
                if searched.returncode == 0 and searched.stdout.strip():
                    window = int(searched.stdout.splitlines()[0])
                    break
                require(player.poll() is None, "native player exited before its window")
                time.sleep(0.05)
            require(window, "native player window missing")

            def wait_frame(width, height, resized=False):
                nonlocal captured
                deadline = time.monotonic() + 10
                while time.monotonic() < deadline:
                    if select.select([player.stderr], [], [], 0.1)[0]:
                        captured += os.read(player.stderr.fileno(), 4096)
                    records = re.findall(rb"native project frame: (\d+) (\d+) (\d+) (\d+) (\d+)",
                                         captured)
                    if any(int(w) == width and int(h) == height and int(draw) > 0 and
                           int(present) > 0 and (not resized or int(generation) > 0)
                           for w, h, draw, present, generation in records):
                        return
                    require(player.poll() is None, "native player failed: " + captured.decode(errors="replace"))
                raise RuntimeError("native frame observation missing: " + captured.decode(errors="replace"))

            def require_material_pixels(width, height):
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    colors = pixels(display, window, width, height)
                    red = sum(r > g * 2 + 20 and r > b * 2 + 20 for r, g, b in colors)
                    green = sum(g > r * 2 + 20 and g > b * 2 + 20 for r, g, b in colors)
                    if red >= 20 and green >= 20:
                        return
                    time.sleep(0.05)
                raise RuntimeError(f"actual scalar materials absent from pixels: red={red}, green={green}")

            wait_frame(960, 640)
            require_material_pixels(960, 640)
            subprocess.run([args.xdotool, "windowsize", str(window), "800", "600"],
                           env=environment, check=True, timeout=3)
            wait_frame(800, 600, resized=True)
            require_material_pixels(800, 600)
            request_window_close(str(window), environment)
            output, errors = player.communicate(timeout=10)
            require(player.returncode == 0, captured.decode(errors="replace") + errors.decode(errors="replace"))
            report = json.loads(output)
            require(report["status"] == "RENDERED_STATIC_VIEW" and report["drained"] and
                    report["native_rendering"] and not report["gameplay_loaded"] and
                    report["render_instances"] == 2 and report["inactive_components"] == 1 and
                    report["resize_generations"] > 0 and report["presented_frames"] > 0 and
                    report["scene_draw_calls"] > 0, "actual native close/drain report invalid")
            bounded = subprocess.run([args.player, "--run-package", str(package), "--backend=vulkan",
                                      "--frames=4"], check=False, env=environment, capture_output=True, text=True, timeout=15)
            require(bounded.returncode == 0, bounded.stderr)
            bounded_report = json.loads(bounded.stdout)
            require(bounded_report["presented_frames"] == 4 and bounded_report["drained"],
                    "bounded native run did not present exactly four frames and drain")
            require("gpu" not in bounded_report and "capture" not in bounded_report,
                    "unrequested Player inspection")
            inspect_player(args.player, package, environment)
            inspect_module_replay(args, package, environment, root)
            gameplay = subprocess.run([args.player, "--run-package", str(package), "--backend=vulkan",
                                       "--frames=30", "--gameplay-module=" + args.gameplay_fixture,
                                       "--save-directory=" + str(root / "saved games")],
                                      check=False, env=environment, capture_output=True, text=True, timeout=15)
            require(gameplay.returncode == 0, gameplay.stderr)
            gameplay_report = json.loads(gameplay.stdout)
            require(gameplay_report["gameplay_loaded"] and gameplay_report["gameplay_updates"] == 30 and
                    gameplay_report["gameplay_fixed_updates"] > 0 and
                    gameplay_report["presented_frames"] == 30 and gameplay_report["drained"],
                    f"gameplay module did not update alongside real presentation: {gameplay_report}")
            require("world=1 spawn=1 component=1 authored_pose=1" in gameplay.stderr and
                    "despawn=1" in gameplay.stderr and "destroy: released=1" in gameplay.stderr,
                    "gameplay host lifecycle/callback evidence missing")
            require("player storage roundtrip: schema=7 removed=1" in gameplay.stderr,
                    "explicit save directory did not provide real storage")
            for module_path in (str(root / "missing.so"), str(package)):
                invalid = subprocess.run([args.player, "--run-package", str(package), "--frames=1",
                                          "--gameplay-module=" + module_path], check=False, env=environment,
                                         capture_output=True, text=True, timeout=5)
                require(invalid.returncode == 1 and not invalid.stdout, "invalid module reported success")
            verifier_module = subprocess.run([args.player, "--verify-package", str(package),
                                              "--gameplay-module=" + args.gameplay_fixture],
                                             check=False, capture_output=True, text=True, timeout=3)
            require(verifier_module.returncode == 2 and not verifier_module.stdout,
                    "verification accepted executable module option")
            for arguments in (["--capture-frame"], ["--gpu-profile"], ["--frames=601", "--gpu-profile"],
                              ["--frames=1", "--capture-frame", "--capture-frame"], ["--save-directory=x"], ["--save-directory="],
                              ["--gameplay-module="],
                              ["--gameplay-module=a", "--gameplay-module=b"], ["--frames=0"], ["--frames=1000001"], ["--frames=-1"],
                              ["--frames=2", "--frames=3"], ["--backend=unknown"]):
                invalid = subprocess.run([args.player, "--run-package", str(package), *arguments],
                                         check=False, env=environment, capture_output=True, text=True, timeout=3)
                require(invalid.returncode == 2 and not invalid.stdout, "invalid native arguments admitted")
            damaged = root / "corrupt.nxproject"
            damaged.write_bytes(baseline[:50])
            invalid = subprocess.run([args.player, "--run-package", str(damaged)],
                                     check=False, env=environment, capture_output=True, text=True, timeout=3)
            require(invalid.returncode == 1 and not invalid.stdout, "invalid native package reported success")
            require(package.read_bytes() == baseline, "native viewing changed cooked project bytes")
            print("Standalone cooked StaticView produced real red/green pixels, resized, closed and drained")
        finally:
            if player is not None and player.poll() is None:
                player.terminate()
                try:
                    player.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    player.kill()
                    player.wait(timeout=5)
            server.terminate()
            server.wait(timeout=5)


if __name__ == "__main__":
    main()
