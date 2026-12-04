#!/usr/bin/env python3
"""Close a real configured Editor while its newer canonical SDK Zig compiler is alive."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

from LinuxDisplayAcceptance import request_window_close, retain_failure_artifacts, start_xvfb, wait_for_window
from NativeCompilerOwnership import (LIVE, identity, observe_compiler, read_identity,
                                     read_process, require, verify_close_receipt)
from NativeFailureEvidence import process_snapshot

ROOT = Path(__file__).resolve().parents[2]
ADMISSION = re.compile(r'script reload admission: .*applied=(\d) generation=(\d+) ')
LIVE_INITIAL = re.compile(r'MAIN SOURCE LIVE code=0 reloads=0 ticks=([1-9]\d*) '
                          r'scene=(\d+) ids=(\d+,\d+) pool=(\d+:\d+:\d+) phase=0')


def bounded_text(path):
    data = path.read_bytes()
    require(len(data) <= 4 * 1024 * 1024, 'native evidence exceeded4MiB')
    return data.decode('utf-8', errors='replace')


def authored_hashes(project):
    result, total = {}, 0
    for path in sorted(project.rglob('*')):
        name = path.relative_to(project).as_posix()
        if not (name in ('project.nexora', 'project.build.json', 'Title.scene', 'Level.scene',
                         '.nexora/scenes/Main.scene') or name.startswith(('Content/', 'Scripts/'))):
            continue
        if path.is_dir():
            continue
        require(not path.is_symlink() and path.is_file(), 'nonregular authored fixture input')
        data = path.read_bytes()
        total += len(data)
        require(total <= 16 * 1024 * 1024 and len(result) < 512, 'authored fixture inventory exceeded')
        result[name] = hashlib.sha256(data).hexdigest()
    return result


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'fixture', 'xvfb', 'xdotool', 'zig', 'evidence-dir'):
        parser.add_argument('--' + name, required=True)
    args = parser.parse_args()
    evidence = Path(args.evidence_dir).resolve() / ('compiler-close-' + str(time.time_ns()))
    evidence.mkdir(parents=True)
    root = Path(tempfile.mkdtemp(prefix='nexora-compiler-close-'))
    project, state = root / 'project 來源', root / 'state'
    state.mkdir()
    proof = dict(schema=1, passed=False, scope='native Editor close while canonical SDK compiler alive',
                 actions=[], commands=[], cleanup_errors=[])
    editor = server = None
    primary = None
    try:
        command = [args.fixture, '--write-animation-fixture', str(project)]
        proof['commands'].append(command)
        subprocess.run(command, check=True, capture_output=True, timeout=20)
        (project / '.nexora/scenes').mkdir(parents=True, exist_ok=True)
        shutil.copyfile(project / 'Title.scene', project / '.nexora/scenes/Main.scene')
        (project / 'Scripts').mkdir()
        script = project / 'Scripts/game.zig'
        template = (ROOT / 'Tests/Editor/GameSourceServices.zig').read_text()
        require(template.count('fixture_generation: u32 = 0;') == 1, 'fixture generation contract changed')
        script.write_text(template)
        (project / 'Scripts/project.json').write_text(
            '{"schema":1,"module_name":"EditorCompilerClose","script":"game.zig"}\n')
        settings = json.loads((project / 'project.build.json').read_text())
        for index, entry in enumerate(settings['scenes'], 1):
            entry['id'] = f'00000000-0000-0001-0000-{index:012x}'
        settings['start_scene'] = settings['scenes'][0]['id']
        settings['build'] = dict(mode='script-project', script_manifest='Scripts/project.json', output='Build/Game')
        (project / 'project.build.json').write_text(json.dumps(settings))
        layout = 'schema=1\n'
        for title, panel in [('Scene','scene'), ('Game','game'), ('Project','project'),
                             ('Hierarchy','hierarchy'), ('Inspector','inspector'),
                             ('Content','content'), ('Console','console'), ('Profiler','profiler'),
                             ('Build','build')]:
            layout += f'[Window][{title}###nexora.{panel}]\n'
            layout += ('Pos=640,40\nSize=620,640\nCollapsed=0\n' if panel == 'game' else
                       'Pos=0,40\nSize=620,640\nCollapsed=0\n' if panel == 'scene' else
                       'Pos=0,700\nSize=100,20\nCollapsed=1\n') + '\n'
        (project / '.nexora/editor-layout.ini').write_text(layout)
        before = authored_hashes(project)
        proof['authored_before_edit'] = before
        server, display = start_xvfb(args.xvfb, '1280x720x24')
        require(display is not None, 'Xvfb unavailable')
        env = dict(os.environ, DISPLAY=display, XDG_STATE_HOME=str(state),
                   NEXORA_LOG_DIR=str(evidence / 'core'), NEXORA_SCRIPT_RELOAD_EVIDENCE='1',
                   NEXORA_PACKAGED_SPRITE_UI_TEST_EVIDENCE='1')
        command = [args.editor, '--graphical', '--native-scene-preview', '--frames=100000',
                   '--play', '--read-only', '--project=' + str(project),
                   '--recent-projects=' + str(root / 'recent')]
        proof['commands'].append(command)
        log = evidence / 'editor.stderr.log'
        with log.open('wb') as err, (evidence / 'editor.stdout.log').open('wb') as out:
            editor = subprocess.Popen(command, stdout=out, stderr=err, env=env)
        proof['actions'].append('launch-play')
        owner = read_process(editor.pid)
        require(owner is not None and owner['uid'] == os.getuid(), 'owning Editor process unavailable')
        editor_executable = str(Path(args.editor).resolve(strict=True))
        zig_executable = str(Path(args.zig).resolve(strict=True))
        require(owner['executable'] == editor_executable, 'unexpected Editor executable')
        window = wait_for_window(args.xdotool, env)
        subprocess.run([args.xdotool, 'windowfocus', str(window)], env=env, check=True, timeout=3)

        def core_text():
            values = [bounded_text(path) for path in sorted((evidence / 'core').rglob('game*.log'))]
            require(sum(len(text.encode()) for text in values) <= 4 * 1024 * 1024,
                    'gameplay evidence exceeded4MiB')
            return '\n'.join(values)

        until = time.monotonic() + 90
        while True:
            require(editor.poll() is None, 'Editor exited before initial dispatch: ' + bounded_text(log)[-4096:])
            live = LIVE_INITIAL.search(core_text())
            if live and ADMISSION.findall(bounded_text(log)) == [('1', '1')]:
                break
            require(time.monotonic() < until, 'initial configured SDK generation not admitted/dispatched')
            time.sleep(.03)
        proof['initial_live'] = dict(code=0, accepted=0, generation=1, ticks=int(live[1]),
                                     scene=live[2], ids=live[3], pool=live[4])
        require(authored_hashes(project) == before, 'initial Play changed authored inputs')
        temporary = root / 'saved-script.pending'
        temporary.write_text(template.replace('fixture_generation: u32 = 0;', 'fixture_generation: u32 = 1;'))
        os.replace(temporary, script)
        proof['actions'].append('save-generation-1')
        expected = authored_hashes(project)
        proof['authored_expected'] = expected
        until = time.monotonic() + 30
        sample = None
        while sample is None:
            require(editor.poll() is None, 'Editor exited before newer compiler observation')
            sample = observe_compiler(owner, editor_executable, zig_executable, expected['Scripts/game.zig'])
            require(time.monotonic() < until, 'actual owned SDK Zig compiler was not observed')
            if sample is None:
                time.sleep(.02)
        proof['compiler'] = sample
        admissions = ADMISSION.findall(bounded_text(log))
        require(admissions == [('1', '1')] and 'MAIN SOURCE LIVE code=1 ' not in core_text(),
                'newer compiler result admitted before native close')
        proof['admissions_before_close'] = [list(row) for row in admissions]
        proof['close_requested_monotonic_ns'] = time.monotonic_ns()
        require(proof['close_requested_monotonic_ns'] - sample['observed_monotonic_ns'] <= 500_000_000,
                'compiler liveness sample became stale before native close')
        proof['actions'].append('WM_DELETE_WINDOW')
        request_window_close(str(window), env)
        editor.wait(timeout=15)
        proof['editor_exited_monotonic_ns'] = time.monotonic_ns()
        text = bounded_text(log)
        exit_record = re.findall(r'script reload exit: reason=([a-z-]+) result=(-?\d+) ', text)
        require(exit_record == [('native-close', '0')], 'Editor did not exit through native close')
        require(not re.search(r'Validation Error|VUID-|SYNC-HAZARD-', text), 'Vulkan validation failed')
        require(re.search(r'graphical evidence: .*ui_rejected=0 ', text), 'stale graphical UI owner')
        require(re.search(r'MAIN SOURCE STOP ticks=[1-9]\d* phase=0 pool_destroy=0', core_text()) and
                re.search(r'MAIN SOURCE DESTROY ticks=[1-9]\d* phase=0', core_text()),
                'native close did not drain the initial module lifecycle')
        current = read_identity(sample['chain'][-1]['pid'])
        compiler_live = current is not None and identity(current) == identity(sample['chain'][-1]) and current['state'] in LIVE
        proof.update(editor_exit=editor.returncode, exit_reason=exit_record[0][0],
                     compiler_live_after_editor_exit=compiler_live,
                     admissions_after_close=[list(row) for row in ADMISSION.findall(text)],
                     late_generation_dispatched='MAIN SOURCE LIVE code=1 ' in core_text(),
                     authored_after_close=authored_hashes(project), passed=True)
        verify_close_receipt(proof)
    except BaseException:
        primary = sys.exc_info()
        proof.update(passed=False, failure=dict(type=type(primary[1]).__name__, message=str(primary[1]),
                     process=process_snapshot(editor)), retained_fixture_root=str(root))
    finally:
        for process in (editor, server):
            if process is not None and process.poll() is None:
                try:
                    process.kill() if process is editor else process.terminate()
                    process.wait(timeout=5)
                except Exception as error:
                    proof['cleanup_errors'].append(str(error))
        if proof['cleanup_errors']:
            proof['passed'] = False
        if not proof['passed'] and project.is_dir():
            retain_failure_artifacts(project, state, evidence / 'failure-fixture')
        try:
            (evidence / 'receipt.json').write_text(json.dumps(proof, indent=2) + '\n')
        except Exception:
            if primary is None:
                raise
        if proof['passed']:
            shutil.rmtree(root)
    if primary:
        raise primary[1].with_traceback(primary[2])
    require(proof['passed'], 'native close cleanup failed')
    print('Native SDK compiler close: native-close exit0; actual owned Zig alive before close; no late admission')


if __name__ == '__main__':
    main()
