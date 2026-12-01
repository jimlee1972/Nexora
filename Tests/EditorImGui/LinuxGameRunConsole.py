#!/usr/bin/env python3
"""Actual saved SDK Build & Run output, normal game close and rendered Stop Game."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from PIL import Image

from LinuxAuthoredPreview import screenshot
from LinuxDisplayAcceptance import request_window_close, start_xvfb, wait_for_window
from NativeSceneInput import NativeSceneInput


def require(value, message):
    if not value:
        raise RuntimeError(message)


def unescape(message):
    result = bytearray()
    index = 0
    while index < len(message):
        if message[index] == '\\':
            require(message[index:index + 2] == '\\x', 'noncanonical raw-byte escape')
            result.append(int(message[index + 2:index + 4], 16))
            index += 4
        else:
            require(32 <= ord(message[index]) < 127, 'unsafe Console display byte')
            result.append(ord(message[index]))
            index += 1
    return bytes(result)


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'fixture', 'player', 'script-source', 'xvfb', 'xdotool', 'evidence-dir'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--capture', action='store_true')
    args = parser.parse_args()
    require(Path(args.player).is_file(), 'Build the real native Project Player first')
    evidence = Path(args.evidence_dir).resolve() / ('game-run-console-' + str(time.time_ns()))
    evidence.mkdir(parents=True)
    root = Path(tempfile.mkdtemp(prefix='nexora-game-run-console-'))
    project = root / 'project 來源'
    state = evidence / 'state'
    state.mkdir()
    server = process = driver = None
    proof = dict(passed=False, scope='actual saved SDK Build & Run process-to-Console route')
    try:
        subprocess.run([args.fixture, '--write-animation-fixture', str(project)], check=True,
                       capture_output=True, timeout=20)
        (project / '.nexora/scenes').mkdir(parents=True, exist_ok=True)
        shutil.copyfile(project / 'Title.scene', project / '.nexora/scenes/Main.scene')
        (project / 'Scripts').mkdir()
        shutil.copyfile(args.script_source, project / 'Scripts/game.zig')
        (project / 'Scripts/project.json').write_text(
            '{"schema":1,"module_name":"GameRunConsoleFixture","script":"game.zig"}\n')
        settings = json.loads((project / 'project.build.json').read_text())
        for index, entry in enumerate(settings['scenes'], 1):
            entry['id'] = f'00000000-0000-0001-0000-{index:012x}'
        settings['start_scene'] = settings['scenes'][0]['id']
        settings['build'] = dict(mode='script-project', script_manifest='Scripts/project.json',
                                 output='Build/Game')
        (project / 'project.build.json').write_text(json.dumps(settings))

        def authored():
            return {str(p.relative_to(project)): hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in project.rglob('*') if p.is_file() and
                    (p.name in ('project.nexora', 'project.build.json', 'Title.scene', 'Level.scene')
                     or p.relative_to(project).as_posix() == '.nexora/scenes/Main.scene'
                     or p.relative_to(project).parts[0] in ('Content', 'Scripts'))}

        original = authored()
        proof.update(authored_sha256=original, project=str(project))
        (evidence / 'initial.json').write_text(json.dumps(proof, indent=2) + '\n')
        server, display = start_xvfb(args.xvfb, '1280x720x24')
        require(display is not None, 'Xvfb did not become ready')
        env = dict(os.environ, DISPLAY=display, XDG_STATE_HOME=str(state),
                   NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY='1',
                   NEXORA_PROJECT_GAME_BUILD_EVIDENCE='1', NEXORA_GAME_RUN_CONSOLE_EVIDENCE='1')
        command = [args.editor, '--graphical', '--native-scene-preview', '--frames=100000',
                   '--project=' + str(project), '--recent-projects=' + str(root / 'recent')]
        proof['command'] = command
        process = subprocess.Popen(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        driver = NativeSceneInput(process, args.xdotool, env, '0', state, 1,
                                  minimum_wait=.12, phase_wait=.06, ack_pointer=True)
        window = wait_for_window(args.xdotool, env)
        driver.window = str(window)

        def wait(predicate, message, seconds=8, deadline=None):
            until = time.monotonic() + seconds if deadline is None else deadline
            while time.monotonic() < until:
                driver.drain(.05)
                require(process.poll() is None, 'Editor exited: ' + message)
                if predicate() and time.monotonic() < until:
                    return
            raise RuntimeError(message)

        def build_ui():
            rows = re.findall(rb'^game build ui ([^\n]*)\n', driver.stderr, re.M)
            return dict(part.split('=', 1) for part in rows[-1].decode().split()) if rows else {}

        def point(key):
            previous, since = None, time.monotonic()
            def stable():
                nonlocal previous, since
                current = build_ui().get(key)
                if current != previous:
                    previous, since = current, time.monotonic()
                return current is not None and time.monotonic() - since >= .25
            wait(stable, 'actual Build control did not settle: ' + key)
            result = tuple(map(float, previous.split(',')))
            require(0 <= result[0] < 1280 and 0 <= result[1] < 720, 'Build control outside window')
            return result

        def focus():
            driver.raw('windowraise', window)
            driver.raw('windowfocus', '--sync', window)
            driver.wait(lambda s: s.get('focused') == '1' and s.get('play_state') == '0' and
                        s.get('text_input') == '0', 'actual stopped Editor did not receive focus')

        def run_results():
            return re.findall(rb'^game run result: exit=(\w+) phase=(\d+)\r?$', driver.stderr, re.M)

        for cycle in (1, 2):
            focus()
            driver.raw('keydown', 'Control_L', minimum_wait=driver.phase_wait)
            driver.wait(lambda s: s['keys'][0] == '1', 'Build & Run Ctrl down not processed')
            driver.raw('keydown', 'b', minimum_wait=driver.phase_wait)
            wait(lambda: len(re.findall(rb'^game build request ', driver.stderr, re.M)) == cycle,
                 'one actual Ctrl+B did not admit exactly one build')
            driver.raw('keyup', 'b', minimum_wait=driver.phase_wait)
            driver.raw('keyup', 'Control_L', minimum_wait=driver.phase_wait)
            driver.wait(lambda s: s['keys'][0] == '0', 'Build & Run Ctrl up not processed')
            ready_deadline = time.monotonic() + 120
            wait(lambda: len(re.findall(rb'^game build result: published\r?$', driver.stderr, re.M)) == cycle
                 and build_ui().get('running') == '1',
                 'real saved ScriptProject was not published and launched', deadline=ready_deadline)
            requests = re.findall(rb'^game build request (\{[^\n]+\})\r?$', driver.stderr, re.M)
            require(json.loads(requests[-1])['settings']['script_manifest'] == 'Scripts/project.json',
                    'Build & Run did not use saved ScriptProject settings')
            require(authored() == original, 'Build & Run changed authored files')
            player_window = None
            first_pixels = None
            def rendered_player():
                nonlocal player_window, first_pixels
                players = subprocess.run(
                    [args.xdotool, 'search', '--onlyvisible', '--name', '^Nexora Game$'],
                    env=env, capture_output=True, text=True,
                    timeout=max(.01, min(3, ready_deadline - time.monotonic())))
                windows = players.stdout.splitlines()
                if not windows:
                    return False
                require(len(windows) == 1, 'actual directly launched game window duplicated')
                player_window = windows[0]
                geometry = subprocess.run(
                    [args.xdotool, 'getwindowgeometry', '--shell', player_window],
                    env=env, capture_output=True, text=True, check=True,
                    timeout=max(.01, min(3, ready_deadline - time.monotonic())))
                dimensions = dict(line.split('=', 1) for line in geometry.stdout.splitlines()
                                  if '=' in line)
                size = (int(dimensions['WIDTH']), int(dimensions['HEIGHT']))
                require(0 < size[0] <= 1280 and 0 < size[1] <= 720,
                        'native game client does not fit the actual test display')
                path = evidence / f'player-{cycle}.png'
                screenshot(display, int(player_window), path, size=size)
                with Image.open(path) as picture:
                    extrema = picture.convert('RGB').getextrema()
                if max(high - low for low, high in extrema) <= 30:
                    first_pixels = None
                    return False
                if first_pixels is None:
                    first_pixels = time.monotonic()
                return time.monotonic() - first_pixels >= .25
            wait(rendered_player, 'launched native game did not expose rendered client pixels',
                 deadline=ready_deadline)
            if cycle == 1:
                request_window_close(player_window, env)
            else:
                focus()
                driver.click(point('p0'))
                driver.click(point('p1'))
                driver.click(point('p14'))  # The actual rendered Stop Game control.
            wait(lambda: len(run_results()) == cycle and build_ui().get('running') == '0',
                 'real game close/Stop did not reach the owning native host', 20)
            require(run_results()[-1][1] == (b'4' if cycle == 1 else b'6'),
                    'original Exited/Cancelled outcome changed')
            if cycle == 1:
                require(run_results()[-1][0] == b'0', 'normally closed game did not exit zero')
            else:
                driver.click(point('p7'))  # Close Settings before inspecting the Console.
            require(authored() == original, 'game close/Stop changed authored files')

        focus()
        if args.capture:
            driver.click((330, 550))
            driver.click((380, 577))
            driver.wait(lambda s: s.get('text_input') == '1', 'Console filter did not receive focus')
            for character in 'GameRunOutput':
                driver.raw('type', '--clearmodifiers', '--delay', '80', '--', character)
            def filtered():
                rows = re.findall(rb'^gamerun console ui visible=(\d+)\r?$', driver.stderr, re.M)
                return bool(rows and int(rows[-1]) > 0)
            wait(filtered, 'actual Console did not expose published game output')
            driver.pointer_move(400, 648)
            driver.drain(.4)
            screenshot(display, int(window), evidence / 'game-run-output.png')
            driver.raw('key', 'Escape')
            driver.wait(lambda s: s.get('text_input') == '0', 'Console filter did not release text ownership')
        request_window_close(window, env)
        driver.finish(15)
        require(process.returncode == 0, 'Editor did not close normally')
        output = bytes(driver.stdout + driver.stderr)
        require(not re.search(rb'Validation Error\b|(?:VUID-|SYNC-HAZARD-)[A-Za-z0-9_-]+', output),
                'native Run case reported Vulkan validation errors')
        admissions = [tuple(map(int, values)) for values in re.findall(
            rb'^gamerun console admitted project=(\d+) scope=(\d+) operation=(\d+)\r?$', output, re.M)]
        require(len(admissions) == 2 and admissions[0][0] == admissions[1][0] and
                all(x > 0 for row in admissions for x in row) and
                admissions[1][1] > admissions[0][1] and admissions[1][2] > admissions[0][2],
                'actual process scopes/operations missing or reused')
        retained = re.findall(rb'^game run output begin\n(.*?)\ngame run output end\r?$', output, re.M | re.S)
        require(len(retained) == 2, 'original retained terminal output is missing')
        records = []
        for category, severity, source, message in re.findall(
                rb'gamerun console record category=(.*?) severity=(\d+) source_hex=([0-9a-f]*) '
                rb'message_hex=([0-9a-f]*)', output):
            records.append(dict(category=category.decode(), severity=int(severity),
                                source=bytes.fromhex(source.decode()).decode(),
                                message=bytes.fromhex(message.decode()).decode()))
        for index, context in enumerate(admissions):
            label = 'GameRun project=%d scope=%d operation=%d' % context
            rows = [r for r in records if r['category'] == 'GameRunOutput' and r['source'] == label]
            actual = b''.join(unescape(r['message']) for r in rows)
            require(rows and all(r['severity'] == 1 for r in rows) and actual == retained[index],
                    'real cumulative/final process bytes were lost, duplicated or mis-scoped')
            require(b'SPRITE BUILD START' in actual and b'SPRITE BUILD UPDATE' in actual,
                    'real SDK/Player output did not reach the ordinary Console')
            if index == 0:
                require(b'SPRITE BUILD STOP ticks=' in actual and b'SPRITE BUILD DESTROY ticks=' in actual
                        and b'RENDERED_GAME_PACKAGE' in actual, 'normal-close terminal tail is missing')
                reports = []
                text = actual.decode('utf-8', errors='replace')
                decoder = json.JSONDecoder()
                for candidate in re.finditer(r'\{', text):
                    try:
                        report, _ = decoder.raw_decode(text[candidate.start():])
                    except ValueError:
                        continue
                    if isinstance(report, dict) and report.get('status') == 'RENDERED_GAME_PACKAGE':
                        reports.append(report)
                require(len(reports) == 1, 'actual normal-close native report missing or duplicated')
                report = reports[0]
                require(report['drained'] and report['presented_frames'] >= 2 and
                        report['scene_draw_calls'] >= 2 and report['gameplay_loaded'] and
                        report['gameplay_updates'] >= 2 and report['visible_sprites'] == 2,
                        'actual native rendering/gameplay counters did not complete')
                proof['normal_close_report'] = report
        summaries = [r['message'] for r in records if r['category'] == 'Game Run']
        require(summaries == ['Game closed normally.', 'Game stopped.'], 'original terminal statuses changed')
        counts = re.search(rb'gamerun console evidence: records=(\d+) consumed_raw_bytes=(\d+) '
                           rb'missing_raw_bytes=(\d+) retained=(\d+) dropped=(\d+)', output)
        require(counts is not None, 'real ingress byte/record counters are missing')
        forwarded, consumed, missing, retained_count, dropped = map(int, counts.groups())
        require(forwarded == sum(r['category'] in ('GameRunOutput', 'GameRunStatus') for r in records)
                and consumed == sum(map(len, retained)) and missing == dropped == 0,
                'byte loss, consumed bytes and Console record drops were confused')
        require(authored() == original, 'Editor close changed authored files')
        proof.update(passed=True, editor_exit=0, admissions=admissions, records=records,
                     retained_output_sha256=[hashlib.sha256(v).hexdigest() for v in retained],
                     retained_output_bytes=list(map(len, retained)), authored_sha256=original,
                     outcomes=[dict(exit=exit.decode(), phase=int(phase)) for exit, phase in run_results()],
                     counters=dict(forwarded=forwarded, consumed_raw_bytes=consumed,
                                   missing_raw_bytes=missing, retained=retained_count, dropped_records=dropped))
        print('Actual published SDK process bytes, both run scopes, normal close/Stop and authored hashes verified')
    finally:
        if driver:
            driver.abort()
        elif process:
            if process.poll() is None:
                process.kill()
            process.communicate(timeout=5)
        if server:
            server.terminate()
            server.communicate(timeout=10)
        (evidence / 'receipt.json').write_text(json.dumps(proof, indent=2) + '\n')
        print('Native Game Run Console evidence: ' + str(evidence), flush=True)
        if proof['passed']:
            shutil.rmtree(root)
        else:
            print('Failed native project retained: ' + str(root), flush=True)


if __name__ == '__main__':
    main()
