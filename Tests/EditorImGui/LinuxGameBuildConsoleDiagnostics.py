#!/usr/bin/env python3
"""Observe real standalone saved ScriptProject Build & Run failures in Runtime Console."""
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

from LinuxAuthoredPreview import screenshot
from LinuxDisplayAcceptance import request_window_close, start_xvfb, wait_for_window
from NativeSceneInput import NativeSceneInput


def require(value, message):
    if not value:
        raise RuntimeError(message)


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'fixture', 'player', 'xvfb', 'xdotool', 'evidence-dir'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--capture', action='store_true')
    args = parser.parse_args()
    require(Path(args.player).is_file(), 'Build the actual Project Player runtime before this test')
    evidence = Path(args.evidence_dir).resolve() / ('game-build-console-' + str(time.time_ns()))
    evidence.mkdir(parents=True)
    root = Path(tempfile.mkdtemp(prefix='nexora-game-build-console-'))
    project = root / 'project 來源'
    state = evidence / 'state'
    state.mkdir()
    server = process = driver = None
    proof = dict(passed=False, scope='actual standalone SDK Build & Run compiler-to-Console route')
    try:
        subprocess.run([args.fixture, '--write-animation-fixture', str(project)], check=True,
                       capture_output=True, timeout=20)
        (project / '.nexora/scenes').mkdir(parents=True, exist_ok=True)
        shutil.copyfile(project / 'Title.scene', project / '.nexora/scenes/Main.scene')
        (project / 'Scripts').mkdir()
        (project / 'Scripts/game.zig').write_text('const unexpected = ;\n')
        (project / 'Scripts/project.json').write_text(
            '{"schema":1,"module_name":"GameBuildConsoleDiagnostics","script":"game.zig"}\n')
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
        server, display = start_xvfb(args.xvfb, '1280x720x24')
        require(display is not None, 'Xvfb did not become ready')
        env = dict(os.environ, DISPLAY=display, XDG_STATE_HOME=str(state),
                   NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY='1',
                   NEXORA_PROJECT_GAME_BUILD_EVIDENCE='1',
                   NEXORA_GAME_BUILD_DIAGNOSTIC_TEST_EVIDENCE='1')
        command = [args.editor, '--graphical', '--native-scene-preview', '--frames=100000',
                   '--project=' + str(project), '--recent-projects=' + str(root / 'recent')]
        proof['command'] = command
        process = subprocess.Popen(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        driver = NativeSceneInput(process, args.xdotool, env, '0', state, 1,
                                  minimum_wait=.15, phase_wait=.06, ack_pointer=True)
        window = wait_for_window(args.xdotool, env)
        driver.window = str(window)
        driver.raw('windowfocus', '--sync', window)
        driver.wait(lambda s: s.get('focused') == '1' and s.get('play_state') == '0',
                    'actual native Editor is not ready', time.monotonic() + 15)

        def requests():
            return [json.loads(v) for v in re.findall(
                rb'^game build request (\{[^\n]+\})\r?$', driver.stderr, re.M)]

        def results():
            return re.findall(rb'^game build result: ([^\n]+)\r?$', driver.stderr, re.M)

        for cycle in (1, 2):
            driver.raw('keydown', 'Control_L', minimum_wait=driver.phase_wait)
            driver.wait(lambda s: s['keys'][0] == '1', 'Build & Run Ctrl down was not processed')
            driver.raw('keydown', 'b', minimum_wait=driver.phase_wait)
            until = time.monotonic() + 8
            while len(requests()) < cycle and time.monotonic() < until:
                require(process.poll() is None, 'Editor exited before actual Build & Run admission')
                driver.drain(.05)
            require(len(requests()) == cycle, 'one actual Ctrl+B did not admit exactly one build')
            driver.raw('keyup', 'b', minimum_wait=driver.phase_wait)
            driver.raw('keyup', 'Control_L', minimum_wait=driver.phase_wait)
            driver.wait(lambda s: s['keys'][0] == '0', 'Build & Run Ctrl up was not processed')
            request = requests()[-1]
            require(request['settings']['script_manifest'] == 'Scripts/project.json',
                    'native Build & Run did not consume the saved ScriptProject settings')
            until = time.monotonic() + 90
            while len(results()) < cycle and time.monotonic() < until:
                require(process.poll() is None, 'Editor exited while compiling the real SDK script')
                driver.drain(.05)
            require(len(results()) == cycle and results()[-1].startswith(b'Game build tool failed:'),
                    'real standalone SDK compiler failure did not reach the native owner')
            require(not (project / 'Build/Game').exists(), 'failed Build & Run published an artifact')
            require(authored() == original, 'standalone build failure changed authored inputs')

        driver.wait(lambda s: s.get('play_state') == '0', 'standalone build changed Play state')
        if args.capture:
            driver.click((330, 550), hold=0)
            driver.click((380, 577), hold=0)
            driver.wait(lambda s: s.get('text_input') == '1', 'Console filter did not receive focus')
            for character in 'GameBuildDiagnostic':
                driver.raw('type', '--clearmodifiers', '--delay', '80', '--', character)
            until = time.monotonic() + 8
            while time.monotonic() < until:
                rows = re.findall(rb'^gamebuild console ui visible=(\d+)\r?$', driver.stderr, re.M)
                if rows and rows[-1] == b'4':
                    break
                require(process.poll() is None, 'Editor exited awaiting the actual Console filter')
                driver.drain(.05)
            else:
                raise RuntimeError('Actual Console did not expose the four structured Error rows')
            driver.pointer_move(400, 648)
            driver.drain(.4)
            screenshot(display, int(window), evidence / 'game-build-errors.png')
            driver.raw('key', 'Escape')
            driver.wait(lambda s: s.get('text_input') == '0', 'Console text ownership did not release')
        request_window_close(window, env)
        driver.finish(15)
        output = (driver.stdout + driver.stderr).decode('utf-8', errors='replace')
        require(process.returncode == 0, 'Editor did not close normally')
        require(not re.search(r'Validation Error\b|(?:VUID-|SYNC-HAZARD-)[A-Za-z0-9_-]+', output),
                'native standalone diagnostic case reported Vulkan validation errors')
        records = []
        for category, severity, source, message in re.findall(
                r'gamebuild console record category=(.*?) severity=(\d+) source_hex=([0-9a-f]*) '
                r'message_hex=([0-9a-f]*)', output):
            records.append(dict(category=category, severity=int(severity),
                                source=bytes.fromhex(source).decode(),
                                message=bytes.fromhex(message).decode()))
        for operation in (1, 2):
            errors = [r for r in records if r['category'] == 'GameBuildDiagnostic' and
                      r['severity'] == 3 and 'expected expression' in r['message'] and
                      re.match(r'GameBuild project=\d+ operation=' + str(operation) + r' \| ',
                               r['source']) and r['source'].endswith('Scripts/game.zig:1:20')]
            require(len(errors) == 1, 'operation diagnostics were lost, replayed or mis-scoped')
        require(sum(r['category'] == 'Game Build' and r['severity'] == 2 and
                    'expected expression' in r['message'] for r in records) == 2,
                'existing terminal Game Build output was lost')
        require('game build receipt:' not in output and 'game run result:' not in output and
                not (project / 'Build/Game').exists(), 'failed build published or launched a game')
        require(authored() == original, 'Editor close changed authored inputs')
        proof.update(passed=True, editor_exit=process.returncode, records=records,
                     authored_sha256=original, operations=[1, 2], requests=requests(),
                     results=[v.decode() for v in results()], project=str(project))
        print('Actual standalone SDK errors, two operation scopes, retained output and authored hashes verified')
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
        print('Native Game Build Console evidence: ' + str(evidence), flush=True)
        if proof['passed']:
            shutil.rmtree(root)
        else:
            print('Failed native project retained: ' + str(root), flush=True)


if __name__ == '__main__':
    main()
