"""Real native gizmo center gestures on two separately selected scene roots."""

import argparse
import ctypes
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from NativeSceneInput import NativeSceneInput

from LinuxNativeScenePreview import (XImage, axis_handle_pixels, channel,
                                    plane_handle_pixels,
                                    scene_region_pixels, settled_scene_preview,
                                    uniform_handle_pixel, undo_and_save)
from LinuxDisplayAcceptance import request_window_close, start_xvfb, wait_for_window


def blue_proxy_pixel(display_name, window, viewport, first=False):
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
    if not display:
        raise RuntimeError("center test pixel reader could not connect")
    try:
        x, y, width, height = viewport
        image = x11.XGetImage(display, window, x, y, width, height,
                             ctypes.c_ulong(-1).value, 2)
        if not image:
            raise RuntimeError("center test pixel readback failed")
        try:
            pixels = []
            for px in range(width):
                for py in range(height):
                    pixel = x11.XGetPixel(image, px, py)
                    r, g, b = (channel(pixel, mask) for mask in
                               (image.contents.red_mask, image.contents.green_mask,
                                image.contents.blue_mask))
                    # Proxy blue has a green channel; blue gizmo handles do not.
                    if b > 110 and g > 75 and b > g + 20 and g > r + 25:
                        pixels.append((x + px, y + py))
            if not pixels:
                return None
            return pixels[len(pixels) // (4 if first else 2)]
        finally:
            x11.XDestroyImage(image)
    finally:
        x11.XCloseDisplay(display)


def root_poses(text):
    lines = text.splitlines()
    header = next(i for i, line in enumerate(lines) if line.startswith("NEXORA_SCENE 3 "))
    count = int(lines[header].split()[-1])
    return {int(fields[0]): tuple(map(float, fields[2:12]))
            for fields in (line.split() for line in lines[header + 1:header + 1 + count])}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--authored-meshes", action="store_true")
    parser.add_argument("--editor", required=True)
    parser.add_argument("--xvfb", required=True)
    parser.add_argument("--xdotool", required=True)
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="nexora-native-center-"))
    user_state = Path(tempfile.mkdtemp(prefix="nexora-center-state-"))
    (root / "Content").mkdir()
    (root / ".nexora/scenes").mkdir(parents=True)
    (root / "project.nexora").write_text("schema=1\nname=Center Acceptance\n")
    (root / ".nexora/workspace").write_text("schema=1\n")
    mesh_ids = (0, 0)
    if args.authored_meshes:
        # Persistent ID golden values shared with the C++ catalog contract, not path hashes.
        mesh_ids = (12751791000609863510, 10105597576554272692)
        (root / "Content/Triangle.obj").write_text(
            "v -0.8 0 0\nv 0.8 0 0\nv 0 1.6 0\nvn 0 1 1\nf 1//1 2//1 3//1\n")
        (root / "Content/Quad.obj").write_text(
            "v -0.55 0 0\nv 0.55 0 0\nv 0.55 1 0\nv -0.55 1 0\nvn 0 1 1\n"
            "f 1//1 2//1 3//1\nf 1//1 3//1 4//1\n")
        for filename, suffix in (("Triangle.obj", "0"), ("Quad.obj", "1")):
            (root / ("Content/" + filename + ".meta")).write_text(
                "schema=1\nuuid=12345678-9abc-def0-fedc-ba987654321" + suffix + "\ntype=.obj\n")
    scene_file = root / ".nexora/scenes/Main.scene"
    scene_file.write_text(
        'NEXORA_EDITOR_SCENE 2\nnode 10 0 Left\nnode 20 0 Right\nworld\n'
        'NEXORA_SCENE 3 "Center scene" 0 2\n'
        f'10 0 -2 1 0 0 {math.sin(0.15)} 0 {math.cos(0.15)} 1 1 1 0 0 {int(args.authored_meshes)} 60 0.1 1000 1 {mesh_ids[0]} 0\n'
        f'20 0 2 1 0 0 0 0 1 1 1 1 0 0 {int(args.authored_meshes)} 60 0.1 1000 1 {mesh_ids[1]} 0\n')
    xvfb, display = start_xvfb(args.xvfb, "1280x720x24")
    editor = None
    driver = None
    passed = False
    try:
        if display is None:
            raise RuntimeError("Xvfb did not become ready")
        environment = os.environ.copy()
        environment["DISPLAY"] = display
        environment["XDG_STATE_HOME"] = str(user_state)
        environment["NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY"] = "1"
        editor = subprocess.Popen(
            [args.editor, f"--project={root}", "--graphical", "--native-scene-preview",
             "--frames=10000", f"--recent-projects={user_state / 'recent-projects'}"],
            env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        window = int(wait_for_window(args.xdotool, environment))
        driver = NativeSceneInput(editor, args.xdotool, environment, window, user_state, 1, minimum_wait=0, phase_wait=.08)
        captured = driver.stderr
        viewport = None
        deadline = time.monotonic() + 12
        while time.monotonic() < deadline and viewport is None:
            driver.drain(.5)
            match = re.search(rb"native scene viewport: (\d+) (\d+) (\d+) (\d+)", captured)
            if match:
                viewport = tuple(map(int, match.groups()))
        if viewport is None:
            raise RuntimeError(f"center preview did not start: {captured.decode(errors='replace')}")

        def send(*arguments):
            driver.send(*arguments)

        def move(point):
            send("mousemove", "--window", window, *point)
            time.sleep(0.15)

        def save_changed(previous):
            send("key", "--delay", "80", "ctrl+s")
            deadline = time.monotonic() + 5
            # Observe the owner's committed bytes within the original deadline. Repeat only
            # Save, as undo_and_save does; never replay the gesture or issue another Undo.
            while time.monotonic() < deadline and scene_file.read_text() == previous:
                driver.chord("ctrl+s", deadline=deadline)
                time.sleep(0.05)
            result = scene_file.read_text()
            if result == previous or time.monotonic() >= deadline:
                raise RuntimeError("center gesture did not change the saved scene within its deadline")
            return result

        def undo_to(previous):
            undo_and_save(args.xdotool, environment, scene_file, previous,
                          "center gesture did not undo in one step", shortcut=driver.chord)

        def move_plane_point(normal, local):
            deadline = time.monotonic() + 3

            def presented(_):
                rows = re.findall(rb'^native scene presented (.*)\n', captured, re.M)
                state = dict(part.split('=', 1) for part in rows[-1].decode().split()) if rows else {}
                return (state.get('tool') == '0' and state.get('local') == str(int(local)) and
                        state.get('center') == '1')

            driver.wait(presented, 'Move basis was not admitted to native presentation', deadline)
            previous = None
            while time.monotonic() < deadline:
                point = plane_handle_pixels(display, window, viewport)[normal]
                if point is not None and point == previous and time.monotonic() < deadline:
                    return point
                previous = point
                driver.drain(min(.05, max(0, deadline - time.monotonic())))
            raise RuntimeError(f"Move plane {normal} is not visible (Local={local})")

        if args.authored_meshes and b"native mesh geometry: meshes=2 vertices=31 indices=45" not in captured:
            raise RuntimeError(f"distinct OBJ geometry was not submitted: {captured!r}")
        send("windowfocus", window)
        viewport = driver.settled_viewport(viewport)
        # Focus the Scene panel and clear selection by clicking empty canvas, not either root.
        move((viewport[0] + 10, viewport[1] + 10))
        send("click", 1)
        time.sleep(0.2)
        # No selection yet: Home fits both roots, then restores the same view after a pan.
        move((viewport[0] + viewport[2] // 2, viewport[1] + viewport[3] // 2))
        send("key", "--delay", "100", "Home")
        time.sleep(0.2)
        all_pixels = scene_region_pixels(display, window, viewport)
        send("mousedown", 2)
        move((viewport[0] + viewport[2] // 2 + 40, viewport[1] + viewport[3] // 2 + 20))
        time.sleep(0.2)
        send("mouseup", 2)
        settled_scene_preview(display, window, viewport, all_pixels)
        send("key", "--delay", "100", "Home")
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if scene_region_pixels(display, window, viewport) == all_pixels:
                break
            time.sleep(0.05)
        else:
            raise RuntimeError("Home did not restore all-scene framing without selection")
        # Q now owns Hand navigation. Select remains an explicit toolbar operation.
        send("key", "--delay", "100", "q")
        driver.wait(lambda value: value.get('native_tool') == '4', 'Q did not select Hand')
        observed = driver.wait(lambda value: 'scene_select_tool' in value,
                               'Select toolbar position is missing')
        driver.click(tuple(map(float, observed['scene_select_tool'].split(','))))
        driver.wait(lambda value: value.get('native_tool') == '3', 'Select toolbar did not select')
        move((viewport[0] + viewport[2] // 2, viewport[1] + viewport[3] // 2))
        send("key", "--delay", "100", "ctrl+a")
        time.sleep(0.2)
        viewport = driver.settled_viewport(viewport)
        if blue_proxy_pixel(display, window, viewport) is not None:
            raise RuntimeError("native Scene Ctrl+A did not select both submitted roots")
        # A Select click on empty canvas clears selection without authoring a transform.
        move((viewport[0] + 10, viewport[1] + 10))
        send("click", 1)
        time.sleep(0.2)
        point = blue_proxy_pixel(display, window, viewport, first=True)
        if point is None:
            raise RuntimeError("first root proxy is not visible")
        move(point)
        send("click", 1)
        time.sleep(0.2)
        # Select preserves picking while removing every transform handle and drag preview.
        viewport = driver.settled_viewport(viewport)
        if any(axis_handle_pixels(display, window, viewport)):
            raise RuntimeError("Select tool still displays colored transform handles")
        # Normalize the hand-authored fixture through a completed Save before comparing bytes.
        baseline = save_changed(scene_file.read_text())
        send("mousedown", 1)
        time.sleep(0.1)
        move((point[0] + 40, point[1] + 20))
        send("mouseup", 1)
        send("key", "--delay", "80", "ctrl+s")
        time.sleep(0.3)
        if scene_file.read_text() != baseline:
            raise RuntimeError("Select drag authored a native Scene transform")
        viewport = driver.settled_viewport(viewport)
        point = blue_proxy_pixel(display, window, viewport)
        if point is None:
            raise RuntimeError("second root proxy is not visible")
        move(point)
        send("keydown", "Shift_L")
        send("click", 1)
        send("keyup", "Shift_L")
        time.sleep(0.2)
        # Home leaves ImGui navigation focus on the canvas. Z must still resolve from real hover.
        send("key", "Home", "z", "r", "f")
        time.sleep(0.2)
        viewport = driver.settled_viewport(viewport)
        send("key", "--delay", "80", "ctrl+s")
        time.sleep(0.15)
        baseline = scene_file.read_text()
        point = uniform_handle_pixel(display, window, viewport)
        if point is None:
            raise RuntimeError("center uniform scale handle is not visible")
        move(point)
        send("keydown", "Shift_L")
        send("mousedown", 1)
        time.sleep(0.1)
        before_preview = scene_region_pixels(display, window, viewport)
        move((point[0], point[1] - 40))
        preview = settled_scene_preview(display, window, viewport, before_preview)
        if scene_file.read_text() != baseline:
            raise RuntimeError("center scale committed before release")
        send("mouseup", 1)
        send("keyup", "Shift_L")
        scaled = root_poses(save_changed(baseline))
        for entity, expected_x in ((10, -3), (20, 3)):
            pose = scaled[entity]
            if (abs(pose[0] - expected_x) > 1e-6 or abs(pose[1] - 1) > 1e-6 or
                    abs(pose[2]) > 1e-6 or any(abs(value - 1.5) > 1e-6 for value in pose[7:10])):
                raise RuntimeError(f"center scale failed to move and scale both roots: {scaled}")
        deadline = time.monotonic() + 3
        release_matches = False
        while time.monotonic() < deadline and not release_matches:
            released = scene_region_pixels(display, window, viewport)
            release_matches = sum(abs(a - b) for a, b in zip(preview, released)) < 100
            if not release_matches:
                time.sleep(0.05)
        if not release_matches:
            raise RuntimeError("center scale geometry jumped on release")
        undo_to(baseline)
        move((viewport[0] + viewport[2] // 2, viewport[1] + viewport[3] // 2))
        send("key", "e")
        time.sleep(0.2)
        point = axis_handle_pixels(display, window, viewport)[1]
        if point is None:
            raise RuntimeError("center Y rotation ring is not visible")
        move(point)
        send("mousedown", 1)
        time.sleep(0.1)
        move((point[0] + 28, point[1] + 20))
        send("mouseup", 1)
        rotated = root_poses(save_changed(baseline))
        a, b = rotated[10], rotated[20]
        if (abs(a[2]) < 0.1 or abs(a[0] + b[0]) > 1e-6 or abs(a[2] + b[2]) > 1e-6 or
                abs(a[1] - 1) > 1e-6 or abs(b[1] - 1) > 1e-6 or
                abs(math.hypot(a[0] - b[0], a[2] - b[2]) - 4) > 1e-6):
            raise RuntimeError(f"center rotation did not retain midpoint and separation: {rotated}")
        undo_to(baseline)
        # Move planes use the same captured Global/Local basis for preview and release.
        send("key", "w", "x") # Scale left Local enabled; X switches Move to Global.
        time.sleep(0.2)
        before = root_poses(baseline)
        for local in (False, True):
            if local:
                send("key", "x")
                time.sleep(0.2)
            normals = ((math.cos(0.3), 0, -math.sin(0.3)), (0, 1, 0),
                       (math.sin(0.3), 0, math.cos(0.3))) if local else ((1, 0, 0), (0, 1, 0), (0, 0, 1))
            for normal, direction in enumerate(normals):
                point = move_plane_point(normal, local)
                move(point)
                if normal == 0:
                    send("keydown", "Shift_L") # Explicit planes override Shift's free-drag Y axis.
                send("mousedown", 1)
                time.sleep(0.1)
                before_preview = scene_region_pixels(display, window, viewport)
                move((point[0] + 28, point[1] - 20))
                settled_scene_preview(display, window, viewport, before_preview)
                if scene_file.read_text() != baseline:
                    raise RuntimeError("plane Move committed before release")
                send("mouseup", 1)
                if normal == 0:
                    send("keyup", "Shift_L")
                moved = root_poses(save_changed(baseline))
                deltas = [tuple(moved[entity][axis] - before[entity][axis] for axis in range(3))
                          for entity in (10, 20)]
                if (abs(sum(a * b for a, b in zip(deltas[0], direction))) > 1e-6 or
                        math.dist(deltas[0], deltas[1]) > 1e-6 or
                        math.sqrt(sum(value * value for value in deltas[0])) < 0.05 or
                        any(moved[entity][3:] != before[entity][3:] for entity in (10, 20))):
                    raise RuntimeError(f"plane Move lost its constraint/root transforms: {local}, {normal}, {moved}")
                if not local and any(abs(deltas[0][axis]) < 0.01 for axis in range(3) if axis != normal):
                    raise RuntimeError(f"plane Move collapsed to one axis: {normal}, {deltas}")
                undo_to(baseline)
        point = plane_handle_pixels(display, window, viewport)[2]
        move(point)
        send("mousedown", 1)
        before_preview = scene_region_pixels(display, window, viewport)
        move((point[0] + 28, point[1] - 20))
        settled_scene_preview(display, window, viewport, before_preview)
        send("key", "Escape")
        send("mouseup", 1)
        send("key", "--delay", "80", "ctrl+s")
        time.sleep(0.2)
        if scene_file.read_text() != baseline:
            raise RuntimeError("Escape committed a plane Move")
        request_window_close(str(window), environment)
        _, stderr = driver.finish(15)
        if editor.returncode != 0 or "scene_draws=" not in stderr:
            raise RuntimeError(f"center acceptance exit failed: {stderr}")
        editor = None
        passed = True
        return 0
    finally:
        if editor is not None:
            if driver is not None:
                driver.abort()
            else:
                editor.kill()
                editor.communicate(timeout=5)
        xvfb.terminate()
        xvfb.wait(timeout=5)
        if passed:
            shutil.rmtree(root, ignore_errors=True)
            shutil.rmtree(user_state, ignore_errors=True)
        else:
            print(f"Native center fixtures retained: {root} {user_state}", flush=True)


if __name__ == "__main__":
    raise SystemExit(main())
