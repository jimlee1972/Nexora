"""Native Play camera/mesh pixels, pause/step/stop, and unchanged Editor scene."""
import argparse
import json
from functools import partial
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
from LinuxDisplayAcceptance import request_window_close, start_xvfb, wait_for_window
from LinuxNativeScenePreview import scene_region_pixels
from NativeSceneInput import NativeSceneInput
from NativeFailureEvidence import retain_startup_failure


def main():
    parser = argparse.ArgumentParser()
    for argument in ('editor', 'xvfb', 'xdotool'):
        parser.add_argument('--' + argument, required=True)
    parser.add_argument('--module')
    parser.add_argument('--input-routing', action='store_true')
    parser.add_argument('--pointer-buttons', action='store_true')
    parser.add_argument('--pointer-motion', action='store_true')
    parser.add_argument('--project-bindings', action='store_true')
    parser.add_argument('--materials', action='store_true')
    parser.add_argument('--scene-services', action='store_true')
    parser.add_argument('--physics-services', action='store_true')
    parser.add_argument('--mesh-assets', action='store_true')
    parser.add_argument('--debug-lines', action='store_true')
    parser.add_argument('--concurrent-views', action='store_true')
    args = parser.parse_args()
    if args.pointer_motion and (not args.input_routing or not args.module or
                                args.project_bindings or args.pointer_buttons):
        parser.error('--pointer-motion requires its independent input-routing fixture')
    if args.pointer_buttons and (not args.input_routing or not args.module or args.project_bindings):
        parser.error('--pointer-buttons requires its independent input-routing fixture')
    if args.concurrent_views and (not args.module or args.materials or args.scene_services or
                                  args.input_routing or args.mesh_assets or args.debug_lines):
        parser.error('--concurrent-views requires an independent gameplay module fixture')
    # Debug ribbons can project to a single pixel; sparse mesh sampling can skip every line.
    capture_pixels = partial(scene_region_pixels, stride=1 if args.debug_lines else 3)
    if args.debug_lines and (not args.module or args.materials or args.scene_services or
                             args.input_routing or args.mesh_assets):
        parser.error('--debug-lines requires an independent debug line module fixture')
    if args.mesh_assets and (not args.module or args.materials or args.scene_services or args.input_routing):
        parser.error('--mesh-assets requires an independent mesh asset module fixture')
    if args.physics_services and not args.scene_services:
        parser.error('--physics-services requires --scene-services and its independent fixture')
    if args.scene_services and (not args.module or args.materials or args.input_routing):
        parser.error('--scene-services requires an independent scene module fixture')
    if args.materials and (args.module or args.input_routing or args.project_bindings):
        parser.error('--materials is an independent scalar material acceptance case')
    root = Path(tempfile.mkdtemp(prefix='nexora-game-view-'))
    state = Path(tempfile.mkdtemp(prefix='nexora-game-state-'))
    (root / 'Content').mkdir()
    (root / '.nexora/scenes').mkdir(parents=True)
    (root / 'project.nexora').write_text('schema=1\nname=Game View Acceptance\n')
    (root / '.nexora/workspace').write_text('schema=1\n')
    if args.concurrent_views:
        layout = 'schema=1\n'
        for name, panel in [('Project', 'project'), ('Hierarchy', 'hierarchy'),
                            ('Inspector', 'inspector'), ('Console', 'console'),
                            ('Content', 'content'), ('Scene', 'scene'), ('Game', 'game'),
                            ('Profiler', 'profiler'), ('Build', 'build')]:
            layout += f'[Window][{name}###nexora.{panel}]\n'
            if panel == 'scene':
                layout += 'Pos=0,40\nSize=620,640\nCollapsed=0\n'
            elif panel == 'game':
                layout += 'Pos=640,40\nSize=620,640\nCollapsed=0\n'
            else:
                layout += 'Pos=0,700\nSize=100,20\nCollapsed=1\n'
            layout += '\n'
        (root / '.nexora/editor-layout.ini').write_text(layout)
    if args.pointer_buttons:
        (root / '.nexora/play-input.ini').write_text(
            'schema=1\nleft=A,Left\nright=D,Right\nforward=W,Up\nbackward=S,Down\n'
            'action=Space,None\nprimary=MouseMiddle,None\nsecondary=MouseBack,None\n'
            'sprint=MouseForward,None\nmodifier=LeftControl,RightControl\n')
        pointer_settings = (root / '.nexora/play-input.ini').read_bytes()
    if args.project_bindings:
        if not args.input_routing:
            parser.error('--project-bindings requires --input-routing')
        (root / '.nexora/play-input.ini').write_text(
            'schema=1\nleft=A,Left\nright=B,Right\nforward=W,Up\nbackward=S,Down\n'
            'action=Space,None\nprimary=MouseLeft,None\nsecondary=MouseRight,None\n'
            'sprint=LeftShift,RightShift\nmodifier=LeftControl,RightControl\n')
    (root / 'Content/Triangle.obj').write_text(
        'v -1 -1 0\nv 1 -1 0\nv 0 1 0\nvn 0 1 1\nf 1//1 2//1 3//1\n')
    (root / 'Content/Triangle.obj.meta').write_text(
        'schema=1\nuuid=12345678-9abc-def0-fedc-ba9876543210\ntype=.obj\n')
    scene = root / '.nexora/scenes/Main.scene'
    material_reference = ''
    material_path = root / 'Content/Paint.nmaterial'

    def material_source(channel):
        color = ' '.join(str(int(index == channel)) for index in range(3))
        return (f'NEXORA_MATERIAL 1\nbase_color {color}\nmetallic 0\n'
                f'roughness 0.5\nocclusion 1\nemission {color}\n')

    if args.materials:
        material_path.write_text(material_source(0))
        (root / 'Content/Paint.nmaterial.meta').write_text(
            'schema=1\nuuid=00000000-0000-0001-0000-000000000002\ntype=.nmaterial\n')
        reference = bytes([1]) + (1).to_bytes(8, 'little') + (2).to_bytes(8, 'little')
        material_reference = (f'opaque 20 {0x45444d41544c0001} "editor.material.asset" '
                              f'{reference.hex()}\n')
    scene_header = 'NEXORA_EDITOR_SCENE 3' if args.materials else 'NEXORA_EDITOR_SCENE 2'
    scene.write_text(scene_header + '\nnode 10 0 Camera\nnode 20 0 Triangle\n' +
        material_reference + 'world\n' +
        'NEXORA_SCENE 3 "Game scene" 0 2\n'
        '10 0 0 0 5 0 0 0 1 1 1 1 1 0 0 60 0.1 1000 1 0 0\n'
        '20 0 0 0 0 0 0 0 1 1 1 1 0 0 1 60 0.1 1000 1 12751791000609863510 0\n')
    library_argument = []
    if args.module:
        filename = Path(args.module).name
        shutil.copy2(args.module, root / 'Content' / filename)
        library_argument = [f'--gameplay-library=Content/{filename}']
    baseline = scene.read_bytes()
    xvfb, display = start_xvfb(args.xvfb, '1280x720x24')
    editor = None
    driver = None
    captured = bytearray()
    launch_number = 0
    passed = False
    try:
        if display is None:
            raise RuntimeError('Xvfb startup failed')
        env = os.environ.copy()
        env['DISPLAY'] = display
        env['XDG_STATE_HOME'] = str(state)
        env['NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY'] = '1'
        if args.pointer_buttons:
            env['NEXORA_NATIVE_GAME_PRESENT_TEST_GEOMETRY'] = '1'

        def attach_process(arguments, windowed=True):
            nonlocal editor, driver, captured, launch_number, window
            editor = subprocess.Popen(arguments, env=env,
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            launch_number += 1
            driver = NativeSceneInput(editor, args.xdotool, env, "0", state, launch_number,
                                      minimum_wait=0, phase_wait=.08)
            captured = driver.stderr
            if windowed:
                window = int(wait_for_window(args.xdotool, env,
                    on_failure=lambda: retain_startup_failure(editor, env, state)))
                driver.window = str(window)

        def send(*arguments):
            # Only Play control keys belong to GUI acknowledgement. Captured movement keys
            # intentionally bypass GUI IO, so their original native gestures remain raw.
            key_arguments = list(arguments[1:]) if arguments and arguments[0] == 'key' else []
            if len(key_arguments) >= 2 and key_arguments[0] == '--delay':
                key_arguments = key_arguments[2:]
            if len(key_arguments) == 1 and key_arguments[0] in ('F5', 'F6', 'F10'):
                driver.play_key(key_arguments[0])
            else:
                driver.raw(*arguments)

        def wait_view(label, deadline=None):
            deadline = time.monotonic() + 12 if deadline is None else deadline
            expression = label + rb': (\d+) (\d+) (\d+) (\d+)\r?\n'
            while time.monotonic() < deadline:
                if editor.poll() is not None:
                    raise RuntimeError(f'Editor exited before {label!r}: {captured!r}')
                # Input acknowledgement may already have drained the complete result.
                matches = list(re.finditer(expression, captured))
                if matches and time.monotonic() < deadline:
                    return tuple(map(int, matches[-1].groups()))
                driver.drain(min(.1, max(0, deadline - time.monotonic())))
            raise RuntimeError(f'No {label!r}: {captured!r}')

        def start_play():
            # Key admission, processed phases and actual viewport share the original bound.
            deadline = time.monotonic() + 12
            driver.play_key('F5', deadline=deadline)
            return wait_view(b'native game viewport', deadline)

        def show_restored_scene():
            # A saved Game tab now survives restart. Explicitly select Scene through real input
            # before its viewport assertions; keep the original twelve-second operation bound.
            deadline = time.monotonic() + 12
            driver.focus_scene(deadline)
            return wait_view(b'native scene viewport', deadline)

        window = None
        attach_process([args.editor, f'--project={root}', '--graphical',
            '--native-scene-preview', '--frames=10000', f'--recent-projects={state / "recent"}', *library_argument])
        wait_view(b'native scene viewport')
        send('windowfocus', window)
        viewport = start_play()
        scene_viewport = None
        if args.concurrent_views:
            scene_viewport = wait_view(b'native scene viewport')
            sx, sy, sw, sh = scene_viewport
            gx, gy, gw, gh = viewport
            if sx < gx + gw and gx < sx + sw and sy < gy + gh and gy < sy + sh:
                raise RuntimeError('Concurrent native viewports overlap')
            scene_deadline = time.monotonic() + 3
            while time.monotonic() < scene_deadline:
                scene_before = capture_pixels(display, window, scene_viewport)
                if sum(b >= 105 and b >= r + 35 and b >= g + 10
                       for r, g, b in zip(scene_before[::3], scene_before[1::3], scene_before[2::3])) >= 20:
                    break
                time.sleep(0.05)
            else:
                from collections import Counter
                colors = Counter(zip(scene_before[::3], scene_before[1::3], scene_before[2::3])).most_common(8)
                raise RuntimeError(f'Concurrent Scene canvas did not rasterize source geometry: '
                                   f'{scene_viewport}; {colors}; {captured!r}')
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            pixels = capture_pixels(display, window, viewport)
            # Bright warm Lambertian geometry, surrounded by the dark Game canvas.
            bright = sum((g > 80 and g > 2 * r and g > 2 * b) if args.debug_lines else
                         (r > 150 and r > 2 * g and r > 2 * b) if args.materials else
                         (r > 100 and g > 90 and b > 75 and r > b + 10)
                         for r, g, b in zip(pixels[::3], pixels[1::3], pixels[2::3]))
            if bright > 20:
                break
            time.sleep(0.1)
        else:
            from collections import Counter
            colors = Counter(zip(pixels[::3], pixels[1::3], pixels[2::3])).most_common(12)
            raise RuntimeError(f'Play camera did not rasterize expected native geometry pixels: '
                               f'{colors}; {captured!r}')
        if not args.module and not args.materials:
            # The legacy native Game image must respect actual popup/window ordering.
            # Select source-positive samples independently, then require the popup to cover
            # their full RGB values and restore the identical source after dismissal.
            before_popup = capture_pixels(display, window, viewport)
            point = tuple(map(float, driver.observation()['game_diagnostics'].split(',')))
            driver.click(point)
            def popup_visible(value):
                if 'game_diagnostics_min' not in value or 'game_diagnostics_max' not in value:
                    return False
                a = tuple(map(float, value['game_diagnostics_min'].split(',')))
                b = tuple(map(float, value['game_diagnostics_max'].split(',')))
                # First-use hidden size measurement initially reports a 16x16 window.
                return b[0] - a[0] > 32 and b[1] - a[1] > 32
            driver.wait(popup_visible, 'Game diagnostics popup did not become visible')
            observation = driver.observation()
            low = tuple(map(float, observation['game_diagnostics_min'].split(',')))
            high = tuple(map(float, observation['game_diagnostics_max'].split(',')))
            x, y, width, height = viewport
            coordinates = [(px, py)
                           for py in range(max(y, y + height // 2 - 110),
                                           min(y + height, y + height // 2 + 90), 3)
                           for px in range(max(x, x + width // 2 - 90),
                                           min(x + width, x + width // 2 + 90), 3)]
            covered = [i for i, (px, py) in enumerate(coordinates)
                       if low[0] + 8 < px < high[0] - 8 and low[1] + 8 < py < high[1] - 8
                       and before_popup[3*i] > 100 and before_popup[3*i+1] > 90
                       and before_popup[3*i+2] > 75
                       and before_popup[3*i] > before_popup[3*i+2] + 10]
            if len(covered) < 20:
                raise RuntimeError('Diagnostics popup did not cover enough independent source pixels')
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                actual = capture_pixels(display, window, viewport)
                if sum(actual[3*i:3*i+3] != before_popup[3*i:3*i+3] for i in covered) >= len(covered) * .8:
                    break
                driver.drain(.05)
            else:
                raise RuntimeError('Native Game image overwrote the diagnostics popup')
            send('key', 'Escape')
            # Leave toolbar hover before comparing restored/paused simulation pixels.
            send('mousemove', '--window', window, 1250, 10)
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                driver.drain(.05)
                if capture_pixels(display, window, viewport) == before_popup:
                    break
            else:
                raise RuntimeError('Closing diagnostics did not restore the identical native Game pixels')
            print(f'Native Game diagnostics occlusion/restoration passed: {len(covered)} source samples',
                  flush=True)
        if args.module and not args.input_routing:
            first = capture_pixels(display, window, viewport)
            time.sleep(0.6)
            if capture_pixels(display, window, viewport) == first:
                raise RuntimeError('Loaded gameplay fixed callback did not move the native mesh')
            if args.concurrent_views and capture_pixels(display, window, scene_viewport) != scene_before:
                raise RuntimeError('Play motion changed the concurrent Editor Scene pixels')
        if args.pointer_motion:
            x, y, width, height = viewport
            cx, cy = x + width // 2, y + height // 2
            first = capture_pixels(display, window, viewport)
            send('mousemove', '--window', window, cx, cy)
            send('click', 4)
            time.sleep(.2)
            if capture_pixels(display, window, viewport) != first:
                raise RuntimeError('Uncaptured motion/wheel reached gameplay')
            send('click', 1)
            time.sleep(.2)
            # A seed after acquisition also covers platforms without a capture-click Pointer event.
            send('mousemove', '--window', window, cx + 1, cy + 1)
            time.sleep(.15)
            for operation in [('mousemove', '--window', window, cx + 41, cy - 19),
                              ('click', 4), ('click', 5), ('click', 6), ('click', 7)]:
                before = capture_pixels(display, window, viewport)
                send(*operation)
                time.sleep(.2)
                if capture_pixels(display, window, viewport) == before:
                    raise RuntimeError(f'Captured pointer operation did not move pixels: {operation}')
                settled = capture_pixels(display, window, viewport)
                time.sleep(.15)
                if capture_pixels(display, window, viewport) != settled:
                    raise RuntimeError('A pointer displacement was replayed in an empty batch')
            send('key', '--delay', '80', 'Escape')
            time.sleep(.15)
            released = capture_pixels(display, window, viewport)
            send('mousemove', '--window', window, cx - 20, cy + 20)
            send('click', 4)
            time.sleep(.2)
            if capture_pixels(display, window, viewport) != released:
                raise RuntimeError('Escape retained pointer motion/wheel capture')
        elif args.pointer_buttons:
            first = capture_pixels(display, window, viewport)
            for button in (2, 8, 9):
                send('mousedown', button)
                time.sleep(0.15)
                send('mouseup', button)
            if capture_pixels(display, window, viewport) != first:
                raise RuntimeError('Uncaptured pointer buttons reached gameplay')
            x, y, width, height = viewport
            send('mousemove', '--window', window, x + width // 2, y + height // 2)
            send('click', 1)
            time.sleep(0.2)
            for button in (2, 8, 9):
                before = capture_pixels(display, window, viewport)
                down_offset = len(captured)
                send('mousedown', button)
                held_until = time.monotonic() + .25
                while time.monotonic() < held_until:
                    driver.drain(min(.005, max(0, held_until - time.monotonic())))
                expected_mask = {2: 2, 8: 4, 9: 8}[button]
                if f'pointer input buttons={expected_mask}\n'.encode() not in captured[down_offset:]:
                    raise RuntimeError(f'Pointer button {button} did not reach the actual consumer')
                if capture_pixels(display, window, viewport) == before:
                    raise RuntimeError(f'Captured pointer button {button} did not drive gameplay')
                # Preserve both original .15 second release intervals. Observe the
                # real neutral consumer and admitted draw poses without treating queue
                # admission as physical display completion or retrying mouseup.
                release_offset = len(captured)
                send('mouseup', button)
                baseline_deadline = time.monotonic() + .15
                while time.monotonic() < baseline_deadline:
                    driver.drain(min(.005, max(0, baseline_deadline - time.monotonic())))
                records = bytes(captured[release_offset:])
                neutral = records.rfind(b'pointer input buttons=0\n')
                # The final held draw can already contain the exact neutral pose.
                # Keep three consecutive equal draws across the release window, while
                # independently requiring neutral input and two later matching draws.
                draw_pattern = rb'^native game draw admitted frame=(\d+) x=([^\n]+)\n'
                draws = list(re.finditer(draw_pattern, records, re.M))
                neutral_draws = [draw for draw in draws if draw.start() > neutral]
                if (neutral < 0 or len(draws) < 3 or len(neutral_draws) < 2 or
                        len({draw.group(2) for draw in draws[-3:]}) != 1 or
                        any(draw.group(2) != draws[-1].group(2) for draw in neutral_draws) or
                        int(draws[-2].group(1)) != int(draws[-3].group(1)) + 1 or
                        int(draws[-1].group(1)) != int(draws[-2].group(1)) + 1):
                    raise RuntimeError(f'Pointer button {button} release/pose was not admitted '
                                       f'inside the original 0.15 second baseline interval: '
                                       f'{records!r}')
                release_pose = draws[-1].group(2)
                release_frame = int(draws[-1].group(1))
                released = capture_pixels(display, window, viewport)
                release_deadline = time.monotonic() + .15
                while time.monotonic() < release_deadline:
                    driver.drain(min(.005, max(0, release_deadline - time.monotonic())))
                actual = capture_pixels(display, window, viewport)
                continued_draws = [(int(frame), pose) for frame, pose in re.findall(
                    draw_pattern, bytes(captured[release_offset:]), re.M)
                    if int(frame) > release_frame]
                pose_stable = bool(continued_draws) and all(
                    pose == release_pose for _, pose in continued_draws)
                if actual != released or not pose_stable:
                    (state / 'pointer-release-reference.rgb').write_bytes(bytes(released))
                    (state / 'pointer-release-actual.rgb').write_bytes(bytes(actual))
                    (state / 'pointer-release-failure.json').write_text(json.dumps(
                        dict(button=button, viewport=viewport, pose=release_pose.decode(),
                             release_frame=release_frame, pose_stable=pose_stable,
                             subsequent_draws=[(frame, pose.decode())
                                               for frame, pose in continued_draws],
                             pixel_format='RGB, center region, stride=3',
                             different_channels=sum(a != b for a, b in zip(released, actual))),
                        indent=2) + '\n')
                    if not pose_stable:
                        raise RuntimeError(f'Pointer button {button} release pose changed or '
                                           'was not admitted during the original second 0.15 seconds')
                    raise RuntimeError(f'Pointer button {button} release retained movement')
            send('mousedown', 8)
            time.sleep(0.2)
            send('key', '--delay', '80', 'Escape')
            time.sleep(0.15)
            escaped = capture_pixels(display, window, viewport)
            time.sleep(0.25)
            if capture_pixels(display, window, viewport) != escaped:
                raise RuntimeError('Escape retained a held side button')
            send('mouseup', 8)
        elif args.input_routing:
            movement_key = 'b' if args.project_bindings else 'd'
            first = capture_pixels(display, window, viewport)
            send('keydown', movement_key)
            time.sleep(0.3)
            send('keyup', movement_key)
            if capture_pixels(display, window, viewport) != first:
                raise RuntimeError('Uncaptured Game input reached the module')
            x, y, width, height = viewport
            send('mousemove', '--window', window, x + width // 2, y + height // 2)
            send('click', 1)
            time.sleep(0.2)
            if args.project_bindings:
                send('keydown', 'd')
                time.sleep(0.25)
                send('keyup', 'd')
                if capture_pixels(display, window, viewport) != first:
                    raise RuntimeError('Persisted bindings still admitted old D movement')
            send('keydown', movement_key)
            time.sleep(0.45)
            if capture_pixels(display, window, viewport) == first:
                raise RuntimeError('Captured bound movement did not drive the native mesh')
            send('key', '--delay', '80', 'Escape')
            time.sleep(0.2)
            released = capture_pixels(display, window, viewport)
            time.sleep(0.3)
            if capture_pixels(display, window, viewport) != released:
                raise RuntimeError('Escape retained a held movement key')
            send('keyup', movement_key)
            send('click', 1)
            time.sleep(0.2)
        send('key', '--delay', '80', 'F6')
        time.sleep(0.3)
        paused = capture_pixels(display, window, viewport)
        if args.pointer_motion:
            send('mousemove', '--window', window, cx + 20, cy - 10)
            send('click', 1)
            send('click', 4)
        if args.materials:
            # Disk changes are not assumed to imply a watcher publication; portable tests
            # separately exercise actual catalog reimport, deletion and reassignment.
            material_path.write_text(material_source(1))
        time.sleep(0.2)
        if capture_pixels(display, window, viewport) != paused:
            raise RuntimeError('Paused Game View was not stable')
        if args.concurrent_views:
            # Move the real floating Game window over Scene and restore it. Both native draws
            # must decline overlap, then recover without corrupting the paused Game image.
            send('mousemove', '--window', window, 900, 50)
            send('mousedown', 1)
            time.sleep(0.1)
            send('mousemove', '--sync', '--window', window, 300, 180)
            time.sleep(0.1)
            send('mouseup', 1)
            time.sleep(0.3)
            if editor.poll() is not None:
                raise RuntimeError('Overlapping native windows terminated the Editor')
            if capture_pixels(display, window, scene_viewport) == scene_before:
                raise RuntimeError('Game window did not actually overlap the Scene canvas')
            send('mousemove', '--window', window, 300, 180)
            send('mousedown', 1)
            time.sleep(0.1)
            send('mousemove', '--sync', '--window', window, 900, 50)
            time.sleep(0.1)
            send('mouseup', 1)
            time.sleep(0.3)
            if capture_pixels(display, window, viewport) != paused:
                raise RuntimeError('Concurrent view restoration changed paused Game pixels')
            if capture_pixels(display, window, scene_viewport) != scene_before:
                raise RuntimeError('Concurrent view restoration changed Editor Scene pixels')
        send('key', '--delay', '80', 'F10')
        time.sleep(0.3)
        if args.pointer_motion and capture_pixels(display, window, viewport) != paused:
            raise RuntimeError('Paused manual Step replayed pointer displacement')
        send('key', '--delay', '80', 'F5')
        time.sleep(0.3)
        if scene.read_bytes() != baseline:
            raise RuntimeError('Play commands modified the authored scene')
        request_window_close(str(window), env)
        _, stderr = driver.finish(15)
        if args.pointer_motion:
            records = [tuple(map(int, match)) for match in re.findall(
                rb'pointer motion evidence: dx=(-?\d+) dy=(-?\d+) wx=(-?\d+) wy=(-?\d+)', captured)]
            if not any(dx == 40 and dy == -20 for dx, dy, wx, wy in records):
                raise RuntimeError(f'Native motion did not reach copied C ABI: {records}')
            for axis, value in ((2, 120), (2, -120), (3, 120), (3, -120)):
                if not any(record[axis] == value for record in records):
                    raise RuntimeError(f'Native wheel axis/sign missing: {axis}, {value}; {records}')
            print(f'Copied C-ABI pointer motion/wheel records: {records}; '
                  'native pixels, empty batches, Escape, Pause/Step and source preservation passed')
        if args.pointer_buttons:
            for mask in (2, 4, 8):
                if f'pointer input buttons={mask}\n'.encode() not in captured:
                    raise RuntimeError(f'Copied gameplay pointer action {mask} was not observed')
            if (root / '.nexora/play-input.ini').read_bytes() != pointer_settings:
                raise RuntimeError('Pointer Play changed persisted bindings')
        if editor.returncode != 0 or b'pie_steps=1' not in captured:
            raise RuntimeError(f'Game View shutdown/step failed: {captured!r}')
        producer = re.search(rb'console producer evidence: source=core_async_log '
                             rb'forwarded=(\d+) retained=(\d+) dropped=(\d+) '
                             rb'gameplay_retained=(\d+)', captured)
        if not producer:
            raise RuntimeError('Native Game shutdown did not report the real Core Console producer')
        forwarded, retained, dropped, gameplay = map(int, producer.groups())
        if forwarded < 1 or retained < 1 or dropped != 0 or (args.module and gameplay < 1):
            raise RuntimeError('Native Core/gameplay producer did not reach bounded Console records')
        if args.module and not re.search(
                rb'play diagnostics fixture evidence: frame=1 entities=[1-9][0-9]* errors=[0-9]+', captured):
            raise RuntimeError('Actual gameplay module did not observe copied Play diagnostics')
        if args.mesh_assets and (not re.search(
                rb'play mesh asset fixture evidence: create=1 start=1 resolved=[1-9][0-9]* '
                rb'spawned=[1-9][0-9]* replaced_clone=1', captured) or
                b'play mesh asset fixture teardown: stop=1 destroy=1' not in captured):
            raise RuntimeError('Actual resolved mesh did not survive native spawn/render/teardown')
        if args.debug_lines and (not re.search(
                rb'play debug line fixture evidence: meshes=0 lines=[1-9][0-9]*', captured) or
                b'play debug line fixture teardown: stop=1 destroy=1' not in captured):
            raise RuntimeError('Actual debug lines did not survive native render/teardown')
        if args.scene_services and b'play scene fixture evidence: loaded=1 activated=1 ' \
                b'spawned=1 despawned=1' not in captured:
            raise RuntimeError('Actual dynamic Play scene callbacks did not execute successfully')
        if args.physics_services and not re.search(
                rb'play physics fixture evidence: distance=2 point_z=4 entity=[1-9][0-9]* '
                rb'despawn_miss=1', captured):
            raise RuntimeError('Actual dynamic Play PhysicsWorld hit/despawn query did not execute')
        editor = None
        if args.materials:
            retained_source = material_path.read_bytes()
            attach_process([args.editor, f'--project={root}', '--graphical',
                '--read-only', '--native-scene-preview', '--frames=10000',
                f'--recent-projects={state / "recent"}'])
            show_restored_scene()
            viewport = start_play()
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                pixels = capture_pixels(display, window, viewport)
                green = sum(g > 150 and g > 2 * r and g > 2 * b
                            for r, g, b in zip(pixels[::3], pixels[1::3], pixels[2::3]))
                if green > 20:
                    break
                time.sleep(0.1)
            else:
                raise RuntimeError('Fresh read-only Play did not render current green material')
            send('key', '--delay', '80', 'F5')
            request_window_close(str(window), env)
            _, stderr = driver.finish(15)
            if editor.returncode != 0 or scene.read_bytes() != baseline or \
                    material_path.read_bytes() != retained_source:
                raise RuntimeError('Read-only material Play changed authored bytes or failed')
            editor = None
        if args.project_bindings:
            bindings_file = root / '.nexora/play-input.ini'
            retained = bindings_file.read_bytes()
            attach_process([args.editor, f'--project={root}', '--graphical',
                '--read-only', '--native-scene-preview', '--frames=10000',
                f'--recent-projects={state / "recent"}'])
            show_restored_scene()
            viewport = start_play()
            time.sleep(0.25)
            first = capture_pixels(display, window, viewport)
            x, y, width, height = viewport
            send('mousemove', '--window', window, x + width // 2, y + height // 2)
            send('click', 1)
            time.sleep(0.2)
            send('keydown', 'd')
            time.sleep(0.25)
            send('keyup', 'd')
            if capture_pixels(display, window, viewport) != first:
                raise RuntimeError('Read-only reopen restored old D instead of project bindings')
            send('keydown', 'b')
            time.sleep(0.45)
            if capture_pixels(display, window, viewport) == first:
                raise RuntimeError('Read-only reopen did not load B movement and saved gameplay module')
            send('keyup', 'b')
            send('key', '--delay', '80', 'Escape')
            send('key', '--delay', '80', 'F5')
            request_window_close(str(window), env)
            _, stderr = driver.finish(15)
            if editor.returncode != 0 or b'ignored input settings' in captured:
                raise RuntimeError(f'Reopened input project failed: {stderr!r}')
            editor = None
            if bindings_file.read_bytes() != retained or scene.read_bytes() != baseline:
                raise RuntimeError('Read-only input reopen changed settings or authored scene')
        if args.module and not args.input_routing:
            expected = f'schema=1\nlibrary=Content/{filename}\n'
            if (root / '.nexora/gameplay-library.ini').read_text() != expected:
                raise RuntimeError('Gameplay library path was not persisted')
            attach_process([args.editor, f'--project={root}', '--graphical',
                '--native-scene-preview', '--frames=10000',
                f'--recent-projects={state / "recent"}'])
            time.sleep(0.3)
            send('windowfocus', window)
            viewport = start_play()
            time.sleep(0.2)
            first = capture_pixels(display, window, viewport)
            time.sleep(0.6)
            if capture_pixels(display, window, viewport) == first:
                raise RuntimeError('Reopened project did not load its persisted gameplay library')
            send('key', '--delay', '80', 'F5')
            time.sleep(0.2)
            request_window_close(str(window), env)
            _, stderr = driver.finish(15)
            if editor.returncode != 0 or scene.read_bytes() != baseline:
                raise RuntimeError(f'Reopened gameplay project failed: {stderr!r}')
            editor = None
            settings = root / '.nexora/gameplay-library.ini'
            corrupt = 'schema=999\nlibrary=Content/old.so\n'
            settings.write_text(corrupt)
            attach_process([args.editor, f'--project={root}', '--graphical',
                '--frames=4', f'--recent-projects={state / "recent"}'], windowed=False)
            driver.finish(15)
            if editor.returncode != 0 or settings.read_text() != corrupt:
                raise RuntimeError('Opening corrupt settings overwrote the saved file')
            editor = None
            settings.write_text(expected)
            attach_process([args.editor, f'--project={root}', '--graphical',
                '--read-only', '--gameplay-library=', '--frames=4',
                f'--recent-projects={state / "recent"}'], windowed=False)
            driver.finish(15)
            if editor.returncode != 0 or settings.read_text() != expected:
                raise RuntimeError('Read-only CLI override wrote project settings')
            editor = None
        passed = True
        return 0
    finally:
        if editor is not None:
            if driver is not None and driver.process is editor:
                driver.abort()
            else:
                if editor.poll() is None:
                    editor.kill()
                editor.communicate(timeout=5)
        xvfb.terminate()
        xvfb.wait(timeout=5)
        if passed:
            shutil.rmtree(root, ignore_errors=True)
            shutil.rmtree(state, ignore_errors=True)
        else:
            print(f'Native Game View fixtures retained: {root} {state}', flush=True)


if __name__ == '__main__':
    raise SystemExit(main())
