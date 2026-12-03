"""Actual X11 Atlas/Clip controls with authoring-byte conservation."""
import argparse
import hashlib, json, os, re, subprocess, time
import tempfile
from pathlib import Path
from LinuxDisplayAcceptance import start_xvfb, wait_for_window, request_window_close
from NativeSceneInput import NativeSceneInput
from LinuxAuthoredPreview import screenshot
from LinuxReflectedInspector import rendered_pixels
from NativeFailureEvidence import process_snapshot

def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'fixture', 'xvfb', 'xdotool', 'evidence-dir'):
        parser.add_argument('--' + name, required=True)
    args = parser.parse_args()
    output = Path(args.evidence_dir)
    output.mkdir(parents=True, exist_ok=True)
    e = Path(tempfile.mkdtemp(prefix='controls-', dir=output))
    root = e / 'project 來源'
    proof = dict(passed=False, evidence=str(e), source_sha=os.environ.get('GITHUB_SHA'), images=[], commands=[])
    server = app = driver = None
    display = window = None

    def require(value, message):
        if not value:
            raise RuntimeError(message)

    def authored():
        return {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest() for p in root.rglob('*') if p.is_file() and (p.relative_to(root).parts[0] == 'Content' or p.suffix == '.scene' or p.name in ['project.nexora', 'project.build.json'])}
    try:
        command = [args.fixture, '--write-native-fixture', str(root)]
        proof['commands'].append(command)
        subprocess.run(command, check=True, timeout=15, capture_output=True)
        original = authored()
        proof['authored_sha256'] = original
        server, display = start_xvfb(args.xvfb, '1600x1000x24')
        require(display, 'Xvfb did not become ready')
        env = dict(os.environ, DISPLAY=display, XDG_STATE_HOME=str(e / 'state'), MESA_SHADER_CACHE_DIR=str(e / 'shader-cache'), NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY='1', NEXORA_SCENE_SPRITE_UI_TEST_EVIDENCE='1', NEXORA_SPRITE_SOURCE_INSPECTOR_TEST_EVIDENCE='1')
        command = [args.editor, '--graphical', '--native-scene-preview', '--project=' + str(root), '--recent-projects=' + str(e / 'recent')]
        proof['commands'].append(command)
        app = subprocess.Popen(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        window = wait_for_window(args.xdotool, env)
        driver = NativeSceneInput(app, args.xdotool, env, window, e, 1, ack_pointer=True)
        driver.raw('windowfocus', '--sync', window)

        def frame():
            rows = re.findall(b'^sprite inspector frame=(\\d+)\\r?$', driver.stderr, re.M)
            return int(rows[-1]) if rows else 0

        def point(name):
            deadline = time.monotonic() + 8
            previous = None
            since = time.monotonic()
            first = frame()
            while time.monotonic() < deadline:
                driver.drain(0.05)
                value = driver.observation().get(name)
                if value != previous:
                    previous = value
                    since = time.monotonic()
                    first = frame()
                if value and time.monotonic() - since >= 0.35 and (frame() >= first + 2):
                    return tuple((float(x) for x in value.split(',')))
                require(app.poll() is None, 'Editor exited awaiting ' + name)
            raise RuntimeError('Visible control did not settle: ' + name)

        def rect(prefix):
            lo = point(prefix + '_min')
            hi = point(prefix + '_max')
            return tuple((round(x) for x in (*lo, *hi)))

        def preview():
            x, y, xx, yy = rect('asset_preview')
            require(xx > x and yy > y, 'Empty actual visible preview rectangle')
            return (x, y, xx - x, yy - y)

        def pixels(box):
            return rendered_pixels(display, window, box)

        def neutral():
            driver.pointer_move(1150, 650)
            driver.drain(0.25)

        def capture(name):
            neutral()
            p = e / (name + '.png')
            screenshot(display, int(window), p)
            proof['images'].append(dict(file=p.name, sha256=hashlib.sha256(p.read_bytes()).hexdigest()))

        def open_asset(atlas):
            x, y = point('sprite_create_atlas' if atlas else 'asset_edit_clip')
            driver.send('mousemove', '--window', window, round(x), round(y), 'click', '3')
            driver.click(point('atlas_edit_menu' if atlas else 'clip_edit_menu'))
            point('asset_edit_16')
            point('asset_edit_14')

        def help_check(name):
            neutral()
            box = preview()
            before = pixels(box)
            driver.click(point('asset_edit_16'))
            capture(name + '-help')
            require(authored() == original, 'Information popup changed authored files')
            driver.raw('key', 'Escape')
            neutral()
            require(preview() == box and pixels(box) == before, 'Help dismissal changed actual preview bounds/pixels')
            require(authored() == original, 'Help dismissal changed authoring')
            proof[name + '_help_restored_exact_preview'] = True

        def narrow(name):
            x, y, xx, yy = rect('asset_editor')
            require(xx - x > 500, 'Expected original wide asset modal')
            driver.pointer_move(xx - 4, yy - 4)
            driver.pointer_button(1, True)
            driver.pointer_move(x + 320 - 4, yy - 4)
            driver.pointer_button(1, False)
            lo, hi = (point('asset_editor_min'), point('asset_editor_max'))
            require(280 <= hi[0] - lo[0] <= 360, 'Real modal resize did not yield a representative narrow width')
            for index in [0, 1, 13, 14, 16]:
                px, py = point('asset_edit_' + str(index))
                require(lo[0] <= px < hi[0] and lo[1] <= py < hi[1], 'Narrow action outside actual modal')
            proof[name + '_narrow_bounds'] = [*lo, *hi]
            capture(name + '-narrow')
            help_check(name + '-narrow')
        open_asset(True)
        capture('atlas')
        help_check('atlas')
        narrow('atlas')
        driver.click(point('asset_edit_14'))
        require(authored() == original, 'Atlas cancel changed source bytes')
        open_asset(False)
        capture('clip')
        help_check('clip')
        neutral()
        box = preview()
        initial = pixels(box)
        driver.click(point('asset_edit_17'))
        neutral()
        deadline = time.monotonic() + 5
        changed = False
        while time.monotonic() < deadline:
            driver.drain(0.05)
            if pixels(box) != initial:
                changed = True
                break
        require(changed, 'Actual preview did not advance after Resume')
        driver.click(point('asset_edit_17'))
        neutral()
        paused = pixels(box)
        started = time.monotonic()
        first = frame()
        deadline = started + 4
        while time.monotonic() < deadline:
            driver.drain(0.05)
            require(pixels(box) == paused, 'Preview changed while paused')
            if time.monotonic() - started >= 0.8 and frame() >= first + 3:
                break
        else:
            raise RuntimeError('Paused preview did not retain real presented frames')
        driver.click(point('asset_edit_18'))
        neutral()
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            driver.drain(0.05)
            if pixels(box) == initial:
                break
        else:
            raise RuntimeError('Paused Restart did not restore first preview pixels')
        proof['native_preview_resume_pause_restart'] = True
        driver.click(point('asset_edit_15'))
        driver.click(point('asset_edit_15'))
        driver.click(point('asset_edit_3'))
        driver.click(point('asset_edit_5'))
        point('asset_edit_10')
        capture('clip-source')
        help_check('clip-source')
        narrow('clip-source')
        driver.click(point('asset_edit_14'))
        require(authored() == original, 'Clip cancel changed source bytes')
        request_window_close(window, env)
        driver.finish(15)
        require(app.returncode == 0, 'Native Editor close failed')
        require(authored() == original, 'Native controls/close changed authored files')
        output = (driver.stdout + driver.stderr).decode(errors='replace')
        require(not re.search('Validation Error\\b|(?:VUID-|SYNC-HAZARD-)[A-Za-z0-9_-]+', output), 'Vulkan validation error in native controls')
        proof.update(passed=True, editor_exit=app.returncode, authored_unchanged=True, actual_x11_dpi_scale=1)
        print(json.dumps(dict(passed=True, evidence=str(e), images=len(proof['images']), authored_files=len(original))))
    except BaseException as error:
        proof.update(failure=dict(type=type(error).__name__, message=str(error), process=process_snapshot(app)))
        try:
            if display and window and app and (app.poll() is None):
                screenshot(display, int(window), e / 'failure.png')
        except Exception:
            pass
        raise
    finally:
        if app and app.poll() is None:
            app.terminate()
            try:
                app.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                app.kill()
                app.communicate(timeout=5)
        if driver:
            (e / 'editor.stdout.log').write_bytes(driver.stdout)
            (e / 'editor.stderr.log').write_bytes(driver.stderr)
        if server and server.poll() is None:
            server.terminate()
            server.wait(timeout=5)
        (e / 'receipt.json').write_text(json.dumps(proof, indent=2) + '\n')
if __name__ == '__main__':
    main()
