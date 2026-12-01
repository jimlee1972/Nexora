#!/usr/bin/env python3
"""Exercise actual native prefab create/edit/save/variant/reopen and source isolation."""
import argparse
import json
import os
from pathlib import Path
import re
import select
import shutil
import struct
import subprocess
import tempfile
import time
from LinuxDisplayAcceptance import collect_output, launch, request_window_close, start_xvfb, wait_for_window
from NativeFailureEvidence import retain_startup_failure


def require(value, message):
    if not value:
        raise RuntimeError(message)


def send_input(xdotool, arguments, environment, actions, drain, *, deadline=None,
               awaiting_ack=False):
    """Bound one transport call; callers with awaiting_ack must await actual GUI state."""
    started = time.monotonic()
    timeout = 8 if deadline is None else min(8, deadline - started)
    actions.write(json.dumps({'time': started, 'input': arguments,
                              'timeout_seconds': max(0, timeout),
                              'awaiting_gui_ack': awaiting_ack}) + '\n')
    actions.flush()
    require(timeout > 0, 'Native input phase deadline expired before transport')
    result = {'started': started, 'input_result': arguments,
              'returncode': None, 'timed_out': False}
    try:
        completed = subprocess.run([xdotool, *arguments], env=environment, check=True,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                   timeout=timeout)
        result['returncode'] = completed.returncode
    except subprocess.TimeoutExpired as error:
        result['timed_out'] = True
        result['stderr'] = (error.stderr or b'').decode('utf-8', errors='replace')
        raise
    except subprocess.CalledProcessError as error:
        result['returncode'] = error.returncode
        result['stderr'] = (error.stderr or b'').decode('utf-8', errors='replace')
        raise
    finally:
        result['time'] = time.monotonic()
        actions.write(json.dumps(result) + '\n')
        actions.flush()
    if not awaiting_ack:
        # Unobserved operations (including scene shortcuts) still hold through native frames.
        settle_until = time.monotonic() + .2
        if deadline is not None:
            settle_until = min(settle_until, deadline)
        while time.monotonic() < settle_until:
            drain(max(0, settle_until - time.monotonic()))


def asset(path):
    raw = path.read_bytes()
    require(raw[:8] == b'NXPFAB1\n' and len(raw) >= 72, 'Actual wrapped prefab header missing')
    count, nested, size = struct.unpack_from('<IIQ', raw, 56)
    cursor = 72
    identities = []
    for _ in range(count):
        identity = raw[cursor:cursor + 24]
        fields = struct.unpack_from('<I', raw, cursor + 24)[0]
        cursor += 28
        properties = []
        for _ in range(fields):
            key = raw[cursor:cursor + 16]
            length = struct.unpack_from('<I', raw, cursor + 16)[0]
            cursor += 20
            properties.append((key, raw[cursor:cursor + length]))
            cursor += length
        identities.append((identity, properties))
    cursor += nested * 56
    require(cursor + size == len(raw), 'Wrapped prefab metadata/source framing changed')
    return raw, struct.unpack_from('<Q', raw, 24)[0], identities, raw[cursor:]


def main():
    parser = argparse.ArgumentParser()
    for name in ('editor', 'fixture', 'xvfb', 'xdotool'):
        parser.add_argument('--' + name, required=True)
    args = parser.parse_args()
    scratch = Path(tempfile.mkdtemp(prefix='nexora-native-prefab-'))
    root = scratch / 'project'
    subprocess.run([args.fixture, '--write-native-fixture', str(root)], check=True)
    source = root / '.nexora/scenes/Main.scene'
    project_id = re.search(rb'^uuid=([0-9a-f-]{36})$',
                           (root / 'project.nexora').read_bytes(), re.M)[1]
    original = source.read_bytes()
    node = re.search(rb'^node (\d+) 0 ', original, re.M)[1]
    opaque = re.search(rb'^opaque .+$', original, re.M)[0]
    base_id = '00000000-0000-02bd-0000-000000000001'
    variant_id = '00000000-0000-02bd-0000-000000000002'
    base = root / '.nexora/prefabs' / (base_id + '.nxprefab')
    variant = root / '.nexora/prefabs' / (variant_id + '.nxprefab')
    xvfb, display = start_xvfb(args.xvfb, '1600x1200x24')
    process = None
    captured = bytearray()
    standard_output = bytearray()
    succeeded = False
    launch_number = 0
    actions = (scratch / 'input.jsonl').open('w', encoding='utf-8')
    try:
        require(display is not None, 'Xvfb failed')
        env = os.environ.copy()
        env['DISPLAY'] = display
        env['XDG_STATE_HOME'] = str(scratch / 'state')
        env['MESA_SHADER_CACHE_DIR'] = str(scratch / 'shader-cache')
        env['NEXORA_PREFAB_WORKFLOW_EVIDENCE'] = '1'

        def drain(timeout=0):
            if process is None:
                return
            ready, _, _ = select.select([process.stdout, process.stderr], [], [], timeout)
            for pipe in ready:
                data = os.read(pipe.fileno(), 65536)
                (captured if pipe is process.stderr else standard_output).extend(data)

        def retain_output():
            (scratch / f'editor-{launch_number}.stderr.log').write_bytes(captured)
            (scratch / f'editor-{launch_number}.stdout.log').write_bytes(standard_output)

        def send(*arguments, deadline=None, awaiting_ack=False):
            send_input(args.xdotool, arguments, env, actions, drain,
                       deadline=deadline, awaiting_ack=awaiting_ack)

        def observation():
            # Ignore an incomplete final pipe read; a future drain completes the same record.
            records = re.findall(rb'^prefab ui ([^\n]*)\n', captured, re.M)
            return dict(part.split('=', 1) for part in records[-1].decode().split()) if records else {}

        def wait_ui(predicate, message, deadline=None):
            deadline = deadline if deadline is not None else time.monotonic() + 8
            while time.monotonic() < deadline:
                require(process.poll() is None, 'Editor exited awaiting prefab GUI input')
                drain(.05)
                value = observation()
                if value and predicate(value):
                    return value
            raise RuntimeError(f'{message}; actual GUI: {observation()}')

        def key(*keys):
            physical = {'ctrl': ('Control_L', 0), 'alt': ('Alt_L', 1), 'p': ('p', 2),
                        'a': ('a', 3), 'Return': ('Return', 4), 'Escape': ('Escape', 5),
                        'shift': ('Shift_L', None)}
            for chord in keys:
                deadline = time.monotonic() + 8
                parts = [physical[part] for part in chord.split('+')]
                for name, index in parts:
                    send('keydown', name, deadline=deadline, awaiting_ack=True)
                    wait_ui(lambda value: (value['shift'] if index is None else
                                          value['keys'][index]) == '1',
                            f'GUI did not observe {name} down', deadline)
                for name, index in reversed(parts):
                    send('keyup', name, deadline=deadline, awaiting_ack=True)
                    wait_ui(lambda value: (value['shift'] if index is None else
                                          value['keys'][index]) == '0',
                            f'GUI did not observe {name} up', deadline)

        def click(window, x, y, history=None):
            deadline = time.monotonic() + 8
            # Input is real X11; copied control geometry only chooses its current target.
            before = None
            if history is not None:
                value = wait_ui(lambda value: value.get(f'c{history}', '').endswith(',1'),
                                'History control is not enabled', deadline)
                x, y, _ = map(float, value[f'c{history}'].split(','))
                before = tuple(map(int, value['undo' if history == 8 else 'redo'].split(',')))
            x, y = round(x), round(y)
            send('mousemove', '--window', window, str(x), str(y),
                 deadline=deadline, awaiting_ack=True)
            wait_ui(lambda value: value['pointer'] == f'{x},{y}' and value['down'] == '0',
                    'GUI did not observe pointer at click target', deadline)
            send('mousedown', '1', deadline=deadline, awaiting_ack=True)
            wait_ui(lambda value: value['down'] == '1', 'GUI did not observe mouse down', deadline)
            send('mouseup', '1', deadline=deadline, awaiting_ack=True)
            value = wait_ui(lambda value: value['down'] == '0',
                            'GUI did not observe mouse up', deadline)
            if history is not None:
                after = tuple(map(int, value['undo' if history == 8 else 'redo'].split(',')))
                require(after == (before[0] + 1, before[1] + 1),
                        f'One history gesture was not applied exactly once: {before} -> {after}')

        def control(window, index, enabled=True):
            value = wait_ui(lambda v: f'c{index}' in v and
                            v[f'c{index}'].endswith(',1' if enabled else ',0'),
                            f'Actual prefab control {index} unavailable/admission changed')
            x, y, _ = map(float, value[f'c{index}'].split(','))
            click(window, x, y, history=index if index in (8, 9) and enabled else None)

        def observed_click(window, name):
            value = wait_ui(lambda v: name in v, f'Actual prefab item {name} unavailable')
            x, y = map(float, value[name].split(','))
            click(window, x, y)

        def text_control(window, index, value, enabled=True):
            control(window, index, enabled)
            key('ctrl+a')
            send('type', '--clearmodifiers', '--delay', '5', '--', value)

        def wait_log(pattern, start=0):
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                require(process.poll() is None, 'Editor exited during prefab controls')
                drain(.1)
                if re.search(pattern, captured[start:].decode('utf-8', errors='replace')):
                    return
            raise RuntimeError(f'Missing prefab action {pattern}: {captured!r}')

        def scene_shortcut(letter):
            # Hold each modifier/key phase through a native frame; one physical action.
            send('keydown', 'Control_L')
            send('keydown', letter)
            send('keyup', letter)
            send('keyup', 'Control_L')

        def wait_scene(predicate, message):
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                require(process.poll() is None, 'Editor exited during scene placement')
                value = source.read_bytes()
                if predicate(value):
                    return value
                drain(.1)
            raise RuntimeError(message)

        def open_host(read_only=False):
            nonlocal process, captured, standard_output, launch_number
            captured = bytearray()
            standard_output = bytearray()
            launch_number += 1
            process = launch(args.editor, root, scratch / 'recent', env,
                             read_only=read_only, binary=True)
            window = wait_for_window(args.xdotool, env,
                on_failure=lambda: retain_startup_failure(process, env, scratch))
            send('windowsize', '--sync', window, '1600', '1200')
            send('windowfocus', '--sync', window)
            wait_ui(lambda value: value['focused'] == '1', 'GUI did not acknowledge focus')
            key('ctrl+alt+shift+p')
            wait_ui(lambda value: 'c0' in value, 'Prefab panel did not open')
            return window

        def close_host(window):
            nonlocal process
            request_window_close(window, env)
            output, diagnostics = collect_output(
                process, 15, stdout_prefix=bytes(standard_output), stderr_prefix=bytes(captured))
            standard_output[:] = output.encode('utf-8')
            captured[:] = diagnostics.encode('utf-8')
            retain_output()
            diagnostics = (captured + standard_output).decode('utf-8', errors='replace')
            require(process.returncode == 0, 'Native prefab host close failed')
            require(not re.search(r'\b(?:VUID-|SYNC-)[A-Za-z0-9_-]*', diagnostics),
                    'Native prefab host emitted Vulkan validation errors')
            process = None

        window = open_host()
        text_control(window, 0, base_id)
        control(window, 1)
        wait_log(r'prefab action=0 applied=1 .*dirty=1')
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=1 dirty=0')
        first = asset(base)
        require(first[1] == 1 and first[3] == original, 'Initial actual prefab capture changed source')
        control(window, 10)
        text_control(window, 11, 'Isolated source')
        key('Return')
        text_control(window, 12, '3.5')
        key('Return')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=2 dirty=0', start)
        edited = asset(base)
        require(edited[1] == 2 and edited[2] == first[2] and opaque in edited[3] and
                b'node ' + node + b' 0 Isolated source\n' in edited[3] and
                re.search(rb'^' + node + rb' 0 3\.5 ', edited[3], re.M),
                'Actual prefab fields/save changed stable IDs or unknown data')
        control(window, 8)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=3 dirty=0', start)
        undone = asset(base)
        require(re.search(rb'^' + node + rb' 0 0 ', undone[3], re.M) and
                b'node ' + node + b' 0 Isolated source\n' in undone[3],
                'Actual field Undo was lost by publication')
        control(window, 9)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=4 dirty=0', start)
        restored = asset(base)
        require(restored[3] == edited[3] and restored[2] == first[2], 'Actual field Redo failed')
        text_control(window, 0, variant_id)
        start = len(captured)
        control(window, 3)
        wait_log(r'prefab action=2 applied=1 .*revision=0 dirty=1', start)
        request_window_close(window, env)
        time.sleep(.4)
        key('Escape')
        require(process.poll() is None and not variant.exists() and asset(base)[0] == restored[0],
                'Actual dirty-prefab window close discarded work or published without consent')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=1 dirty=0', start)
        child_asset = asset(variant)
        (scratch / 'variant-before-revert.nxprefab').write_bytes(child_asset[0])
        require(child_asset[3] == restored[3] and child_asset[2] == restored[2] and
                child_asset[0][32:48] == restored[0][8:24] and
                struct.unpack_from('<Q', child_asset[0], 48)[0] == 4,
                'Actual variant lost its exact base/identity/source')
        require(source.read_bytes() == original and asset(base)[0] == restored[0],
                'Prefab workflow changed its original scene or base')
        before_review = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        control(window, 10)
        text_control(window, 11, 'Variant override')
        key('Return')
        text_control(window, 12, '9')
        key('Return')
        wait_ui(lambda value: value.get('node') == node.decode() and
                value.get('name_hex') == b'Variant override'.hex() and
                value.get('x') == '9', 'Both variant edits were not committed before Review')
        start = len(captured)
        control(window, 15)
        wait_log(r'prefab action=5 applied=1 .*dirty=1', start)
        control(window, 16)
        time.sleep(.3)
        start = len(captured)
        control(window, 17)
        wait_log(r'prefab action=6 applied=1 .*dirty=0', start)
        require(before_review == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Review/revert published source or changed project files')
        control(window, 8)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=2 dirty=0', start)
        undo_revert = asset(variant)
        (scratch / 'variant-after-undo.nxprefab').write_bytes(undo_revert[0])
        require(b'node ' + node + b' 0 Variant override\n' in undo_revert[3] and
                re.search(rb'^' + node + rb' 0 9 ', undo_revert[3], re.M) and
                undo_revert[2] == child_asset[2] and opaque in undo_revert[3],
                'One native Undo did not restore all reverted properties/identities')
        control(window, 9)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=3 dirty=0', start)
        require(asset(variant)[3] == child_asset[3] and asset(variant)[2] == child_asset[2] and
                source.read_bytes() == original and asset(base)[0] == restored[0],
                'Native Redo lost exact source properties or changed original/base')
        # Select one stable field in the actual differences table; preserve the other edit.
        root_fields = next(properties for identity, properties in child_asset[2]
                           if struct.unpack_from('<Q', identity, 16)[0] == int(node))
        fields = {name: struct.unpack('<QQ', identity) for identity, name in root_fields}
        selected_name = fields[b'name'] < fields[b'transform.position']
        control(window, 10)
        text_control(window, 11, 'Selected override')
        key('Return')
        text_control(window, 12, '7')
        key('Return')
        unchanged_files = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        start = len(captured)
        control(window, 15)
        wait_log(r'prefab action=5 applied=1 .*dirty=1', start)
        observed_click(window, 'p0')
        start = len(captured)
        control(window, 19)
        wait_log(r'prefab action=7 applied=1 .*dirty=1', start)
        control(window, 16)
        start = len(captured)
        control(window, 17)
        wait_log(r'prefab action=6 applied=1 .*dirty=1', start)
        require(unchanged_files == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Selected review/revert wrote project files before explicit Save')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=4 dirty=0', start)
        partial = asset(variant)
        expected_name = b'Isolated source' if selected_name else b'Selected override'
        expected_position = rb'7' if selected_name else rb'3\.5'
        require(b'node ' + node + b' 0 ' + expected_name + b'\n' in partial[3] and
                re.search(rb'^' + node + rb' 0 ' + expected_position + rb' ', partial[3], re.M) and
                partial[2] == child_asset[2] and opaque in partial[3],
                'Actual selected revert changed an unselected value, stable identity or unknown bytes; '
                f'name_first={selected_name} expected_name={expected_name!r} '
                f'expected_position={expected_position!r} '
                f'metadata_match={partial[2] == child_asset[2]} opaque_retained={opaque in partial[3]} '
                f'actual_prefix={partial[3][:2048]!r}')
        control(window, 8)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=5 dirty=0', start)
        selected_undo = asset(variant)
        require(b'node ' + node + b' 0 Selected override\n' in selected_undo[3] and
                re.search(rb'^' + node + rb' 0 7 ', selected_undo[3], re.M),
                'One selected native Undo failed to restore both edits')
        control(window, 9)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=6 dirty=0', start)
        require(asset(variant)[3] == partial[3] and asset(variant)[2] == partial[2],
                'One selected native Redo failed to retain unselected properties')
        start = len(captured)
        control(window, 15)
        wait_log(r'prefab action=5 applied=1 .*dirty=0', start)
        control(window, 16)
        start = len(captured)
        control(window, 17)
        wait_log(r'prefab action=6 applied=1 .*dirty=1', start)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=7 dirty=0', start)
        require(asset(variant)[3] == child_asset[3] and asset(variant)[2] == child_asset[2] and
                source.read_bytes() == original and asset(base)[0] == restored[0],
                'Full review after selected workflow failed to restore exact source properties')
        # Explicit selected publication advances only the exact current base source.
        control(window, 10)
        text_control(window, 11, 'Source applied')
        key('Return')
        text_control(window, 12, '11')
        key('Return')
        before_apply = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        start = len(captured)
        control(window, 15)
        wait_log(r'prefab action=5 applied=1 .*dirty=1', start)
        observed_click(window, 'p0')
        start = len(captured)
        control(window, 19)
        wait_log(r'prefab action=7 applied=1 .*dirty=1', start)
        control(window, 20)
        require(before_apply == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Source application review/confirmation published before explicit consent')
        start = len(captured)
        control(window, 21)
        wait_log(r'prefab action=8 applied=1 .*revision=7 dirty=1', start)
        applied_source = asset(base)
        source_name = b'Source applied' if selected_name else b'Isolated source'
        source_position = rb'3\.5' if selected_name else rb'11'
        require(applied_source[1] == 5 and applied_source[2] == restored[2] and
                b'node ' + node + b' 0 ' + source_name + b'\n' in applied_source[3] and
                re.search(rb'^' + node + rb' 0 ' + source_position + rb' ', applied_source[3], re.M) and
                opaque in applied_source[3] and asset(variant)[1] == 7 and
                asset(variant)[3] == child_asset[3] and source.read_bytes() == original,
                'Selected source publication changed unselected values, variant file, IDs or original scene')
        retained_base = root / '.nexora/prefabs/revisions' / base_id / '4.nxprefab'
        require(retained_base.read_bytes() == restored[0], 'Source apply lost exact prior base revision')
        after_apply = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        changed = {path for path in before_apply.keys() | after_apply.keys()
                   if before_apply.get(path) != after_apply.get(path)}
        require(changed == {base.relative_to(root), retained_base.relative_to(root)},
                'Source apply changed unrelated project files')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=8 dirty=0', start)
        after_local_save = asset(variant)
        require(b'node ' + node + b' 0 Source applied\n' in after_local_save[3] and
                re.search(rb'^' + node + rb' 0 11 ', after_local_save[3], re.M) and
                struct.unpack_from('<Q', after_local_save[0], 48)[0] == 4,
                'Source publication acknowledged/rewrote local edits or implicitly rebased the variant')
        control(window, 8)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=9 dirty=0', start)
        require(b'node ' + node + b' 0 Source applied\n' in asset(variant)[3] and
                re.search(rb'^' + node + rb' 0 3\.5 ', asset(variant)[3], re.M),
                'Source apply occupied/erased local Undo history')
        control(window, 9)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=10 dirty=0', start)
        require(asset(variant)[3] == after_local_save[3] and asset(variant)[2] == child_asset[2] and
                asset(base)[0] == applied_source[0] and source.read_bytes() == original,
                'Source apply changed local Redo, stable identities or published base after Save')
        # Create two real three-way conflicts against the retained v4 reference.
        text_control(window, 0, base_id)
        start = len(captured)
        control(window, 2)
        wait_log(r'prefab action=1 applied=1 .*revision=5 dirty=0', start)
        control(window, 10)
        text_control(window, 11, 'New source')
        key('Return')
        text_control(window, 12, '19')
        key('Return')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=6 dirty=0', start)
        rebase_source = asset(base)
        text_control(window, 0, variant_id)
        start = len(captured)
        control(window, 2)
        wait_log(r'prefab action=1 applied=1 .*revision=10 dirty=0', start)
        control(window, 10)
        before_rebase_variant = asset(variant)
        rebase_before = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        start = len(captured)
        control(window, 23)
        wait_log(r'prefab action=9 applied=1 .*revision=10 dirty=0', start)
        control(window, 25, enabled=False)
        require(rebase_before == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Unresolved native rebase wrote project files')
        # Stable field UUID ordering defines the two actual clipped table rows.
        name_row, position_row = (0, 1) if selected_name else (1, 0)
        observed_click(window, f'choice{name_row}_2')
        observed_click(window, f'choice{name_row}_1')  # Take source name.
        observed_click(window, f'choice{position_row}_2')
        observed_click(window, f'choice{position_row}_0')  # Keep local complete position group.
        start = len(captured)
        control(window, 24)
        wait_log(r'prefab action=10 applied=1 .*revision=10 dirty=0', start)
        control(window, 25)
        require(rebase_before == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Native rebase preparation/confirmation published without explicit Save')
        start = len(captured)
        control(window, 26)
        wait_log(r'prefab action=11 applied=1 .*revision=10 dirty=1', start)
        require(rebase_before == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Native rebase wrote sources before explicit Save')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=11 dirty=0', start)
        rebased = asset(variant)
        require(b'node ' + node + b' 0 New source\n' in rebased[3] and
                re.search(rb'^' + node + rb' 0 11 ', rebased[3], re.M) and
                rebased[2] == child_asset[2] and opaque in rebased[3] and
                struct.unpack_from('<Q', rebased[0], 48)[0] == 6 and
                asset(base)[0] == rebase_source[0] and source.read_bytes() == original,
                'Native rebase choices lost whole-group overrides, exact reference, IDs or source isolation')
        retained_variant = root / '.nexora/prefabs/revisions' / variant_id / '10.nxprefab'
        require(retained_variant.read_bytes() == before_rebase_variant[0],
                'Native rebase publication lost exact previous variant')
        control(window, 8)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=12 dirty=0', start)
        unrebased = asset(variant)
        require(unrebased[3] == after_local_save[3] and unrebased[2] == child_asset[2] and
                struct.unpack_from('<Q', unrebased[0], 48)[0] == 4,
                'One native Undo failed to restore properties plus exact retained reference')
        control(window, 9)
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=13 dirty=0', start)
        require(asset(variant)[3] == rebased[3] and asset(variant)[2] == rebased[2] and
                struct.unpack_from('<Q', asset(variant)[0], 48)[0] == 6 and
                asset(base)[0] == rebase_source[0],
                'One native Redo failed properties/reference history or mutated the source')
        # Advance source again through actual controls for read-only latest-source review.
        text_control(window, 0, base_id)
        start = len(captured)
        control(window, 2)
        wait_log(r'prefab action=1 applied=1 .*revision=6 dirty=0', start)
        control(window, 10)
        text_control(window, 11, 'Readonly newer source')
        key('Return')
        start = len(captured)
        control(window, 4)
        wait_log(r'prefab action=3 applied=1 .*revision=7 dirty=0', start)
        # Instantiate the exact saved variant into the original active Scene, independently
        # of the isolation document and the subsequently advanced base publication.
        text_control(window, 0, variant_id)
        start = len(captured)
        control(window, 2)
        wait_log(r'prefab action=1 applied=1 .*revision=13 dirty=0', start)
        placement_before = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        start = len(captured)
        control(window, 28)
        wait_log(r'prefab action=12 applied=1 .*revision=13 dirty=0', start)
        require(placement_before == {p.relative_to(root): p.read_bytes()
                                    for p in root.rglob('*') if p.is_file()},
                'Native scene instantiation published files before explicit Scene Save')
        key('ctrl+alt+shift+p')  # Hide the clean panel through its actual toggle shortcut.
        click(window, 397, 29)  # Restore original Scene focus for ordinary Save/Undo/Redo.
        scene_shortcut('s')
        placed_scene = wait_scene(lambda value: value.startswith(b'NEXORA_EDITOR_SCENE 4\n'),
                                  'Explicit Scene Save did not publish placement bindings')
        scene_nodes = re.findall(rb'^node (\d+) ', placed_scene, re.M)
        clone = next((identity for identity in scene_nodes if identity != node), None)
        require(len(scene_nodes) == 2 and clone and
                b'node ' + clone + b' 0 New source\n' in placed_scene and
                re.search(rb'^' + clone + rb' 0 11 ', placed_scene, re.M) and
                len(re.findall(rb'^opaque .+$', placed_scene, re.M)) == 2 and
                re.search(rb'^prefab-placement [0-9a-f-]{36} ' + variant_id.encode() + rb' 13$',
                          placed_scene, re.M) and
                re.search(rb'^prefab-node [0-9a-f-]{36} 0 [0-9a-f-]{36} ' + clone + rb'$',
                          placed_scene, re.M),
                'Native saved placement lost exact revision, scoped identity, properties or unknown data')
        scene_shortcut('z')
        scene_shortcut('s')
        wait_scene(lambda value: value == original,
                   'One native Scene Undo failed to remove the complete placement and bindings')
        scene_shortcut('y')
        scene_shortcut('s')
        wait_scene(lambda value: value == placed_scene,
                   'One native Scene Redo failed to restore exact placement bytes and bindings')
        placement_after = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        placement_changed = {path for path in placement_before.keys() | placement_after.keys()
                             if placement_before.get(path) != placement_after.get(path)}
        startup_path = Path('.nexora/scene-session.ini')
        expected_startup = (b'schema=1\nproject=' + project_id + b'\nscene=' +
                            source.relative_to(root).as_posix().encode() + b'\n')
        require(source.relative_to(root) in placement_changed and
                placement_changed <= {source.relative_to(root), startup_path} and
                placement_after.get(startup_path) == expected_startup,
                'Scene placement/save/history changed unexpected files: ' +
                ', '.join(sorted(str(path) for path in placement_changed)))
        close_host(window)
        before = {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()}
        window = open_host(True)
        text_control(window, 0, variant_id)
        control(window, 2)
        wait_log(r'prefab action=1 applied=1 .*revision=13 dirty=0')
        control(window, 28, enabled=False)
        require(b'prefab action=12' not in captured, 'Read-only prefab enabled scene instantiation')
        start = len(captured)
        control(window, 15)
        wait_log(r'prefab action=5 applied=1 .*dirty=0', start)
        control(window, 16, enabled=False)
        require(b'prefab action=6' not in captured, 'Read-only review enabled property revert')
        start = len(captured)
        control(window, 23)
        wait_log(r'prefab action=9 applied=1 .*revision=13 dirty=0', start)
        start = len(captured)
        control(window, 24)
        wait_log(r'prefab action=10 applied=1 .*revision=13 dirty=0', start)
        control(window, 25, enabled=False)
        require(b'prefab action=11' not in captured, 'Read-only latest-source review enabled rebase')
        control(window, 10)
        text_control(window, 11, 'Forbidden readonly edit', enabled=False)
        key('Return')
        control(window, 4, enabled=False)
        close_host(window)
        require(before == {p.relative_to(root): p.read_bytes() for p in root.rglob('*') if p.is_file()},
                'Read-only reopened prefab controls changed project files')
        succeeded = True
    finally:
        if process is not None:
            if process.poll() is None:
                process.kill()
            output, diagnostics = process.communicate(timeout=10)
            standard_output.extend(output)
            captured.extend(diagnostics)
            retain_output()
        if xvfb.poll() is None:
            xvfb.terminate()
        xvfb.communicate(timeout=10)
        actions.close()
        if succeeded:
            shutil.rmtree(scratch)
        else:
            print(f'Prefab failure evidence retained: {scratch}', flush=True)


if __name__ == '__main__':
    main()
